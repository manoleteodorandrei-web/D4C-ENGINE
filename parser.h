#ifndef PARSER_H
#define PARSER_H
#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>

// Structura care tine adresa de memorie de la inceput si cea de la final
typedef struct {
    uint64_t start;
    uint64_t end;
} mem_region_t;

// Structura care reprezinta vectorul de regiuni de memorie 
typedef struct {
    mem_region_t *items;
    size_t count;
    size_t cap;
} region_vec_t;

int read_rw_regions(pid_t pid, region_vec_t *out);

#endif
