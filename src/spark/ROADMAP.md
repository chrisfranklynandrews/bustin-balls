# Spark roadmap — beyond v1

Improvements that take advantage of the Franklyn Spark platform over
the Sega Master System design the front-end was ported from. The Spark
port is feature-complete for v1 (steps 1–6, see `HANDOVER.md`); this
file is the candidate list for what comes next, grouped by effort.
Nothing here is committed scope — pick items in order and move them
into `docs/phases.md` when scheduled.

## Platform facts these items rest on

- 18.37 MHz Z80 (~5× the SMS per-frame cycle budget), fixed 60 Hz,
  306,167 cycles/frame. Current use at 32 balls: ~53–56% CPU.
- 320×240 screen (40×30 tiles). The 24×24 field sits at tile (4,3)
  with a 12-column panel at columns 28–39; columns 0–3, rows 0–2 and
  rows 27–29 are empty black margins during gameplay.
- 3 tile layers (512 tiles each), 96 sprites (32/line, 8×8 to 32×32,
  4 compositing bands), 16 palette banks × 16 RGB565 colours, a
  512-entry per-line gradient behind everything, per-layer scroll.
- Currently used: main + foreground layers, palette banks 0–4 and 15,
  8×8 sprites in band 0, solid-black gradient, boot font.
- Audio: 3 square + 1 noise channel with hardware ADSR, 4 PCM
  channels, 256 KB audio RAM, stereo (3-way pan), and a software
  music player (8 tracks) already linked for sound effects.
- Cartridge: up to 32 banks (512 KB); the game uses 5. Fixed bank
  `_CODE` is 16,213 of 16,384 bytes — new per-frame code needs a
  bank or headroom measured in `build/linked/game.map`.
- No raster interrupts, no alpha blending, no rotation/scaling:
  scanline effects are impossible; the substitutes are layers,
  the gradient and the row/column offset tables (8 px granularity).

## Tier 1 — quick wins (hours, high visibility)

### 1. Real colours from the free palette banks

Tile indices and palette indices are still the SMS ones
(`src/spark/src/c/gfx.h`), and the palettes are the SMS 64-colour
set expanded to RGB565 by bit replication (`gfx.c` `SPK_RGB`).
Palette banks 5–14 are free. Define richer RGB565 palettes there —
true shades for bricks, distinct cash/poison/diamond treatments,
per-element banks instead of SMS's two-palette sharing — without
touching a single tile. The SDK's canonical palette ramps (banks
12–14 in `spark-canonical-palette-v2.json`) are a starting point.
The prestige flash (`flash.c`) brightens banks 0–2 in SMS k=0..3
steps; new banks need to join that loop or be excluded deliberately.
Verify by frame capture: the headless check cannot see pixels.

### 2. Gradient backdrop instead of solid black

The gradient is loaded as all zeros (`s_black`, 240 lines) and shows
through every colour-0-transparent crack and empty cell. Load a
subtle vertical ramp instead (the gradient has 512 entries; screen
line *y* shows entry *y + scroll*). Slowly scrolling the gradient
register animates the backdrop at zero CPU cost. Watch the title
screen and menu window: the menu's solid tiles are opaque, so the
gradient only shows around the field/panel and through cracks.
Small palette-table change in `gfx.c`.

### 3. Redraw the balls full-cell

Balls are still the SMS 4×4 px art centred in 8×8 sprites, and at
32 real balls readable ball art matters. Sprite palette bank 1 has
entries 8–15 empty. Redraw sprite tiles 0–3 as full 8×8 shaded
balls (one per type), keeping the `-2` centred offset or removing
it consistently in `gfx_prepare_balls`. Art only — no code path
change. Also the cheapest place to spend flips: none needed.

### 4. Screen shake the SMS could not do

Scroll is per-layer on Spark. Shake the MAIN layer (field) for a
few frames on prestige and big breaks while the panel and menu
(foreground layer) stay locked — impossible on SMS, where scroll
was whole-screen. Implement as decaying offsets in
`gfx_prepare_*`/the VBlank draw via `spark_layer_scroll`; keep
amplitude in whole pixels and restore (0,0) exactly. The field
origin math in `gfx_prepare_balls` is screen-space, so balls shake
with the field if their entries are offset too (or not — decide
deliberately; offsetting only the layer makes balls swim against
bricks).

### 5. Use the spare buttons

Only START, A, B and the D-pad are read (`spark_input_read(0u)` in
`main.c`); X, Y, L, R and SELECT are free. Natural mappings:
L/R previous/next ball type in the panel, X cycle bulk amount
(today B does this, and only once bulk is unlocked), SELECT as a
second menu opener. Update the HELP page text to match. The SDK's
`spark_input_repeat` helper exists if the hand-rolled hold-repeat
in `panel.c` is ever revisited.

## Tier 2 — medium effort, signature Spark features

### 6. Music

The marquee addition. The music player is already in the fixed
bank for the ten sound effects (`sound.c`), using tracks 0–3
(3 squares + noise); `spark_music_sfx` silences a track while an
effect plays on it, which is exactly the ducking music needs.
Tracks 4–7 (PCM) are free for percussion/melody samples.
There is no tracker-file converter yet: either hand-author byte
streams like the SFX streams, or write a small converter for an
existing tracker format. Music also needs an OPTIONS on/off
separate from the effects volume (today one master volume gates
both — `sound.c` syncs `spark_audio_master_volume` every frame).
CPU cost is ~10k cycles/frame for 5–6 tracks (~3%), affordable
against the current ~53% at 32 balls; re-measure with
`tools/pool-bench` after adding it. Composition time, not code,
is the real cost.

### 7. PCM sampled effects

4 PCM channels, variable rate, per-channel ADSR, samples up to
16 KB in one of 16 audio-RAM banks, loaded by DMA at any time
(not VBlank-gated) at 2 cycles/byte. Candidates: a brick-break
crunch replacing noise preset 5, a cash-register chime, a
prestige sweep. Boot-time upload of a few samples is a few
thousand cycles total. Needs generated/recorded sample data
checked in like the title image.

### 8. Particles from spare sprites

64 of 96 sprites are unused (32 used max by the ball pool).
Brick-break debris is currently tile repaints with a 2-frame
debris animation. Spawn 2–4 short-lived sprite particles per
break (ball-type tiles, flips for mirrored variants, band 0),
managed in the shadow table `gfx_prepare_balls` already
publishes. Particle lifetime/velocity in the CPU prepare step;
no VBlank cost beyond the existing table DMA.

### 9. Background layer for the margins

Layer 2 is explicitly disabled (`gfx_disable` in `gfx.c`).
The gameplay margins (columns 0–3, rows 0–2, rows 27–29, below
the panel) are bare black today. A dim decorative pattern on
the background layer — or a starfield behind the title screen —
costs one tilemap fill at boot and one layer enable. Keep it
dim: it sits behind the gradient-transparent cracks too, where
it would compete with the field.

### 10. Stereo panning for game sounds

Flair pan is 3-way (left/centre/right) per channel, driven by a
PAN command in the music-player streams. Hit/break sounds could
pan by the brick's field third. Fiddly with fixed SFX streams
(three variants per effect, or pan-aware instrument selection),
hence Tier 2 despite being "just audio". Music (item 6) gets
panning for free via stream commands.

### 11. Font treatment for headings

The SDK ships banked fonts (MCR bold, fantasy; 8 KB each,
loadable into a cartridge data bank — bank 3 has ~13 KB spare).
Fonts own tiles 0–255 of a layer, so a second font means either
swapping the foreground font per screen (menu titles vs body)
or moving menu text to the background layer. Only worth it if
the menu/title gets a visual refresh; the boot font at two
palette banks is fine for body text.

## Tier 3 — bigger structural items

### 12. Fix the stage-load hitch

The only missed frames in benchmarks are 2–3 frame
`econ_next_stage` loads (level build + price recomputation in
one frame). At high ball counts stages clear in seconds, so the
hitch is frequent. Spreading stage setup across frames (the
sweep already animates a stage load over 24 frames visually —
the sim-side work is the blocker) would smooth high-end play
and is a prerequisite for raising the pool past 32, where
steady-state sim cost was the other limiter (48 balls averaged
68–72% and missed frames). Profile first with `tools/pool-bench`
(32- and 256-owned runs) before changing core code; core changes
must keep the PC/Z80 goldens green.

### 13. More levels

ROM space stopped being a constraint (5 of 32 banks used).
Hand-made layouts beyond the SMS 20 can be added as data with
no engine work; procedural stages already exist in core for
late stages. Cheapest content win available.

### 14. Field size / placement

The field is 24×24 at tile (4,3) by owner decision (balance and
goldens are tuned to it, and the core is shared with SMS).
Spark's 40×30 screen could host a larger field or a centred
24×24 with a bottom strip, but that is a core change touching
levels, balance and every platform's tests. Only revisit with
a rebalance plan (`make pc-calib`) in hand.

### 15. DEBUG menu page on Spark

Still absent (six release pages only); the decision is open in
`HANDOVER.md`. The SMS debug page (profiler marks, cheats, save
tests) would need Spark-side equivalents — the frame-timing
figures exist host-side (`SparkFrameTimingSnapshot`) but the
cartridge has no sampler for them today. Only if debugging on
hardware/emulator proves necessary.

## Constraints to respect (learned in steps 1–6)

- Compose in the CPU section, DMA in VBlank. Anything that adds
  VBlank work must be measured with `tools/pool-bench` (ticks
  advanced is the tell: busy cycles can look fine while ticks
  are silently lost to late DMAs).
- The fixed bank is nearly full (16,213/16,384). New per-frame
  code goes in a bank or is measured first; libspark's player
  cannot move.
- No RAM initialisation: mutable file-scope state needs explicit
  defaults in `main` (`bb_zero_data` only zeroes).
- SDCC 4.6.0 miscompiles in `docs/sdcc-bugs/` — notably #5
  (pointer variable held across a pointer walk). Check the asm
  for new hot loops.
- Rendering changes need frame captures, not just the headless
  check: it asserts globals only and passed while the panel
  rendered garbage in step 6.
- Owner decisions still in force unless revisited: 24×24 field,
  no tile balls (revisit only via item 8-style sprite tracers,
  which are a different mechanism), single-slot saves.

## Suggested sequencing

1. Tier 1 as one polish pass (items 1–3 are data/art, 4–5 small
   code), verified by frame capture + pool-bench.
2. Music (item 6) as its own step, with PCM samples (item 7) if
   the composition wants them.
3. Particles/background layer (8–9) opportunistically with
   Tier 1 art.
4. Stage-load hitch (12) only when raising the pool or adding
   levels makes it worthwhile.
