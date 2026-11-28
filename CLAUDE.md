# CLAUDE.md

Incremental brick-breaker for Sega Master System (later Amiga). Read `docs/design.md` (decisions/open questions) and `docs/phases.md` (roadmap) before design work. Keep both up to date when decisions change.

## Build & test
- `make -j8 test` must pass before calling work done: it runs lint, gcc tests and the same tests on emulated Z80 (ucsim_z80).
- `make -j8 sms` builds `build/sms/bustinballs.sms`. `make run` opens it in Emulicious (path in `local.mk`), NTSC by default, `TV=pal` for PAL. `DEBUG=1` builds/runs the debug ROM (DEBUG page; `BB_DEBUG`) in `build/sms-debug/`; debug-only SMS code goes under `#ifdef BB_DEBUG`.
- Tools: MSYS2 make/gcc (`C:\msys64`), SDCC 4.6.0 (`C:\Program Files\SDCC\bin`). When calling MSYS2 make from Git Bash, `TMP` can arrive empty; the Makefile falls back to `build/tmp`.
- The Makefile runs in the user's MSYS2 shell, which lacks some tools Git Bash has (no `cmp`/`diff`). Use make functions (`write_if_changed`) or tools in `C:\msys64\usr\bin`, and test builds from PowerShell. A no-op `make sms` must compile nothing.
- `make clean` keeps `build/**/*.sav` (Emulicious saves next to the ROM).
- If gcc exits 1 with no message, check PATH: `C:\msys64\ucrt64\bin` must come before SDCC's bin (DLL clash).

## Core rules (src/core)
- Fixed-width types only (`uint8_t`, `int16_t`, ...). Never plain `int`/`long`/`short`: SDCC int is 16-bit, gcc's is 32-bit.
- No floating point (PC build uses `-mgeneral-regs-only`), no heap, fixed-size arrays.
- Cast narrow arithmetic back explicitly: `(uint16_t)(x << 7)`. gcc promotes to int first.
- Deterministic: the seeded RNG in `rng.c`. Golden values in `tests/test_*.c` (run by `tests/test_main.c`) are the cross-platform contract. Add golden tests for new simulation code.
- Prefer 8/16-bit maths in hot paths; 32-bit is expensive on Z80 (32-bit multiply ~4k T-states, divide ~8k; measured costs in design.md §4, re-measure with `make z80-bench`). No 32-bit division in core.
- Big numbers (`bignum.h`) are for the economy only — never per hit or per ball. Format on change only, and cache the string.
- Every new piece of simulation code gets a PC-vs-Z80 cross-check test (seeded run → checksum). One already caught an SDCC miscompile (`docs/sdcc-bugs/`). Avoid `uint32_t x <<= 8` on stack variables.
- SDCC is 4.6.0 #16555 (stable). Known miscompiles are in `docs/sdcc-bugs/README.md`; the `uint32 <<= 8` one is still present in 4.6.0. SMS-side code isn't covered by the cross-check, so when SMS output looks wrong, inspect the generated asm (`sdcc -S`) early.
- No platform headers in core. Platform code goes in `src/sms/` and `src/pc/`. Exception: Z80 assembly that replaces a core hot path stays in core next to its C reference (`step_ball_z80` in world.c, bignum.c's division and digit loops, under `__SDCC_z80`), so the Z80 tests run it.

## SMS notes
- SMSlib is compiled from the submodule's source into `build/smslib` (the prebuilt .lib's calling convention doesn't match SDCC 4.5). Don't modify files inside `third_party/devkitSMS`.
- NTSC is the reference platform: frame budget 16.67 ms (about 59,700 T). Real-ball pool is 12 (`MAX_BALLS`).
- Hand-written Z80 assembly: `step_ball` (world.c `step_ball_z80`, user decision in Phase 10) bignum.c's `div_loop`, `divmod16`, `digits5` (HUD formatting), and tballs.c's tile balls (SMS-side, no C reference: display only). Rules for any more: only where `make timing` shows the need; keep the C version as the reference under `-DBB_C_REF` (`make z80-test` runs both parts again with it, so the goldens check both); hard cases may call back into C. The SMSlib interrupt handler doesn't touch the alternate registers, so asm may use `exx`. The real-ball pool stays at 12 (user: no fewer).
- Keep `--nmos-z80` in `SMS_CFLAGS`: without it `__critical` can leave interrupts off for good (NMOS `ld a,i` bug) and the game freezes waiting for VBlank. But don't use `__critical` at all: with `--nmos-z80`, SDCC 4.6.0 miscompiles parameters used inside it (`docs/sdcc-bugs/` #3, the Phase 9-10 sound bug).
- `make timing` (TV=pal, STAGE=n, BALLS=n) measures the debug ROM's frame timing in Mesen headless (design.md §4 "Frame timing"); use it before and after performance work. The debug ROM marks main-loop sections in `prof_mark` (game.h `MK_*`).
- `make shots` (STAGE=n, BALLS=n, TV=pal) captures screenshots of the debug ROM in Mesen headless into `build/shots/` (1x and 3x PNGs; `tools/mesen/screenshots.lua`): it unlocks every ball type and buys the ball cap up first, so the HUD reads true.
- `make run EMU=mesen` (Mesen 2) randomises power-on RAM and warns on uninitialised reads; its `--testRunner` runs Lua scripts headless (`emu.read`, memory/exec callbacks; registers as `cpu.ixh`/`cpu.ixl`). `emu.exit` doesn't end the process, so wrap runs in `timeout`.
- ROM banking (design.md §7 "ROM layout"): only bank 0 (16KB) is always mapped. Modules listed in the Makefile's `SMS_BANK*_SRC` are banked; their public functions need `BB_BANKED` in header and definition (lint checks headers). Keep per-frame code in bank 0 (about 3.7KB free since the Phase 10 `world_setup.c` split); put new rarely-run code in a bank. `check-map.sh banked` guards the limits.
