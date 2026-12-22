TARGET = medma
OBJS = medma.o
BUILD_PRX = 1
CFLAGS = -O2 -G0 -Wall
CXXFLAGS = $(CFLAGS) -fno-rtti -fno-exceptions
LIBS = -lme-core -lme-core-lib -lpspgu -lpsppower -lpspge
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
