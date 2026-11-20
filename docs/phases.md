# Development Phases

Principle: tackle the biggest unknowns early, prove the fun on PC, and keep the SMS build working from day one so we never fall far behind the hardware.

Each phase has an **exit check** — don't move on until it passes.

---

## Phase 0 — Repo & toolchain
- MSYS2 GCC + make, SDCC, devkitSMS (submodule), Emulicious.
- Makefile targets: `pc-test`, `pc-sim`, `sms`, `z80-test`, `run`.
- A trivial shared core function called from all three builds.

**Exit:** all targets build from a clean checkout; ROM boots in Emulicious; tests pass on gcc and on ucsim_z80.

## Phase 1 — Core foundations
- Fixed-point type for positions/velocities.
- **Big-number type**: add, multiply, compare, multiply by a scalar, format for the HUD. Fuzz-tested on PC against a reference.
- Seeded PRNG.
- Determinism harness: a run is reduced to a checksum; PC and Z80 checksums must match.
- Cycle-count benchmarks under ucsim (cost of a big-number add/multiply, a ball step).

**Exit:** big-number design settled; PC == Z80 checksums; we know roughly how many cycles our core operations cost.

## Phase 2 — Ball & brick simulation
- Logical brick grid with 1×1, 2×1, 2×2 bricks; HP and toughness.
- Ball movement, wall and brick collisions using grid lookup; damage; destruction.
- Poison flag on bricks; cheap Seeking steering.
- Headless `pc-sim`: run N balls for T seconds, report hits and DPS.
- **SMS**: brick tilemap + a handful of sprite balls running the real core. Measure the frame budget in Emulicious's profiler.

**Exit:** the same simulation runs on both; we know how many balls the SMS can step per frame.

## Phase 3 — Ball population model
- Simulated pool + aggregate damage for the owned balls outside the pool (owned ≤ 256).
- Calibrate aggregate damage against full simulation on PC (they should give similar DPS).
- Updating balls in turns across frames, for when the pool is bigger than one frame's budget.

**Exit:** 256 owned balls behave plausibly; SMS stays within the 16.67 ms frame budget.

## Phase 4 — Run economy & stages
- Run currency, buying balls (×1/×10/×20/MAX), speed/power upgrades per type, geometric price curves.
- Stage progression (cleared = all bricks gone) and toughness/reward scaling by brick size and stage; cash bricks; diamond bricks.
- Data tables for ball types and prices.
- Balancing scripts in `pc-sim` (e.g. a "greedy bot" that plays a whole run).

**Exit:** a bot run shows a satisfying ramp that slows to a crawl.

## Phase 5 — Prestige
- Prestige points formula, permanent multipliers, extra capacity, unlocks.
- Diamond shop: per-ball-type stars (permanent multipliers). Separate from the prestige shop, which sells global upgrades.
- Multi-run bot simulation: time to each prestige, how far each run gets.

**Exit:** the first several prestiges feel progressively faster on paper; progression curve documented.

## Phase 6 — PC viewer *(optional, can move earlier)*
- SDL2 or raylib window over the same core: see balls, bricks, debug overlays, live tuning.
- For when the numbers look right but we need to *see* if it's fun.

## Phase 7 — SMS presentation
- HUD mockups → decide bottom vs. side; build it.
- Brick graphics: fill shades, outlines, diamond, cracks, hit flash.
- Ball sprites + flicker/multiplexing strategy.
- **Tile-ball experiment** (4×4 balls in 8×8 tiles, lookup table) — keep or drop depending on the result.
- Input, shop interaction, pause menu (NMI-safe).

**Exit:** a playable SMS build with the full run loop.

## Phase 8 — Saving
- SRAM via devkitSMS mapper, two save slots + checksums, autosave triggers.

**Exit:** turn the emulator off and on and carry on; a deliberately corrupted save recovers from the other slot.

## Phase 9 — Content & juice
- Level formats + simple editor in `tools/`; abstract and silhouette levels.
- PSG sound effects (and maybe music) via PSGlib.
- Effects for breaking bricks and prestiging.

## Phase 10 — Polish & release
- Verify NTSC timing, test in more than one emulator, write the README/manual, release the ROM.

## Later — Amiga 1200
- Compile the core with a 68k toolchain; build the AGA renderer.
