# Bustin' Balls build
#
#   make            - everything except running: lint, pc-test, z80-test, pc-sim, sms
#   make test       - lint + core tests on PC (gcc) and on emulated Z80 (sdcc + ucsim_z80)
#   make z80-bench  - Z80 cycle counts of core operations (see docs/design.md section 4)
#   make pc-sim     - build the headless simulator (build/pc/bustinballs-sim.exe)
#   make pc-bot     - the greedy bot plays whole runs (economy balancing)
#   make pc-levels  - level balance report (the scales make writes into level_balance.c)
#   make sms        - build the Master System ROM (build/sms/bustinballs.sms)
#   make spark      - Spark build via src/spark when the franklyn-spark sibling
#                     checkout is present (prints a skip message otherwise)
#   make run        - build the ROM and open it in Emulicious (NTSC;
#                     `make run TV=pal` for PAL, `EMU=mesen` for Mesen 2)
#   make timing     - frame timing of the debug ROM in Mesen 2 (TV=pal,
#                     STAGE=n, BALLS=n owned balls; design.md section 4)
#   make shots      - screenshots of the debug ROM in Mesen 2 (same options)
#   DEBUG=1         - with sms/run: the debug ROM (DEBUG page: profiler,
#                     auto-buy, cheats, save tests) in build/sms-debug
#   make clean
#
# Machine-specific settings (e.g. EMULICIOUS path) go in local.mk (git-ignored).

-include local.mk

# Native Windows gcc needs TMP; it can arrive empty (e.g. Git Bash -> MSYS2
# make), and gcc then tries C:\Windows. Fall back to a folder under build/.
ifeq ($(strip $(TMP)),)
export TMP  := $(CURDIR)/build/tmp
export TEMP := $(TMP)
$(shell mkdir -p build/tmp)
endif

# ---- tools -------------------------------------------------------------
CC_PC      ?= gcc
SDCC       ?= sdcc
UCSIM      ?= ucsim_z80
EMULICIOUS ?= C:/Tools/Emulicious/Emulicious.exe
MESEN ?= C:/Tools/Mesen_2.2.1_Windows/Mesen.exe
# Emulator for `make run`: emulicious (the reference) or mesen (Mesen 2, a
# second opinion: randomised power-on RAM, uninitialised-read warnings).
EMU ?= emulicious
# TV system for `make run`: ntsc (the reference) or pal. Set explicitly on
# every launch, since both emulators remember the last setting.
TV ?= ntsc

DEVKITSMS  := third_party/devkitSMS
SMSLIB_INC := $(DEVKITSMS)/SMSlib/src
PEEP_RULES := $(DEVKITSMS)/SMSlib/src/peep-rules.txt
CRT0_SMS   := $(DEVKITSMS)/crt0/crt0_sms.rel
MAKESMS    := $(DEVKITSMS)/tools/makesms/Windows/makesms.exe

# ---- sources -----------------------------------------------------------
CORE_SRC   := $(wildcard src/core/*.c)
TEST_SRC   := tests/test_main.c tests/testfw.c tests/test_core.c tests/test_bignum.c tests/test_sim.c tests/test_economy.c tests/test_prestige.c tests/test_save.c
# PC-only tests (need 64/128-bit reference maths)
PC_TEST_SRC := $(wildcard tests/pc/*.c)
INC        := -Isrc/core -Itests

BUILD      := build

# ---- flags -------------------------------------------------------------
PC_WARN    := -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion \
              -Wdouble-promotion -Werror
PC_CFLAGS  := -std=c11 -O2 -g $(PC_WARN) $(INC) -DBB_PC_TESTS
# Core on PC: forbid floating point at the codegen level.
PC_CORE_CFLAGS := $(PC_CFLAGS) -mgeneral-regs-only

Z80_CFLAGS := -mz80 --std-c11 $(INC)
# --nmos-z80: the SMS has an NMOS Z80, whose `ld a,i` can report interrupts
# off when an interrupt lands on it; __critical then never re-enables them
# and the game freezes in SMS_waitForVBlank (seen in Phase 9, sound_play).
# Defines that SMSlib and our SMS code must share, since they change what
# SMSlib.h declares. VDPTYPE_DETECTION: SMS_init measures NTSC/PAL
# (SMS_VDPType).
SMS_DEFS := -DVDPTYPE_DETECTION
SMS_CFLAGS := $(Z80_CFLAGS) -I$(SMSLIB_INC) -Isrc/sms --peep-file $(PEEP_RULES) --nmos-z80 $(SMS_DEFS)

# DEBUG=1 builds the debug ROM (BB_DEBUG: the DEBUG page, profiler, auto-buy,
# cheats) apart from the release ROM, so switching never mixes objects and
# each keeps its own save. SMSlib is the same for both.
ifeq ($(DEBUG),1)
SMS_CFLAGS += -DBB_DEBUG
SMS_DIR := $(BUILD)/sms-debug
else
SMS_DIR := $(BUILD)/sms
endif

# A recipe that fails (e.g. check-map) must not leave its target behind,
# or the next make treats the broken file as up to date.
.DELETE_ON_ERROR:

# $(call write_if_changed,file,text): rewrites file only when its text
# differs, so its date marks the last real change (flag stamps, the level
# list). Make's own $(file) functions, no shell tools: MSYS2 has no cmp
# unless diffutils is installed. Not run for `make clean`.
neq = $(subst x$(1),,x$(2))$(subst x$(2),,x$(1))
write_if_changed = $(if $(call neq,$(file <$(1)),$(2)),$(shell mkdir -p $(dir $(1)))$(file >$(1),$(2)))
ifeq ($(MAKECMDGOALS),clean)
write_if_changed :=
endif

.PHONY: shots all test lint pc-test z80-test z80-bench pc-sim pc-calib pc-bot pc-levels stage-table levels sms spark run timing clean
all: test pc-sim $(BUILD)/pc/bustinballs-bot.exe sms

test: lint pc-test z80-test

# ---- lint: portability rules for src/core ------------------------------
# Strips comments with the preprocessor, then rejects plain int/long/short,
# floating point and heap allocation.
lint:
	@fail=0; for f in src/core/*.c src/core/*.h; do \
	  hits=$$($(CC_PC) -fpreprocessed -dD -E -P "$$f" 2>/dev/null \
	    | grep -nE '(^|[^A-Za-z0-9_])(int|long|short|float|double|malloc|calloc|realloc|free)([^A-Za-z0-9_]|$$)' ); \
	  if [ -n "$$hits" ]; then echo "lint: $$f"; echo "$$hits"; fail=1; fi; \
	done; \
	if [ $$fail -ne 0 ]; then echo "lint: FAILED (see docs/design.md section 4)"; exit 1; fi; \
	echo "lint: OK"
	@CC=$(CC_PC) sh tools/check-banked.sh $(SMS_BANKED_HDR)
	@sh tools/check-spark-banks.sh 0 $(SMS_BANK1_SRC) 1 $(SMS_BANK2_SRC) 2 $(SMS_BANK3_SRC)
	@if command -v node >/dev/null 2>&1; then \
	  node tools/convert_spark_tiles.mjs --check && node tools/convert_spark_title.mjs --check; \
	else echo "lint: convert_spark_tiles/title --check skipped (no node on PATH)"; fi

# ---- PC ----------------------------------------------------------------
PC_CORE_OBJ := $(CORE_SRC:src/core/%.c=$(BUILD)/pc/core/%.o)
# The tests (PC and Z80) link fixed fixture levels (tests/levels/, compiled
# like the real ones) instead of levels/: goldens stay the same on both CPUs
# and don't change when levels are added or edited, and the unbanked 64KB
# Z80 test programs don't grow with content. levelc checks the real levels
# at build time and the bot (pc-bot) plays them.
TEST_LEVEL_TXT    := $(sort $(wildcard tests/levels/*.txt))
LEVEL_FIXTURE     := $(BUILD)/levels/level_fixture.c
LEVEL_FIXTURE_BAL := $(BUILD)/levels/level_fixture_balance.c
PC_TEST_LEVEL_OBJ := $(filter-out %/level_data.o %/level_balance.o,$(PC_CORE_OBJ)) $(BUILD)/pc/level_fixture.o
PC_TEST_CORE_OBJ  := $(PC_TEST_LEVEL_OBJ) $(BUILD)/pc/level_fixture_balance.o

$(BUILD)/pc/core/%.o: src/core/%.c src/core/*.h
	@mkdir -p $(@D)
	$(CC_PC) $(PC_CORE_CFLAGS) -c $< -o $@

$(BUILD)/pc/%.o: %.c src/core/*.h tests/*.h
	@mkdir -p $(@D)
	$(CC_PC) $(PC_CFLAGS) -c $< -o $@

$(BUILD)/pc/test_core.exe: $(PC_TEST_CORE_OBJ) $(TEST_SRC:%.c=$(BUILD)/pc/%.o) $(PC_TEST_SRC:%.c=$(BUILD)/pc/%.o) $(BUILD)/pc/tests/support_pc.o
	$(CC_PC) $^ -o $@

$(BUILD)/pc/bustinballs-sim.exe: $(PC_CORE_OBJ) $(BUILD)/pc/src/pc/sim_main.o
	$(CC_PC) $^ -o $@

pc-test: $(BUILD)/pc/test_core.exe
	@echo "== core tests (PC/gcc)"
	@$<

pc-sim: $(BUILD)/pc/bustinballs-sim.exe

# Economy balancing: the greedy bot plays whole runs (see src/pc/bot_main.c)
$(BUILD)/pc/bustinballs-bot.exe: $(PC_CORE_OBJ) $(BUILD)/pc/src/pc/bot_main.o
	$(CC_PC) $^ -o $@

pc-bot: $(BUILD)/pc/bustinballs-bot.exe
	@$<

# Level balance: every stage layout's pay and clear times (src/pc/levels_main.c)
# and the per-level HP/pay scales it writes into src/core/level_balance.c
# (checked in; regenerated whenever the levels or the core change). The tool
# measures unscaled levels, so it links its own level_balance stub.
$(BUILD)/pc/bustinballs-levels.exe: $(filter-out %/level_balance.o,$(PC_CORE_OBJ)) $(BUILD)/pc/src/pc/levels_main.o
	$(CC_PC) $^ -o $@ -lm

pc-levels: $(BUILD)/pc/bustinballs-levels.exe
	@$<

src/core/level_balance.c: $(BUILD)/pc/bustinballs-levels.exe
	$< -q -o $@

# The same for the test fixture levels.
$(BUILD)/pc/levels-fixture.exe: $(PC_TEST_LEVEL_OBJ) $(BUILD)/pc/src/pc/levels_main.o
	$(CC_PC) $^ -o $@ -lm

$(LEVEL_FIXTURE_BAL): $(BUILD)/pc/levels-fixture.exe
	@mkdir -p $(@D)
	$< -q -o $@

$(BUILD)/pc/level_fixture_balance.o: $(LEVEL_FIXTURE_BAL) src/core/*.h
	$(CC_PC) $(PC_CORE_CFLAGS) -c $< -o $@

# Regenerates src/core/stage_table.c from econ_stage_slow (stage_table.h).
# Run after changing the stage HP/reward/PP tuning in economy.h/.c; the tests
# fail until then. The generator doesn't link the old table (it has its own
# stub), so a table whose shape changed can still be regenerated; it writes
# a temporary file and renames it only when complete.
$(BUILD)/pc/gen_stage_table.exe: $(filter-out %/stage_table.o,$(PC_CORE_OBJ)) $(BUILD)/pc/tools/gen_stage_table.o
	$(CC_PC) $^ -o $@

# Levels: tools/levelc compiles the levels/ .txt files into
# src/core/level_data.c (checked in) whenever a level is added, removed,
# renamed or changed. $(LEVEL_LIST) holds the file list and is rewritten only
# when the list changes, so a deleted level also triggers a rebuild.
LEVEL_TXT  := $(sort $(wildcard levels/*.txt))
LEVEL_LIST := $(BUILD)/levels.list
LEVELC_DEP := tools/levelc.c src/core/config.h src/core/field.h src/core/level_data.h src/core/bb_types.h
$(call write_if_changed,$(LEVEL_LIST),$(LEVEL_TXT))

$(BUILD)/pc/levelc.exe: $(LEVELC_DEP)
	@mkdir -p $(@D)
	$(CC_PC) $(PC_CFLAGS) $< -o $@

src/core/level_data.c: $(LEVEL_TXT) $(LEVEL_LIST) $(LEVELC_DEP) | $(BUILD)/pc/levelc.exe
	$(BUILD)/pc/levelc.exe $@ $(LEVEL_TXT)

$(LEVEL_FIXTURE): $(TEST_LEVEL_TXT) $(LEVELC_DEP) | $(BUILD)/pc/levelc.exe
	@mkdir -p $(@D)
	$(BUILD)/pc/levelc.exe $@ $(TEST_LEVEL_TXT)

$(BUILD)/pc/level_fixture.o: $(LEVEL_FIXTURE) src/core/*.h
	$(CC_PC) $(PC_CORE_CFLAGS) -c $< -o $@

levels: src/core/level_data.c

# Loading-screen image: tools/imgc converts assets/title.png into
# src/sms/title_image.c/.h (checked in) whenever the PNG or the tool changes.
# Tiles 268..447 (gfx.h TILE_TITLE_BASE/END): 180 at most.
IMGC := $(BUILD)/pc/imgc.exe
$(IMGC): tools/imgc.c third_party/stb/stb_image.h
	@mkdir -p $(@D)
	$(CC_PC) $(PC_CFLAGS) -Ithird_party/stb $< -o $@

# Game tiles: tools/tilec draws the brick, ball and icon tiles into
# src/sms/tile_data.c (checked in, bank 3) whenever the tool or the VRAM
# layout changes. It rewrites the file only when the tiles change; the stamp
# records the run.
TILEC := $(BUILD)/pc/tilec.exe
TILEC_STAMP := $(BUILD)/tile_data.stamp
$(TILEC): tools/tilec.c src/sms/gfx.h src/core/*.h $(BUILD)/pc/core/field.o
	@mkdir -p $(@D)
	$(CC_PC) $(PC_CFLAGS) -Isrc/sms tools/tilec.c $(BUILD)/pc/core/field.o -o $@
$(TILEC_STAMP): $(TILEC)
	$(TILEC) src/sms/tile_data.c
	@touch $@
src/sms/tile_data.c: $(TILEC_STAMP) ;

# One run writes both files, and leaves the header alone (date included) when
# only the picture changed, not its size; the stamp records the run.
TITLE_STAMP := $(BUILD)/title_image.stamp
$(TITLE_STAMP): assets/title.png tools/imgc.c | $(IMGC)
	$(IMGC) $< src/sms/title_image.c title_image 268 180
	@touch $@
src/sms/title_image.c src/sms/title_image.h: $(TITLE_STAMP) ;

stage-table: $(BUILD)/pc/gen_stage_table.exe
	$< src/core/stage_table.c.tmp && mv src/core/stage_table.c.tmp src/core/stage_table.c

# Calibration build: same core, but room to simulate every owned ball for real.
CALIB_CORE_OBJ := $(CORE_SRC:src/core/%.c=$(BUILD)/pc-calib/core/%.o)

$(BUILD)/pc-calib/core/%.o: src/core/%.c src/core/*.h
	@mkdir -p $(@D)
	$(CC_PC) $(PC_CORE_CFLAGS) -DMAX_BALLS=255u -c $< -o $@

$(BUILD)/pc-calib/calib_main.o: src/pc/calib_main.c src/core/*.h
	@mkdir -p $(@D)
	$(CC_PC) $(PC_CFLAGS) -DMAX_BALLS=255u -c $< -o $@

$(BUILD)/pc-calib/bustinballs-calib.exe: $(CALIB_CORE_OBJ) $(BUILD)/pc-calib/calib_main.o
	$(CC_PC) $^ -o $@

pc-calib: $(BUILD)/pc-calib/bustinballs-calib.exe
	@$<

# ---- Z80 tests under ucsim ---------------------------------------------
# Two programs (test_main.c TEST_PART): all the tests and the core no longer
# fit one 64KB program. Each part links the whole core.
Z80T_COMMON := $(patsubst %.c,$(BUILD)/z80test/%.rel,$(filter-out src/core/level_data.c src/core/level_balance.c,$(CORE_SRC)) tests/testfw.c tests/support_z80.c) \
               $(BUILD)/z80test/level_fixture.rel $(BUILD)/z80test/level_fixture_balance.rel

$(BUILD)/z80test/level_fixture.rel: $(LEVEL_FIXTURE) src/core/*.h
	$(SDCC) $(Z80_CFLAGS) -c $< -o $@
$(BUILD)/z80test/level_fixture_balance.rel: $(LEVEL_FIXTURE_BAL) src/core/*.h
	$(SDCC) $(Z80_CFLAGS) -c $< -o $@
Z80T_PART1  := $(patsubst %.c,$(BUILD)/z80test/%.rel,tests/test_core.c tests/test_bignum.c tests/test_sim.c)
Z80T_PART2  := $(patsubst %.c,$(BUILD)/z80test/%.rel,tests/test_economy.c tests/test_prestige.c tests/test_save.c)

$(BUILD)/z80test/%.rel: %.c src/core/*.h tests/*.h
	@mkdir -p $(@D)
	$(SDCC) $(Z80_CFLAGS) -c $< -o $@

$(BUILD)/z80test/tests/test_main_p%.rel: tests/test_main.c src/core/*.h tests/*.h
	@mkdir -p $(@D)
	$(SDCC) $(Z80_CFLAGS) -DTEST_PART=$* -c $< -o $@

# Data at 0xC000 leaves 0x0200-0xBFFF for code (each part uses about 41KB);
# the tests' data (about 8KB, shared scratch state in tests.h) and the stack
# fit above. The linker does
# NOT complain if code runs into data - the program just hangs - so
# check-map fails the build if the code ends past the data start or the
# data past 0xF000.
$(BUILD)/z80test/test_part1.ihx: $(BUILD)/z80test/tests/test_main_p1.rel $(Z80T_PART1) $(Z80T_COMMON)
	$(SDCC) -mz80 --data-loc 0xC000 $^ -o $@
	@sh tools/check-map.sh $(BUILD)/z80test/test_part1.map

$(BUILD)/z80test/test_part2.ihx: $(BUILD)/z80test/tests/test_main_p2.rel $(Z80T_PART2) $(Z80T_COMMON)
	$(SDCC) -mz80 --data-loc 0xC000 $^ -o $@
	@sh tools/check-map.sh $(BUILD)/z80test/test_part2.map

# Both parts again with SDCC's builds of the C references (-DBB_C_REF) for
# the core's Z80 assembly (world.c step_ball, bignum.c's division loops), so
# the C versions are compiled and checked by SDCC too (design.md section 4
# "Frame timing").
Z80T_ASM    := world bignum
Z80T_CREF   := $(patsubst %,$(BUILD)/z80test/cref/%.rel,$(Z80T_ASM))
Z80T_COMMON_CREF := $(filter-out $(patsubst %,$(BUILD)/z80test/src/core/%.rel,$(Z80T_ASM)),$(Z80T_COMMON)) $(Z80T_CREF)

$(BUILD)/z80test/cref/%.rel: src/core/%.c src/core/*.h
	@mkdir -p $(@D)
	$(SDCC) $(Z80_CFLAGS) -DBB_C_REF -c $< -o $@

$(BUILD)/z80test/test_part1c.ihx: $(BUILD)/z80test/tests/test_main_p1.rel $(Z80T_PART1) $(Z80T_COMMON_CREF)
	$(SDCC) -mz80 --data-loc 0xC000 $^ -o $@
	@sh tools/check-map.sh $(BUILD)/z80test/test_part1c.map

$(BUILD)/z80test/test_part2c.ihx: $(BUILD)/z80test/tests/test_main_p2.rel $(Z80T_PART2) $(Z80T_COMMON_CREF)
	$(SDCC) -mz80 --data-loc 0xC000 $^ -o $@
	@sh tools/check-map.sh $(BUILD)/z80test/test_part2c.map

z80-test: $(foreach p,1 2 1c 2c,$(BUILD)/z80test/test_part$(p).ihx)
	@echo "== core tests (Z80/sdcc under ucsim): parts 1 and 2, then again with the C references (BB_C_REF)"
	@ok=0; for p in 1 2 1c 2c; do \
	  $(UCSIM) -q -I 'if=outputs[0xff]' -G $(BUILD)/z80test/test_part$$p.ihx < /dev/null 2>&1 | tr -d '\r' \
	    | grep -vE '^(uCsim|This is free software|under certain conditions)' > $(BUILD)/z80test/out$$p.txt; \
	  cat $(BUILD)/z80test/out$$p.txt; \
	  grep -q '^RESULT: OK' $(BUILD)/z80test/out$$p.txt || ok=1; \
	done; exit $$ok

# Cycle counts of core operations on the Z80 (slow: builds one binary per op)
z80-bench:
	@sh tools/z80bench.sh

# ---- SMSlib, built from source with *our* SDCC -------------------------
# The prebuilt SMSlib.lib in devkitSMS isn't tagged sdcccall(1), so linking it
# with SDCC 4.5 objects warns and the linker exits non-zero. Building it here
# keeps the calling convention consistent. Mirrors SMSlib/src/Makefile (SMS libs).
SMSLIB_SRC := $(addprefix $(SMSLIB_INC)/, \
  SMSlib.c SMSlib_autotext.c SMSlib_spriteClip.c SMSlib_paletteZero.c SMSlib_paletteAdv.c \
  SMSlib_aPLib.c SMSlib_deprecated.c SMSlib_load1bppTiles.c SMSlib_load2bppTiles.c \
  SMSlib_loadTileMapArea.c SMSlib_loadTileMapColumn.c SMSlib_paddle.c SMSlib_paletteAdd.c \
  SMSlib_paletteSub.c SMSlib_STC0comp.c SMSlib_STC4comp.c SMSlib_PSGaiden.c SMSlib_spriteAdv.c \
  SMSlib_sprite.c SMSlib_STMcomp.c SMSlib_textrenderer.c SMSlib_twosprites.c \
  SMSlib_threesprites.c SMSlib_foursprites.c SMSlib_metasprite.c SMSlib_UNSAFE.c \
  SMSlib_UNSAFE_SAT.c SMSlib_UNSAFE_memcpy.c SMSlib_UNSAFE_aPLib.c SMSlib_VRAMmemcpy_brief.c \
  SMSlib_VRAMmemcpy.c SMSlib_VRAMmemset.c SMSlib_zx7.c SMSlib_zx7_VRAM.c SMSlib_string.c \
  SMSlib_getTile.c SMSlib_readVRAM.c SMSlib_debug.c)
SMSLIB_OBJ := $(SMSLIB_SRC:$(SMSLIB_INC)/%.c=$(BUILD)/smslib/%.rel)
SMSLIB_LIB := $(BUILD)/smslib/SMSlib.lib

SMSLIB_PEEP := --peep-file $(PEEP_RULES)
# upstream compiles these without the peephole rules
$(BUILD)/smslib/SMSlib_zx7.rel $(BUILD)/smslib/SMSlib_aPLib.rel $(BUILD)/smslib/SMSlib_paddle.rel: SMSLIB_PEEP :=

SMSLIB_FLAGS := -mz80 --max-allocs-per-node 100000 $(SMS_DEFS)

# Flag stamps: each holds the flags its objects were last compiled with and
# is rewritten (newer) only when they change, so a flag change rebuilds them.
SMSLIB_STAMP := $(BUILD)/smslib/flags
SMS_STAMP := $(SMS_DIR)/flags
$(call write_if_changed,$(SMSLIB_STAMP),$(SMSLIB_FLAGS))
$(call write_if_changed,$(SMS_STAMP),$(SMS_CFLAGS))

$(BUILD)/smslib/%.rel: $(SMSLIB_INC)/%.c $(SMSLIB_INC)/SMSlib.h $(SMSLIB_STAMP)
	@mkdir -p $(@D)
	$(SDCC) $(SMSLIB_FLAGS) $(SMSLIB_PEEP) -c -o $@ $<

$(SMSLIB_LIB): $(SMSLIB_OBJ)
	rm -f $@
	sdar r $@ $^

# ---- SMS ROM -----------------------------------------------------------
# Banked code (design.md section 7 "ROM layout"): only bank 0 (0x0000-0x3FFF)
# is always mapped; these modules live in code banks paged into slot 1
# (0x4000-0x7FFF) by SDCC's __banked call trampolines. Hot per-frame code
# stays in bank 0. Their public functions are marked BB_BANKED (bb_types.h).
SMS_BANK1_SRC := src/core/bignum.c src/core/economy.c src/core/field_build.c src/core/levels.c src/core/autoplay.c src/core/seek.c
SMS_BANK2_SRC := src/core/prestige.c src/sms/flash.c src/sms/menu.c src/sms/tiles.c src/core/save.c src/sms/savegame.c
SMS_BANK3_SRC := src/core/world_setup.c src/sms/tile_data.c src/core/level_data.c src/core/level_balance.c src/core/stage_table.c src/sms/title.c src/sms/title_image.c
SMS_BANKED_HDR := $(SMS_BANK1_SRC:.c=.h) $(SMS_BANK2_SRC:.c=.h) $(SMS_BANK3_SRC:.c=.h)
# only the debug ROM's auto-buy uses the bot
SMS_DEBUG_ONLY := src/core/autoplay.c

sms_obj = $(patsubst %.c,$(SMS_DIR)/%.rel,$(1))
SMS_FIXED_OBJ := $(call sms_obj,$(filter-out $(SMS_BANK1_SRC) $(SMS_BANK2_SRC) $(SMS_BANK3_SRC),$(CORE_SRC) $(wildcard src/sms/*.c)))
SMS_BANK1_OBJ := $(call sms_obj,$(if $(filter 1,$(DEBUG)),$(SMS_BANK1_SRC),$(filter-out $(SMS_DEBUG_ONLY),$(SMS_BANK1_SRC))))
SMS_BANK2_OBJ := $(call sms_obj,$(SMS_BANK2_SRC))
SMS_BANK3_OBJ := $(call sms_obj,$(SMS_BANK3_SRC))
$(SMS_BANK1_OBJ): SMS_SEG := --codeseg BANK1
$(SMS_BANK2_OBJ): SMS_SEG := --codeseg BANK2
$(SMS_BANK3_OBJ): SMS_SEG := --codeseg BANK3

$(SMS_DIR)/%.rel: %.c src/core/*.h src/sms/*.h $(SMS_STAMP)
	@mkdir -p $(@D)
	$(SDCC) $(SMS_CFLAGS) -DBB_SMS_BANKED $(SMS_SEG) -c $< -o $@

# crt0 first, banked modules last in ascending bank order (devkitSMS README)
$(SMS_DIR)/bustinballs.ihx: $(SMS_FIXED_OBJ) $(SMS_BANK1_OBJ) $(SMS_BANK2_OBJ) $(SMS_BANK3_OBJ) $(SMSLIB_LIB)
	$(SDCC) -mz80 --no-std-crt0 --data-loc 0xC000 -Wl-b_BANK1=0x14000 -Wl-b_BANK2=0x24000 -Wl-b_BANK3=0x34000 -o $@ \
	  $(CRT0_SMS) $(SMS_FIXED_OBJ) $(SMSLIB_LIB) $(SMS_BANK1_OBJ) $(SMS_BANK2_OBJ) $(SMS_BANK3_OBJ)
	@sh tools/check-map.sh $(SMS_DIR)/bustinballs.map banked

$(SMS_DIR)/bustinballs.sms: $(SMS_DIR)/bustinballs.ihx
	$(MAKESMS) $< $@

sms: $(SMS_DIR)/bustinballs.sms

# Spark build (src/spark/Makefile). Needs the franklyn-spark repo as a sibling
# checkout (ROOT there, overridable); skips with a message when it is absent,
# so the other targets work everywhere. The pragmas it exercises are also
# covered by `make lint` (tools/check-spark-banks.sh).
spark:
	@if [ -f ../franklyn-spark/spark-sdk/templates/spark-sdcc.mk ]; then \
	  $(MAKE) -C src/spark; \
	else \
	  echo "spark: skipping - no Spark SDK at ../franklyn-spark (sibling checkout required, see src/spark/README.md)"; \
	fi

run: sms
	@case "$(TV)" in ntsc|pal) ;; *) echo "TV must be ntsc or pal" >&2; exit 1;; esac
	@case "$(EMU)" in emulicious|mesen) ;; *) echo "EMU must be emulicious or mesen" >&2; exit 1;; esac
ifeq ($(EMU),mesen)
	"$(MESEN)" --sms.region=$(if $(filter pal,$(TV)),Pal,Ntsc) "$(abspath $(SMS_DIR)/bustinballs.sms)" &
else
	"$(EMULICIOUS)" -set SMSPAL=$(if $(filter pal,$(TV)),true,false) "$(abspath $(SMS_DIR)/bustinballs.sms)" &
endif

# Frame timing in Mesen 2 (design.md section 4 "Frame timing"): the debug
# ROM from a new game, skipped to STAGE (default 90) with BALLS owned balls
# (default 255), TV=ntsc|pal. Prints a report every 30 s of play; takes
# about two minutes.
STAGE ?= 90
BALLS ?= 255
timing:
	$(MAKE) --no-print-directory sms DEBUG=1
	@sh tools/mesen/timing.sh "$(MESEN)" "$(abspath $(BUILD)/sms-debug/bustinballs.sms)" 	  $(BUILD)/sms-debug/bustinballs.map $(TV) $(STAGE) $(BALLS)

# Screenshots of the debug ROM in Mesen, headless (STAGE, BALLS, TV as for
# timing): build/shots/*.png at 1x and 3x. For promo art and docs.
SHOTS_DIR ?= $(BUILD)/shots
shots:
	$(MAKE) --no-print-directory sms DEBUG=1
	@mkdir -p $(SHOTS_DIR)
	@sh tools/mesen/timing.sh "$(MESEN)" "$(abspath $(BUILD)/sms-debug/bustinballs.sms)" 	  $(BUILD)/sms-debug/bustinballs.map $(TV) $(STAGE) $(BALLS) screenshots > $(SHOTS_DIR)/shots.txt
	@python3 tools/mesen/shots2png.py $(SHOTS_DIR)/shots.txt $(SHOTS_DIR) 3

# Keeps the *.sav files: Emulicious stores the game's save next to the ROM.
clean:
	-/usr/bin/find $(BUILD) -type f ! -name '*.sav' -delete 2>/dev/null
	-/usr/bin/find $(BUILD) -depth -type d -empty -delete 2>/dev/null
