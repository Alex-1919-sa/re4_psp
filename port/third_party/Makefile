# Media Engine libraries -> $(OUT)/lib*.a (flags as in the original CMake files; see README.md). Called by link.py.
OUT ?= ../../build/me
SDK := $(shell psp-config --pspsdk-path)
DEFS = -I. -I$(PSPDEV)/psp/include -I$(SDK)/include -DPSP -D_PSP_FW_VERSION=600 -D__PSP__
LIBFLAGS = $(DEFS) -Os -G0 -Wall -fno-pic
CORE = me-core-mapper
MIST = $(addprefix $(OUT)/mist_,me-mist-kcall.o me-mist-utils.o me-mist.o me-mist-eshot.o)

all: $(OUT)/libme-core.a $(OUT)/libme-core-lib.a $(OUT)/libme-core-mapper.a $(OUT)/libme-mist.a

$(OUT):
	mkdir -p $(OUT)

# the small kernel module the library writes out and loads at run time
$(OUT)/kcall.prx: $(CORE)/kernel/main.c $(CORE)/kernel/exports.exp | $(OUT)
	psp-build-exports -b $(CORE)/kernel/exports.exp > $(OUT)/exports.c
	psp-gcc $(DEFS) -Wno-narrowing -fsingle-precision-constant -Os -G0 -Wall -L$(PSPDEV)/psp/lib -L$(SDK)/lib \
	  -nostartfiles -Wl,-q -Wl,-T$(SDK)/lib/linkfile.prx -Wl,-zmax-page-size=128 -Wl,--strip-all \
	  $(CORE)/kernel/main.c $(OUT)/exports.c -o $(OUT)/kcall.elf -lpspkernel
	psp-prxgen $(OUT)/kcall.elf $@
	psp-fixup-imports $@
$(OUT)/embedded.c: $(OUT)/kcall.prx
	python3 -c "import sys; d = open(sys.argv[1], 'rb').read(); print('unsigned char embedded_kcall[] = {%s};\nunsigned int embedded_kcall_len = %d;' % (','.join(map(str, d)), len(d)))" $< > $@
$(OUT)/kcall.S: $(CORE)/kernel/exports.exp | $(OUT)
	cd $(OUT) && psp-build-exports -s "$(CURDIR)/$<"   # writes kcall.S (the library's name) itself

$(OUT)/embedded.o: $(OUT)/embedded.c
	psp-gcc $(LIBFLAGS) -c $< -o $@
$(OUT)/kcall.o: $(OUT)/kcall.S
	psp-gcc $(LIBFLAGS) -c $< -o $@
$(OUT)/%.o: $(CORE)/%.c | $(OUT)
	psp-gcc $(LIBFLAGS) -I$(CORE) -c $< -o $@
$(OUT)/%.o: $(CORE)/%.S | $(OUT)
	psp-gcc $(LIBFLAGS) -I$(CORE) -c $< -o $@
$(OUT)/mist_%.o: me-mist/%.c | $(OUT)
	psp-gcc $(LIBFLAGS) -DPRX_FREE -Ime-mist -c $< -o $@

$(OUT)/libme-core.a: $(addprefix $(OUT)/,me-core-custom.o me-core-mapping.o context.o)
	psp-ar rcs $@ $^
$(OUT)/libme-core-mapper.a: $(OUT)/me-core-mapping.o
	psp-ar rcs $@ $^
$(OUT)/libme-core-lib.a: $(addprefix $(OUT)/,me-lib.o embedded.o kcall.o)
	psp-ar rcs $@ $^
$(OUT)/libme-mist.a: $(MIST)
	psp-ar rcs $@ $^
