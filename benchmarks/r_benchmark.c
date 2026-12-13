#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <sys/ptrace.h>
#include <sys/wait.h>

#define SIZE (10UL * 1024 * 1024)
#define REPS 3

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static int ok(const unsigned char *buf)
{
    return buf[0] == 0xAB && buf[SIZE - 1] == 0xAB;
}

static double bench_vm(pid_t pid, uint64_t addr, unsigned char *buf)
{
    struct iovec l = { .iov_base = buf, .iov_len = SIZE };
    struct iovec r = { .iov_base = (void *)(uintptr_t)addr, .iov_len = SIZE };

    double t0 = now();
    ssize_t n = process_vm_readv(pid, &l, 1, &r, 1, 0);
    double t1 = now();

    if (n != (ssize_t)SIZE) { perror("process_vm_readv"); return -1; }
    return t1 - t0;
}

static double bench_pread(pid_t pid, uint64_t addr, unsigned char *buf)
{
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/mem", (int)pid);
    int fd = open(path, O_RDONLY);
    if (fd < 0) { perror("open mem"); return -1; }

    double t0 = now();
    size_t done = 0;
    while (done < SIZE) {
        ssize_t n = pread(fd, buf + done, SIZE - done, (off_t)(addr + done));
        if (n <= 0) { perror("pread"); close(fd); return -1; }
        done += (size_t)n;
    }
    double t1 = now();

    close(fd);
    return t1 - t0;
}

static double bench_ptrace(pid_t pid, uint64_t addr, unsigned char *buf)
{
    if (ptrace(PTRACE_ATTACH, pid, NULL, NULL) == -1) {
        perror("PTRACE_ATTACH");
        return -1;
    }
    waitpid(pid, NULL, 0);

    double t0 = now();
    for (size_t off = 0; off < SIZE; off += sizeof(long)) {
        errno = 0;
        long w = ptrace(PTRACE_PEEKDATA, pid, (void *)(uintptr_t)(addr + off), NULL);
        if (w == -1 && errno) {
            perror("PTRACE_PEEKDATA");
            ptrace(PTRACE_DETACH, pid, NULL, NULL);
            return -1;
        }
        memcpy(buf + off, &w, sizeof w);
    }
    double t1 = now();

    ptrace(PTRACE_DETACH, pid, NULL, NULL);
    return t1 - t0;
}

typedef double (*bench_fn)(pid_t, uint64_t, unsigned char *);

static void run(const char *name, bench_fn fn, pid_t pid, uint64_t addr,
                unsigned char *buf)
{
    double total = 0;
    for (int i = 0; i < REPS; i++) {
        memset(buf, 0, SIZE);
        double t = fn(pid, addr, buf);
        if (t < 0) { printf("%-18s EROARE\n", name); return; }
        if (!ok(buf)) { printf("%-18s date incorecte!\n", name); return; }
        total += t;
    }
    double avg = total / REPS;
    printf("%-18s %9.4f s   %9.1f MB/s\n", name, avg, (SIZE / (1024.0 * 1024.0)) / avg);
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "Folosire: %s <pid> <adresa_hex>\n", argv[0]);
        return 1;
    }
    pid_t pid = (pid_t)atoi(argv[1]);
    uint64_t addr = strtoull(argv[2], NULL, 16);

    unsigned char *buf = malloc(SIZE);
    if (!buf) { perror("malloc"); return 1; }

    printf("Citire %lu MiB, media pe %d rulari\n", SIZE / (1024 * 1024), REPS);
    run("process_vm_readv", bench_vm, pid, addr, buf);
    run("pread /proc/mem", bench_pread, pid, addr, buf);
    run("ptrace PEEKDATA", bench_ptrace, pid, addr, buf);

    free(buf);
    return 0;
}