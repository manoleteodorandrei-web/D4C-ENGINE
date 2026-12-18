#ifndef SOFTDIRTY_H
#define SOFTDIRTY_H

#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>
#include "parser.h"

#define PM_SOFT_DIRTY (1ULL << 55)
#define PM_SWAPPED    (1ULL << 62)
#define PM_PRESENT    (1ULL << 63)

typedef struct {
	size_t total_pages;
	size_t dirty_pages;
} sd_stats_t;

int sd_clear(pid_t pid);

int sd_dirty_ranges(pid_t pid, const region_vec_t *regions, size_t max_range,
		    region_vec_t *out, sd_stats_t *st);

#endif
