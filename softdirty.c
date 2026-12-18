#define _GNU_SOURCE
#include "softdirty.h"
#include "memread.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <unistd.h>

#define PM_BATCH 4096

static uint64_t max_off_t(void)
{
	return sizeof(off_t) == 4 ? (uint64_t)INT32_MAX : (uint64_t)INT64_MAX;
}

int sd_clear(pid_t pid)
{
	char path[64];
	int fd;
	ssize_t n;
	int saved;

	if (pid <= 0) {
		errno = EINVAL;
		return -1;
	}

	snprintf(path, sizeof(path), "/proc/%d/clear_refs", (int)pid);
	fd = open(path, O_WRONLY);
	if (fd < 0)
		return -1;

	do {
		n = write(fd, "4", 1);
	} while (n < 0 && errno == EINTR);

	saved = errno;
	close(fd);
	if (n != 1) {
		errno = n < 0 ? saved : EIO;
		return -1;
	}
	return 0;
}

static int pread_full(int fd, void *buf, size_t len, off_t off)
{
	unsigned char *p = buf;
	size_t done = 0;
	uint64_t off_max = max_off_t();

	if (off < 0) {
		errno = EINVAL;
		return -1;
	}

	while (done < len) {
		ssize_t n;

		if ((uint64_t)done > off_max - (uint64_t)off) {
			errno = EOVERFLOW;
			return -1;
		}
		n = pread(fd, p + done, len - done, off + (off_t)done);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			if (n == 0)
				errno = EIO;
			return -1;
		}
		done += (size_t)n;
	}
	return 0;
}

int sd_dirty_ranges(pid_t pid, const region_vec_t *regions, size_t max_range,
		    region_vec_t *out, sd_stats_t *st)
{
	char path[64];
	uint64_t entries[PM_BATCH];
	uint64_t off_max = max_off_t();
	size_t ps;
	int fd;

	if (pid <= 0 || !regions || !out) {
		errno = EINVAL;
		return -1;
	}

	snprintf(path, sizeof(path), "/proc/%d/pagemap", (int)pid);
	fd = open(path, O_RDONLY);
	if (fd < 0)
		return -1;

	ps = mem_page_size();
	out->count = 0;
	if (st) {
		st->total_pages = 0;
		st->dirty_pages = 0;
	}

	for (size_t r = 0; r < regions->count; r++) {
		uint64_t rstart = regions->items[r].start;
		uint64_t rend = regions->items[r].end;
		size_t npages;
		size_t first_in_region = out->count;

		if (rend < rstart) {
			close(fd);
			errno = EINVAL;
			return -1;
		}
		npages = (size_t)((rend - rstart) / ps);

		for (size_t done = 0; done < npages; done += PM_BATCH) {
			size_t cnt = npages - done < PM_BATCH ?
				     npages - done : PM_BATCH;
			uint64_t vaddr = rstart + done * ps;
			uint64_t pidx = vaddr / ps;
			off_t off;

			if (pidx > off_max / sizeof(uint64_t)) {
				close(fd);
				errno = EOVERFLOW;
				return -1;
			}
			off = (off_t)(pidx * sizeof(uint64_t));

			if (pread_full(fd, entries, cnt * sizeof(uint64_t),
				       off) != 0) {
				int saved = errno;

				close(fd);
				errno = saved;
				return -1;
			}

			for (size_t k = 0; k < cnt; k++) {
				uint64_t page = vaddr + k * ps;
				mem_region_t *last;

				if (!(entries[k] & PM_SOFT_DIRTY))
					continue;

				if (page > UINT64_MAX - ps) {
					close(fd);
					errno = EOVERFLOW;
					return -1;
				}
				if (st)
					st->dirty_pages++;

				last = out->count > first_in_region ?
				       &out->items[out->count - 1] : NULL;
				if (last && last->end == page &&
				    (page + ps - last->start) <= max_range) {
					last->end = page + ps;
				} else if (vec_push(out, page,
						    page + ps) != 0) {
					int saved = errno;

					close(fd);
					errno = saved ? saved : ENOMEM;
					return -1;
				}
			}
		}
		if (st)
			st->total_pages += npages;
	}

	close(fd);
	return 0;
}
