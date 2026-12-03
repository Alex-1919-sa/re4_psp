#ifndef RE4_PSP_BONE_WORDS_H
#define RE4_PSP_BONE_WORDS_H

/* One GE CALL target: slot, matrix in column order, RET and padding. */
static inline void re4_pack_bone_words(const float m[3][4], u32 *out,
                                       unsigned int index, float translation_scale)
{
    out[0] = 0x2a000000u | (index % 8) * 12;
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 3; ++row) {
            union { float value; unsigned int bits; } word;
            word.value = col == 3 ? m[row][col] * translation_scale : m[row][col];
            out[1 + col * 3 + row] = 0x2b000000u | word.bits >> 8;
        }
    }
    out[13] = 0x0b000000u;
    out[14] = out[15] = 0;
}

/* Synthetic palette entries use three source bones and the game's
 * percentage weights, with the remainder assigned to the last bone. */
static inline float re4_probe_weight(unsigned int index, int bone, float total)
{
    if (bone == 2) return 1.0f - total;
    return (float)(10 + (index + 7 * bone) % 31) * 0.01f;
}

#endif
