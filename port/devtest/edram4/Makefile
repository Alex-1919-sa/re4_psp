TARGET = edram4
OBJS = edram4.o ge.o
BUILD_PRX = 1
USE_KERNEL_LIBC = 1
USE_KERNEL_LIBS = 1
CFLAGS = -O2 -G0 -Wall
# SetSize is an undocumented sceGe_driver export; ge.S imports its kernel NID.
LIBS = -lgcc -lpspge_driver
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
