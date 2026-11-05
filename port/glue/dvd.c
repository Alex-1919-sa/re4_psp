/* dvd.c - DVD glue: files are read straight from the GameCube disc image (ms0:/PSP/GAME/RE4PSP/re4.gcm, or the path in
 * glue_dvd_path), through the disc's own file table (FST). Reads run on a worker thread that sets the command block
 * busy, reads, then calls the completion callback under the interrupt lock like the drive interrupt would. */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include <ctype.h>
#include <stdio.h>
#include "glue.h"

static const char *paths[] = {"", "host0:/re4.gcm", "umd0:/re4.gcm", 0};   /* "" = <glue_root>re4.gcm */
static SceUID disc = -1;
static DVDDiskID disk_id;
static u32 nent, fst_size;
static u8 *fst;
static char **names;                  /* full path of each entry, lower case, no leading '/' */

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

static int disc_read(void *dst, u32 len, u32 off)
{
    if (sceIoLseek(disc, (SceOff)off, PSP_SEEK_SET) < 0) return -1;
    u32 got = 0;
    while (got < len) {
        int n = sceIoRead(disc, (u8 *)dst + got, len - got > 0x100000 ? 0x100000 : len - got);
        if (n <= 0) return got ? (int)got : -1;
        got += (u32)n;
    }
    return (int)got;
}

static void build_names(u32 i, u32 end, const char *prefix, u32 strtab)
{
    while (i < end) {
        const u8 *e = fst + i * 12;
        const char *nm = (const char *)fst + strtab + (be32(e) & 0xFFFFFF);
        size_t lp = strlen(prefix), ln = strlen(nm);
        char *full = malloc(lp + ln + 2);
        memcpy(full, prefix, lp);
        for (size_t k = 0; k < ln; k++) full[lp + k] = (char)tolower((unsigned char)nm[k]);
        full[lp + ln] = 0;
        names[i] = full;
        if (e[0]) {                                        /* a directory: its entries run to `next` */
            u32 next = be32(e + 8);
            char *dir = malloc(lp + ln + 2);
            memcpy(dir, full, lp + ln); dir[lp + ln] = '/'; dir[lp + ln + 1] = 0;
            build_names(i + 1, next, dir, strtab);
            free(dir);
            i = next;
        } else i++;
    }
}

static int dvd_open_disc(void)
{
    if (disc >= 0) return 1;
    for (int k = 0; paths[k]; k++) {
        char p[160];
        snprintf(p, sizeof p, "%s", paths[k][0] ? paths[k] : glue_root);
        if (!paths[k][0]) strncat(p, "re4.gcm", sizeof p - strlen(p) - 1);
        disc = sceIoOpen(p, PSP_O_RDONLY, 0);
        if (disc >= 0) { glue_log("dvd: disc image %s\n", p); break; }
    }
    if (disc < 0) glue_fatal("No disc image.\n Copy your own Resident Evil 4 GameCube disc 1\n image to %sre4.gcm\n", glue_root);
    u8 hdr[0x440];
    disc_read(hdr, sizeof hdr, 0);
    memcpy(&disk_id, hdr, sizeof disk_id);
    u32 fst_off = be32(hdr + 0x424);
    fst_size = be32(hdr + 0x428);
    fst = malloc(fst_size);
    disc_read(fst, fst_size, fst_off);
    nent = be32(fst + 8);
    names = calloc(nent, sizeof *names);
    names[0] = "";
    build_names(1, nent, "", nent * 12);
    glue_log("dvd: %.4s%.2s disc %u, %u entries\n", disk_id.gameName, disk_id.company, disk_id.diskNumber, nent);
    return 1;
}

s32 DVDConvertPathToEntrynum(const char *path)
{
    dvd_open_disc();
    while (*path == '/') path++;
    char low[256];
    size_t n = 0;
    for (; path[n] && n < sizeof low - 1; n++) low[n] = (char)tolower((unsigned char)(path[n] == '\\' ? '/' : path[n]));
    low[n] = 0;
    for (u32 i = 1; i < nent; i++)
        if (names[i] && !strcmp(names[i], low)) return (s32)i;
    glue_log("dvd: no file %s\n", path);
    return -1;
}

static u32 ov_size(u32 e);
BOOL DVDFastOpen(s32 entry, DVDFileInfo *fi)
{
    dvd_open_disc();
    if (entry <= 0 || (u32)entry >= nent || fst[entry * 12]) return 0;
    memset(fi, 0, sizeof *fi);
    fi->startAddr = be32(fst + entry * 12 + 4);
    fi->length = be32(fst + entry * 12 + 8);
    u32 cl = ov_size((u32)entry);                       /* a converted file can be larger (rooms: decompressed) */
    if (cl) fi->length = cl;
    return 1;
}
BOOL DVDOpen(const char *path, DVDFileInfo *fi) { s32 e = DVDConvertPathToEntrynum(path); return e > 0 && DVDFastOpen(e, fi); }
BOOL DVDClose(DVDFileInfo *fi) { (void)fi; return 1; }
void *DVDGetFSTLocation(void) { dvd_open_disc(); return (void *)(0x80000000u + 0x01800000u - fst_size); }

/* ------------------------------------------------------------------ converted files (port/tools/conv.py) */
/* The converted files and their GE sidecars are read through a few open handles: a PSP allows only about ten open
 * files (PPSSPP many more), so the least recently used one is closed when another is needed. One semaphore covers the
 * handle cache and the disc image, which three threads read (the DVD worker, the game thread's opens, gx.c's sidecar
 * loads). */
static s8 *ov_st;                     /* per entry: 0 = not checked, -1 = no converted file, 1 = converted */
static u32 *ov_len;                   /* per converted entry: its size */
#define NFD 6
static struct { int key; SceUID fd; u32 used; } fdc[NFD];
static u32 fd_tick, fd_opens, fd_retry;
static SceUID fd_sema = -1;
static void fd_lock(void)
{
    if (fd_sema < 0) fd_sema = sceKernelCreateSema("re4_files", 0, 1, 1, 0);
    sceKernelWaitSema(fd_sema, 1, 0);
}
static void fd_unlock(void) { sceKernelSignalSema(fd_sema, 1); }
/* the open handle for key (entry number, or 0x40000000 + sidecar), opening path if needed; caller holds fd_lock */
static SceUID fd_get(int key, const char *path)
{
    int slot = -1;
    for (int i = 0; i < NFD; i++)
        if (fdc[i].fd > 0 && fdc[i].key == key) { fdc[i].used = ++fd_tick; return fdc[i].fd; }
    for (int tries = 0; tries < 3; tries++) {
        slot = -1;
        for (int i = 0; i < NFD; i++) {
            if (fdc[i].fd <= 0) { slot = i; break; }
            if (slot < 0 || fdc[i].used < fdc[slot].used) slot = i;
        }
        if (fdc[slot].fd > 0) { sceIoClose(fdc[slot].fd); fdc[slot].fd = 0; }
        SceUID f = sceIoOpen(path, PSP_O_RDONLY, 0);
        fd_opens++;
        if (f >= 0) { fdc[slot].key = key; fdc[slot].fd = f; fdc[slot].used = ++fd_tick; return f; }
        if ((u32)f == 0x80010002u) return f;              /* not found */
        fd_retry++;                                        /* too many open files (or a card hiccup): close more */
        glue_log("dvd: open %s failed %08x, closing handles (%u opens, %u retries)\n", path, (unsigned)f, fd_opens, fd_retry);
        for (int i = 0; i < NFD; i++) if (fdc[i].fd > 0 && tries) { sceIoClose(fdc[i].fd); fdc[i].fd = 0; }
        sceKernelDelayThread(2000);
    }
    return -1;
}

void glue_dvd_stats(u32 *opens, u32 *retries) { *opens = fd_opens; *retries = fd_retry; }

static const char *ov_dir = "disc/";

/* GE sidecars (port/tools/gemodel.py): <converted file>.ge holds the model display lists of that file as GE-ready
 * geometry. Its index (sorted {k1, k2, offset, size}) stays in memory from the file's first open; gx.c reads an entry
 * the first time a part is drawn (glue_ge_find). */
typedef struct { char *path; u32 n; u32 *idx; } GeSide;
#define NGE 128
static GeSide ge_side[NGE];
static int ge_nside;
static void ge_open(const char *path)                   /* caller holds fd_lock */
{
    char p[340];
    snprintf(p, sizeof p, "%s.ge", path);
    if (ge_nside >= NGE) { glue_log("dvd: GE sidecar %s: registry full\n", p); return; }
    SceUID f = fd_get(0x40000000 + ge_nside, p);
    if (f < 0) return;
    u32 hd[4];
    sceIoLseek(f, 0, PSP_SEEK_SET);
    if (sceIoRead(f, hd, 16) != 16 || hd[0] != 0x43534547u || hd[1] != 1) {
        glue_log("dvd: GE sidecar %s unusable\n", p);
        return;
    }
    u32 *idx = malloc(hd[2] * 16);
    char *name = malloc(strlen(p) + 1);
    if (!idx || !name || sceIoRead(f, idx, hd[2] * 16) != (int)(hd[2] * 16)) { free(idx); free(name); return; }
    strcpy(name, p);
    ge_side[ge_nside].path = name; ge_side[ge_nside].n = hd[2]; ge_side[ge_nside].idx = idx;
    ge_nside++;
    glue_log("dvd: GE sidecar %s: %u lists\n", p, hd[2]);
}
/* the entry for keys (k1, k2): read into a new 16-aligned block (the caller frees it); 0 when no sidecar has it */
int glue_ge_find(u32 k1, u32 k2, void **out, u32 *size)
{
    fd_lock();
    for (int s = 0; s < ge_nside; s++) {
        const u32 *x = ge_side[s].idx;
        int lo = 0, hi = (int)ge_side[s].n - 1;
        while (lo <= hi) {
            int m = (lo + hi) / 2;
            const u32 *r = x + m * 4;
            if (r[0] == k1 && r[1] == k2) {
                void *b = memalign(16, r[3]);
                SceUID f = b ? fd_get(0x40000000 + s, ge_side[s].path) : -1;
                if (f < 0 || sceIoLseek(f, (SceOff)r[2], PSP_SEEK_SET) < 0 || sceIoRead(f, b, r[3]) != (int)r[3]) {
                    free(b);
                    fd_unlock();
                    return 0;
                }
                fd_unlock();
                *out = b; *size = r[3];
                return 1;
            }
            if (r[0] < k1 || (r[0] == k1 && r[1] < k2)) lo = m + 1;
            else hi = m - 1;
        }
    }
    fd_unlock();
    return 0;
}

/* the converted file of entry e: its handle, or < 0 (none); caller holds fd_lock */
static SceUID ov_fd(u32 e)
{
    if (!ov_st) { ov_st = calloc(nent, 1); ov_len = calloc(nent, sizeof *ov_len); }
    if (ov_st[e] < 0) return -1;
    char path[320];
    snprintf(path, sizeof path, "%s%s%s", glue_root, ov_dir, names[e]);
    if (!ov_st[e] && (gx_dbg & 0x4000)) {             /* test: slow file opens (0..50 ms) */
        static u32 rs;
        if (!rs) rs = 4242u + ((u32)gx_dbg >> 16) * 31337u;
        rs = rs * 1103515245u + 12345u;
        sceKernelDelayThread((rs >> 16) % 50000);
    }
    SceUID f = fd_get((int)e, path);
    if (ov_st[e]) return f;
    if (f < 0) {
        ov_st[e] = -1;
        size_t l = strlen(names[e]);
        if (l > 4 && (!strcmp(names[e] + l - 4, ".das") || !strcmp(names[e] + l - 4, ".drs") || !strcmp(names[e] + l - 4, ".dat")))
            glue_log("dvd: NOT CONVERTED (big-endian) %s\n", names[e]);
        return -1;
    }
    SceOff end = sceIoLseek(f, 0, PSP_SEEK_END);
    ov_len[e] = end > 0 ? (u32)end : 0;
    ov_st[e] = 1;
    glue_log("dvd: converted %s\n", names[e]);
    ge_open(path);
    return fd_get((int)e, path);                       /* ge_open may have closed it */
}
static u32 ov_size(u32 e)
{
    fd_lock();
    u32 n = ov_fd(e) >= 0 ? ov_len[e] : 0;
    fd_unlock();
    return n;
}
static int read_entry(u32 start, void *dst, u32 len, u32 off)
{
    u32 e;
    for (e = 1; e < nent; e++)
        if (!fst[e * 12] && be32(fst + e * 12 + 4) == start) break;
    fd_lock();
    SceUID f = e < nent ? ov_fd(e) : -1;
    int r;
    if (f >= 0) {
        if (sceIoLseek(f, (SceOff)off, PSP_SEEK_SET) < 0) r = -1;
        else {
            u32 got = 0;
            while (got < len) {
                int n = sceIoRead(f, (u8 *)dst + got, len - got);
                if (n <= 0) break;
                got += (u32)n;
            }
            if (got < len) memset((u8 *)dst + got, 0, len - got);   /* past the end: the disc would give the next bytes */
            r = (int)len;
        }
    } else r = disc_read(dst, len, start + off);
    fd_unlock();
    return r;
}

/* ------------------------------------------------------------------ the read worker */
#define NQ 64
static DVDFileInfo *q[NQ];
static u32 qh, qt;
static SceUID qsem = -1;

static int worker(SceSize a, void *p)
{
    (void)a; (void)p;
    for (;;) {
        sceKernelWaitSema(qsem, 1, 0);
        glue_lock();
        DVDFileInfo *fi = qh != qt ? q[qh++ % NQ] : 0;
        glue_unlock();
        if (!fi) continue;
        DVDCommandBlock *cb = &fi->cb;
        if (gx_dbg & 0x2000) {                  /* test: slow disc reads (0..30 ms per request) */
            static u32 rs;
            if (!rs) rs = 777u + ((u32)gx_dbg >> 16) * 104729u;
            rs = rs * 1103515245u + 12345u;
            sceKernelDelayThread((rs >> 16) % 30000);
        }
        int r = read_entry(fi->startAddr, cb->addr, cb->length, cb->offset);
        glue_stress();
        glue_lock();
        cb->transferredSize = r > 0 ? (u32)r : 0;
        cb->state = r < 0 ? -1 : 0;
        if (fi->callback) fi->callback(r < 0 ? -1 : (s32)cb->transferredSize, fi);
        glue_unlock();
    }
    return 0;
}

BOOL DVDReadAsyncPrio(DVDFileInfo *fi, void *addr, s32 length, s32 offset, DVDCallback callback, s32 prio)
{
    (void)prio;
    dvd_open_disc();
    if (qsem < 0) {
        qsem = sceKernelCreateSema("re4_dvdq", 0, 0, NQ, 0);
        SceUID t = sceKernelCreateThread("re4_dvd", worker, 0x12, 64 * 1024, PSP_THREAD_ATTR_USER, 0);
        sceKernelStartThread(t, 0, 0);
    }
    glue_lock();
    fi->cb.addr = addr; fi->cb.length = (u32)length; fi->cb.offset = (u32)offset;
    fi->cb.state = 1; fi->cb.transferredSize = 0; fi->callback = callback;
    q[qt++ % NQ] = fi;
    glue_unlock();
    sceKernelSignalSema(qsem, 1);
    return 1;
}
s32 DVDReadPrio(DVDFileInfo *fi, void *addr, s32 length, s32 offset, s32 prio)
{
    (void)prio;
    dvd_open_disc();
    int r = read_entry(fi->startAddr, addr, (u32)length, (u32)offset);
    return r;
}

s32 DVDGetCommandBlockStatus(const DVDCommandBlock *cb) { return cb->state; }
s32 DVDGetDriveStatus(void) { return 0; }
u32 DVDGetTransferredSize(DVDFileInfo *fi) { return fi->cb.transferredSize; }
BOOL DVDCancelAsync(DVDCommandBlock *cb, DVDCBCallback callback) { if (callback) callback(0, cb); return 1; }
s32 DVDCancelAll(void) { return 0; }
DVDDiskID *DVDGetCurrentDiskID(void) { dvd_open_disc(); return &disk_id; }
BOOL DVDCompareDiskID(const DVDDiskID *a, const DVDDiskID *b)
{
    (void)a; (void)b; return 1;   /* one disc image (disc 1) for now: disc 2 only holds the island stages */
}
BOOL DVDChangeDiskAsync(DVDCommandBlock *cb, DVDDiskID *id, DVDCBCallback callback) { (void)id; if (callback) callback(0, cb); return 1; }
DVDDiskID *DVDGenerateDiskID(DVDDiskID *id, const char *game, const char *company, u8 disk, u8 version)
{
    memset(id, 0, sizeof *id);
    if (game) memcpy(id->gameName, game, 4);
    if (company) memcpy(id->company, company, 2);
    id->diskNumber = disk; id->gameVersion = version;
    return id;
}
