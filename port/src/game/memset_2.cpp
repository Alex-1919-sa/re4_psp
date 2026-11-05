// PSP port: C versions of Capcom's fill helpers (the original game/memset_2.cpp is PowerPC assembly).
#include "types.h"
#include <string.h>

extern "C" {
void memset_asm(void* dst, int c, u32 n) { memset(dst, c, n); }
void memclr_asm(void* dst, u32 n) { memset(dst, 0, n); }
void mtxclr_asm(void* dst, u32 count) { memset(dst, 0, count * 48); }   // count 3x4 float matrices
}
