// PSP port: stand-in for the GameCube's locked cache (the 16 KB scratch at 0xE0000000 the game uses for the skinning
// matrix palette and the pendulum collision list). prep.py rewrites the literal address to re4_lc; the SDK glue's LC*
// functions (LCEnable, LCLoadBlocks, LCStoreBlocks, ...) must work on this buffer too.
extern "C" {
unsigned char re4_lc[16384] __attribute__((aligned(64)));
}
