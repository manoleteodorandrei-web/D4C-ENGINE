#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include "parser.h"

int main(int argc, char **argv)
{
    if (argc < 2 ) {
        fprintf(stderr, "Folosire: %s <pid>\n", argv[0]);
        return 1;
    }

    region_vec_t regions;
    if (read_rw_regions((pid_t)atoi(argv[1]), &regions) != 0)
        return 1;
    
    for (size_t i = 0; i < regions.count; i++) {
        printf("[%#" PRIx64 ", %#" PRIx64 "]  (%" PRIu64 " bytes)\n",
               regions.items[i].start, regions.items[i].end,
               regions.items[i].end - regions.items[i].start);
        
        free(regions.items);
        return 0;
    }
}
