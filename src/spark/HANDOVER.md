# Spark port — handover

State of the Bustin' Balls → Spark port, written so another session can
continue without the conversation. Read this, then `README.md` (build and
layout), `docs/design.md` §8 ("Spark port") and `docs/phases.md` Phase 11.

## Status (as of 2026-12-14)

| Step | State |
|---|---|
| 1. Core on Spark (headless, goldens) | **done**, merged to `main` |
| 2. Field and balls playable | **done**, merged to `main` |
| 3. HUD, run shop, pause menu | **done**, merged to `main` (PR #3), review fixes included |
| 4. Saves (single slot, survives restart) | **done**, on `spark/step4-saves`, review fixes included |
| 5. Sound effects via `spark/music.h` | **done**, verified; ready to commit |
| 6. Title and polish, real-ball pool by measurement | **next** |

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
| `c/flash.c/.h` | prestige palette fade (rare, so banked) | bank 0 |
| `c/panel.c/.h` | side HUD + run shop | bank 1 |
| `c/menu.c/.h` | pause menu (6 release pages) | bank 1 |
| `c/sound.c/.h` | ten effects as `spark/music.h` streams, OPTIONS volume/enable | bank 2 |
| `c/savegame.c/.h` | single-payload save + options persistence | fixed |
| `c/tile_data_packed.c` | packed 4bpp tiles, generated | bank 2 |
| `asm/sdcc32.s` | `__mullong`/`__divulong` in `_CODE` | fixed |
| `asm/bsszero.s` | zero `_DATA` before core code (crt0 does not clear RAM) | fixed |

Bank 0 of the cartridge = bignum/economy/levels/field_build/seek/autoplay
+ the prestige flash; bank 1 = prestige/save + panel/menu; bank 2 =
world_setup/level data + tiles + boot checks + sound effects; bank 3 =
fixed code. `make lint` (`tools/check-spark-banks.sh`) ties the core
pragmas to the SMS bank lists. Sound and the boot checks moved out of the
fixed bank at step 5: libspark's music player alone is ~3 KB there, and
the fixed bank has only a few hundred bytes spare.

## Lessons that cost time (read before editing)

- **VRAM writes only land in VBlank**, at ~145 cycles a byte through the
  port (`SPARK_WRITE_VRAM_DATA`). All drawing happens right after
  `spark_wait_vblank()`; CPU-only work (formatting, logic) comes after.
  Budget a few text rows a frame, not dozens.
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
  boot checks, sound streams and flash. Fixed `_CODE` is 16,271 of
  16,384 bytes (about 110 spare). Any new per-frame code needs the same
  treatment or headroom measured in `build/linked/game.map` first.
  `__banked` calls take their arguments on the stack; keep per-frame code
  fixed-bank.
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
  the backdrop (black gradient), not a black tile.
- **Known SDCC 4.6.0 miscompiles** (`docs/sdcc-bugs/`): avoid
  `uint32_t x <<= 8` on stack variables, `__critical` parameters (and
  `__critical` generally here), and struct fields in argument
  expressions (use locals). Read the generated asm for hot or odd code.

## Next steps

1. **Step 6, title and polish, pool measurement.** Title screen from
   `assets/title.png`; measure a larger real-ball pool with
   `MAX_BALLS` (`PROJECT_CFLAGS := -DMAX_BALLS=...`), using the
   diagnostics dump and the per-frame CPU figures; consider the DEBUG
   menu page. Tile balls are dropped by owner decision; music, PCM
   samples, gradient and HUD changes are not in v1.

## Open decisions

- Real-ball pool size: by measurement (96 sprites available; the
  `_Static_assert(MAX_BALLS <= SPARK_SPRITE_COUNT)` guards it).
- Whether the Spark front-end ever needs the DEBUG menu page.
