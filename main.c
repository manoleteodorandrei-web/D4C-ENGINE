#define _GNU_SOURCE
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "parser.h"
#include "memread.h"

#define CHUNK (16UL * 1024 * 1024)

static int parse_pid(const char *s, pid_t *out)
{
	char *end;
	long val;

	errno = 0;
	val = strtol(s, &end, 10);
	if (errno || end == s || *end != '\0' || val <= 0 || val > INT_MAX)
		return -1;
	*out = (pid_t)val;
	return 0;
}

static int parse_i32(const char *s, int32_t *out)
{
	char *end;
	long val;

	errno = 0;
	val = strtol(s, &end, 0);
	if (errno || end == s || *end != '\0' ||
	    val < INT32_MIN || val > INT32_MAX)
		return -1;
	*out = (int32_t)val;
	return 0;
}

int main(int argc, char **argv)
{
	pid_t pid;
	int32_t target = 100;
	region_vec_t regions;
	unsigned char *buffer;
	uint64_t sum = 0;
	uint64_t unreadable = 0;
	size_t found = 0;

	if (argc < 2) {
		fprintf(stderr, "Folosire: %s <pid> [valoare_int32=100]\n",
			argv[0]);
		return 1;
	}

	if (parse_pid(argv[1], &pid) != 0) {
		fprintf(stderr, "PID invalid: %s\n", argv[1]);
		return 1;
	}
	if (argc >= 3 && parse_i32(argv[2], &target) != 0) {
		fprintf(stderr, "Valoare int32 invalida: %s\n", argv[2]);
		return 1;
	}

	if (read_rw_regions(pid, &regions) != 0)
		return 1;

	buffer = malloc(CHUNK);
	if (!buffer) {
		perror("malloc");
		free(regions.items);
		return 1;
	}

	printf("Caut valoarea %" PRId32 " in %zu regiuni rw-p...\n",
	       target, regions.count);

	for (size_t i = 0; i < regions.count; i++) {
		uint64_t start = regions.items[i].start;
		uint64_t len = regions.items[i].end - start;

		sum += len;
		printf("[%#" PRIx64 ", %#" PRIx64 "]  (%" PRIu64 " bytes)\n",
		       start, regions.items[i].end, len);

		for (uint64_t pos = 0; pos < len; pos += CHUNK) {
			size_t part = (len - pos) < CHUNK ?
				      (size_t)(len - pos) : CHUNK;
			ssize_t n = read_remote(pid, start + pos, buffer, part);

			if (n < 0) {
				fprintf(stderr, "process_vm_readv: %s\n",
					strerror(errno));
				free(buffer);
				free(regions.items);
				return 1;
			}
			unreadable += part - (size_t)n;

			for (size_t off = 0; off + 4 <= part; off += 4) {
				int32_t v;

				memcpy(&v, buffer + off, 4);
				if (v == target) {
					printf("  Am gasit %" PRId32 " la adresa %#" PRIx64 "\n",
					       v, start + pos + off);
					found++;
				}
			}
		}
	}

	printf("Total: %" PRIu64 " bytes (%.2f MB), %" PRIu64 " bytes ilizibili, %zu potriviri.\n",
	       sum, sum / (1024.0 * 1024.0), unreadable, found);
	free(buffer);
	free(regions.items);
	return 0;
}
