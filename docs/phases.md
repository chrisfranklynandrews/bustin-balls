# Development Phases

Principle: tackle the biggest unknowns early, prove the fun on PC, and keep the SMS build working from day one so we never fall far behind the hardware.

Each phase has an **exit check** — don't move on until it passes.

---

## Phase 0 — Repo & toolchain ✅
- MSYS2 GCC + make, SDCC, devkitSMS (submodule), Emulicious.
- Makefile targets: `pc-test`, `pc-sim`, `sms`, `z80-test`, `run`.
- A trivial shared core function called from all three builds.

**Exit:** ✅ all targets build from a clean checkout; ✅ ROM boots in Emulicious and shows core checksum 0x3930, matching the PC build; ✅ tests pass on gcc and on ucsim_z80.

## Phase 1 — Core foundations ✅
- ✅ **Big-number type**: add, sub, multiply, compare, scalar multiply, ×2^k, 10^n, HUD formatting. 200k-case PC fuzz test against exact 128-bit maths.
- ✅ Seeded PRNG.
- ✅ Determinism harness: cross-check checksums (core RNG, 2,400 random bignum operations) that PC and Z80 must reproduce exactly. It has already caught an SDCC miscompile.
- ✅ Cycle-count benchmarks under ucsim: `make z80-bench`; results in design.md §4.
- Moved to Phase 2, where they're first needed: the fixed-point position type, and the cost of a ball step.

**Exit:** ✅ big-number design settled; ✅ PC == Z80 checksums; ✅ core operation costs known.

## Phase 2 — Ball & brick simulation
- ✅ Fixed-point positions/velocities: 256 units per cell (8.8); 32×20-cell field; 50 sim ticks/s (`src/core/config.h`).
- ✅ Brick grid with 1×1, 2×1, 2×2 bricks; **HP as a 16-bit fraction** of full HP; `hp_units_per_hit()` converts big-number damage (`src/core/field.c`).
- ✅ Ball movement, wall and brick collisions (leading-edge cell, X then Y), damage, destruction, dirty-brick queue for renderers (`src/core/world.c`).
- ✅ Poison status (green outline, ×1.5 damage placeholder). Seeking was ineffective here; redesigned in Phase 7 (design.md §2).
- ✅ Headless `pc-sim`: `bustinballs-sim -t <seconds> -b basic,heavy,poison,seeking` reports hits, stage times, the last-brick share and kills.
- ✅ Cross-check test (seeded 1,500-tick run, PC == Z80) and ball step in `make z80-bench`: ~2,500 T per ball.
- ✅ **SMS**: generated brick tiles (size colour, damage shade, poison/cash outlines), 4×4 ball sprites, HUD, Button 1 adds a ball, Button 2 toggles a colour-band CPU profiler.
- ✅ Run in Emulicious (NTSC), measured with the profiler band:
  - **17 balls**: simulation plus drawing fill the frame (the red band reaches the bottom); slowdown starts above this.
  - **22 balls**: simulation alone fills the frame (the blue band pushes the red off-screen).
  - Consistent with the ~2,500 T per-ball benchmark.
- ✅ Sprites fixed (the SDCC 4.5.24 miscompile, `docs/sdcc-bugs/README.md`). Toolchain moved to stable SDCC 4.6.0.

**Exit:** ✅ the same simulation runs on both; ✅ ball budget known.

**Decision:** the SMS real-ball pool was set to 16, then **12** in Phase 3 to leave room for hidden hits at high ball counts on NTSC (the reference). A hand-written Z80 `step_ball` could raise it later, but only once we know more about the game (no premature optimisation).

## Phase 3 — Ball population model
- ✅ Owned vs. real: up to 256 owned balls, a 12-ball real pool shared between types, the rest as hidden hits (design.md §2 "How hidden balls work").
- ✅ Calibrated against full simulation (`make pc-calib`): within ±10% for 32–255 owned and mixed types.
- ✅ Fixed two real bugs found by calibration: clumped spawns, and balls trapped inside a newly loaded stage.
- ✅ Cross-check test with hidden balls (PC == Z80); `make z80-bench` entries for a full real pool, with and without hidden balls.
- ✅ SMS: Button 1 buys 1 ball, Up buys 10; HUD shows owned vs. real.
- ➖ Updating balls in turns across frames: not needed yet, since the pool is sized to fit.
- ✅ **Frame budget:** pool reduced to 12 so 255 owned balls fit NTSC (12 real = 33,300 T; typically about 39,000 T with hidden hits, before drawing). Assembly optimisation deferred.
- ✅ SMS controls: 1 adds a ball, 2 removes one, Up/Down add/remove 10, Pause toggles the profiler.

- ✅ Fixed: destroyed bricks stayed on screen at high ball counts (an overflowing dirty queue left bricks flagged forever). The SMS now refreshes with a 2-rows-per-frame sweep instead of a display-off redraw, so there are no blank frames.

**Exit:** ✅ 256 owned balls behave plausibly (calibrated); ✅ Emulicious profiler at 256 owned / 12 real: work ends around visible line 133, about 78% of an NTSC frame, a steady 60 fps.

## Phase 4 — Run economy & stages
- ✅ Run currency, buying balls (single and bulk), speed/power upgrades per type, step-by-step price growth, 16-bit fixed-point fractions (design.md §1 "Economy mechanics").
- ✅ Stage progression (cleared = all bricks gone), HP/reward scaling by size and stage, cash bricks ×5, diamonds counted (spent in Phase 5).
- ✅ Tuning table in `src/core/economy.c`; greedy bot in the core (`autoplay.c`); `make pc-bot` prints the progression curve.
- ✅ Tests: economy rules, cached == recomputed prices, PC-vs-Z80 cross-check of a bot-played run.
- ✅ SMS: economy running with auto-buy (Button 2 toggles), manual buy (Button 1), HUD cash/stage/owned/real.
- ✅ Tuning decisions with the user: wall at 15–30 min (met: 2 min per stage at 20 min, 3–4 at 30 min); small, wide stage-1 layout (all seeds clear it in < 1 min); capped speed can't be bought. Fine-tuning waits for prestige (Phase 5), which reshapes the curve.
- Note: the ROM is at 21.5KB of 32KB; ROM banking (devkitSMS supports it) will be needed before Phase 7's graphics.

**Exit:** ✅ the bot run ramps fast and slows to a crawl, with the wall inside the agreed 15–30 min window.

## Phase 5 — Prestige
- ✅ PP = 1.1^(stage − 25) from stage 25; prestige shop (damage, cash, head start, starting balls, ball capacity, bulk buying); diamond shop (unlock Heavy/Poison/Seeking, per-type stars). Details in design.md §1 "Prestige".
- ✅ Run modifiers (`RunMods`) carry permanent bonuses into a run; with none, behaviour is unchanged (all earlier tests and golden values unchanged).
- ✅ Bot plays many runs (`bustinballs-bot -r N -p S`): player models "prestige when a stage takes > S seconds" and "PP-optimal".
- ✅ Tests: points, shops, locks and cap, prestige flow, PC-vs-Z80 cross-check of two runs with a prestige.
- ✅ Found and fixed: the Z80 test program had outgrown its memory map (code silently overlapping data, so it hung); `tools/check-map.sh` now fails any build where that happens, and checks the SMS ROM's code stays under 0x8000 until ROM banking.
- ✅ SMS debug: Down prestiges, HUD shows PP, diamonds, run number.
- ✅ Decided: no cap on head start/PP despite short PP-optimal runs; a badge system rewarding longer runs is parked for later.

**Exit:** ✅ every run goes further than the last (stuck-60 s player: run 1 14 min, stage 75; 10 runs later stage 189; stuck-180 s player: run 1 40 min, stage 87; later stage 220); types unlock gradually over runs 1–4.

## Phase 6 — PC viewer — ❌ Dropped (user decision)
Not needed: the SMS build runs fast enough in Emulicious to play and judge the game directly; balancing uses the headless bot.

<!-- original plan kept for reference -->
### (dropped) PC viewer
- SDL2 or raylib window over the same core: see balls, bricks, debug overlays, live tuning.
- For when the numbers look right but we need to *see* if it's fun.

## Phase 7 — SMS presentation
- ✅ HUD mockups → **side HUD decided** (design.md §7): 192×192 playfield, 8-column panel on the right, suffix number format (K…S, then e-notation), short ball names BAS/HVY/PSN/SEK.
- ✅ Core grid moved to 24×24: hidden-ball gain recalibrated to 1.4375 (0.90–1.06 of a full simulation); stage 1 anchored to the bottom edge; golden values updated (PC == Z80); bot curves unchanged from about minute 10, first wall still 14 min / stage 75 (design.md §7).
- ✅ `bn_format_hud()`: K…S suffixes, e-notation from 10²⁷; tested on PC and Z80.
- ✅ Side HUD built with placeholder layout: text and ball icons on palette 1, per-type counts with BAS/HVY/PSN/SEK.
- ✅ Run shop in the panel (D-pad, Button 1 buys and repeats when held, Button 2 sets the bulk amount); Pause menu with PRESTIGE, UPGRADES, DIAMONDS and DEBUG pages; the game keeps running in the menu. A grey second font marks unaffordable or unavailable items. Debug cheats moved into the menu, and auto-buy and the profiler are now off by default (design.md §7).
- ✅ Core: `meta_end_run()`, so shopping happens between runs and head start and starting balls apply to the next run straight away (design.md §1).
- ✅ **ROM banking** (design.md §7 "ROM layout"): SDCC `__banked` code. The economy, bignum, prestige, levels and autoplay are in bank 1, and the menu in bank 2. The simulation and per-frame code stay in bank 0, which has 1.3KB free. `BB_BANKED` marks banked functions (lint-checked), and `check-map.sh banked` guards every bank. ROM 48KB.
- ✅ Art decided from mockups (design.md §3, §7): bricks in **bevel + cracks** (red / blue / steel, 13 colours); balls as grey spheres with a **2×2 type-colour core** (Basic white, Heavy magenta, Poison green, Seeking yellow).
- ✅ Ball sprites and panel icons redrawn with the 2×2 core.
- ✅ Brick graphics: bevel + cracks tiles, outlines, diamond, hit flash on a new crack, break debris. Tile generation moved to bank 2 (`src/sms/tiles.c`); bank 0 now has 1.8KB free.
- ✅ Sprite flicker: the sprite table starts at a different ball each frame, so more than 8 balls on a line flicker instead of one disappearing.
- ➖ Tile-ball experiment: parked (design.md §10) until we know whether the field feels empty at high ball counts.
- ✅ Input, shop interaction, pause menu (the NMI only sets a flag; the menu runs in the main loop).
- ✅ Playtest decisions: ball prices keep growing per purchase; **BALL−** sells a ball for half of what the last one cost, and the price steps back (design.md §1). Tested on PC and Z80 across the price checkpoints.

**Exit:** a playable SMS build with the full run loop. ✅ Played by the user in Emulicious with no cheats: fresh start, run shop (including BALL−), the wall, prestige and shopping between runs, diamond unlocks, a longer second run. The known gap is now closed: Seeking balls steer for a target brick and get about 2.4× Basic's hits per ball (design.md §2 "Seeking rule").

## Phase 8 — Saving
- ✅ Core save format (`src/core/save.c`): two slots, sequence numbers, Fletcher-16 checksum, little-endian bytes, cached prices so loading is fast (design.md §6). Tests on PC and Z80: round trip, loaded cache == full recompute, slot choice, corruption fallback, wrap-around, version, between-runs saves, golden bytes.
- ✅ SMS: SRAM slots (`src/sms/savegame.c`, bank 2), load at boot, autosave at a stage clear after 30 s (2 min fallback) / on menu close / after menu purchases / after a prestige; DEBUG page SAVE NOW, CORRUPT SAVE, ERASE SAVES.
- ✅ Playtest fixes: run-shop actions reordered to BALL+ / SPD / POW / BALL− (selling is least wanted and was too easy to hit); missed button presses when a frame overran (late game, menu) — `main.c` now detects key edges against its own last read instead of SMSlib's per-VBlank copy.
- ✅ Review fixes: debug corrupt/erase no longer undone by the next save; between-runs boot no longer builds the head-start run; checksum is mod-256 Fletcher (0x00/0xFF flips caught, 5× faster; format version 2); save_pack 709k → 212k T; timed autosave on a frame with no sim tick.
- ✅ A save takes about 3.5 frames, so the timed autosave waits for a stage clear after 30 s (fallback 2 minutes) to hide the hitch (design.md §6).
- ✅ Head-start freeze (after Phase 8): starting a run at stage 96 took 2.3 s, now 0.27 s (ROM table of stage values, `stage_table.c`). Closing the menu after a prestige purchase mid-run took up to 5.7 s late game, now 0.1 s (`meta_reapply` refreshes only what the modifiers change). design.md §4 rule 5.
- ✅ PR review fixes: saves carry tuning fingerprints so retuning reaches old saves (format version 4); the slow references (`econ_stage_slow`, `prestige_points`) use the closed form again, so tests compare independent code; `make stage-table` no longer links the table it replaces; PP_GROWTH sits next to PRESTIGE_MIN_STAGE in economy.h; prestige.c moved to bank 2 (bank 1 was down to 348 bytes); the bot reads the cached PP gain.
- ✅ Same cause, also fixed: prestige modifiers took 1.5 s at damage/cash level 100 (now 1.3 frames), PP gain 1.0 s at stage 300, prestige and star prices stepped per level. All cached and stepped on change, tested against a slow recompute, and saved (save format version 3).
- ✅ Test build: the Z80 test program had outgrown 64KB (code past 0xC000, data past the top). It's now two programs (core/bignum/sim and economy/prestige/save, about 8KB headroom each), tests share one set of scratch game state (`tests.h`), check-map also checks the data end (including initialised data), and the Makefile deletes a target whose recipe failed (`.DELETE_ON_ERROR`). Sharing state exposed a leak: a new run kept the last run's price checkpoints, which then went into the save; `econ_new_run` now clears them.

**Exit:** turn the emulator off and on and carry on; a deliberately corrupted save recovers from the other slot. ✅ Played by the user in Emulicious: autosave and save on pause, power cycle, corruption recovery, erase, prestige then quit reopens the shop.

## Phase 9 — Content & juice
- ✅ Level pipeline: text grids in `levels/`, `tools/levelc.c` compiles them into ROM bank 3 (checked, regenerated by make), shuffled stage order with no repeats, tests and goldens (design.md §3 "Levels"). Four hand-typed levels.
- Visual level editor `tools/level-editor.html` (user decision): open the levels/ folder in Chrome or Edge, paint bricks in the game's look with mirroring, box fill and undo, trace or auto-fill from an image, save in place (design.md §3 "Levels"). User-tested: levels 05–18 were made with it.
- ✅ Level balance (automatic): per-level HP and pay scales measured against the procedural layout, regenerated by make, so every layout clears in about the same time and pays the same per second; the bot run is back on the tuned curve (design.md §3 "Levels").
- Abstract and silhouette levels, made in the editor. User decision: after the game is complete end to end.
- ✅ Freeze at stage 37 (NMOS `ld a,i` bug in `__critical`, fixed with `--nmos-z80`). User-tested: 12+ hours of play with no freeze; balance after the level balance pass is fine.
- ✅ Loading screen (user request): title image, name, progress bar and brick frame while boot generates the tiles (design.md §7 "Loading screen"). The image is a PNG converted at build time (`tools/imgc.c`, user request in Phase 10), drawn by the user.
- ✅ GLOSSARY page in the Pause menu (user request): every abbreviation on screen and the number suffixes. Approved by the user.
- DEBUG: NEXT STAGE item, to step through layouts in the game.
- ✅ PSG sound effects: own player in the VBlank interrupt, effects as step tables (user decision over PSGlib + tracker); hit, break, cash, diamond, stage clear, buy, sell, deny, move, prestige (design.md §7 "Sound"). Played by the user: fine for now; tuning may follow longer play. Music: later, maybe PSGlib.
- ✅ OPTIONS page in the Pause menu (user request): sound on/off, volume, RESET GAME (confirm with a second press); options saved in SRAM apart from the game. User-tested: settings survive a power cycle, reset works.
- ✅ Effects for breaking bricks (Phase 7: flash, debris).
- ✅ Prestige screen flash (fade to white and back) with a SCREEN FLASHES option. A stage-clear flash was tried and dropped by the user (design.md §7).

## Phase 10 — Polish & release
- Name: **Bustin' Balls** (user decision). Screens, ROM header, docs, the ROM (`bustinballs.sms`) and the PC tools (`bustinballs-sim` etc.) renamed; code prefixes (`bb_`) unchanged.
- Second emulator: Mesen 2 (`make run EMU=mesen`, with `TV=pal` as before). Headless Lua runs (`--testRunner`) confirm NTSC/PAL detection there. Mesen's uninitialised-read warnings led to a real bug: every sound request had been garbage since Phase 9 (SDCC miscompile of `__critical` with `--nmos-z80`, `docs/sdcc-bugs/` #3): the missing hit ticks and the random "sirens". Fixed by dropping the critical section. Needs a listen and a play in Mesen by the user.
- ✅ `make timing`: frame timing of the debug ROM in Mesen, headless and repeatable (design.md §4 "Frame timing"). Findings: late game (256 owned) runs at about half speed on NTSC and PAL; stage clears hitch; boot took 14.7 s.
- ✅ Boot: tiles drawn at build time (`tools/tilec.c`): 14.7 s -> about 2.8 s to play, with the title held 2 s (design.md §7 "Loading screen").
- ✅ Stage-clear hitch 1.03M -> 0.81M T (field building, layout pick). The rest is bignum economy maths.
- ✅ Per-tick budget: `step_ball` in Z80 assembly (user decision; the 12-ball pool stays). Late game (256 owned) NTSC 57 passes a second (was 32), PAL 47.6 of 50; the remaining 4-5% overruns were mostly the HUD refresh (design.md §4 "Frame timing").
- ✅ HUD refresh 50k -> 8k T: values redrawn only when they change, cheaper number formatting (Z80 assembly for bignum's division loops). Late game NTSC 59.5 passes a second, PAL 50.0 of 50, under 1% overrun.
- ✅ Levels: 20 hand-made layouts (user).
- ✅ Promo: `make shots` (screenshots of the debug ROM in Mesen, headless) and the itch page text (`itchio.html`); box, cartridge, cover and banner art mocked up on a design canvas.
- ✅ Tile balls (user design, from a browser mock-up): decoy 2x2 dots for hidden balls and tracers where hidden hits land, in background tiles; budgeted by scanline so they never drop frames (design.md §7 "Tile balls").
- ✅ Release 1.0: the ROM header version set to 1.0 and the release ROM (`build/sms/bustinballs.sms`) published on itch with `itchio.html` and the shots in `assets/itch/`.
- ✅ HELP page in the pause menu (user request): the concept and the controls, starting with Pause opening the menu. Every boot (saved game or not) and RESET GAME open the menu on it (design.md §7).
- ✅ README brought up to date (toolchain, every build target, releasing); the player's manual is the itch page text (`itchio.html`) and the in-game HELP page.
- ✅ PAL (design.md §5 "PAL"): the region is detected at boot and timing steps by 50 or 60 frames per second: same game speed, autosave interval, buy repeat, brick redraw rate and sound effect lengths. The DEBUG page shows the TV system. User-tested in NTSC and PAL (`make run TV=pal`).
- ✅ Diamond and stage-clear sounds made distinct (twinkle vs fanfare), (user request, design.md §7 "Sound"). Approved by the user. A DIA label blink was added with it, then removed (user: it looked like a bug).
- ✅ DEBUG page only in the debug ROM (`make sms DEBUG=1`, `make run DEBUG=1`; design.md §7 "Debug ROM"). The release ROM leaves out the page, profiler, auto-buy and the bot.
- ✅ Bank 0 room: `world.c` split, its setup half moved to bank 3 (`world_setup.c`): bank 0 free went from 362 bytes to about 3.7KB (design.md §7 "ROM layout").

## Phase 11 — Spark port (built, steps 1–6)
- ✅ Step 1 (core on Spark): headless build of `src/core` via the Spark SDK template (`src/spark/`), guarded banking pragmas (Spark 0/1/2 = SMS 1/2/3, fixed = last bank), fixed-bank 32-bit helpers (`sdcc32.s`, SDCC's are in `_HOME` which Spark crt0 does not copy). Seeded boot + 1000-tick simulation + save round trip verified in Spark.Sre against the PC/Z80 goldens (`test_boot_golden`, `core_checksum` 0x3930/0xA9C0); `make spark` builds it when the franklyn-spark sibling checkout is present, and `make lint` ties the bank pragmas to the SMS bank lists.
- Decisions (owner, 2026-12-13, design.md §8): 24×24 field kept; tile balls dropped on Spark; single-slot saves; no Spark-only additions in v1.
- ✅ Step 2 (field and balls): brick tiles converted to Spark packed 4bpp (`tools/convert_spark_tiles.mjs`), field on the main layer with sweep/dirty redraw and hit-flash/debris effects, ball sprites; a stage plays and clears (verified headless: stage 1 → 2, zero dropped VRAM writes, CPU ~8%/frame at one ball). No input yet — the idle game plays itself.
- ✅ Step 3 (HUD/run shop/pause menu): side panel with run shop (buy/sell/upgrade, bulk amounts, hold-to-repeat), pause menu with all six release pages (prestige with palette flash, PP upgrades, diamond unlocks/stars, options, glossary, help), game running behind the menu, boot opens on HELP. Draws-first loop (VRAM work in VBlank before input/sim), panel+menu banked in Spark bank 1, menu rows composed in RAM and DMA'd. Verified headless with scripted input (buy/sell, page navigation, zero dropped VRAM writes). Sound calls were still stubs; no DEBUG page yet.
- ✅ Step 3 review fixes (PR #3): flash's final step restores the base palette; menu text clears on close; panel updates beside the open menu; menu VRAM work deferred into VBlank (ordered port writes before DMA); bulk buys cancelled on menu open; `rb_right` keeps the exponent.
- ✅ Step 4 (saves): single Spark save-service payload (768-byte core slot + 5-byte options block), boot load including between-runs shop saves, menu/permanent-purchase/post-prestige writes, OPTIONS persistence, timed autosave, and RESET GAME preserving options. Verified headless with a file-backed save root across restart and reset, zero dropped VRAM writes.
- ✅ Step 4 review fixes: unreadable boot saves block writes rather than being overwritten; failed writes stay dirty, retry on spare frames and surface in the menu status row; the boot check reuses the shadow payload instead of a second 768-byte buffer; shop price/refund formatting moved out of VBlank; prestige flash leaves the menu-background palette alone and stops when flashes are disabled mid-flash; mutable file-scope state is zero-initialised with explicit defaults; `text_right` keeps the tail of over-long fixed-width values. Headless coverage now includes autosave timing, all options, the prestige between-runs round trip and injected read/write failures.
- ✅ Step 5 (sound): the ten SMS effects ported to `spark/music.h` effect streams (`src/spark/src/c/sound.c`) on the same channels and priorities, with instrument fade for SMS volume decay, equal-tempered notes, frequency slides for hit/buy/sell and Spark noise preset 5 for brick breaks. OPTIONS sound enable and LOW/MED/HIGH map to the Flair master volume (0/4/8/15) and sync every frame; `sound_init` resets the player before options load and `sound_update` runs per frame. To make room for libspark's ~3 KB fixed-bank player, the boot self-checks and sound moved to Spark bank 2 and the prestige flash to bank 0. Verified with `make -j8 test`, `make spark` and the headless check (zero dropped VRAM writes).
- ✅ Step 6 (title and pool): the SMS loading screen ported to Spark (title image converted by `tools/convert_spark_title.mjs` into Spark bank 3; cartridge bank count 5, bank 4 fixed), held ~2 s with the boot checks behind it. Real-ball pool raised to **32** by measurement (`tools/pool-bench`): ~53–56% CPU over 600-frame runs with no lost ticks; at 48 balls it averaged 68–72% and missed frames in steady play; reaching it took composing field/panel/sprite rows in the CPU section and DMA-ing only in VBlank (late DMAs silently cost ticks before), plus direct sprite-table fills. Verified by frame capture (title bar fill, panel/field rendering) — the headless check's globals cannot see pixels, and this step found two rendering-only bugs (an SDCC IY-clobber miscompile, `docs/sdcc-bugs/` #5, and a 5-bit green expansion in the title converter). The Spark port is feature-complete for v1; still no DEBUG menu page. Handover: `src/spark/HANDOVER.md`.
- ✅ Post-v1 polish, palette pass (Spark): the SMS 64-colour palettes expanded by bit replication became hand-picked RGB565 (`src/spark/src/c/gfx.c`): true bevel shades for the red/blue/steel brick families, distinct poison green / cash gold / diamond cyan outlines, and softer ball rims with vivid type cores. HUD and menu ball icons got their own bank (5), split from the ball sprites so their 2x2 cores read brighter; the boot font's text bank (15) is loaded explicitly instead of trusting the boot palette; the prestige flash brightens the icon bank too. No tile changed. Verified by frame capture against the previous build; tests, both ROM builds and the Spark headless check stay green.
- ✅ Post-v1 polish, backdrop and balls (Spark, ROADMAP items 2–3): the solid-black gradient became a subtle static vertical ramp generated at boot in 16-line segments (`src/spark/src/c/gradient.c`, bank 2; no ROM table, no permanent RAM buffer), showing through cracks and empty cells. The ball sprites became full-cell 8×8 shaded spheres tinted per type (light/dark shade pairs in sprite palette entries 8–15, generated by `SPARK_BALL_PX` in `tools/convert_spark_tiles.mjs`; HUD icons unchanged), centred with a −4 offset in `gfx_prepare_balls`. Dropping the old 512-byte zero gradient table also freed the fixed bank (16,334 → 15,806 bytes). Verified by frame capture, the headless check and pool-bench (0 dropped VRAM writes); tests stay green.
- ✅ Post-v1 polish, screen shake (Spark, ROADMAP item 4): the main field layer shakes on diamond breaks (8 frames, ±2 px), stage clears and post-prestige run starts (12 frames, ±3 px) while the foreground panel/menu remains fixed. The main layer now wraps on both axes with its full 64×64 tilemap cleared at boot; ball sprite origins receive the same offset once per frame, and opening the menu or switching FLASH & SHAKE off suppresses and exactly recentres the shake. Fixed `_CODE` is 16,092 bytes. Verified headless (wrap flags, bounded main-layer amplitude, fixed foreground, return to zero, sprite-origin pixel locking and active menu suppression) and by pool-bench with 0 dropped VRAM writes. The few-pixel positive-x overlap under transparent panel cells is a deliberate cosmetic acceptance: an exact gutter would mean offsetting the shared main layer (which also carries the menu background) or moving the field a whole tile column, and Spark has no per-layer horizontal clip.
- ✅ Post-v1 polish, spare buttons (Spark, ROADMAP item 5): L/R select the previous/next ball type in the panel, X cycles the bulk amount alongside B, and SELECT opens/closes the menu alongside START; Y remains free. The HELP page and bulk-upgrade text name the new controls. Fixed `_CODE` is 16,160 bytes. Verified headless, including a crafted bulk-unlocked save for X/B cycling.

## Later — Amiga 1200
- Compile the core with a 68k toolchain; build the AGA renderer.
