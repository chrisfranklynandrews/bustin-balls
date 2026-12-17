# Bustin' Balls — Spark build

Spark front-end for the game, beside `src/sms/`. The shared core in
`../../src/core` builds unchanged (see `docs/design.md` §8, "Spark port"
for the banking arrangement and the port decisions: 24×24 field, no tile
balls, single-slot saves, no Spark-only additions in v1).

## Build

Needs the franklyn-spark checkout as a sibling of this repo
(`C:\Programming\franklyn-spark`) and MSYS2 make + SDCC 4.6.0 on PATH —
the same tools as the SMS build. From this directory, in an MSYS2 shell:

```sh
make        # builds dist/bustin-balls-spark.spk (+ .noi symbols, .lines)
make clean
```

`make spark` from the repo root does the same when the sibling checkout
is present (and prints a skip message when it is not). If the SDK lives
elsewhere, point `ROOT` at its `spark-sdk/` directory:
`make ROOT=/path/to/spark-sdk` (or set it in the environment).

## Step 1: core check (history)

At step 1 `src/c/main.c` was headless and parked in the VBlank loop
after its checks. Those checks still run at boot (before the game loop
below): `src/c/main.c` zeroes `_DATA` (Spark's crt0 does not clear RAM —
see `src/asm/bsszero.s`), brings the video hardware up, runs the seeded
boot path (`world_init` → `meta_init` → `meta_start_run`), 1000
`world_step` ticks and `econ_collect`, then a save pack → unpack →
repack round trip. `g_bb_done` is 1 only if every check passed.
Results are published in RAM globals (symbols in `dist/*.noi`, readable
in Spark.Sre's debugger):

| Global | Expected |
|---|---|
| `g_bb_check_rng_1` | `0x3930` (`core_checksum(1, 1000)`, golden) |
| `g_bb_check_rng_2` | `0xA9C0` (`core_checksum(12345, 5000)`, golden) |
| `g_bb_mul_test` / `g_bb_div_test` | `0x242D2080` / `0x006C6144` (`src/asm/sdcc32.s` self-tests) |
| `g_bb_mul_failures` / `g_bb_div_failures` | `0` / `0` (edge-case vector sets) |
| `g_bb_world_checksum` / `g_bb_econ_checksum` | `0x9AFD` / `0xFAF1` (goldens in `test_boot_golden`, `tests/test_sim.c` — same seeded sequence on PC/Z80) |
| `g_bb_world_golden_ok` / `g_bb_econ_golden_ok` | `1` / `1` |
| `g_bb_save_valid`, `g_bb_save_unpack_ok`, `g_bb_save_econ_match`, `g_bb_save_meta_match`, `g_bb_done` | all `1` |

`g_bb_done` is 1 only when every boot check above passed (it stays 0 on
any failure, so a runner gating on it cannot mistake a failed golden
for success). The checks take about 26 frames of compute before the
game starts (the loading-screen title, drawn by `title_init()` before
the checks run, is on display meanwhile).

Banks (cartridge bank count is 5, so bank 4 is the fixed bank): bank 0 =
bignum/economy/levels/field_build/seek/autoplay + the prestige flash,
bank 1 = prestige/save + panel/menu (front-end), bank 2 =
world_setup/level data + `tile_data_packed.c` (the brick/ball tile
bytes) + the boot self-checks, the sound effects and the backdrop
gradient generator (`gradient.c`), bank 3 = the
loading-screen title (`title_data_packed.c` + `title.c`, step 6),
bank 4 (fixed) = world/field/rng/core + this front-end's loop and text.
Per-frame field code stays fixed-bank, as on SMS. `make lint`
(`tools/check-spark-banks.sh`) ties the core modules' pragmas to the SMS
bank lists in the root Makefile (the front-end's own pragmas are not
checked by it).

Two constraints to know:

- **Bank 0 headroom.** `autoplay.c` (the debug bot, excluded from SMS
  release builds) is linked here because the SDK template compiles every
  `.c` in `C_SOURCE_DIRS`; it is unused by this front-end. Bank 0 is
  15,456 of 16,384 bytes (about 0.9 KB free, after step 5) — watch it
  before adding bank-0 code, or teach the template to exclude files.
- **Forbidden 32-bit operators.** Only `__mullong`/`__divulong` are
  replaced (`src/asm/sdcc32.s`). A `uint32_t %`, or signed 32-bit
  division/modulo, in code linked into this build pulls the matching
  SDCC helper from `_HOME` — which Spark cannot run. The build then
  fails loudly in `spark-bank-image.mjs`; add a replacement helper to
  `sdcc32.s` rather than working around it.

## Step 2: field and balls

The game now plays: after the boot checks, `gfx_init()` uploads the
RGB565 palettes (bricks bank 0, ball sprites 1, dim text 2, menu
background 3, HUD icons 5, normal text 15), a gradient backdrop
(`src/c/gradient.c`), the packed brick/flash/debris/diamond tiles
and the ball sprites (full-cell 8×8 Spark art; the HUD icons keep
the SMS 4×4 art)
(`src/c/tile_data_packed.c`, generated from `src/sms/tile_data.c` by
`node tools/convert_spark_tiles.mjs` — rerun it after any `tilec.c`
change), and a new game starts at stage 1. Each frame: VBlank →
`gfx_draw_dirty()` (1-row sweep after a stage load, otherwise ≤6 dirty
bricks with hit-flash/debris effects) → `gfx_draw_balls()` (sprite DMA)
→ `simulate()` (5 ticks in 6 frames, `econ_collect` 5×/s, stage advance
on clear). Drawing precedes the simulation so every VRAM write lands in
the VBlank window (the display trails the sim by one frame). Sweep and
dirty rows are composed in RAM and DMA'd (`spark_vram_copy`), not written
byte by byte through the port.

Headless checks (in addition to the boot table above): `g_bb_stage`
reaches 2 (stage 1 clears), `g_bb_alive`/`g_bb_ticks` advance, and the
runner's dropped-VRAM-write count stays 0. Measured at 1 ball: CPU
~8% of a frame, VRAM work ≤47% into VBlank.

## Step 3: HUD, run shop and pause menu

The side panel (tile columns 28–39) shows cash/stage/PP/diamonds/ball
counts and runs the shop (Up/Down type, Left/Right action, A buys with
hold-to-repeat, B cycles bulk once unlocked; selling is one at a time).
Start opens the pause menu over the field (game keeps running, balls
hidden): PRESTIGE, UPGRADES, DIAMONDS, OPTIONS, GLOSSARY, HELP pages,
Left/Right to change page, A to buy/confirm, B or Start to close. Every
boot opens on HELP, as on SMS. The prestige palette flash is in.

Text is the boot font in layer 0 (white bank 15, dim bank 2 grey); the
menu background is solid tiles on the main layer, so colour-0 text
cells show black. Because VRAM writes land only in VBlank at ~145
cycles a byte, all drawing happens right after `spark_wait_vblank()`
(menu rows composed in RAM and DMA'd whole; panel rows budgeted a
couple a frame; field sweep/dirty as in step 2), then input,
formatting and simulation run for the next frame. Panel and menu are
banked in cartridge bank 1.

The VBlank pass is ordered **port-write work first** (panel text), DMA
after (menu rows, field rows, sprite upload): a DMA that runs late just
finishes at the next VBlank, while a port write that runs late is lost
(the hardware drops it). Menu open/close VRAM work is deferred into that
pass too (`menu_draw` handles it), and the menu window's foreground text
is cleared a few rows a frame after closing.

Controls: D-pad as on SMS, **A** = Button 1 (buy/confirm), **B** =
Button 2 (bulk/close), **Start** or **Select** = Pause (open/close menu).
In the panel, **L/R** also select the ball type and **X** also cycles the
bulk amount. **Y** is unused so far.

At the end of step 3, sound effects and saves were still stubs and there
was no DEBUG menu page. Saves were added at step 4 and sound at step 5
(next sections); there is still no DEBUG page.

## Step 4: saves

`src/c/savegame.c` uses Spark's save service (`spark/save.h`). The Game
ID in `packaging/spk-metadata.json` selects the save file; the payload is
773 bytes: one 768-byte core save slot (the same bytes as SMS) followed
by the 5-byte options block. Boot queries first and reads only the exact
payload length. A valid save restores meta/run/world; a save made in the
prestige shop reopens the shop between runs, while missing, wrong-length
or corrupt data starts a new game. Bad or missing options use the SMS
defaults (sound on, HIGH, flashes on).

Writes happen where the menu already called for them (menu close,
permanent purchases, straight after prestige, RESET GAME), at the timed
autosave points from the SMS design (first stage clear after 30 s, or
the 2-minute fallback on a no-simulation-tick frame), and when OPTIONS
changes. Because the service replaces the whole payload and has no erase
command, the module keeps a shadow payload: options writes carry the last
saved game bytes rather than accidentally saving the live run, and RESET
GAME first writes an invalid game slot plus the preserved options before
writing the new game. Boot query/read failures are retried once and then
make the save unreadable for the session: writes are blocked rather than
risking an intact old save. A failed write leaves the previous stored
payload intact, so the shadow payload stays dirty and is retried about
once a second on spare frames; the menu status row reports
`SAVE ERROR - RETRYING` or `SAVE UNREADABLE`, with detail on the
OPTIONS page.

The headless check uses a temporary file-backed save root and verifies
the timed autosave, a restart with stage/owned balls and all options
preserved, RESET GAME as a new game with options kept, a crafted
prestige payload entering and surviving the between-runs shop, an
injected write failure followed by a dirty-shadow retry, and an
unreadable boot save not being overwritten. All of this runs with zero
dropped VRAM writes (`tools/headless-check/`, see `HANDOVER.md`).

## Step 5: sound effects (current state)

`src/c/sound.c` replaces the stub with the ten SMS effects written as
`spark/music.h` byte streams. Channels match SMS: 0 = brick hit, 1 =
cash/diamond, 2 = buy/sell/deny/move/stage/prestige, 3 = brick-break
noise. Each effect keeps its SMS frame lengths and priorities (a lower
priority never interrupts a higher one on a busy channel; equal replaces
it), and `sound_play` ignores out-of-range effect numbers. The shared
instrument table turns the SMS volume decay into Spark instrument fade
(16 sixteenths per level, one extra level to allow the player's fade on
the note's first frame) and square instruments use a full sustain with a
short release so key-off does not click. SMS PSG periods become
equal-tempered notes (`spark_note`); the period slides on hit/buy/sell
become equivalent frequency-value slides. The brick-break burst (white
noise, rate 1 of 4) uses Spark's closest noise preset, note 5 (6 kHz
steps). Hits are coalesced when the next frame's field rows are
prepared (step 6 moved that composing to the CPU section) and posted
once a frame from the CPU section; break/cash/diamond come from the
simulation counters, as in `src/sms/main.c`, so no kill is missed.

OPTIONS still owns `sound_enabled` and `sound_volume`: disabling stops
the player and takes the master volume to 0; LOW/MED/HIGH map to linear
master volumes 4/8/15 (the SMS 6/3/0 dB attenuation steps). The settings
are re-read every frame, so toggling them in the menu takes effect
immediately. `sound_init()` runs after the tile/palette setup and before
the options load (crt0 does not clear RAM, so the player state is reset
explicitly); `sound_update()` runs once a frame, after `sound_play`.

The sound streams and the boot self-checks are in Spark bank 2 and the
prestige flash is in bank 0: libspark's music player is ~3 KB in the
fixed bank, which otherwise would not fit. The headless check still
passes (boot goldens, all scripted menu/save cases, zero dropped VRAM
writes); sound writes no VRAM.

## Step 6: loading-screen title and the real-ball pool

The boot sequence now opens on the SMS loading screen: `src/c/title.c`
(Spark bank 3, next to its data) draws the title image from
`assets/title.png` (converted by `tools/convert_spark_title.mjs` from
the SMS `title_image.c` into packed Spark tiles, an RGB565 palette in
palette bank 4 and a Spark tilemap), `BUSTIN' BALLS`, a 20-cell loading bar,
`LOADING` and two rows of fresh bricks, as on SMS. The boot self-checks
run behind it (~26 frames), then `title_hold()` keeps the screen up and
fills the bar for a total of about two seconds before blanking it for
the game's first draw. There is still no "press start" and no DEBUG
menu page.

The real-ball pool is **32** (`-DMAX_BALLS=32u` in `PROJECT_CFLAGS`, the
`_Static_assert` against `SPARK_SPRITE_COUNT` guards the sprite table),
chosen by measurement with `tools/pool-bench/`, which boots a crafted
save owning a chosen number of balls of one type and reports the
cartridge's own per-frame CPU (`SparkFrameTimingSnapshot`: cycles run
rather than halted), ticks advanced and how far into VBlank the DMA
work ran. At 32 real balls it averages ~53-56% of a frame over
600-frame runs (basic, split and seeking) with no dropped VRAM writes
and no lost ticks; the only missed frames are the 2-3 frame stage-load
hitches in `econ_next_stage`, present at any pool size. 48 averaged
68-72% and missed frames in steady play, so 32 is the largest size with
comfortable headroom (the brief's 48-90 guess did not survive contact
with the simulation cost).

Making 32 (or even 12) balls work took a drawing restructure: the
field rows, panel rows and sprite shadow table are now **composed in
RAM during the CPU section** (`gfx_prepare_dirty`, `gfx_prepare_balls`,
`panel_prepare`) and only DMA'd in VBlank (`gfx_draw_dirty`,
`gfx_draw_balls`, `panel_draw`), instead of composing inside the
VBlank window. Before, a late DMA missed the VBlank and the scheduler
silently skipped simulation ticks at high ball counts — busy cycles
looked healthy while the game ran at half speed. The sprite entries
are also filled directly instead of through `spark_sprite_set` (~35k
cycles at 12 balls). One rewrite fell foul of an SDCC miscompile
(`docs/sdcc-bugs/` #5): a string pointer held in IY while storing
through a pointer variable rendered panel labels as first letter plus
garbage; the panel now addresses its row queue directly, as the menu
rows always did. Fixed bank is 16,213 of 16,384 bytes after step 6.

Where things stand: [`HANDOVER.md`](HANDOVER.md) (the Spark port is
feature-complete for v1; the Amiga phase is next in the roadmap).
