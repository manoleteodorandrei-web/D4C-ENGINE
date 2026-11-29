#include "parser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

static int vec_push(region_vec_t *v, uint64_t start, uint64_t end)
{
    if (v->count == v-> cap) {
        size_t new_cap = v->cap ? v->cap * 2 : 64;
        mem_region_t *tmp = realloc(v->items, new_cap * sizeof(*tmp));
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
    snprintf(path, sizeof(path), "/proc/%d/maps", (int)pid);

    FILE *f = fopen(path, "r");
    if (!f) {
        perror("fopen maps");
        return -1;
    }

    out->items = NULL;
    out->count = 0;
    out->cap = 0;

    char line [4096];
    while (fgets(line, sizeof(line), f)) {
        uint64_t start, end;
        char perms[8];
        int offset = 0;

        if (sscanf(line, "%" SCNx64 "-%" SCNx64 " %7s %*s %*s %*s %n",
            &start, &end, perms, &offset) < 3)
            continue;
        
        if (strcmp(perms, "rw-p") != 0)
            continue;
        
        const char *name = line + offset;
        if (strncmp(name, "[vdso]", 6) == 0 || strncmp(name, "[vvar]", 6) == 0)
            continue;
        
        if (vec_push(out, start, end) != 0) {
            fclose(f);
            free(out->items);
            out->items = NULL;
            out->count = out->cap = 0;
            return -1;
        }
    }

    fclose(f);
    return 0;
}
