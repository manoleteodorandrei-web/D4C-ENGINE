#include "parser.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int vec_push(region_vec_t *v, uint64_t start, uint64_t end)
{
	if (v->count == v->cap) {
		size_t new_cap;
		mem_region_t *tmp;

		if (v->cap > SIZE_MAX / 2) {
			errno = ENOMEM;
			return -1;
		}
		new_cap = v->cap ? v->cap * 2 : 64;
		if (new_cap > SIZE_MAX / sizeof(*tmp)) {
			errno = ENOMEM;
			return -1;
		}
		tmp = realloc(v->items, new_cap * sizeof(*tmp));
		if (!tmp)
			return -1;
		v->items = tmp;
		v->cap = new_cap;
	}
	v->items[v->count].start = start;
	v->items[v->count].end = end;
	v->count++;
	return 0;
}

int read_rw_regions(pid_t pid, region_vec_t *out)
{
	char path[64];
	char line[4096];
	FILE *f;

	out->items = NULL;
	out->count = 0;
	out->cap = 0;

	if (pid <= 0) {
		errno = EINVAL;
		return -1;
	}

	snprintf(path, sizeof(path), "/proc/%d/maps", (int)pid);
	f = fopen(path, "r");
	if (!f) {
		perror("fopen maps");
		return -1;
	}

	while (fgets(line, sizeof(line), f)) {
		uint64_t start, end;
		char perms[8];
		const char *name;
		int offset = 0;

		if (!strchr(line, '\n')) {
			int ch;

			while ((ch = fgetc(f)) != '\n' && ch != EOF)
				;
			continue;
		}

		if (sscanf(line, "%" SCNx64 "-%" SCNx64 " %7s %*s %*s %*s %n",
			   &start, &end, perms, &offset) < 3)
			continue;

		if (end <= start || strcmp(perms, "rw-p") != 0)
			continue;

		name = line + offset;
		if (strncmp(name, "[vdso]", 6) == 0 ||
		    strncmp(name, "[vvar]", 6) == 0)
			continue;

		if (vec_push(out, start, end) != 0) {
			int saved = errno;

			fclose(f);
			free(out->items);
			out->items = NULL;
			out->count = 0;
			out->cap = 0;
			errno = saved;
			return -1;
		}
	}

	if (ferror(f)) {
		int saved = errno;

		fclose(f);
		free(out->items);
		out->items = NULL;
		out->count = 0;
		out->cap = 0;
		errno = saved ? saved : EIO;
		return -1;
	}

	fclose(f);
	return 0;
}
