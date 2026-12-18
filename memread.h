#ifndef MEMREAD_H
#define MEMREAD_H

#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>

size_t mem_page_size(void);

ssize_t read_remote(pid_t pid, uint64_t addr, void *buf, size_t len);

#endif
