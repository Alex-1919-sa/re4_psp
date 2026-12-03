/* card.c - the GameCube memory card (CARD*) as one PSP save data (the system save dialog, AUTOSAVE / AUTOLOAD):
 * the virtual card is kept in RAM (directory table + the card files) and written whole as RE4PSP00/CARD0000/DATA.BIN
 * when a card file is closed, deleted or the card is unmounted. The game's own state machine (its slot screens) drives
 * it; every call completes at once. Save data is stored as the game wrote it (PSP byte order, read back by the PSP
 * only). One virtual card in slot A. */
#ifndef _PSP_FW_VERSION
#define _PSP_FW_VERSION 661   /* the full SceUtilitySavedataParam (key, idList...) the firmware expects */
#endif
#include <pspiofilemgr.h>
#include <psputility.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "glue.h"

enum { OK = 0, WRONGDEVICE = -2, NOCARD = -3, NOFILE = -4, IOERROR = -5, EXIST = -7, NOENT = -8, INSSPACE = -9, NAMETOOLONG = -12 };
#define SECTOR 0x2000
#define BLOCKS 100      /* shortcut: 100 usable blocks (800 KB; a game save is 8, the system file 1), the image must fit IMGMAX */
#define IMGMAX 0x100000
#define NFILES 64       /* shortcut: 64 directory entries (the game needs 21), the real card has 127 */
#define STATSZ 0x6C     /* CARDStat */

typedef struct { u32 used; char name[32]; u32 length; u8 stat[STATSZ]; } Ent;
typedef struct { s32 chan, fileNo, offset, length; u16 iBlock, pad; } FileInfo;   /* CardFileInfo */

static Ent dir[NFILES];
static u8 *fdata[NFILES];      /* the contents of each used card file */
static int loaded, dirty, last_result;

int glue_volatile_suspend(void);
void glue_volatile_resume(void);
void glue_gx_dialog_begin(void), glue_gx_dialog_end(void);   /* gx.c: the frame around a system dialog update */
static const char GAME[] = "RE4PSP00", SAVE[] = "CARD0000", FILE_[] = "DATA.BIN";

/* run the save data utility in mode AUTOSAVE or AUTOLOAD; returns its result (0 = ok). The volatile partition (ARAM)
 * is given back to the system for the duration: the dialog does not start while it is locked. */
static int sd_run(int mode, void *buf, u32 size, u32 *got)
{
    SceUtilitySavedataParam p;
    int val = 0;
    memset(&p, 0, sizeof p);
    p.base.size = sizeof p;
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &val);
    p.base.language = val;
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_UNKNOWN, &val);
    p.base.buttonSwap = val;
    p.base.graphicsThread = 0x11; p.base.accessThread = 0x13; p.base.fontThread = 0x12; p.base.soundThread = 0x10;
    p.mode = mode;
    p.overwrite = 1;
    strcpy(p.gameName, GAME); strcpy(p.saveName, SAVE); strcpy(p.fileName, FILE_);
    p.dataBuf = buf; p.dataBufSize = size; p.dataSize = size;
    if (mode == PSP_UTILITY_SAVEDATA_AUTOSAVE) {
        strcpy(p.sfoParam.title, "Resident Evil 4");
        strcpy(p.sfoParam.savedataTitle, "RE4 Lite save data");
        strcpy(p.sfoParam.detail, "Virtual memory card of the Resident Evil 4 PSP port.");
        p.sfoParam.parentalLevel = 1;
    }
    if (glue_volatile_suspend() < 0) return -2;
    if (sceUtilitySavedataInitStart(&p) < 0) { glue_volatile_resume(); return -1; }
    for (int quit = 0; !quit;) {
        int st = sceUtilitySavedataGetStatus();
        glue_gx_dialog_begin();
        if (st == PSP_UTILITY_DIALOG_VISIBLE) sceUtilitySavedataUpdate(1);
        else if (st == PSP_UTILITY_DIALOG_QUIT) sceUtilitySavedataShutdownStart();
        else if (st == PSP_UTILITY_DIALOG_NONE) quit = 1;
        glue_gx_dialog_end();
    }
    glue_volatile_resume();
    if (got) *got = p.dataSize;
    return p.base.result;
}

static void card_flush(void)
{
    if (!dirty) return;
    u32 n = sizeof dir;
    for (int i = 0; i < NFILES; i++) if (dir[i].used) n += dir[i].length;
    u8 *img = malloc(n);
    if (!img) return;
    memcpy(img, dir, sizeof dir);
    u8 *q = img + sizeof dir;
    for (int i = 0; i < NFILES; i++) if (dir[i].used) { memcpy(q, fdata[i], dir[i].length); q += dir[i].length; }
    int r = sd_run(PSP_UTILITY_SAVEDATA_AUTOSAVE, img, n, 0);
    glue_log("card: saved %u bytes, result %08x\n", n, r);
    if (r == 0) dirty = 0;      /* on failure the card stays dirty: the next close tries again */
    free(img);
}

static void dir_load(void)
{
    if (loaded) return;
    loaded = 1;
    SceUID d = sceIoDopen("ms0:/PSP/SAVEDATA/RE4PSP00CARD0000");   /* no save data yet: an empty card, no dialog */
    if (d < 0) d = sceIoDopen("ef0:/PSP/SAVEDATA/RE4PSP00CARD0000");
    if (d < 0) return;
    sceIoDclose(d);
    u8 *img = malloc(IMGMAX);
    u32 got = 0;
    if (!img) return;
    int r = sd_run(PSP_UTILITY_SAVEDATA_AUTOLOAD, img, IMGMAX, &got);
    glue_log("card: loaded %u bytes, result %08x\n", got, r);
    if (r == 0 && got >= sizeof dir) {
        u8 *q = img + sizeof dir;
        memcpy(dir, img, sizeof dir);
        for (int i = 0; i < NFILES; i++) {
            if (!dir[i].used) continue;
            if (q + dir[i].length > img + got || !(fdata[i] = malloc(dir[i].length))) { dir[i].used = 0; continue; }
            memcpy(fdata[i], q, dir[i].length);
            q += dir[i].length;
        }
    }
    free(img);
}
static int find(const char *name)
{
    dir_load();
    for (int i = 0; i < NFILES; i++) if (dir[i].used && !strncmp(dir[i].name, name, 32)) return i;
    return -1;
}
static s32 done(s32 r, void *cb, s32 chan) { last_result = r; if (cb) ((void (*)(s32, s32))cb)(chan, r); return OK; }

s32 CARDInit(void) { return 0; }
s32 CARDProbeEx(s32 chan, s32 *memSize, s32 *sectorSize)
{
    if (chan != 0) return NOCARD;
    if (memSize) *memSize = 16;
    if (sectorSize) *sectorSize = SECTOR;
    return OK;
}
s32 CARDMountAsync(s32 chan, void *work, void *detach, void *attach) { (void)work; (void)detach; (void)attach; dir_load(); return done(chan ? NOCARD : OK, 0, chan); }
s32 CARDUnmount(s32 chan) { (void)chan; card_flush(); return OK; }
s32 CARDGetResultCode(s32 chan) { (void)chan; return last_result; }
s32 CARDCheckAsync(s32 chan, void *cb) { return done(OK, cb, chan); }
s32 CARDFreeBlocks(s32 chan, s32 *bytes, s32 *files)
{
    int used = 0, nf = 0;
    (void)chan;
    dir_load();
    for (int i = 0; i < NFILES; i++) if (dir[i].used) { used += dir[i].length / SECTOR; nf++; }
    if (bytes) *bytes = (BLOCKS - used) * SECTOR;
    if (files) *files = 127 - nf;
    return OK;
}
s32 CARDCreateAsync(s32 chan, const char *name, u32 size, void *fi, void *cb)
{
    int i;
    size_t nl = strnlen(name, 32);
    if (nl == 32) return done(NAMETOOLONG, cb, chan);
    if (find(name) >= 0) return done(EXIST, cb, chan);
    s32 freeb; CARDFreeBlocks(chan, &freeb, 0);
    if (size % SECTOR || (s32)size > freeb) return done(INSSPACE, cb, chan);
    for (i = 0; i < NFILES && dir[i].used; i++) {}
    if (i == NFILES) return done(NOENT, cb, chan);
    memset(&dir[i], 0, sizeof dir[i]);
    dir[i].used = 1; dir[i].length = size; strncpy(dir[i].name, name, 31);
    memcpy(dir[i].stat, name, nl); *(u32 *)(dir[i].stat + 0x20) = size;
    *(u32 *)(dir[i].stat + 0x38) = 0xFFFFFFFF;   /* commentAddr: unset until CARDSetStatus (the game tests it) */
    free(fdata[i]);
    if (!(fdata[i] = calloc(1, size))) { dir[i].used = 0; return done(IOERROR, cb, chan); }
    dirty = 1;
    if (fi) { FileInfo *x = fi; x->chan = chan; x->fileNo = i; x->offset = 0; x->length = size; x->iBlock = 0; }
    return done(OK, cb, chan);
}
s32 CARDDeleteAsync(s32 chan, const char *name, void *cb)
{
    int i = find(name);
    if (i < 0) return done(NOFILE, cb, chan);
    free(fdata[i]); fdata[i] = 0;
    dir[i].used = 0;
    dirty = 1; card_flush();
    return done(OK, cb, chan);
}
s32 CARDFormatAsync(s32 chan, void *cb)
{
    dir_load();
    for (int i = 0; i < NFILES; i++) { free(fdata[i]); fdata[i] = 0; }
    memset(dir, 0, sizeof dir);
    dirty = 1; card_flush();
    return done(OK, cb, chan);
}
s32 CARDOpen(s32 chan, const char *name, void *fi)
{
    int i = find(name);
    if (i < 0) return NOFILE;
    FileInfo *x = fi;
    x->chan = chan; x->fileNo = i; x->offset = 0; x->length = dir[i].length; x->iBlock = 0;
    return OK;
}
s32 CARDClose(void *fi) { (void)fi; card_flush(); return OK; }
s32 CARDReadAsync(void *fi, void *buf, s32 len, s32 off, void *cb)
{
    FileInfo *x = fi;
    if (x->fileNo < 0 || x->fileNo >= NFILES || !dir[x->fileNo].used) return done(NOFILE, cb, x->chan);
    memset(buf, 0, len);   /* past the file's end it reads as zeros, like a fresh card block */
    if (off >= 0 && (u32)off < dir[x->fileNo].length) memcpy(buf, fdata[x->fileNo] + off, (u32)(off + len) > dir[x->fileNo].length ? dir[x->fileNo].length - off : (u32)len);
    return done(OK, cb, x->chan);
}
s32 CARDWriteAsync(void *fi, const void *buf, s32 len, s32 off, void *cb)
{
    FileInfo *x = fi;
    if (x->fileNo < 0 || x->fileNo >= NFILES || !dir[x->fileNo].used) return done(NOFILE, cb, x->chan);
    if (off < 0 || (u32)(off + len) > dir[x->fileNo].length) return done(IOERROR, cb, x->chan);
    memcpy(fdata[x->fileNo] + off, buf, len);
    dirty = 1;
    return done(OK, cb, x->chan);
}
s32 CARDGetStatus(s32 chan, s32 fileNo, void *stat)
{
    (void)chan;
    dir_load();
    if (fileNo < 0 || fileNo >= NFILES || !dir[fileNo].used) return NOFILE;
    memcpy(stat, dir[fileNo].stat, STATSZ);
    return OK;
}
s32 CARDSetStatusAsync(s32 chan, s32 fileNo, void *stat, void *cb)
{
    dir_load();
    if (fileNo < 0 || fileNo >= NFILES || !dir[fileNo].used) return done(NOFILE, cb, chan);
    memcpy(dir[fileNo].stat, stat, STATSZ);
    memcpy(dir[fileNo].stat, dir[fileNo].name, 32);   /* name and length are the card's, not the game's */
    *(u32 *)(dir[fileNo].stat + 0x20) = dir[fileNo].length;
    dirty = 1;
    return done(OK, cb, chan);
}
s32 CARDGetSerialNo(s32 chan, u64 *serial) { (void)chan; if (serial) *serial = 0x5245340050535000ull; return OK; }
