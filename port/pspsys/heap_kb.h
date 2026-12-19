/* The C heap size in KB (psp_main.c PSP_HEAP_SIZE_KB, link.py's memory budget, memmap.c). The largest village scene
 * peaks at about 11 MB; with less, model streams no longer fit and those models are not drawn. */
#define RE4_HEAP_KB 12800
