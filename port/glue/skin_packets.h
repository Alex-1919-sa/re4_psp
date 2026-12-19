/* Immutable native GE dispatch packets. Geometry and palette addresses stay
 * pinned by DlEnt / bone_pool; matrix CONTENTS remain live animation data.
 * No vertex conversion or source display-list interpretation occurs here. */
#define SK_PACKET_BUDGET (512u * 1024u)
#define SK_PACKET_HASH 512u
typedef struct SkPacket {
    struct SkPacket *next, *hash_next;
    DlEnt *owner;
    const u8 *palette;
    u32 matrices, lod, charge, *commands, mask;
    u16 tail[8];
    u32 triangles, batches, bytes, bones, skipped, used;
} SkPacket;
static SkPacket *sk_packet_index[SK_PACKET_HASH];
static void sk_packets_reset_index(void) { memset(sk_packet_index, 0, sizeof sk_packet_index); }
static void sk_packets_free(DlEnt *e)
{
    SkPacket *p = e->packets;
    while (p) {
        SkPacket *next = p->next;
        sk_packet_bytes -= p->charge;
        free(p->commands);
        free(p);
        p = next;
    }
    e->packets = NULL;
}
/* the budget filled with packets of palettes no longer drawn (24-32 fallbacks a frame on the rapid route, each a full
 * chain walk plus the slow bone path): packets unused for 4 frames are freed (the GE is past them, two lists in flight)
 */
static u32 sk_packet_evict_frame = ~0u;
static void sk_packets_evict(void)
{
    if (sk_packet_evict_frame == st_frames) {
        return;
    }
    sk_packet_evict_frame = st_frames;
    for (u32 h = 0; h < SK_PACKET_HASH; ++h) {
        for (SkPacket **pp = &sk_packet_index[h], *p; (p = *pp) != NULL;) {
            if (st_frames - p->used < 4) {
                pp = &p->hash_next;
                continue;
            }
            *pp = p->hash_next;
            for (SkPacket **op = &p->owner->packets; *op; op = &(*op)->next) {
                if (*op == p) {
                    *op = p->next;
                    break;
                }
            }
            sk_packet_bytes -= p->charge;
            free(p->commands);
            free(p);
        }
    }
}
static SkPacket *sk_packet_get(DlEnt *e, const u8 *pal, int lod)
{
    u32 np = ((const u32 *)pal)[1];
    u32 hash = (((u32)(uintptr_t)e >> 5) ^ ((u32)(uintptr_t)pal >> 6) ^ np ^ (u32)lod) & (SK_PACKET_HASH - 1);
    for (SkPacket *p = sk_packet_index[hash]; p; p = p->hash_next) {
        if (p->owner == e && p->palette == pal && p->matrices == np && p->lod == (u32)lod) {
            sk_packet_hits++;
            p->used = st_frames;
            return p;
        }
    }
    const SkHead *sk = e->sk;
    u32 first = lod ? sk->nb_full : 0, end = lod ? sk->nb_full + sk->nb_lod : sk->nb_full;
    if (!np || end < first || end - first > (0xffffffffu - 1) / 26u) {
        return NULL;
    }
    u32 words = 1, local[8], bones = 0, skipped = 0;
    for (u32 j = 0; j < 8; ++j) {
        local[j] = 0xffffu;
    }
    for (u32 q = first; q < end; ++q) {
        const SkBatch *b = sk->b + q;
        if (b->nw > 8) {
            return NULL;
        }
        for (u32 j = 0; j < b->nw; ++j) {
            if (b->mats[j] != 0xffffu) {
                u32 mi = b->mats[j] < np ? b->mats[j] : 0;
                if (local[j] == mi) {
                    skipped++;
                    continue;
                }
                words += j == mi % 8 ? 2 : 3;
                local[j] = mi;
                bones++;
            }
        }
        words += 2;
    }
    if (words > (SK_PACKET_BUDGET - sizeof(SkPacket)) / 4) {
        return NULL;
    }
    u32 bytes = (words * 4 + 63) & ~63u, charge = bytes + sizeof(SkPacket);
    if (charge > SK_PACKET_BUDGET - sk_packet_bytes) {
        sk_packets_evict();
    }
    if (charge > SK_PACKET_BUDGET - sk_packet_bytes) {
        return NULL;
    }
    SkPacket *p = calloc(1, sizeof *p);
    u32 *commands = p ? memalign(64, bytes) : NULL;
    if (!commands) {
        free(p);
        return NULL;
    }
    memset(commands, 0, bytes);
    u32 *out = commands;
    for (u32 j = 0; j < 8; ++j) {
        local[j] = 0xffffu;
    }
    for (u32 q = first; q < end; ++q) {
        const SkBatch *b = sk->b + q;
        for (u32 j = 0; j < b->nw; ++j) {
            if (b->mats[j] != 0xffffu) {
                u32 mi = b->mats[j] < np ? b->mats[j] : 0;
                if (local[j] == mi) {
                    continue;
                }
                const u32 *entry = (const u32 *)(pal + 16) + mi * 16;
                if (j != mi % 8) {
                    *out++ = 0x2a000000u | j * 12;
                    entry++;
                }
                u32 address = (u32)(uintptr_t)entry & 0x0fffffffu;
                *out++ = 0x10000000u | ((address >> 8) & 0xf0000u);
                *out++ = 0x0a000000u | (address & 0xffffffu);
                local[j] = mi;
            }
        }
        u32 address = (u32)(uintptr_t)e->gpu_skin[q].draw & 0x0fffffffu;
        *out++ = 0x10000000u | ((address >> 8) & 0xf0000u);
        *out++ = 0x0a000000u | (address & 0xffffffu);
        p->triangles += b->nidx / 3;
        p->bytes += b->nidx * (2 + ((b->nw + 1) & ~1u) + (e->h->flags & 1 ? 14 : 10));
    }
    *out++ = 0x0b000000u;
    if ((u32)(out - commands) != words) {
        free(commands);
        free(p);
        return NULL;
    }
    for (u32 j = 0; j < 8; ++j) {
        if (local[j] != 0xffffu) {
            p->mask |= 1u << j;
            p->tail[j] = local[j];
        }
    }
    p->palette = pal;
    p->matrices = np;
    p->lod = lod;
    p->owner = e;
    p->charge = charge;
    p->commands = commands;
    p->batches = end - first;
    p->bones = bones;
    p->skipped = skipped;
    p->used = st_frames;
    sceKernelDcacheWritebackRange(commands, bytes);
    p->next = e->packets;
    e->packets = p;
    p->hash_next = sk_packet_index[hash];
    sk_packet_index[hash] = p;
    sk_packet_bytes += charge;
    sk_packet_builds++;
    return p;
}
static int sk_packet_emit(DlEnt *e, const u8 *pal, int lod, int frac)
{
    SkPacket *p = sk_packet_get(e, pal, lod);
    if (!p) {
        sk_packet_fallback++;
        return 0;
    }
    sceGuCallList(p->commands);
    for (u32 j = 0; j < 8; ++j) {
        if (p->mask & (1u << j)) {
            ge_bone[j].pal = pal;
            ge_bone[j].mi = p->tail[j];
            ge_bone[j].frame = st_frames;
            ge_bone[j].frac = frac;
        }
    }
    st_tris += p->triangles;
    st_tk[1] += p->triangles;
    st_bk[1] += p->bytes;
    sk_batches += p->batches;
    sk_bone_up += p->bones;
    sk_bone_skip += p->skipped;
    return 1;
}
