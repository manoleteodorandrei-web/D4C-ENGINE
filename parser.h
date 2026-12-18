#ifndef PARSER_H
#define PARSER_H

#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>

typedef struct {
	uint64_t start;
	uint64_t end;
} mem_region_t;

typedef struct {
	mem_region_t *items;
	size_t count;
	size_t cap;
} region_vec_t;

int read_rw_regions(pid_t pid, region_vec_t *out);

int vec_push(region_vec_t *v, uint64_t start, uint64_t end);

#endif
