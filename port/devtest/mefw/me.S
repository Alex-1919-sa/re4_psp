.set noreorder

#include <pspstub.s>

STUB_START "sceMeCore_driver", 0x40090000, 0x00010005
STUB_FUNC  0x5DFF5C50, sceMeBootStart
STUB_END
