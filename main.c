#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <sys/uio.h>
#include "parser.h"

int main(int argc, char **argv)
{
    uint64_t sum = 0;
    if (argc < 2 ) {
        fprintf(stderr, "Not enough args: %s <pid>\n", argv[0]);
        return 1;
    }

    pid_t PID = (pid_t)atoi(argv[1]);
    region_vec_t regions;

    if (read_rw_regions(PID, &regions) != 0)
        return 1;
    
    for (size_t i = 0; i < regions.count; i++) {
        uint64_t interval_length = regions.items[i].end - regions.items[i].start;
         
        sum += interval_length;
        printf("[%#" PRIx64 ", %#" PRIx64 "]  (%" PRIu64 " bytes)\n",
               regions.items[i].start, regions.items[i].end,
               regions.items[i].end - regions.items[i].start);

        unsigned char *buffer = malloc(interval_length);

        if (!buffer) {
            perror("malloc");
            break;
        }

        struct iovec local = { .iov_base = buffer, .iov_len = interval_length };
        struct iovec remote = { .iov_base = (void *)(uintptr_t)regions.items[i].start, .iov_len = interval_length };
        ssize_t n = process_vm_readv(PID, &local, 1, &remote, 1, 0);

        printf("Caut valoarea ceruta.....\n");
        if (n <= 0) {
            free(buffer);
            continue;
        }

        for (size_t off = 0; off + 4 <= (size_t)n; off += 4) {
            int32_t v;
            memcpy(&v, buffer + off, 4);
            if (v == 100) {
                printf("Am gasit valoarea %d! Se afla la adresa %#" PRIx64 "\n", v, regions.items[i].start + off);
            }
        }
        free(buffer);
    }

    printf("Total of %" PRIu64 " bytes.(%.2f MB)\n", sum, sum / (1024.0 * 1024.0));
    free(regions.items);
    return 0;
}
