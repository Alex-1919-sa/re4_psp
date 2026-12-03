/* glue.h - the PSP port's minimal SDK glue (temporary until the user's glue layer replaces it piece by piece).
 * Built with the PSP SDK headers, not the decomp's: the few SDK structures the glue touches are declared here with
 * the layouts of include/dolphin (offsets checked against those headers). */
#ifndef RE4_GLUE_H
#define RE4_GLUE_H
#include <stdint.h>
#include <stddef.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
typedef float f32; typedef int BOOL;
typedef s64 OSTime; typedef u32 OSTick;

#define GC_TIMER_HZ 40500000u                 /* OS_TIMER_CLOCK = bus clock 162 MHz / 4 */

/* the big lock: OSDisableInterrupts / OSRestoreInterrupts and every "interrupt" callback (DVD, VI) take it */
void glue_lock(void);
void glue_unlock(void);
int glue_lock_release_all(void);
void glue_lock_restore(int depth);
void glue_log(const char *fmt, ...);
void glue_fatal(const char *fmt, ...);
void glue_memmap(const char *why);              /* memmap.c: user partition map in the log */
void glue_mm_note(const char *name, void *p, u32 n);   /* a partition block for the map */
void glue_log_flush(void);
void glue_fnprof_init(void);              /* fnprof.c: per-function profiler (RE4_FNPROF builds) */
void glue_fnprof_frame(u32 frame);
int glue_mtx_concat_scratch(void);
int glue_dbg_flags(void);   /* gxdbg.txt (gx.c), read on first use */
extern char glue_root[128];   /* the EBOOT's folder with a trailing '/', e.g. ms0:/PSP/GAME/RE4PSP/ */

/* include/dolphin/dvd.h */
typedef struct DVDDiskID { char gameName[4]; char company[2]; u8 diskNumber, gameVersion, streaming, streamingBufSize; u8 padding[22]; } DVDDiskID;
typedef struct DVDCommandBlock DVDCommandBlock;
typedef void (*DVDCBCallback)(s32 result, DVDCommandBlock *block);
struct DVDCommandBlock {
    DVDCommandBlock *next, *prev; u32 command; s32 state; u32 offset, length; void *addr; u32 currTransferSize, transferredSize;
    DVDDiskID *id; DVDCBCallback callback; void *userData;
};
typedef struct DVDFileInfo DVDFileInfo;
typedef void (*DVDCallback)(s32 result, DVDFileInfo *fileInfo);
struct DVDFileInfo { DVDCommandBlock cb; u32 startAddr, length; DVDCallback callback; };

/* include/dolphin/pad.h */
typedef struct PADStatus { u16 button; s8 stickX, stickY, substickX, substickY; u8 triggerLeft, triggerRight, analogA, analogB; s8 err; } PADStatus;

/* include/dolphin/os.h */
typedef struct OSCalendarTime { int sec, min, hour, mday, mon, year, wday, yday, msec, usec; } OSCalendarTime;
typedef struct OSStopwatch { char *name; u32 hits; OSTime total, min, max, last; BOOL running; u32 _padding; } OSStopwatch;
#endif

/* test: gxdbg.txt bit 0x1000 adds random short delays at thread hand-offs (load hang hunt) */
extern int gx_dbg;
void glue_stress(void);

void glue_suspend_point(void);
int glue_lock_uid(void);
