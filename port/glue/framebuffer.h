#ifndef RE4_PSP_FRAMEBUFFER_H
#define RE4_PSP_FRAMEBUFFER_H
/* Shared display/depth/texture arena boundary. Colour 5650 with dither: half the bytes per blended pixel
 * of 8888 (effects are fill-bound on the device) and 544 KB more VRAM for textures. Nothing uses destination alpha or
 * stencil (checked: no GU_DST_ALPHA blend factor in the village). Depth: the GE's native 16 bits. */
/* RE4_FB32: colour 8888. The 5650 frame banded under filter00's x2 glow / contrast passes ("low quality video
 * stream"); the GE is idle now (GE wait 0), so the fill cost is affordable. The 544 KB more come out of the geometry
 * arena (gx.c VT_EXTRA keeps the texture arena the same). 0: the old 5650 + dither. */
#ifndef RE4_FB32
#define RE4_FB32 1
#endif
#if RE4_FB32
#define RE4_FB_PSM 3 /* GU_PSM_8888 */
#define RE4_FB_BPP 4u
#else
#define RE4_FB_PSM 0 /* GU_PSM_5650 */
#define RE4_FB_BPP 2u
#endif
#define RE4_FB_WIDTH 480
#define RE4_FB_HEIGHT 272
#define RE4_FB_STRIDE 512u
#define RE4_FB_BYTES (RE4_FB_STRIDE * RE4_FB_HEIGHT * RE4_FB_BPP)
#define RE4_FB_SECOND RE4_FB_BYTES
#define RE4_FB_DEPTH (RE4_FB_BYTES * 2u)
#define RE4_FB_END (RE4_FB_DEPTH + RE4_FB_STRIDE * RE4_FB_HEIGHT * 2u)
/* occl.c draws its map (48 KB) into the depth buffer after the picture: over the last lines, so the rest still holds the
 * picture's depth for peek_capture (gx/frame.inl) */
#define OCCL_DEPTH_LINE 224
typedef char Re4FramebufferFits[RE4_FB_END < 0x200000u ? 1 : -1];
/* A vertex buffer the GE reads from eDRAM once it is drawn regularly (gx/geometry_residency.inl). Zero = in main RAM */
typedef struct {
    const void *ram;
    u32 size, vram;
    u8 seen, wanted;
} VramVertices;
/* where the GE reads it now; asks for a place in eDRAM */
const void *vram_vertices(VramVertices *v, const void *ram, u32 size);
/* n of them no longer exist (the GE must not be reading) */
void vram_vertices_forget(VramVertices *v, u32 n);

#endif
