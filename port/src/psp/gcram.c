/* PSP port: the GameCube main RAM the game addresses directly. game/main_mem.cpp lays out fixed areas from 0x80350000
 * (DVD buffers, sound data, GX FIFO, frame buffers, core / option / player / weapon archives) and its main heap up to
 * 0x817F4000; the IPL font sits at 0x816D3100 / 0x817D3EE0. prep.py rewrites those constants to RE4_GC(address) =
 * re4_gcram + (address - 0x80350000), so the layout and its size arithmetic stay the same. re4_gc_lowmem stands in for
 * the OS low memory at 0x80000000 (the game reads the bus clock at +0xF8). */
unsigned char re4_gcram[0x81800000u - 0x80350000u] __attribute__((aligned(64)));
unsigned char re4_gc_lowmem[0x3100] __attribute__((aligned(64))) = {
    /* +0xF8: bus clock 162 MHz (native byte order) */
    [0xF8] = (unsigned char)(162000000u & 0xFF), [0xF9] = (unsigned char)((162000000u >> 8) & 0xFF),
    [0xFA] = (unsigned char)((162000000u >> 16) & 0xFF), [0xFB] = (unsigned char)(162000000u >> 24),
};
/* the core archive (etc/core.das, read.cpp CoreDataRead): larger than the GC build's fixed window (0x234000) */
unsigned char re4_core_buf[0x280000] __attribute__((aligned(64)));
/* the memory card screen's archive (etc/memcard.das, SndMem.sub_adr): SndInit loads it into the sound memory, which
 * the sound cut does not set up */
unsigned char re4_snd_sub_buf[0x100000] __attribute__((aligned(64)));
/* the room archive read buffer (read.cpp ReadAreaData): rooms ship decompressed (conv.py), up to 6,087,744 bytes (r120) */
unsigned char re4_room_buf[0x5D0000] __attribute__((aligned(64)));
