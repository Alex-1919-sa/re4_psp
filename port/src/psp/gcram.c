/* PSP port: buffers the game addressed at fixed GameCube addresses (psp_prelude.h RE4_GC, os.c re4_bufs_init).
 * re4_gc_lowmem stands in for the OS low memory at 0x80000000 (the game reads the bus clock at +0xF8). */
unsigned char re4_gc_lowmem[0x3100] __attribute__((aligned(64))) = {
    /* +0xF8: bus clock 162 MHz (native byte order) */
    [0xF8] = (unsigned char)(162000000u & 0xFF), [0xF9] = (unsigned char)((162000000u >> 8) & 0xFF),
    [0xFA] = (unsigned char)((162000000u >> 16) & 0xFF), [0xFB] = (unsigned char)(162000000u >> 24),
};
/* the core archive (etc/core.das, read.cpp CoreDataRead): larger than the GC build's fixed window (0x234000) */
unsigned char *re4_core_buf;      /* allocated at start (re4_bufs_init): the PRX image must stay under 32 MB, see README 2026-11-11 */
/* the memory card screen's archive (etc/memcard.das, SndMem.sub_adr): SndInit loads it into the sound memory, which
 * the sound cut does not set up */
unsigned char *re4_snd_sub_buf;
/* the room archive read buffer (read.cpp ReadAreaData): rooms ship decompressed (conv.py), up to 6,124,896 bytes (r31c) */
unsigned char *re4_room_buf;

