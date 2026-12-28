# The decoder's test programs: movie_test (PC) and EBOOT.PBP (PSP). OUT: folder for the results
PSPDEV ?= $(HOME)/pspdev-v20261203/pspdev
export PATH := $(PSPDEV)/bin:$(PATH)
SDK := $(PSPDEV)/psp/sdk
OUT ?= .

all: $(OUT)/movie_test $(OUT)/EBOOT.PBP

$(OUT)/movie_test: movie_test.c ../../src/movie_ipu.c ../../src/movie.h
	gcc -O2 -Wall -Wextra movie_test.c ../../src/movie_ipu.c -o $@

$(OUT)/EBOOT.PBP: movie_psp.c ../../src/movie_ipu.c ../../src/movie.h
	psp-gcc -G0 -O2 -fno-strict-aliasing -fwrapv -std=gnu11 -Wall -Wextra -I$(SDK)/include -D_PSP_FW_VERSION=660 movie_psp.c ../../src/movie_ipu.c \
	  -specs=$(SDK)/lib/prxspecs -Wl,-q,-T$(SDK)/lib/linkfile.prx -Wl,-zmax-page-size=128 -L$(SDK)/lib $(SDK)/lib/prxexports.o \
	  -lpsppower -lm -lc -lpspuser -o $(OUT)/movie_psp.elf
	psp-fixup-imports $(OUT)/movie_psp.elf
	psp-prxgen $(OUT)/movie_psp.elf $(OUT)/movie_psp.prx
	mksfoex -d MEMSIZE=1 'movie test' $(OUT)/PARAM.SFO
	pack-pbp $@ $(OUT)/PARAM.SFO NULL NULL NULL NULL NULL $(OUT)/movie_psp.prx NULL >/dev/null
