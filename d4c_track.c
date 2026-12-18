#define _GNU_SOURCE
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/uio.h>
#include "parser.h"
#include "memread.h"
#include "softdirty.h"

#ifndef IOV_MAX
#define IOV_MAX 1024
#endif

#define MAX_RANGE (1UL << 20)
#define SCRATCH   (16UL * 1024 * 1024)
#define MAX_PRINT 20

typedef struct {
	region_vec_t regs;
	unsigned char **base;
} snapshot_t;

static double now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

static long find_region(const region_vec_t *regs, uint64_t addr)
{
	size_t lo = 0;
	size_t hi = regs->count;

	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;

		if (addr < regs->items[mid].start)
			hi = mid;
		else if (addr >= regs->items[mid].end)
			lo = mid + 1;
		else
			return (long)mid;
	}
	return -1;
}

static void snapshot_free(snapshot_t *s)
{
	if (s->base) {
		for (size_t i = 0; i < s->regs.count; i++)
			free(s->base[i]);
		free(s->base);
	}
	free(s->regs.items);
}

static int snapshot_full(pid_t pid, snapshot_t *s)
{
	if (s->regs.count == 0)
		return 0;

	s->base = calloc(s->regs.count, sizeof(*s->base));
	if (!s->base)
		return -1;

	for (size_t i = 0; i < s->regs.count; i++) {
		uint64_t span = s->regs.items[i].end - s->regs.items[i].start;
		size_t len;

		if (span > SIZE_MAX) {
			errno = EOVERFLOW;
			return -1;
		}
		len = (size_t)span;
		s->base[i] = malloc(len);
		if (!s->base[i])
			return -1;
		if (read_remote(pid, s->regs.items[i].start,
				s->base[i], len) < 0)
			return -1;
	}
	return 0;
}

static size_t compare_range(snapshot_t *s, uint64_t start,
			    const unsigned char *fresh, size_t len,
			    size_t *printed)
{
	long idx = find_region(&s->regs, start);
	unsigned char *base;
	size_t changes = 0;

	if (idx < 0)
		return 0;

	base = s->base[idx] + (start - s->regs.items[idx].start);

	for (size_t off = 0; off + 4 <= len; off += 4) {
		if (memcmp(base + off, fresh + off, 4) == 0)
			continue;
		changes++;
		if (*printed < MAX_PRINT) {
			int32_t old_v, new_v;

			memcpy(&old_v, base + off, 4);
			memcpy(&new_v, fresh + off, 4);
			printf("  %#" PRIx64 ": %" PRId32 " -> %" PRId32 "\n",
			       start + off, old_v, new_v);
			(*printed)++;
		}
	}
	memcpy(base, fresh, len);
	return changes;
}

static int read_dirty(pid_t pid, snapshot_t *s, const region_vec_t *ranges,
		      unsigned char *scratch, size_t *changed, size_t *bytes)
{
	struct iovec local[IOV_MAX];
	struct iovec remote[IOV_MAX];
	size_t printed = 0;
	size_t i = 0;

	while (i < ranges->count) {
		size_t cnt = 0;
		size_t used = 0;
		ssize_t n;

		while (i < ranges->count && cnt < IOV_MAX) {
			uint64_t span = ranges->items[i].end -
					ranges->items[i].start;
			size_t len;

			if (span > SCRATCH - used)
				break;
			len = (size_t)span;
			local[cnt].iov_base = scratch + used;
			local[cnt].iov_len = len;
			remote[cnt].iov_base =
				(void *)(uintptr_t)ranges->items[i].start;
			remote[cnt].iov_len = len;
			used += len;
			cnt++;
			i++;
		}

		if (cnt == 0) {
			errno = EMSGSIZE;
			return -1;
		}

		do {
			n = process_vm_readv(pid, local, cnt, remote, cnt, 0);
		} while (n < 0 && errno == EINTR);

		if (n < 0 && errno != EFAULT)
			return -1;
		if (n != (ssize_t)used) {
			for (size_t j = 0; j < cnt; j++) {
				uint64_t raddr =
					(uint64_t)(uintptr_t)remote[j].iov_base;

				if (read_remote(pid, raddr, local[j].iov_base,
						local[j].iov_len) < 0)
					return -1;
			}
		}

		*bytes += used;
		for (size_t j = 0; j < cnt; j++) {
			uint64_t raddr =
				(uint64_t)(uintptr_t)remote[j].iov_base;

			*changed += compare_range(s, raddr, local[j].iov_base,
						  local[j].iov_len, &printed);
		}
	}
	if (*changed > printed)
		printf("  ... si inca %zu schimbari\n", *changed - printed);
	return 0;
}

static void sleep_seconds(double sec)
{
	struct timespec ts;
	time_t whole;
	long nsec;

	if (!(sec > 0.0))
		return;
	whole = (time_t)sec;
	nsec = (long)((sec - (double)whole) * 1e9);
	if (nsec >= 1000000000L) {
		whole += 1;
		nsec -= 1000000000L;
	}
	ts.tv_sec = whole;
	ts.tv_nsec = nsec;
	while (nanosleep(&ts, &ts) == -1 && errno == EINTR)
		;
}

static int parse_int(const char *s, int min_v, int max_v, int *out)
{
	char *end;
	long val;

	errno = 0;
	val = strtol(s, &end, 10);
	if (errno || end == s || *end != '\0' || val < min_v || val > max_v)
		return -1;
	*out = (int)val;
	return 0;
}

int main(int argc, char **argv)
{
	int pid_i;
	pid_t pid;
	double interval = 1.0;
	int rounds = 5;
	snapshot_t snap = { 0 };
	uint64_t total_bytes = 0;
	double t0, t_full;
	unsigned char *scratch;
	region_vec_t ranges = { 0 };
	double sum_scan = 0;
	int ok_rounds = 0;
	int ret = 0;

	if (argc < 2) {
		fprintf(stderr, "Folosire: %s <pid> [interval_s=1] [runde=5]\n",
			argv[0]);
		return 1;
	}
	if (parse_int(argv[1], 1, INT_MAX, &pid_i) != 0) {
		fprintf(stderr, "PID invalid: %s\n", argv[1]);
		return 1;
	}
	pid = (pid_t)pid_i;

	if (argc >= 3) {
		char *end;

		errno = 0;
		interval = strtod(argv[2], &end);
		if (errno || end == argv[2] || *end != '\0' ||
		    !(interval >= 0.0)) {
			fprintf(stderr, "Interval invalid: %s\n", argv[2]);
			return 1;
		}
	}
	if (argc >= 4 && parse_int(argv[3], 1, INT_MAX, &rounds) != 0) {
		fprintf(stderr, "Numar de runde invalid: %s\n", argv[3]);
		return 1;
	}

	if (read_rw_regions(pid, &snap.regs) != 0)
		return 1;

	for (size_t i = 0; i < snap.regs.count; i++)
		total_bytes += snap.regs.items[i].end -
			       snap.regs.items[i].start;
	printf("%zu regiuni rw-p, %.2f MiB\n",
	       snap.regs.count, total_bytes / (1024.0 * 1024.0));

	if (sd_clear(pid) != 0) {
		fprintf(stderr,
			"clear_refs: %s (kernel cu CONFIG_MEM_SOFT_DIRTY? acelasi utilizator?)\n",
			strerror(errno));
		snapshot_free(&snap);
		return 1;
	}

	t0 = now();
	if (snapshot_full(pid, &snap) != 0) {
		fprintf(stderr, "snapshot complet: %s\n", strerror(errno));
		snapshot_free(&snap);
		return 1;
	}
	t_full = now() - t0;
	printf("Snapshot complet: %.3f ms\n", t_full * 1e3);

	scratch = malloc(SCRATCH);
	if (!scratch) {
		perror("malloc");
		snapshot_free(&snap);
		return 1;
	}

	for (int r = 1; r <= rounds; r++) {
		sd_stats_t st;
		size_t changed = 0;
		size_t bytes = 0;
		double a, b, c, d;

		sleep_seconds(interval);
		printf("--- Runda %d ---\n", r);

		a = now();
		if (sd_dirty_ranges(pid, &snap.regs, MAX_RANGE,
				    &ranges, &st) != 0) {
			fprintf(stderr, "pagemap: %s\n", strerror(errno));
			ret = 1;
			break;
		}
		b = now();
		if (sd_clear(pid) != 0) {
			fprintf(stderr, "clear_refs: %s\n", strerror(errno));
			ret = 1;
			break;
		}
		c = now();
		if (read_dirty(pid, &snap, &ranges, scratch,
			       &changed, &bytes) != 0) {
			fprintf(stderr, "citire pagini murdare: %s\n",
				strerror(errno));
			ret = 1;
			break;
		}
		d = now();

		printf("  %zu/%zu pagini murdare (%.2f%%), %zu intervale, %zu KiB citite\n",
		       st.dirty_pages, st.total_pages,
		       st.total_pages ?
		       100.0 * st.dirty_pages / st.total_pages : 0.0,
		       ranges.count, bytes / 1024);
		printf("  pagemap %.3f ms | clear_refs %.3f ms | citire %.3f ms | %zu valori int32 schimbate\n",
		       (b - a) * 1e3, (c - b) * 1e3, (d - c) * 1e3, changed);

		sum_scan += d - a;
		ok_rounds++;
	}

	if (ok_rounds > 0) {
		double avg = sum_scan / ok_rounds;

		printf("Medie runda soft-dirty: %.3f ms vs snapshot complet %.3f ms (x%.1f)\n",
		       avg * 1e3, t_full * 1e3, avg > 0 ? t_full / avg : 0.0);
	}

	free(ranges.items);
	free(scratch);
	snapshot_free(&snap);
	return ret;
}
