TARGET = mefw
OBJS = mefw.o me.o
BUILD_PRX = 1
USE_KERNEL_LIBC = 1
USE_KERNEL_LIBS = 1
CFLAGS = -O2 -G0 -Wall
# sceMeBootStart is an undocumented sceMeCore_driver export; me.S imports it by its number.
LIBS = -lgcc -lpspsysmem_kernel_660
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
