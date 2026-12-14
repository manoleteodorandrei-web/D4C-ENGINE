#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BIG_SIZE (10UL * 1024 * 1024)

int g_hp = 100;

/* Contor modificat o data pe secunda: pagina lui trebuie sa apara soft-dirty.
 * volatile = compilatorul chiar scrie in memorie la fiecare incrementare. */
volatile unsigned long g_tick = 0;

int main(void)
{
    volatile int *heap_hp = malloc(sizeof *heap_hp);
    unsigned char *big  = malloc(BIG_SIZE);
    if (!heap_hp || !big)
        return 1;
    
    *heap_hp = 100;
    memset(big, 0xAB, BIG_SIZE);

    printf("PID:    %d\n", getpid());
    printf("&g_hp   = %p\n", (void *)&g_hp);
    printf("&g_tick = %p\n", (void *)&g_tick);
    printf("heap_hp = %p\n", (void *)heap_hp);
    printf("big     = %p\n", (void *)big);
    fflush(stdout);

    for (;;) {
        g_tick++;       /* singura scriere periodica; g_hp ramane neatins */
        sleep(1);
    }
}