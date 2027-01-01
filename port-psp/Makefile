# OpenSpira for the PSP. Runs on Linux or WSL with PSPDEV; see DOKUMENTATION.md.
#   make                 the program: $(BUILD)/OPENSPIRA/, to be copied as PSP/GAME/OPENSPIRA/: EBOOT.PBP (looks for enough memory),
#                        OpenSpira.prx (the game), data/overlays.bin (battle effects) and in modules/ (see LAYOUT.md): iopsound.prx (sound),
#                        meboot.prx (starts the second CPU), mefirm.prx (settles who has it, the firmware or the sound), profiler.prx (measurements),
#                        crash.prx (reports about faults), freecam.prx (the free camera), usblink.prx (the debugging connection over the USB cable)
#   make gen ELF_UK=... ELF_DE=... [TARGET=usa ELF=...]   gen/ again after an update of the decomp (addresses only, no game data)
PSPDEV ?= $(HOME)/pspdev-v20261203/pspdev
DECOMP ?= $(HOME)/osp/decomp
PLAYER ?= iopsound/player# the music player that the sound module is built from: the files it needs, without tables of a disc
BUILD  ?= $(HOME)/osp/build
export PATH := $(PSPDEV)/bin:$(PATH)
export PSPDEV

SHELL := /bin/bash -o pipefail
# The discs differ in their code and in the addresses of their data, so each release has a program of its own: pal (SCES_504.90 and .92), usa
# (SLUS_203.12) and jp-intl (SLPS_250.88, International). "make" builds the one for PAL and then the others (RELEASES)
TARGET ?= pal
RELEASES ?= usa jp-intl
STAGE := $(BUILD)/stage
OBJ   := $(BUILD)/obj$(if $(filter-out pal,$(TARGET)),-$(TARGET))
LINK  := $(BUILD)$(if $(filter-out pal,$(TARGET)),/$(TARGET))
GEN   := gen$(if $(filter-out pal,$(TARGET)),/$(TARGET))
# the names of the program and of its battle effects' code in OPENSPIRA/, as in src/region.c
FILE_pal     := OpenSpira.prx data/overlays.bin
FILE_usa     := data/usa.prx data/usa.bin
FILE_jp-intl := data/international.prx data/international.bin
FILES  := $(FILE_$(TARGET))
# the decomp's switches for the release (config/targets/<release>.json)
TARGET_D := $(if $(filter-out pal,$(TARGET)),$(shell python3 -B tools/release.py defines "$(DECOMP)" $(TARGET)))
SDK   := $(PSPDEV)/psp/sdk
CC    := psp-gcc
VERSION := 0.1.7
# shown by the launcher; a + behind it: with changes that are not committed
COMMIT ?= $(or $(shell git rev-parse --short=8 HEAD 2>/dev/null),unknown)

BASE  := -G0 -O2 -fno-strict-aliasing -fwrapv -fno-pic -MMD -MP
# the game's sources: another printf and rand than the PSP's C library, and its results for arguments out of range. An access to address 0
# stays one, as on the PS2: without the option the compiler puts a break behind it, which ends the program
# FFX_PARTIAL_EE: the decomp's C files leave out the tables that the user's disc has (see gen/)
GAME  := $(BASE) $(TARGET_D) -DFFX_PARTIAL_EE $(if $(EDGE_CHECK),-DEDGE_CHECK) $(if $(FIGURE_CHECK),-DFIGURE_CHECK) -fno-math-errno -fpeel-loops -fno-isolate-erroneous-paths-dereference -std=gnu11 -w -I$(STAGE)/include -I$(GEN) -I$(STAGE)/src -Wa,-I$(STAGE) -Wno-incompatible-pointer-types -Wno-int-conversion \
         -Dprintf=ee_printf -Drand=ee_rand -Dsrand=ee_srand -D_impure_ptr=ee_impure_ptr \
         -Dacosf=ee_acosf -Dacos=ee_acos -Datan2f=ee_atan2f -Datan2=ee_atan2
TRACE ?=
CALL_TRACE ?=# 1 = a program for the emulator that lists every call of a function, for tools/code_order.py
SND_TRACE ?=# 1 = the log shows every sound command and the load
MEM_TRACE ?=# 1 = every texture is compared with a slow, simple copy of the GS memory (gfx_mem_test.h)
GE_CHECK ?=# 1 = every command for the GE is looked at (gfx_ge_check.h)
CALLS := $(if $(CALL_TRACE),-pg -DCALL_TRACE)
SMALL ?=# 1 = every PSP is taken for a PSP-1000, for tests (host_small)
EDGE_CHECK ?=# 1 = looks for triangles that are missing at the edges of the picture (gfx_edge_check.h), slow
FIGURE_CHECK ?=# 1 = with "figures 1": are the figures the same with little memory (game/src/game/chr/port_figure_check.c)

PORT  := $(BASE) $(if $(TRACE),-DGFX_TRACE=$(TRACE)) $(if $(SND_TRACE),-DSND_TRACE) $(if $(MEM_TRACE),-DMEM_TRACE) $(if $(GE_CHECK),-DGE_CHECK) $(if $(EDGE_CHECK),-DEDGE_CHECK) $(if $(SMALL),-DSMALL_PSP) $(if $(PSP_MODEL),-DPSP_MODEL=$(PSP_MODEL)) $(if $(PSP_VITA),-DPSP_VITA) -std=gnu11 -Wall -Wextra -Isrc -I$(GEN) -I$(SDK)/include -D_PSP_FW_VERSION=660 -DVERSION='"$(VERSION)"' -DPROGRAM_FILE='"$(word 1,$(FILES))"' -DPATH_OVERLAYS='"$(word 2,$(FILES))"'
FAST  := -O2
# most of the game: small code. These parts take nearly all of its time in a step, and -O2 is faster there on the PSP
GAME_FAST := $(foreach d,chr main op particle platform,$(OBJ)/src/game/$(d)/%)
SECTIONS := -ffunction-sections# each function by itself, so that hot.txt can place it
# Not in this list: what psp-gcc adds behind the C library (-lpsputility -lpsprtc -lpspnet_inet -lpspuser). Taken twice, a system library's
# functions lie in two places, and the system would connect the second half with functions of another library (check_imports.py).
# -G8: the renderer's own small variables lie side by side and are reached through gp, with one instruction instead of two. Only here: the sound
# module and crash.prx call functions of the other files, and gp is theirs then
GFX   := -O2 -fno-math-errno -mno-memcpy -fno-reorder-blocks-and-partition -G8 -mno-extern-sdata
LIBS  := -lpspgum_vfpu -lpspvfpu -lpspgu -lpspge -lpspdebug -lpspdisplay -lpspctrl -lpspaudio -lpsppower -lpspnet_apctl -lpspnet -lpspwlan -lpspusb -lpspdmac \
         -lpspsystemctrl_user -lpspkubridge

# the program as it is installed
OUT    := $(BUILD)/OPENSPIRA
MODS   := $(OUT)/modules

$(shell mkdir -p $(OBJ)/port $(MODS) $(OUT)/data $(LINK))
ifneq ($(MAKECMDGOALS),clean)
STAGED := $(shell python3 tools/prepare_decomp.py "$(DECOMP)" "$(STAGE)" 2>&1 >/dev/null)
ifneq ($(STAGED),)
$(error $(STAGED))
endif
endif

GAME_C := $(shell cd $(STAGE) && find src/game src/sdk -name '*.c')
GAME_O := $(addprefix $(OBJ)/,$(GAME_C:.c=.o))
# the battle effects' programs (overlays). Undeclared functions: 21 calls, all with pointers and integers
OVL_C  := $(shell cd $(STAGE) && find overlays -name '*.c' ! -name '*.inc.c' ! -path '*/jp_060/*') # *.inc.c: parts of others; jp_060: an effect of the first Japanese disc only
OVL_O  := $(addprefix $(OBJ)/,$(OVL_C:.c=.o))
OVL    := $(filter-out $(TARGET_D),$(GAME)) -I$(STAGE)/overlays -Wno-implicit-function-declaration -fno-toplevel-reorder
ifneq ($(TARGET),pal) # some units in another form (tools/overlays.py variants): <unit>@<form>.o
OVL_V  := $(shell python3 -B tools/overlays.py variants "$(DECOMP)" $(TARGET))
OVL_O  += $(addprefix $(OBJ)/overlays/,$(addsuffix .o,$(OVL_V)))
OVL_F  := $(shell python3 -B tools/overlays.py flags "$(DECOMP)" $(TARGET) | tr ' \n' ':;') # form:switch;
define VARIANT
$(OBJ)/overlays/%@$(word 1,$(subst :, ,$1)).o: $(STAGE)/overlays/%.c
	@mkdir -p $$(@D)
	@$(CC) $(OVL) $(wordlist 2,9,$(subst :, ,$1)) -mno-branch-likely -MF $$(@:.o=.d) -MT $$@ -S $$< -o - | awk -f tools/ps2_fpu.awk | $(CC) $(OVL) -MF /dev/null -x assembler -c - -o $$@
endef
endif
EE_C   := $(wildcard src/ee_sdk.c)
PORT_C := $(filter-out $(EE_C),$(wildcard src/*.c))
PORT_O := $(patsubst src/%.c,$(OBJ)/port/%.o,$(PORT_C) $(EE_C)) $(OBJ)/port/ee_relocs.o $(OBJ)/port/ee_syms.o $(OBJ)/port/ee_dead.o $(OBJ)/port/mpeg_stubs.o
# what is in memory only while it is used (src/parts.h), in this order; the program itself is linked without it, but with what it calls
PART_debug := debug_net debug_usb debug_link
PART_shot  := shot
PART_dump  := ge_dump
PART_menu  := launcher_menu look
PART_table := ee_table ee_relocs
# the game's own menus: loaded when one of their functions is called (tools/lazy.py)
LAZY_gamemenu := $(addprefix $(OBJ)/src/game/menu/,$(addprefix tk/tk_,$(addsuffix .o,config equip hdd ishop item kaizou limit main name save status summon tuto wshop)) tk_help.o tk_name_scene.o)
LAZY_NAMES := gamemenu
# of them the start of the game calls these: they are in the program as well (game/src/game/port_save_start.c)
LAZY_KEEP := TOMenuMakeSaveFileName TkMenuClearLoadFilePosAll
PART_NAMES := debug shot dump menu table $(LAZY_NAMES)
part_o = $(PART_$1:%=$(OBJ)/port/%.o) $(if $(LAZY_$1),$(OBJ)/port/lazy_$1.o $(LAZY_$1))
PART_O := $(foreach p,$(PART_NAMES),$(call part_o,$p))
MAIN_O := $(filter-out $(PART_O),$(GAME_O) $(PORT_O)) $(OBJ)/port/lazy.o $(OBJ)/port/lazy_ways.o $(OBJ)/port/overlay_imports.o

all: $(OUT)/EBOOT.PBP $(addprefix $(MODS)/,iopsound.prx meboot.prx mefirm.prx memory.prx crash.prx freecam.prx profiler.prx usblink.prx) $(RELEASES)
	@rm -f $(addprefix $(OUT)/,OVERLAYS.BIN IOPSOUND.PRX meboot.prx MEFIRM.PRX CRASH.PRX CLOCK.PRX PROFILER.PRX USBLINK.PRX modules/clock.prx) # where builds before December 2026 put them
# the programs for the other releases, one after the other: each uses all of the computer's cores
program: $(OUT)/$(word 1,$(FILES))
$(RELEASES): $(OUT)/EBOOT.PBP
	+$(MAKE) TARGET=$@ program
.PHONY: program $(RELEASES)
$(GAME_O) $(OVL_O) $(PORT_O): Makefile
$(GAME_O) $(OVL_O): tools/ps2_fpu.awk

# our own Japanese words: in the letters of the disc's table
$(foreach f,words config colors,$(OBJ)/src/game/port_$f.o): GAME += -fexec-charset=CP932
$(OBJ)/src/%.o: $(STAGE)/src/%.c
	@mkdir -p $(@D)
	@$(CC) $(GAME) $(CALLS) $(SECTIONS) $(if $(filter %/main/mem.o,$@),,$(if $(filter $(GAME_FAST),$@),$(FAST),-Os) -mno-memcpy) -mno-branch-likely -MF $(@:.o=.d) -MT $@ -S $< -o - | awk -f tools/ps2_fpu.awk | $(CC) $(GAME) -MF /dev/null -x assembler -c - -o $@
$(OBJ)/overlays/%.o: $(STAGE)/overlays/%.c
	@mkdir -p $(@D)
	@$(CC) $(OVL) -mno-branch-likely -MF $(@:.o=.d) -MT $@ -S $< -o - | awk -f tools/ps2_fpu.awk | $(CC) $(OVL) -MF /dev/null -x assembler -c - -o $@
$(foreach f,$(subst ;, ,$(OVL_F)),$(eval $(call VARIANT,$f)))
$(OBJ)/port/ee_sdk.o: src/ee_sdk.c
	@mkdir -p $(@D)
	$(CC) $(GAME) -Isrc -c $< -o $@
# the renderer: small code, the seldom parts (gfx_note) apart, and what runs for each drawing side by side in the program (hot.txt), because
# the CPU has room for 16 KB of code only and waits for the rest
$(patsubst src/%.c,$(OBJ)/port/%.o,$(wildcard src/gfx*.c) src/text.c): $(OBJ)/port/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(PORT) $(CALLS) $(SECTIONS) $(GFX) -c $< -o $@
$(OBJ)/port/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(PORT) $(CALLS) $(SECTIONS) -c $< -o $@
$(OBJ)/port/%.o: src/%.S
	@mkdir -p $(@D)
	$(CC) $(PORT) -c $< -o $@
$(OBJ)/port/%.o: $(GEN)/%.c
	@mkdir -p $(@D)
	@$(CC) $(PORT) -w -c $< -o $@
$(OBJ)/port/%.o: $(GEN)/%.S
	@mkdir -p $(@D)
	@$(CC) $(BASE) -c $< -o $@

comma := ,
space := $(subst ,, )
$(LINK)/lazy_ways.S: $(GAME_O) $(PORT_O) $(OVL_O) tools/lazy.py
	$(file >$(LINK)/callers.txt,$(GAME_O) $(PORT_O) $(OVL_O))
	python3 -B tools/lazy.py $(LINK) $(LINK)/callers.txt $(subst $(space),$(comma),$(LAZY_KEEP)) $(foreach n,$(LAZY_NAMES),$n=$(subst $(space),$(comma),$(strip $(LAZY_$n))))
	@touch $@
$(LAZY_NAMES:%=$(OBJ)/port/lazy_%.o) $(OBJ)/port/lazy_ways.o: $(OBJ)/port/%.o: $(LINK)/lazy_ways.S
	$(CC) $(BASE) -c $(LINK)/$*.S -o $@

# the effects' code goes to one file next to the program, its imports into the program
$(LINK)/overlay_imports.S: $(filter-out $(PART_O),$(GAME_O) $(PORT_O)) $(OBJ)/port/lazy_ways.o $(OVL_O) gen/overlay_addrs.txt $(GEN)/overlay_addrs.txt tools/overlays.py tools/release.py
	@printf '%s\n' $(filter-out $(PART_O),$(GAME_O) $(PORT_O)) $(OBJ)/port/lazy_ways.o > $(LINK)/main.txt
	python3 -B tools/overlays.py link "$(DECOMP)" $(OBJ) $(LINK)/main.txt gen/overlay_addrs.txt $(OUT)/$(word 2,$(FILES)) $@ $(if $(filter-out pal,$(TARGET)),$(TARGET) $(GEN)/overlay_addrs.txt)
$(OBJ)/port/overlay_imports.o: $(LINK)/overlay_imports.S
	$(CC) $(BASE) -c $< -o $@

# The functions that run in every step lie so that they do not push each other out of the CPU's cache for code (hot.txt). After larger changes of
# the code hot.txt is made again: tools/code_order.py says how. Nothing breaks when it is old, only the time gets longer.
$(LINK)/linkfile.prx: $(MAIN_O) hot.txt tools/code_order.py
	@printf '%s\n' $(MAIN_O) > $(LINK)/objects.txt
	python3 -B tools/code_order.py link hot.txt $(LINK)/objects.txt > $(LINK)/hot.ld
	sed "/^ *_ftext = /r $(LINK)/hot.ld" $(SDK)/lib/linkfile.prx > $@
	@grep -q "text.vif" $@

# with the version the launcher shows, and the time of this link
$(LINK)/commit.txt: always
	@echo '$(COMMIT)' | cmp -s - $@ || echo '$(COMMIT)' > $@
.PHONY: always
$(LINK)/parts.txt: $(PART_O)
	psp-ld -r $(PART_O) -o $(LINK)/parts.o
	psp-nm -u $(LINK)/parts.o | awk '{ print "-Wl,-u," $$2 }' > $@
$(LINK)/OpenSpira.elf: $(LINK)/linkfile.prx $(LINK)/commit.txt $(LINK)/parts.txt
	echo "const char build_commit[] = \"$(COMMIT)\", build_time[] = \"$$(date '+%Y-%m-%d %H:%M')\";" | $(CC) $(PORT) -MF /dev/null -x c -c - -o $(OBJ)/port/stamp.o
	$(CC) -G0 -specs=$(SDK)/lib/prxspecs -Wl,-q,-T$(LINK)/linkfile.prx -Wl,--wrap=module_start -Wl,-zmax-page-size=128 -Wl,-Map=$(LINK)/OpenSpira.map \
	  -L$(SDK)/lib @$(LINK)/parts.txt $(SDK)/lib/prxexports.o @$(LINK)/objects.txt $(OBJ)/port/stamp.o $(LIBS) -o $@
	psp-fixup-imports $@
	python3 tools/check_imports.py $@ || (rm $@; false)
	python3 tools/check_imports.py $@
	@psp-size $@
	$(foreach p,$(PART_NAMES),psp-ld -q --no-warn-mismatch -T tools/parts.ld $(call part_o,$p) $(if $(LAZY_$p),-z muldefs) --just-symbols=$@ -o $(LINK)/part_$p.elf || { rm $@; exit 1; };)
	python3 -B tools/parts.py $@ $(OUT)/$(word 2,$(FILES)) $(PART_NAMES:%=$(LINK)/part_%.elf) || { rm $@; false; }
	python3 -B tools/check_ulv.py $@ $(OUT)/$(word 2,$(FILES)) || { rm $@; false; }

$(OUT)/$(word 1,$(FILES)): $(LINK)/OpenSpira.elf
	psp-prxgen $< $@
	python3 tools/prx_rules.py $@
	psp-nm -n $< | grep -iE " t | ee_mem$$" > $(OUT)/symbols$(if $(filter-out pal,$(TARGET)),-$(TARGET)).txt

# the EBOOT only looks for enough memory and loads OpenSpira.prx: a program that is too large would end with the system's error number
$(BUILD)/boot.prx: boot/boot.c src/model.h src/paths.h src/need.h src/inventory.h check/memory.h Makefile
	$(CC) $(PORT) -c $< -o $(OBJ)/port/boot.o
	$(CC) -G0 -nostartfiles -nostdlib -specs=$(SDK)/lib/prxspecs -Wl,-q,-T$(SDK)/lib/linkfile.prx -Wl,-zmax-page-size=128 \
	  -L$(SDK)/lib $(SDK)/lib/prxexports.o $(OBJ)/port/boot.o -lpspmodinfo -lpspkubridge -lpspdebug -lpspdisplay -lpspge -lpspctrl -lpspuser -lc -lgcc -o $(BUILD)/boot.elf
	psp-fixup-imports $(BUILD)/boot.elf
	python3 tools/check_imports.py $(BUILD)/boot.elf
	psp-prxgen $(BUILD)/boot.elf $@
	python3 tools/prx_rules.py $@

$(OUT)/EBOOT.PBP: $(BUILD)/boot.prx assets/ICON0.PNG assets/PIC1.PNG $(OUT)/$(word 1,$(FILES))
	mksfoex -d MEMSIZE=1 'OpenSpira' $(BUILD)/PARAM.SFO # no DISC_ID of its own: the XMB called the program's data corrupted with it (PSP, 6.61)
	pack-pbp $@ $(BUILD)/PARAM.SFO assets/ICON0.PNG NULL NULL assets/PIC1.PNG NULL $(BUILD)/boot.prx NULL

# PSP memory check: who has the PSP's memory, and why OpenSpira does not start; copied as PSP/GAME/MEMORYCHECK/
check: $(BUILD)/MEMORYCHECK/EBOOT.PBP $(BUILD)/MEMORYCHECK/MEMORY.PRX
$(BUILD)/MEMORYCHECK/MEMORY.PRX: $(MODS)/memory.prx
	@mkdir -p $(@D)
	cp $< $@
# who has the memory: for the check at each start (src/memory_check.c)
$(MODS)/memory.prx: check/memory.c check/memory.h check/exports.exp Makefile
	@mkdir -p $(@D) $(OBJ)/check
	psp-build-exports -b check/exports.exp > $(OBJ)/check/exports.c
	$(CC) $(MEB) -c $(OBJ)/check/exports.c -o $(OBJ)/check/exports.o
	$(CC) $(MEB) -Wextra -c $< -o $(OBJ)/check/memory.o
	$(CC) $(PRX) -nostdlib $(OBJ)/check/memory.o $(OBJ)/check/exports.o -lpspmodinfo -lpspsdk -lpspsystemctrl_kernel -lpspkernel -o $(BUILD)/memory.elf
	psp-fixup-imports $(BUILD)/memory.elf
	psp-prxgen $(BUILD)/memory.elf $@
	python3 tools/prx_rules.py $@
$(BUILD)/MEMORYCHECK/EBOOT.PBP: check/check.c check/memory.h src/model.h src/paths.h src/need.h src/inventory.h src/inventory_text.h assets/CHECK_ICON0.PNG Makefile
	@mkdir -p $(@D) $(OBJ)/check
	$(CC) $(PORT) -Wno-format-truncation -c $< -o $(OBJ)/check/check.o
	$(CC) -G0 -specs=$(SDK)/lib/prxspecs -Wl,-q,-T$(SDK)/lib/linkfile.prx -Wl,-zmax-page-size=128 -L$(SDK)/lib $(SDK)/lib/prxexports.o $(OBJ)/check/check.o \
	  -lpspdebug -lpspdisplay -lpspge -lpspctrl -lpsppower -lpsprtc -lpsputility -lpspsystemctrl_user -lpspkubridge -o $(BUILD)/check.elf
	psp-fixup-imports $(BUILD)/check.elf
	python3 tools/check_imports.py $(BUILD)/check.elf
	psp-prxgen $(BUILD)/check.elf $(BUILD)/check.prx
	python3 tools/prx_rules.py $(BUILD)/check.prx
	mksfoex -d MEMSIZE=1 'PSP memory check' $(BUILD)/CHECK.SFO
	pack-pbp $@ $(BUILD)/CHECK.SFO assets/CHECK_ICON0.PNG NULL NULL NULL NULL $(BUILD)/check.prx NULL

# OpenSpira Bench: what a PSP does in which time, the same program for a PSP and an emulator (tools/bench.py); PSP/GAME/OSBENCH/, or OpenSpira's tools/benchmark.pbp
bench: $(BUILD)/OSBENCH/EBOOT.PBP $(BUILD)/OSBENCH/benchk.prx
$(BUILD)/OSBENCH/benchk.prx: bench/benchk.c bench/exports.exp Makefile
	@mkdir -p $(@D) $(OBJ)/bench
	psp-build-exports -b bench/exports.exp > $(OBJ)/bench/exports.c
	$(CC) $(MEB) -c $(OBJ)/bench/exports.c -o $(OBJ)/bench/exports.o
	$(CC) $(MEB) -Wextra -c $< -o $(OBJ)/bench/benchk.o
	$(CC) $(PRX) -nostdlib $(OBJ)/bench/benchk.o $(OBJ)/bench/exports.o -lpspmodinfo -lpspsdk -lpspsystemctrl_kernel -lpspkernel -o $(BUILD)/benchk.elf
	psp-fixup-imports $(BUILD)/benchk.elf
	psp-prxgen $(BUILD)/benchk.elf $@
	python3 tools/prx_rules.py $@
$(BUILD)/OSBENCH/EBOOT.PBP: bench/bench.c bench/cpu.h bench/ge.h src/paths.h Makefile
	@mkdir -p $(@D) $(OBJ)/bench
	$(CC) $(PORT) -fno-strict-aliasing -c $< -o $(OBJ)/bench/bench.o
	$(CC) -G0 -specs=$(SDK)/lib/prxspecs -Wl,-q,-T$(SDK)/lib/linkfile.prx -Wl,-zmax-page-size=128 -L$(SDK)/lib $(SDK)/lib/prxexports.o $(OBJ)/bench/bench.o \
	  -lpspdebug -lpspdisplay -lpspge -lpspctrl -lpsppower -lpspdmac -lpspsystemctrl_user -o $(BUILD)/bench.elf
	psp-fixup-imports $(BUILD)/bench.elf
	python3 tools/check_imports.py $(BUILD)/bench.elf
	psp-prxgen $(BUILD)/bench.elf $(BUILD)/bench.prx
	python3 tools/prx_rules.py $(BUILD)/bench.prx
	mksfoex -d MEMSIZE=1 'OpenSpira Bench' $(BUILD)/BENCH.SFO
	pack-pbp $@ $(BUILD)/BENCH.SFO assets/ICON0.PNG NULL NULL NULL NULL $(BUILD)/bench.prx NULL

# the sound module, and the player's kernel module for the Media Engine; nothing is written to the player's folder
ifneq ($(MAKECMDGOALS),clean)
ifeq ($(wildcard $(PLAYER)/core/spu2.c),)
$(error PLAYER=$(PLAYER) has no core/spu2.c)
endif
endif
IOPS   := $(BASE) -O3 -fno-tree-loop-distribute-patterns -std=gnu11 -Wall -Wextra -Wno-sign-compare -Iiopsound -I$(OBJ)/iopsound -idirafter $(PLAYER)/core \
          -I$(SDK)/include -D_PSP_FW_VERSION=660 $(if $(PSP_VITA),-DPSP_VITA)
IOPS_O := $(addprefix $(OBJ)/iopsound/,module.o iops.o driver.o spu2.o me_stubs.o exports.o)
MEB    := -G0 -Os -Wall -fno-pic -I$(SDK)/include -D_PSP_FW_VERSION=660
MEB_O  := $(addprefix $(OBJ)/meboot/,meboot.o stub.o exports.o)
PRX    := -G0 -L$(SDK)/lib -Wl,-q,-T$(SDK)/lib/linkfile.prx -nostartfiles -Wl,-zmax-page-size=128
$(IOPS_O) $(MEB_O): Makefile
$(OBJ)/iopsound/module.o: mefirm/mefirm.h src/model.h

$(OBJ)/iopsound/tables.h: tools/sound_tables.py
	@mkdir -p $(@D)
	python3 -B $< $@
$(OBJ)/iopsound/driver.o: $(OBJ)/iopsound/tables.h
$(OBJ)/iopsound/%.o: iopsound/%.c
	@mkdir -p $(@D)
	$(CC) $(IOPS) -c $< -o $@
$(OBJ)/iopsound/%.o: iopsound/%.S
	@mkdir -p $(@D)
	$(CC) $(IOPS) -c $< -o $@
$(OBJ)/iopsound/spu2.o: $(PLAYER)/core/spu2.c
	@mkdir -p $(@D)
	$(CC) $(IOPS) -c $< -o $@
$(OBJ)/iopsound/exports.o: iopsound/exports.exp
	@mkdir -p $(@D)
	psp-build-exports -b $< > $(@:.o=.c)
	$(CC) $(IOPS) -w -c $(@:.o=.c) -o $@
$(MODS)/iopsound.prx: $(IOPS_O)
	@mkdir -p $(@D)
	$(CC) $(PRX) $^ -lpspaudio -lpsppower -lc -lpspuser -o $(BUILD)/iopsound.elf
	psp-fixup-imports $(BUILD)/iopsound.elf
	@psp-size $(BUILD)/iopsound.elf
	psp-prxgen $(BUILD)/iopsound.elf $@
	python3 tools/prx_rules.py $@

$(OBJ)/meboot/%.o: $(PLAYER)/kernel/%.c
	@mkdir -p $(@D)
	$(CC) $(MEB) -c $< -o $@
$(OBJ)/meboot/%.o: $(PLAYER)/kernel/%.S
	@mkdir -p $(@D)
	$(CC) $(MEB) -c $< -o $@
$(OBJ)/meboot/exports.o: $(PLAYER)/kernel/exports.exp
	@mkdir -p $(@D)
	psp-build-exports -b $< > $(@:.o=.c)
	$(CC) $(MEB) -c $(@:.o=.c) -o $@
$(MODS)/meboot.prx: $(MEB_O)
	@mkdir -p $(@D)
	$(CC) $(PRX) -nostdlib $^ -lpspmodinfo -lpspsdk -lpspkernel -o $(BUILD)/meboot.elf
	psp-prxgen $(BUILD)/meboot.elf $@
	python3 tools/prx_rules.py $@

# measurements on the PSP (src/profile.c); a kernel module, only loaded while the program records
$(MODS)/profiler.prx: profiler/profiler.c profiler/profiler.h profiler/exports.exp Makefile
	@mkdir -p $(@D) $(OBJ)/profiler
	psp-build-exports -b profiler/exports.exp > $(OBJ)/profiler/exports.c
	$(CC) $(MEB) -c $(OBJ)/profiler/exports.c -o $(OBJ)/profiler/exports.o
	$(CC) $(MEB) -Wextra -Wno-sign-compare -c $< -o $(OBJ)/profiler/profiler.o
	$(CC) $(PRX) -nostdlib $(OBJ)/profiler/profiler.o $(OBJ)/profiler/exports.o -lpspmodinfo -lpspsdk -lpspkernel -o $(BUILD)/profiler.elf
	psp-fixup-imports $(BUILD)/profiler.elf
	psp-prxgen $(BUILD)/profiler.elf $@
	python3 tools/prx_rules.py $@

# what happens when the program makes a fault on the PSP itself (src/crash.c); a kernel module, always loaded
CRASH_O := $(addprefix $(OBJ)/crash/,crash.o step.o handler.o)
$(MODS)/crash.prx: crash/crash.c crash/step.c crash/handler.S crash/crash.h crash/exports.exp Makefile
	@mkdir -p $(@D) $(OBJ)/crash
	psp-build-exports -b crash/exports.exp > $(OBJ)/crash/exports.c
	$(CC) $(MEB) -c $(OBJ)/crash/exports.c -o $(OBJ)/crash/exports.o
	$(CC) $(MEB) -Wextra -Wno-sign-compare -c crash/crash.c -o $(OBJ)/crash/crash.o
	$(CC) $(MEB) -Wextra -Wno-sign-compare -c crash/step.c -o $(OBJ)/crash/step.o
	$(CC) $(MEB) -c crash/handler.S -o $(OBJ)/crash/handler.o
	$(CC) $(PRX) -nostdlib $(CRASH_O) $(OBJ)/crash/exports.o -lpspmodinfo -lpspsdk -lpspsystemctrl_kernel -lpspkernel -o $(BUILD)/crash.elf
	psp-fixup-imports $(BUILD)/crash.elf
	psp-prxgen $(BUILD)/crash.elf $@
	python3 tools/prx_rules.py $@

# takes the Media Engine from the firmware for the sound and gives it back for movies and dialogs; a kernel module
$(MODS)/mefirm.prx: mefirm/mefirm.c mefirm/mefirm.h mefirm/exports.exp Makefile
	@mkdir -p $(@D) $(OBJ)/mefirm
	psp-build-exports -b mefirm/exports.exp > $(OBJ)/mefirm/exports.c
	$(CC) $(MEB) -c $(OBJ)/mefirm/exports.c -o $(OBJ)/mefirm/exports.o
	$(CC) $(MEB) -Wextra -Wno-sign-compare -c $< -o $(OBJ)/mefirm/mefirm.o
	$(CC) $(PRX) -nostdlib $(OBJ)/mefirm/mefirm.o $(OBJ)/mefirm/exports.o -lpspmodinfo -lpspsdk -lpspsystemctrl_kernel -lpspkernel -o $(BUILD)/mefirm.elf
	psp-fixup-imports $(BUILD)/mefirm.elf
	psp-prxgen $(BUILD)/mefirm.elf $@
	python3 tools/prx_rules.py $@

# the free camera (src/freecam.c); a user module, in the memory only while it is on
$(MODS)/freecam.prx: freecam/freecam.c freecam/freecam.h freecam/exports.exp Makefile
	@mkdir -p $(@D) $(OBJ)/freecam
	psp-build-exports -b freecam/exports.exp > $(OBJ)/freecam/exports.c
	$(CC) $(MEB) -w -c $(OBJ)/freecam/exports.c -o $(OBJ)/freecam/exports.o
	$(CC) $(MEB) -Wextra -Wno-sign-compare -c $< -o $(OBJ)/freecam/freecam.o
	$(CC) $(PRX) -nostdlib $(OBJ)/freecam/freecam.o $(OBJ)/freecam/exports.o -lpspmodinfo -o $(BUILD)/freecam.elf
	@psp-size $(BUILD)/freecam.elf
	psp-prxgen $(BUILD)/freecam.elf $@
	python3 tools/prx_rules.py $@

# shows the PSP to a PC as a USB serial port, for the debugging connection (src/debug_usb.c); a kernel module
$(MODS)/usblink.prx: usblink/usblink.c usblink/usblink.h usblink/exports.exp Makefile
	@mkdir -p $(@D) $(OBJ)/usblink
	psp-build-exports -b usblink/exports.exp > $(OBJ)/usblink/exports.c
	$(CC) $(MEB) -c $(OBJ)/usblink/exports.c -o $(OBJ)/usblink/exports.o
	$(CC) $(MEB) -Wextra -c $< -o $(OBJ)/usblink/usblink.o
	$(CC) $(PRX) -nostdlib $(OBJ)/usblink/usblink.o $(OBJ)/usblink/exports.o -lpspmodinfo -lpspsdk -lpspusbbus_driver -lpspkernel -o $(BUILD)/usblink.elf
	psp-fixup-imports $(BUILD)/usblink.elf
	python3 tools/check_imports.py $(BUILD)/usblink.elf
	psp-prxgen $(BUILD)/usblink.elf $@
	python3 tools/prx_rules.py $@

# every global and function that the game's sources want or define, then the addresses
objects: $(GAME_O)
.PHONY: objects
gen-effects: $(OVL_O) # EFFECTS_UK=, EFFECTS=: folders with the files of group 0x11, NNNNN.bin
	python3 -B tools/overlays.py release "$(DECOMP)" $(OBJ) gen/overlay_addrs.txt gen/ee_relocs.c $(GEN)/ee_relocs.c $(TARGET) "$(EFFECTS_UK)" "$(EFFECTS)" > $(BUILD)/overlay_addrs.txt
	cp $(BUILD)/overlay_addrs.txt $(GEN)/
gen: $(GAME_O) $(OBJ)/port/ee_sdk.o
	psp-nm $(GAME_O) 2>/dev/null | awk '$$1=="U"{print $$2}' | sort -u > $(BUILD)/undefined
	psp-nm $(GAME_O) 2>/dev/null | awk 'NF==3 && $$2 ~ /[TDBRC]/{print $$3}' | sort -u > $(BUILD)/defined
	python3 -B tools/gen_ee_data.py "$(DECOMP)" gen/types.tsv $(BUILD)/undefined $(BUILD)/defined "$(ELF_UK)" "$(ELF_DE)" $(BUILD)/gen $(if $(filter-out pal,$(TARGET)),$(TARGET) "$(ELF)")
	mkdir -p $(GEN) && cp $(BUILD)/gen/ee_layout.h $(BUILD)/gen/ee_syms.S $(BUILD)/gen/ee_relocs.c $(BUILD)/gen/ee_dead.c $(GEN)/

# the vector unit against plain C, a program of its own: $(BUILD)/VFPUTEST/EBOOT.PBP
T := $(BUILD)/VFPUTEST
vfpu-test:
	@mkdir -p $(T)
	$(CC) $(GAME) -I$(STAGE)/src/game/main -c tests/vfpu_test.c -o $(T)/test.o
	$(CC) $(PORT) -c tests/vfpu_main.c -o $(T)/main.o
	$(CC) -G0 -specs=$(SDK)/lib/prxspecs -Wl,-q,-T$(SDK)/lib/linkfile.prx -Wl,-zmax-page-size=128 -L$(SDK)/lib $(SDK)/lib/prxexports.o \
	  $(T)/main.o $(T)/test.o -lpspdebug -lpspdisplay -lpspge -lpspctrl -lpsppower -lpspsystemctrl_user -lm -o $(T)/test.elf
	psp-fixup-imports $(T)/test.elf
	python3 tools/check_imports.py $(T)/test.elf
	psp-prxgen $(T)/test.elf $(T)/test.prx
	python3 tools/prx_rules.py $(T)/test.prx
	mksfoex -d MEMSIZE=1 'OpenSpira vector unit test' $(T)/PARAM.SFO
	pack-pbp $(T)/EBOOT.PBP $(T)/PARAM.SFO NULL NULL NULL NULL NULL $(T)/test.prx NULL

# the game's vector helpers on the vector unit (game/vfpu) against the plain C of the decomp: $(BUILD)/VU0TEST/EBOOT.PBP
V := $(BUILD)/VU0TEST
vu0-test:
	@mkdir -p $(V)
	python3 tools/prepare_decomp.py "$(DECOMP)" $(V)/plain plain
	$(CC) $(subst $(STAGE),$(V)/plain,$(GAME)) -Os -I$(V)/plain/overlays -DPLAIN -c tests/vu0_test.c -o $(V)/plain.o
	$(CC) $(GAME) -Os -I$(STAGE)/overlays -DVFPU -c tests/vu0_test.c -o $(V)/vfpu.o
	$(CC) $(BASE) -std=gnu11 -Wall -Wextra -c tests/vu0_test.c -o $(V)/test.o
	$(CC) $(PORT) -c tests/vfpu_main.c -o $(V)/main.o
	$(CC) -G0 -specs=$(SDK)/lib/prxspecs -Wl,-q,-T$(SDK)/lib/linkfile.prx -Wl,-zmax-page-size=128 -L$(SDK)/lib $(SDK)/lib/prxexports.o \
	  $(V)/main.o $(V)/test.o $(V)/plain.o $(V)/vfpu.o -lpspdebug -lpspdisplay -lpspge -lpspctrl -lpsppower -lpspsystemctrl_user -lm -o $(V)/test.elf
	psp-fixup-imports $(V)/test.elf
	python3 tools/check_imports.py $(V)/test.elf
	psp-prxgen $(V)/test.elf $(V)/test.prx
	python3 tools/prx_rules.py $(V)/test.prx
	mksfoex -d MEMSIZE=1 'OpenSpira vector helpers test' $(V)/PARAM.SFO
	pack-pbp $(V)/EBOOT.PBP $(V)/PARAM.SFO NULL NULL NULL NULL NULL $(V)/test.prx NULL

# where the textures lie, on this computer
test-room: tests/room_test.c src/gfx_room.h
	@mkdir -p $(BUILD)/host
	gcc -std=gnu11 -g -O1 -Wall -Wextra -Wno-parentheses -fsanitize=address,undefined $< -o $(BUILD)/host/room_test
	$(BUILD)/host/room_test

# the smaller copies of textures; which figures get new normals (the function as it is compiled)
test-small: tests/small_test.c src/gfx_small.h
	@mkdir -p $(BUILD)/host
	gcc -std=gnu11 -g -O1 -Wall -Wextra -fsanitize=address,undefined $< -o $(BUILD)/host/small_test
	$(BUILD)/host/small_test

test-normals: tests/normals_test.c
	@mkdir -p $(BUILD)/host
	awk '/^void Ch_DrawReserveCalcNorm/,/^}/' $(STAGE)/src/game/chr/ch_1074A8.c > $(BUILD)/host/normals_function.h
	gcc -std=gnu11 -g -O1 -Wall -Wextra -fsanitize=address,undefined -I$(BUILD)/host $< -o $(BUILD)/host/normals_test
	$(BUILD)/host/normals_test

# src/disc.c on this computer: every fault of the parts, and with ISO= and PARTS= the same bytes as in the unsplit image
test-disc: tests/disc_test.c src/disc.c
	@mkdir -p $(BUILD)/host/faults
	gcc -std=gnu11 -g -O1 -Wall -Wextra -fsanitize=address,undefined -D_FILE_OFFSET_BITS=64 -Isrc $^ -o $(BUILD)/host/disc_test
	$(BUILD)/host/disc_test faults $(BUILD)/host/faults/
	$(if $(ISO),$(BUILD)/host/disc_test data "$(ISO)" "$(DATA)/")

# src/movie_ipu.c on this computer: every picture of the 52 movies in ISO= (the image, or its parts in their order)
test-movies: tests/movies_test.py src/movie_ipu.c src/movie.h
	@mkdir -p $(BUILD)/host
	gcc -std=gnu11 -O2 -shared -fPIC -Wall -Wextra src/movie_ipu.c -o $(BUILD)/host/movie_ipu.so -lm
	python3 -B tests/movies_test.py $(BUILD)/host/movie_ipu.so "$(ISO)"

# the player of the converted movies on the PC: slow decoder, slow memory stick, and a decoder that gives nothing any more
test-movie-file: tests/movie_file_test.c src/movie_file.c src/movie_mp4.c src/movie_pmf.c
	@mkdir -p $(BUILD)/host
	gcc -std=gnu11 -O2 -w -D_FILE_OFFSET_BITS=64 -Isrc -idirafter $(SDK)/include $< src/movie_mp4.c src/movie_pmf.c -o $(BUILD)/host/movie_file_test -lm
	$(BUILD)/host/movie_file_test "$(MP4)" 12000 4000 -1
	$(BUILD)/host/movie_file_test "$(MP4)" 34000 4000 -1
	$(BUILD)/host/movie_file_test "$(MP4)" 12000 700 -1
	$(BUILD)/host/movie_file_test "$(MP4)" 12000 4000 100
	$(BUILD)/host/movie_file_test "$(MP4)" 12000 4000 -1 small
	$(BUILD)/host/movie_file_test "$(MP4)" 12000 1000 -1 small

# src/movie_pmf.c: make test-pmf PMF="<files of ffxprep.exe>"
test-pmf: tests/pmf_test.c src/movie_pmf.c
	@mkdir -p $(BUILD)/host
	gcc -std=gnu11 -O2 -g -Wall -Wextra -fsanitize=address,undefined -Isrc $^ -o $(BUILD)/host/pmf_test
	python3 tests/pmf_test.py $(BUILD)/host/pmf_test $(PMF)

# usblink/usblink.c on this computer, with a pretended bus driver and a pretended PC
test-usb: tests/usblink_test.c usblink/usblink.c usblink/usblink.h
	@mkdir -p $(BUILD)/host
	gcc -std=gnu11 -g -O1 -Wall -Wextra -fsanitize=address,undefined -pthread -DUSBLINK_RX=2048 -Iusblink -idirafter $(SDK)/include $< -o $(BUILD)/host/usblink_test
	$(BUILD)/host/usblink_test

# psp_debug.py report
test-report:
	python3 -B tests/psp_debug_test.py

clean:
	@echo "delete $(BUILD) yourself"

# crash/step.c, a program of its own: $(BUILD)/CRASHTEST/EBOOT.PBP
C := $(BUILD)/CRASHTEST
crash-test:
	@mkdir -p $(C)
	$(CC) $(PORT) -c tests/crash_test.c -o $(C)/main.o
	$(CC) $(MEB) -c crash/step.c -o $(C)/step.o
	$(CC) -G0 -specs=$(SDK)/lib/prxspecs -Wl,-q,-T$(SDK)/lib/linkfile.prx -Wl,-zmax-page-size=128 -L$(SDK)/lib $(SDK)/lib/prxexports.o \
	  $(C)/main.o $(C)/step.o -lpspdebug -lpspdisplay -lpspge -lpspctrl -lm -o $(C)/test.elf
	psp-fixup-imports $(C)/test.elf
	python3 tools/check_imports.py $(C)/test.elf
	psp-prxgen $(C)/test.elf $(C)/test.prx
	python3 tools/prx_rules.py $(C)/test.prx
	mksfoex -d MEMSIZE=1 "Crash test" $(C)/PARAM.SFO
	pack-pbp $(C)/EBOOT.PBP $(C)/PARAM.SFO NULL NULL NULL NULL NULL $(C)/test.prx NULL

# a file whose rule fails goes away: OpenSpira.prx is there before tools/prx_rules.py looks at it, and the next make would take it as good
.DELETE_ON_ERROR:

.PHONY: all check bench gen clean vfpu-test vu0-test crash-test test-disc test-movies test-movie-file test-pmf test-usb test-room test-small test-normals
-include $(GAME_O:.o=.d) $(OVL_O:.o=.d) $(PORT_O:.o=.d) $(IOPS_O:.o=.d)
