/* Occlusion culling: the offline bake port/tools/pvs.py -> disc/pvs/rNNN.pvs, one room in memory.
 * trans.cpp ModelTrans asks re4_pvs_hidden for characters; a hidden one gets no draw, skin palette or lights.
 * Conservative: unbaked room or camera cell, camera height outside the baked range, a box that leaves its floor
 * columns' height band, or any column not a target -> visible. nopvs.txt in the game folder turns it off;
 * pvsdry.txt computes it but draws everything (the trisdump frame then logs `pvs 1` on hidden draws). */
#include <pspiofilemgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "glue.h"

typedef struct {
    s16 bit, set;
    f32 y0, y1, cy0, cy1;
} PvsCell;
typedef struct {
    u32 magic;
    u16 nx, nz;
    f32 x0, z0, cell;
    u16 nbits, nsets;
    u32 pad[2];
} PvsHead;

static u8 *pvs_file;
static PvsHead *pvs_header;
static PvsCell *pvs_cells;
static u32 *pvs_sets;
static int pvs_room = -1, pvs_mode = -1; /* mode: 0 off, 1 on, 2 dry */
int re4_pvs_dry;
u32 re4_pvs_hidden_n, re4_pvs_tested_n;

static void pvs_load(int room)
{
    free(pvs_file);
    pvs_file = 0;
    pvs_header = 0;
    pvs_room = room;
    char p[192];
    snprintf(p, sizeof p, "%sdisc/pvs/r%03x.pvs", glue_root, room & 0xFFF);
    SceUID f = sceIoOpen(p, PSP_O_RDONLY, 0);
    if (f < 0) {
        return;
    }
    int n = (int)sceIoLseek(f, 0, PSP_SEEK_END);
    sceIoLseek(f, 0, PSP_SEEK_SET);
    u8 *b = n > (int)sizeof(PvsHead) ? malloc(n) : 0;
    if (b && sceIoRead(f, b, n) == n && ((PvsHead *)b)->magic == 0x31535650) {
        pvs_file = b;
        pvs_header = (PvsHead *)b;
        pvs_cells = (PvsCell *)(b + sizeof(PvsHead));
        pvs_sets = (u32 *)(pvs_cells + pvs_header->nx * pvs_header->nz);
        glue_log("pvs: r%03x %ux%u cells, %u targets, %u sets, %d KB\n", room & 0xFFF, pvs_header->nx, pvs_header->nz,
                 pvs_header->nbits, pvs_header->nsets, n >> 10);
    } else {
        free(b);
        glue_log("pvs: r%03x: no bake (%s)\n", room & 0xFFF, b ? "bad file" : "missing or out of memory");
    }
    sceIoClose(f);
}

static PvsCell *pvs_cell_at(f32 x, f32 z)
{
    int i = (int)((x - pvs_header->x0) / pvs_header->cell), k = (int)((z - pvs_header->z0) / pvs_header->cell);
    if (x < pvs_header->x0 || z < pvs_header->z0 || i >= pvs_header->nx || k >= pvs_header->nz) {
        return 0;
    }
    return &pvs_cells[k * pvs_header->nx + i];
}

/* 1: the box (centre c, half size r in x / z, y from c[1] - r to c[1] + r) cannot be seen from cam */
int re4_pvs_hidden(int room, const f32 cam[3], const f32 c[3], f32 r)
{
    if (pvs_mode < 0) {
        char p[192];
        SceUID f;
        snprintf(p, sizeof p, "%snopvs.txt", glue_root);
        pvs_mode = (f = sceIoOpen(p, PSP_O_RDONLY, 0)) >= 0 ? 0 : 1;
        if (f >= 0) {
            sceIoClose(f);
        }
        snprintf(p, sizeof p, "%spvsdry.txt", glue_root);
        if (pvs_mode && (f = sceIoOpen(p, PSP_O_RDONLY, 0)) >= 0) {
            pvs_mode = 2;
            sceIoClose(f);
        }
        re4_pvs_dry = pvs_mode == 2;
        glue_log("pvs: %s\n", pvs_mode == 0 ? "off (nopvs.txt)" : pvs_mode == 2 ? "dry run (pvsdry.txt)" : "on");
    }
    if (!pvs_mode) {
        return 0;
    }
    if (room != pvs_room) {
        pvs_load(room);
    }
    if (!pvs_header) {
        return 0;
    }
    re4_pvs_tested_n++;
    PvsCell *v = pvs_cell_at(cam[0], cam[2]);
    if (!v || v->set < 0 || cam[1] < v->cy0 || cam[1] > v->cy1) {
        return 0;
    }
    const u32 *vis = pvs_sets + v->set * ((pvs_header->nbits + 31) >> 5);
    f32 cs = pvs_header->cell;
    for (f32 z = c[2] - r;; z += cs) {
        if (z > c[2] + r) {
            z = c[2] + r;
        }
        for (f32 x = c[0] - r;; x += cs) {
            if (x > c[0] + r) {
                x = c[0] + r;
            }
            PvsCell *t = pvs_cell_at(x, z);
            if (!t || t->bit < 0 || c[1] - r < t->y0 || c[1] + r > t->y1) {
                return 0;
            }
            if (vis[t->bit >> 5] & 1u << (t->bit & 31)) {
                return 0;
            }
            if (x >= c[0] + r) {
                break;
            }
        }
        if (z >= c[2] + r) {
            break;
        }
    }
    re4_pvs_hidden_n++;
    return 1;
}
