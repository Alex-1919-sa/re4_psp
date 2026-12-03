#ifndef RE4_PSP_FRAMEBUFFER_H
#define RE4_PSP_FRAMEBUFFER_H
/* Shared display/depth/texture arena boundary. Colour 5650 with dither (2026-11-20): half the bytes per blended pixel
 * of 8888 (effects are fill-bound on the device) and 544 KB more VRAM for textures. Nothing uses destination alpha or
 * stencil (checked: no GU_DST_ALPHA blend factor in the village). Depth: the GE's native 16 bits. */
#define RE4_FB_PSM 0                     /* GU_PSM_5650 */
#define RE4_FB_BPP 2u
#define RE4_FB_WIDTH 480
#define RE4_FB_HEIGHT 272
#define RE4_FB_STRIDE 512u
#define RE4_FB_BYTES (RE4_FB_STRIDE * RE4_FB_HEIGHT * RE4_FB_BPP)
#define RE4_FB_SECOND RE4_FB_BYTES
#define RE4_FB_DEPTH (RE4_FB_BYTES * 2u)
#define RE4_FB_END (RE4_FB_DEPTH + RE4_FB_STRIDE * RE4_FB_HEIGHT * 2u)
typedef char Re4FramebufferFits[RE4_FB_END < 0x200000u ? 1 : -1];
#endif
