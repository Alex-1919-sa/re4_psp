TARGET = occlprobe
OBJS = occlprobe.o
BUILD_PRX = 1
CFLAGS = -O2 -G0 -Wall
LIBS = -lpspgum -lpspgu -lpsppower -lm
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
