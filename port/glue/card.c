/* card.c - the GameCube memory card (CARD*) as one file, save.bin in the game's folder: the virtual card is kept in RAM
 * (directory table + the card files) and written whole after every change. The game's own state machine (its slot
 * screens) drives it; every call completes at once. Save data is stored as the game wrote it (PSP byte order, read back
 * by the PSP only). One virtual card in slot A. was the system's save data utility; the PSP refused the call (80110388)
 * while the game showed "Save Successful". */
#include <pspiofilemgr.h>
#include <pspsysmem.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "glue.h"

enum {
    OK = 0,
    WRONGDEVICE = -2,
    NOCARD = -3,
    NOFILE = -4,
    IOERROR = -5,
    EXIST = -7,
    NOENT = -8,
    INSSPACE = -9,
    NAMETOOLONG = -12
};
#define SECTOR 0x2000
#define BLOCKS 100  /* shortcut: 100 usable blocks (800 KB; a game save is 8, the system file 1) */
#define NFILES 64   /* shortcut: 64 directory entries (the game needs 21), the real card has 127 */
#define STATSZ 0x6C /* CARDStat */

typedef struct {
    u32 used;
    char name[32];
    u32 length;
    u8 stat[STATSZ];
} Ent;
typedef struct {
    s32 chan, fileNo, offset, length;
    u16 iBlock, pad;
} FileInfo; /* CardFileInfo */

static Ent dir[NFILES];
static u8 *fdata[NFILES];     /* the contents of each used card file */
static SceUID fblock[NFILES]; /* its partition block, 0 = from the C heap */
static int loaded, dirty, last_result;

static void file_free(int i)
{
    if (fblock[i]) {
        sceKernelFreePartitionMemory(fblock[i]);
    } else {
        free(fdata[i]);
    }
    fdata[i] = 0;
    fblock[i] = 0;
}
/* zeroed. The draw caches can fill the C heap; saving failed then, with the PS2's blank error text ("dammy") on the screen */
static int file_alloc(int i, u32 size)
{
    file_free(i);
    if ((fdata[i] = calloc(1, size))) {
        return 1;
    }
    SceUID id = sceKernelAllocPartitionMemory(2, "re4_save", PSP_SMEM_High, size, NULL);
    if (id < 0) {
        glue_log("card: no memory for a file of %u bytes\n", (unsigned)size);
        return 0;
    }
    fblock[i] = id;
    fdata[i] = sceKernelGetBlockHeadAddr(id);
    memset(fdata[i], 0, size);
    return 1;
}

static void save_path(char *p, int n, const char *name) { snprintf(p, n, "%s%s", glue_root, name); }

/* save.tmp first, then in place of save.bin: a full stick or a pulled battery leaves the old save. 0 = written */
static int card_flush(void)
{
    if (!dirty) {
        return OK;
    }
    char tmp[160], bin[160];
    save_path(tmp, sizeof tmp, "save.tmp");
    save_path(bin, sizeof bin, "save.bin");
    SceUID f = sceIoOpen(tmp, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    int ok = f >= 0 && sceIoWrite(f, dir, sizeof dir) == sizeof dir;
    u32 n = sizeof dir;
    for (int i = 0; ok && i < NFILES; i++) {
        if (dir[i].used) {
            ok = sceIoWrite(f, fdata[i], dir[i].length) == (int)dir[i].length;
            n += dir[i].length;
        }
    }
    if (f >= 0 && sceIoClose(f) < 0) {
        ok = 0;
    }
    if (ok) {
        sceIoRemove(bin);
        ok = sceIoRename(tmp, bin) >= 0;
    }
    glue_log("card: %s: %u bytes %s\n", bin, n, ok ? "saved" : "NOT SAVED");
    if (!ok) {
        return IOERROR; /* the card stays dirty: the next change tries again */
    }
    dirty = 0;
    return OK;
}

/* the card from one file; 0 = not there or cut short (then nothing is kept) */
static int card_read(const char *name)
{
    char p[160];
    save_path(p, sizeof p, name);
    SceUID f = sceIoOpen(p, PSP_O_RDONLY, 0);
    if (f < 0) {
        return 0;
    }
    int ok = sceIoRead(f, dir, sizeof dir) == sizeof dir;
    for (int i = 0; ok && i < NFILES; i++) {
        if (!dir[i].used) {
            continue;
        }
        ok = dir[i].length <= BLOCKS * SECTOR && file_alloc(i, dir[i].length) &&
             sceIoRead(f, fdata[i], dir[i].length) == (int)dir[i].length;
    }
    sceIoClose(f);
    glue_log("card: %s %s\n", p, ok ? "loaded" : "is damaged");
    if (!ok) {
        for (int i = 0; i < NFILES; i++) {
            file_free(i);
        }
        memset(dir, 0, sizeof dir);
    }
    return ok;
}

static void dir_load(void)
{
    if (loaded) {
        return;
    }
    loaded = 1;
    if (!card_read("save.bin")) {
        card_read("save.tmp"); /* stopped between the two steps of card_flush */
    }
}
static int find(const char *name)
{
    dir_load();
    for (int i = 0; i < NFILES; i++) {
        if (dir[i].used && !strncmp(dir[i].name, name, 32)) {
            return i;
        }
    }
    return -1;
}
static s32 done(s32 r, void *cb, s32 chan)
{
    last_result = r;
    if (cb) {
        ((void (*)(s32, s32))cb)(chan, r);
    }
    return OK;
}

s32 CARDInit(void) { return 0; }
s32 CARDProbeEx(s32 chan, s32 *memSize, s32 *sectorSize)
{
    if (chan != 0) {
        return NOCARD;
    }
    if (memSize) {
        *memSize = 16;
    }
    if (sectorSize) {
        *sectorSize = SECTOR;
    }
    return OK;
}
s32 CARDMountAsync(s32 chan, void *work, void *detach, void *attach)
{
    (void)work;
    (void)detach;
    (void)attach;
    dir_load();
    return done(chan ? NOCARD : OK, 0, chan);
}
s32 CARDUnmount(s32 chan)
{
    (void)chan;
    return card_flush();
}
s32 CARDGetResultCode(s32 chan)
{
    (void)chan;
    return last_result;
}
s32 CARDCheckAsync(s32 chan, void *cb) { return done(OK, cb, chan); }
s32 CARDFreeBlocks(s32 chan, s32 *bytes, s32 *files)
{
    int used = 0, nf = 0;
    (void)chan;
    dir_load();
    for (int i = 0; i < NFILES; i++) {
        if (dir[i].used) {
            used += dir[i].length / SECTOR;
            nf++;
        }
    }
    if (bytes) {
        *bytes = (BLOCKS - used) * SECTOR;
    }
    if (files) {
        *files = 127 - nf;
    }
    return OK;
}
s32 CARDCreateAsync(s32 chan, const char *name, u32 size, void *fi, void *cb)
{
    int i;
    size_t nl = strnlen(name, 32);
    if (nl == 32) {
        return done(NAMETOOLONG, cb, chan);
    }
    if (find(name) >= 0) {
        return done(EXIST, cb, chan);
    }
    s32 freeb;
    CARDFreeBlocks(chan, &freeb, 0);
    if (size % SECTOR || (s32)size > freeb) {
        return done(INSSPACE, cb, chan);
    }
    for (i = 0; i < NFILES && dir[i].used; i++) {
    }
    if (i == NFILES) {
        return done(NOENT, cb, chan);
    }
    memset(&dir[i], 0, sizeof dir[i]);
    dir[i].used = 1;
    dir[i].length = size;
    strncpy(dir[i].name, name, 31);
    memcpy(dir[i].stat, name, nl);
    *(u32 *)(dir[i].stat + 0x20) = size;
    /* commentAddr: unset until CARDSetStatus (the game tests it) */
    *(u32 *)(dir[i].stat + 0x38) = 0xFFFFFFFF;
    if (!file_alloc(i, size)) {
        dir[i].used = 0;
        return done(IOERROR, cb, chan);
    }
    dirty = 1;
    if (fi) {
        FileInfo *x = fi;
        x->chan = chan;
        x->fileNo = i;
        x->offset = 0;
        x->length = size;
        x->iBlock = 0;
    }
    return done(OK, cb, chan);
}
s32 CARDDeleteAsync(s32 chan, const char *name, void *cb)
{
    int i = find(name);
    if (i < 0) {
        return done(NOFILE, cb, chan);
    }
    file_free(i);
    dir[i].used = 0;
    dirty = 1;
    return done(card_flush(), cb, chan);
}
s32 CARDFormatAsync(s32 chan, void *cb)
{
    dir_load();
    for (int i = 0; i < NFILES; i++) {
        file_free(i);
    }
    memset(dir, 0, sizeof dir);
    dirty = 1;
    return done(card_flush(), cb, chan);
}
s32 CARDOpen(s32 chan, const char *name, void *fi)
{
    int i = find(name);
    if (i < 0) {
        return NOFILE;
    }
    FileInfo *x = fi;
    x->chan = chan;
    x->fileNo = i;
    x->offset = 0;
    x->length = dir[i].length;
    x->iBlock = 0;
    return OK;
}
s32 CARDClose(void *fi)
{
    (void)fi;
    return card_flush();
}
s32 CARDReadAsync(void *fi, void *buf, s32 len, s32 off, void *cb)
{
    FileInfo *x = fi;
    if (x->fileNo < 0 || x->fileNo >= NFILES || !dir[x->fileNo].used) {
        return done(NOFILE, cb, x->chan);
    }
    memset(buf, 0, len); /* past the file's end it reads as zeros, like a fresh card block */
    if (off >= 0 && (u32)off < dir[x->fileNo].length) {
        memcpy(buf, fdata[x->fileNo] + off,
               (u32)(off + len) > dir[x->fileNo].length ? dir[x->fileNo].length - off : (u32)len);
    }
    return done(OK, cb, x->chan);
}
s32 CARDWriteAsync(void *fi, const void *buf, s32 len, s32 off, void *cb)
{
    FileInfo *x = fi;
    if (x->fileNo < 0 || x->fileNo >= NFILES || !dir[x->fileNo].used) {
        return done(NOFILE, cb, x->chan);
    }
    if (off < 0 || (u32)(off + len) > dir[x->fileNo].length) {
        return done(IOERROR, cb, x->chan);
    }
    memcpy(fdata[x->fileNo] + off, buf, len);
    dirty = 1;
    return done(card_flush(), cb, x->chan);
}
s32 CARDGetStatus(s32 chan, s32 fileNo, void *stat)
{
    (void)chan;
    dir_load();
    if (fileNo < 0 || fileNo >= NFILES || !dir[fileNo].used) {
        return NOFILE;
    }
    memcpy(stat, dir[fileNo].stat, STATSZ);
    return OK;
}
s32 CARDSetStatusAsync(s32 chan, s32 fileNo, void *stat, void *cb)
{
    dir_load();
    if (fileNo < 0 || fileNo >= NFILES || !dir[fileNo].used) {
        return done(NOFILE, cb, chan);
    }
    memcpy(dir[fileNo].stat, stat, STATSZ);
    memcpy(dir[fileNo].stat, dir[fileNo].name, 32); /* name and length are the card's, not the game's */
    *(u32 *)(dir[fileNo].stat + 0x20) = dir[fileNo].length;
    dirty = 1;
    return done(OK, cb, chan);
}
s32 CARDGetSerialNo(s32 chan, u64 *serial)
{
    (void)chan;
    if (serial) {
        *serial = 0x5245340050535000ull;
    }
    return OK;
}
