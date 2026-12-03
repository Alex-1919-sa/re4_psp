# Run from build/posebench: make -f ../../port/devtest/posebench/Makefile
TARGET = posebench
OBJS = posebench.o sdkmath.o
BUILD_PRX = 1
CFLAGS = -O2 -G0 -Wall -ffunction-sections -fdata-sections
LDFLAGS = -Wl,--gc-sections
LIBS = -lpsppower -lm
PSPSDK = $(shell psp-config --pspsdk-path)
SRC := $(dir $(lastword $(MAKEFILE_LIST)))
VPATH := $(SRC):$(SRC)../../glue
include $(PSPSDK)/lib/build.mak
