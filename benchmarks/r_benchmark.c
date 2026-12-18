#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/ptrace.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <sys/wait.h>

#define SIZE (10UL * 1024 * 1024)
#define REPS 3

static double now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

static uint64_t max_off_t(void)
{
	return sizeof(off_t) == 4 ? (uint64_t)INT32_MAX : (uint64_t)INT64_MAX;
}

static int ok(const unsigned char *buf)
{
	return buf[0] == 0xAB && buf[SIZE - 1] == 0xAB;
}

static double bench_vm(pid_t pid, uint64_t addr, unsigned char *buf)
{
	size_t done = 0;
	double t0, t1;

	if (addr > UINT64_MAX - (SIZE - 1)) {
		errno = EOVERFLOW;
		perror("process_vm_readv");
		return -1;
	}

	t0 = now();
	while (done < SIZE) {
		struct iovec l = {
			.iov_base = buf + done,
			.iov_len = SIZE - done,
		};
		struct iovec r = {
			.iov_base = (void *)(uintptr_t)(addr + done),
			.iov_len = SIZE - done,
		};
		ssize_t n = process_vm_readv(pid, &l, 1, &r, 1, 0);

		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			if (n == 0)
				errno = EIO;
			perror("process_vm_readv");
			return -1;
		}
		done += (size_t)n;
	}
	t1 = now();

	return t1 - t0;
}

static double bench_pread(pid_t pid, uint64_t addr, unsigned char *buf)
{
	char path[64];
	uint64_t off_max = max_off_t();
	size_t done = 0;
	double t0, t1;
	int fd;

	if (addr > off_max - (SIZE - 1)) {
		errno = EOVERFLOW;
		perror("pread");
		return -1;
	}

	snprintf(path, sizeof(path), "/proc/%d/mem", (int)pid);
	fd = open(path, O_RDONLY);
	if (fd < 0) {
		perror("open mem");
		return -1;
	}

	t0 = now();
	while (done < SIZE) {
		ssize_t n = pread(fd, buf + done, SIZE - done,
				  (off_t)(addr + done));

		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			if (n == 0)
				errno = EIO;
			perror("pread");
			close(fd);
			return -1;
		}
		done += (size_t)n;
	}
	t1 = now();

	close(fd);
	return t1 - t0;
}

static double bench_ptrace(pid_t pid, uint64_t addr, unsigned char *buf)
{
	int status;
	pid_t wret;
	double t0, t1;

	if (addr > UINT64_MAX - (SIZE - 1)) {
		errno = EOVERFLOW;
		perror("PTRACE_PEEKDATA");
		return -1;
	}

	if (ptrace(PTRACE_ATTACH, pid, NULL, NULL) == -1) {
		perror("PTRACE_ATTACH");
		return -1;
	}

	do {
		wret = waitpid(pid, &status, 0);
	} while (wret == -1 && errno == EINTR);

	if (wret == -1 || !WIFSTOPPED(status)) {
		if (wret == -1)
			perror("waitpid");
		ptrace(PTRACE_DETACH, pid, NULL, NULL);
		return -1;
	}

	t0 = now();
	for (size_t off = 0; off < SIZE; off += sizeof(long)) {
		size_t chunk = SIZE - off < sizeof(long) ?
			       SIZE - off : sizeof(long);
		long w;

		errno = 0;
		w = ptrace(PTRACE_PEEKDATA, pid,
			   (void *)(uintptr_t)(addr + off), NULL);
		if (w == -1 && errno) {
			perror("PTRACE_PEEKDATA");
			ptrace(PTRACE_DETACH, pid, NULL, NULL);
			return -1;
		}
		memcpy(buf + off, &w, chunk);
	}
	t1 = now();

	ptrace(PTRACE_DETACH, pid, NULL, NULL);
	return t1 - t0;
}

typedef double (*bench_fn)(pid_t, uint64_t, unsigned char *);

static void run(const char *name, bench_fn fn, pid_t pid, uint64_t addr,
		unsigned char *buf)
{
	double total = 0;
	double avg;

	for (int i = 0; i < REPS; i++) {
		double t;

		memset(buf, 0, SIZE);
		t = fn(pid, addr, buf);
		if (t < 0) {
			printf("%-18s EROARE\n", name);
			return;
		}
		if (!ok(buf)) {
			printf("%-18s date incorecte!\n", name);
			return;
		}
		total += t;
	}
	avg = total / REPS;
	printf("%-18s %9.4f s   %9.1f MB/s\n",
	       name, avg, (SIZE / (1024.0 * 1024.0)) / avg);
}

int main(int argc, char **argv)
{
	char *end;
	long pid_l;
	pid_t pid;
	uint64_t addr;
	unsigned char *buf;

	if (argc < 3) {
		fprintf(stderr, "Folosire: %s <pid> <adresa_hex>\n", argv[0]);
		return 1;
	}

	errno = 0;
	pid_l = strtol(argv[1], &end, 10);
	if (errno || end == argv[1] || *end != '\0' ||
	    pid_l <= 0 || pid_l > INT_MAX) {
		fprintf(stderr, "PID invalid: %s\n", argv[1]);
		return 1;
	}
	pid = (pid_t)pid_l;

	errno = 0;
	addr = strtoull(argv[2], &end, 16);
	if (errno || end == argv[2] || *end != '\0') {
		fprintf(stderr, "Adresa hex invalida: %s\n", argv[2]);
		return 1;
	}

	buf = malloc(SIZE);
	if (!buf) {
		perror("malloc");
		return 1;
	}

	printf("Citire %lu MiB, media pe %d rulari\n",
	       SIZE / (1024 * 1024), REPS);
	run("process_vm_readv", bench_vm, pid, addr, buf);
	run("pread /proc/mem", bench_pread, pid, addr, buf);
	run("ptrace PEEKDATA", bench_ptrace, pid, addr, buf);

	free(buf);
	return 0;
}
