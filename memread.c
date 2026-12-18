#define _GNU_SOURCE
#include "memread.h"
#include <errno.h>
#include <limits.h>
#include <string.h>
#include <unistd.h>
#include <sys/uio.h>

size_t mem_page_size(void)
{
	static size_t ps;

	if (ps == 0) {
		long v = sysconf(_SC_PAGESIZE);

		ps = v > 0 ? (size_t)v : 4096;
	}
	return ps;
}

ssize_t read_remote(pid_t pid, uint64_t addr, void *buf, size_t len)
{
	unsigned char *dst = buf;
	size_t ps = mem_page_size();
	size_t off = 0;
	size_t good = 0;

	if (pid <= 0 || (!buf && len > 0) || len > (size_t)SSIZE_MAX ||
	    (len > 0 && addr > UINT64_MAX - (len - 1))) {
		errno = EINVAL;
		return -1;
	}

	while (off < len) {
		struct iovec l = {
			.iov_base = dst + off,
			.iov_len = len - off,
		};
		struct iovec r = {
			.iov_base = (void *)(uintptr_t)(addr + off),
			.iov_len = len - off,
		};
		ssize_t n = process_vm_readv(pid, &l, 1, &r, 1, 0);
		size_t skip;

		if (n > 0) {
			off += (size_t)n;
			good += (size_t)n;
			continue;
		}
		if (n == 0) {
			errno = EIO;
			return -1;
		}
		if (errno == EINTR)
			continue;
		if (errno != EFAULT)
			return -1;

		skip = ps - (size_t)((addr + off) % ps);
		if (skip > len - off)
			skip = len - off;
		memset(dst + off, 0, skip);
		off += skip;
	}
	return (ssize_t)good;
}
