/* p11mem.h - request to the kernel helper: blocks from the firmware's partition 11 (4 MB) */
#ifndef P11MEM_H
#define P11MEM_H
#define P11_BLOCKS 2
typedef struct {
    int size[P11_BLOCKS];           /* bytes wanted */
    unsigned int addr[P11_BLOCKS];  /* cached user address, 0 = not given */
    int id[P11_BLOCKS];             /* block id or error */
    int probe;                      /* 1 = free the blocks again (boot stub) */
    unsigned int prot[2];           /* memory protection of the partition's 4 MB, before */
    unsigned int after[2], known;   /* the same after opening; the word of 0x0A000000, memory the game always has */
    unsigned int head[P11_BLOCKS];  /* what sceKernelGetBlockHeadAddr gave */
    int max_free, total_free;       /* before the allocations */
    volatile int done;
} P11Request;
#endif
