/* mefw.prx: gives the Media Engine back to the firmware (H.264 movies) and returns it to the game's worker.
 * Shared by the kernel helper (mefw.c) and the game (port/glue/me.c). */
/* MEFW_LEAVE: the program ends. The ME stays in reset, the firmware gets its sleep handler back and "no ME program runs" */
enum { MEFW_SAVE, MEFW_FIRMWARE, MEFW_GAME, MEFW_LEAVE };
#define MEFW_RESET_WORDS 384 /* 0xBFC00000..0xBFC00600; the firmware's command table follows */
typedef struct {
    int op;
    void *firmware_handler; /* the firmware's sleep handler, recorded by MEFW_SAVE before the worker boots */
    void *game_handler;     /* ours, recorded by MEFW_FIRMWARE */
    int *boot_type;         /* me_wrapper's "ME program running" variable */
    int boot_value;
    unsigned int reset_code[MEFW_RESET_WORDS]; /* the firmware's code at the ME's reset vector, recorded by MEFW_SAVE */
    int result;
    volatile int done;
} MefwRequest;
