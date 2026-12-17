# Spark port — handover

State of the Bustin' Balls → Spark port, written so another session can
continue without the conversation. Read this, then `README.md` (build and
layout), `docs/design.md` §8 ("Spark port") and `docs/phases.md` Phase 11.

## Status (as of 2026-12-16)

| Step | State |
|---|---|
| 1. Core on Spark (headless, goldens) | **done**, merged to `main` |
| 2. Field and balls playable | **done**, merged to `main` |
| 3. HUD, run shop, pause menu | **done**, merged to `main` (PR #3), review fixes included |
| 4. Saves (single slot, survives restart) | **done**, merged to `main` (PR #4), review fixes included |
| 5. Sound effects via `spark/music.h` | **done**, merged to `main` (PR #5) |
| 6. Title and polish, real-ball pool by measurement | **done**, on `spark/step6-title` |

Post-v1 ROADMAP items 1-5 are also done: palettes, gradient backdrop,
full-cell balls, screen shake and spare-button shortcuts.

The Spark port is feature-complete for v1 (steps 1-6). In the committed
phase plan, what remains is the later Amiga 1200 phase (see
`docs/phases.md`); optional post-v1 Spark improvements are in `ROADMAP.md`.

Nothing in `src/sms/` or `src/core/` was rewritten for Spark: the core is
shared, and the Spark front-end is a new `src/spark/` beside the SMS one.
`make -j8 test` (lint, PC and Z80 core tests) and `make -j8 sms` must stay
green: they are the SMS/PC regression contract.

## Where things live

- Game repo: `C:\Programming\bustin-balls` (this repo).
- Spark SDK: `C:\Programming\franklyn-spark` (sibling checkout, required
  for the Spark build; `spark-sdk/` inside it).
- Port brief (origin): `franklyn-spark/spark-project-management/planning/BUSTIN_BALLS_PORT.md`.
  Its intro still says nothing has been built; this file supersedes that.
- Spark C rules: `franklyn-spark/spark-sdk/docs/SPARK_C_GUIDE.md`.
- Hardware authority: `franklyn-spark/spark-docs/authority/validated/SYSTEM/`.

## Build, run, verify

All from an MSYS2 shell with `make` and SDCC 4.6.0 on PATH
(`C:\msys64\ucrt64\bin` before SDCC's bin):

```sh
make spark                     # from the repo root: builds src/spark/dist/bustin-balls-spark.spk
make -C src/spark              # same build directly (ROOT=... to override the SDK path)
make -j8 test                  # the game's own suite: lint, PC, Z80 (must stay green)
make -j8 sms                   # the Master System ROM (must stay unchanged)
```

Running and inspecting on Spark (needs dotnet):

```sh
# Headless acceptance check: boots the .spk with garbage-filled RAM, scripts
# pad input (menu, buy/sell, pages, options), writes through a temporary
# file-backed save root, checks timed autosave, RESET GAME, prestige
# between-runs restore and injected read/write failures, and asserts the
# published globals.
dotnet run --project src/spark/tools/headless-check

# Interactive (CLI with an ASCII frame preview; GUI without --cli)
cd /c/Programming/franklyn-spark
dotnet run --project spark-emulator/Spark.Sre -- --cli \
  --external /c/Programming/bustin-balls/src/spark/dist/bustin-balls-spark.spk --autostart external

# Debug dump (VRAM/tilemap/banks/pacing/debugger) without a window
dotnet run --project spark-emulator/Spark.Sre -- \
  --external .../bustin-balls-spark.spk --autostart external \
  --diagnostics-out out.txt --diagnostics-frames 200

# Real-ball pool benchmark (step 6): boots a crafted save owning N balls
# of one type (3=seeking, 4=split) and reports per-frame CPU %, ticks
# advanced and VBlank work-end over the measured frames.
dotnet run --project src/spark/tools/pool-bench -- [owned] [type] [frames] [warmup]
```

The build writes `dist/bustin-balls-spark.noi` beside the `.spk`: the
global symbols the debugger reads (`g_bb_*` are the published check
values). Spark.Sre's Debug page has a full cartridge debugger (breakpoints
per bank, watchpoints, stepping, disassembly with C source lines).

## Architecture in one screen

`src/spark/src/`

| File | Role | Bank |
|---|---|---|
| `c/main.c` | game state (`w`, `run`, `meta`), main loop, `simulate` | fixed |
| `c/bootchecks.c/.h` | step-1 boot self-checks, moved out of `main.c` | bank 2 |
| `c/gfx.c/.h` | palettes, gradient backdrop, tile uploads, sweep/dirty/fx field draw, sprites | fixed |
| `c/gfx_tiles.h` | pure tile lookups (shared with the host test) | header |
| `c/text.c/.h` | text on the foreground boot font | fixed |
| `c/gradient.c/.h` | backdrop gradient ramp, generated at boot in 16-line segments | bank 2 |
| `c/flash.c/.h` | prestige palette fade (rare, so banked) | bank 0 |
| `c/panel.c/.h` | side HUD + run shop | bank 1 |
| `c/menu.c/.h` | pause menu (6 release pages) | bank 1 |
| `c/sound.c/.h` | ten effects as `spark/music.h` streams, OPTIONS volume/enable | bank 2 |
| `c/savegame.c/.h` | single-payload save + options persistence | fixed |
| `c/title.c/.h` | loading-screen title (image, name, bar, bricks), ~2 s hold | bank 3 |
| `c/tile_data_packed.c` | packed 4bpp tiles, generated | bank 2 |
| `c/title_data_packed.c/.h` | packed title tiles/palette/map, generated | bank 3 |
| `asm/sdcc32.s` | `__mullong`/`__divulong` in `_CODE` | fixed |
| `asm/bsszero.s` | zero `_DATA` before core code (crt0 does not clear RAM) | fixed |

The cartridge has 5 banks (`BANK_COUNT := 5`): bank 0 =
bignum/economy/levels/field_build/seek/autoplay + the prestige flash;
bank 1 = prestige/save + panel/menu; bank 2 = world_setup/level data +
tiles + boot checks + sound effects + the boot gradient generator; bank 3 = the loading-screen title
data and its loader; bank 4 = fixed code. `make lint`
(`tools/check-spark-banks.sh`) ties the core pragmas to the SMS bank
lists. Sound and the boot checks moved out of the fixed bank at step 5:
libspark's music player alone is ~3 KB there, and the fixed bank is
nearly full: `_CODE` is 16,160 of 16,384 bytes (224 spare) after the
spare-button pass. Bank 1 is
at 15,861 bytes after the spare-button panel/menu changes;
`_DATA` is 6,042 bytes at `MAX_BALLS=32`, leaving about 1.6 KB of stack
below the 8 KB RAM top.

## Lessons that cost time (read before editing)

- **VRAM writes only land in VBlank**, at ~145 cycles a byte through the
  port (`SPARK_WRITE_VRAM_DATA`). All drawing happens right after
  `spark_wait_vblank()`; CPU-only work (formatting, logic) comes after.
  Budget a few text rows a frame, not dozens.
- **Compose in the CPU part, DMA in VBlank** (step 6). At 12 balls the
  original in-VBlank composing (tile lookups, per-character text) fit,
  but at 32 balls a late DMA missed the VBlank and the scheduler
  skipped whole simulation ticks (measured with `tools/pool-bench`):
  busy cycles looked fine while ticks advanced at half rate. Now
  `panel_prepare` (from `panel_update`), `gfx_prepare_dirty` and
  `gfx_prepare_balls` compose rows and the sprite shadow table during
  the CPU section and the VBlank pass only DMAs them, ordered
  port-writes first (title bar), DMA after.
- **The sprite table is filled directly, not via `spark_sprite_set`**
  (step 6): the library call plus 16-bit shifts cost ~35k cycles at 12
  balls alone. `gfx_prepare_balls` writes the 5-byte entries from the
  ball's bytes (cell in the high byte, top 3 bits of the low byte);
  verified against the hardware encoding in VRAM (x-160/y-120 as nine
  signed bits, sign in `extended`).
- **Order the VBlank pass port writes first, DMA after.** A late DMA
  finishes at the next VBlank; a late port write is silently dropped.
  `SparkExternalRunner.Bus.DroppedVramDataWriteOutsideVBlankCount` (used
  by the headless check) is how overruns were found.
- **Prefer DMA for runs of VRAM bytes** (`spark_vram_copy`,
  `spark_tilemap_fill` with a full-width row). Menu rows are composed in
  RAM then copied; the menu background is a full-width fill where the
  tile byte equals the attribute byte.
- **No RAM initialisation**: crt0 clears nothing on Spark (or SMS), and
  emulators zeroing RAM hides the bug. `bb_zero_data()` runs first; core
  statics and cached values assume zero. Mutable file-scope state has no
  non-zero initialisers either (nothing copies an `_INITIALIZER` image);
  restore defaults explicitly in `main`.
- **SDCC `_HOME` helpers**: `__mullong`/`__divulong` live in `_HOME`
  (RAM address) which Spark's crt0 does not copy. `src/asm/sdcc32.s`
  provides them in `_CODE`; avoid `uint32 %` and signed 32-bit `/` in
  new code (they would pull in more `_HOME` helpers; the build fails
  loudly if they are). IY and EDHL are preserved by those helpers.
- **Banking**: banked modules need `#pragma codeseg BANKk` under
  `BB_SPARK_BANKED` (Spark bank = SMS bank − 1; the last bank is fixed).
  `#pragma codeseg` only takes effect at file scope and cannot be
  reverted mid-file, so a file is banked whole: split out a separate
  file instead. Banked definitions also need `__banked` (the pragma
  does not add it); put it on the header declaration.
- **The fixed bank is nearly full.** libspark's music player is ~3 KB
  and cannot move (it is in the SDK's fixed bank), so step 5 banked the
  boot checks, sound streams and flash. Fixed `_CODE` is 16,160 of
  16,384 bytes (224 spare) after the spare-button pass. Any new per-frame code
  needs the same treatment or headroom measured in
  `build/linked/game.map` first. `__banked` calls take their arguments on
  the stack; keep per-frame code fixed-bank.
- **The save service replaces the whole payload**: keep a shadow copy so
  an options write carries the last saved game bytes rather than accidentally
  saving the live run. There is no erase command; RESET GAME writes an
  invalid slot plus the options, then the new game immediately after.
  Distinguish absent/corrupt from unreadable: after repeated boot storage
  failures all writes are blocked rather than risking the old payload.
  A failed write leaves the old stored payload intact, so the shadow is
  marked dirty and retried about once a second on spare frames; the
  menu status row shows the failure and OPTIONS adds `SAVE ERROR`/
  `RETRYING` or `SAVE UNREADABLE`/`OLD SAVE KEPT`.
  The boot self-check reuses the shadow as its scratch buffer rather than
  keeping another 768-byte buffer resident.
- **Colour 0 is transparent on tile layers**: cracks and empty cells show
  the backdrop (the gradient ramp, `gradient.c`), not a black tile. The
  side margins in the field's rows are the exception: the menu-background
  fill is full-width solid black there, so they stay black until a
  background-layer item (ROADMAP #9) covers them.
- **Known SDCC 4.6.0 miscompiles** (`docs/sdcc-bugs/`): avoid
  `uint32_t x <<= 8` on stack variables, `__critical` parameters (and
  `__critical` generally here), struct fields in argument expressions
  (use locals), and a pointer variable held across a second pointer
  walk (bug 5: the string pointer in IY was clobbered when addressing
  the destination pointer variable, so panel labels rendered as first
  letter + `0x12` repeats; address the destination array directly
  instead). Read the generated asm for hot or odd code.
- **The headless check cannot see pixels.** Step 6's panel bug passed
  every global assertion while the panel rendered garbage; catch
  rendering regressions by capturing a frame (`SparkExternalRunner.
  CaptureFrame`) or dumping tilemap bytes through the VRAM port
  registers ($2000-$2003). The title bar also exposed two bugs the
  check missed: `gfx_set_tile` not setting attribute bit 7 for tiles
  256-511, and the title converter's 5-bit green expansion.

## Next steps

None for Spark v1: steps 1-6 are built and verified. Post-v1 Spark
improvements (using more of the platform: palettes, gradient, music,
PCM, layers, buttons) are catalogued in `ROADMAP.md`. The remaining
roadmap item in `docs/phases.md` is the Amiga 1200 phase.

Step 6 summary (for the record):

- **Title**: the SMS loading screen ported (`src/c/title.c`, Spark bank
  3, `BANK_COUNT` now 5 with bank 4 fixed): title image from
  `assets/title.png` via `tools/convert_spark_title.mjs` (from the SMS
  `title_image.c`), BUSTIN' BALLS, a 20-cell bar filling over a ~2 s
  hold (boot checks run behind it), LOADING and two brick rows, then
  blanked for the first draw. Verified by frame capture at several
  points in the hold and after it.
- **Pool**: `MAX_BALLS=32` in `src/spark/Makefile` (`PROJECT_CFLAGS`),
  set by measurement with `tools/pool-bench` (crafted save owning N
  balls; per-frame CPU from `SparkFrameTimingSnapshot`, ticks and
  VBlank work-end). At 32: ~53-56% CPU average over 600-frame runs
  (basic/split/seeking), no dropped VRAM writes; the only missed
  frames are the 2-3 frame stage-load hitches in `econ_next_stage`,
  present at any pool size. 48 averaged 68-72% and missed frames in
  steady play, so 32 is the largest size with comfortable headroom.
  Getting there took the prepare/draw split above: without it, ticks
  were silently lost to late DMAs even at 12 balls.
- **DEBUG menu page**: not ported. The Spark front-end still has the
  six release pages; the decision stays open (below) but nothing
  needs it for v1. Tile balls remain dropped by owner decision;
  music, PCM samples, gradient and HUD changes are not in v1.

## Open decisions

- Whether the Spark front-end ever needs the DEBUG menu page.
