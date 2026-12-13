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

## Step 1: core check (current state)

`src/c/main.c` is headless: it runs the seeded boot path
(`world_init` → `meta_init` → `meta_start_run`), 1000 `world_step` ticks,
and a save pack/validate round trip, then parks in the VBlank loop.
Results are published in RAM globals (symbols in `dist/*.noi`, readable
in Spark.Sre's debugger):

| Global | Expected |
|---|---|
| `g_bb_check_rng_1` | `0x3930` (`core_checksum(1, 1000)`, golden) |
| `g_bb_check_rng_2` | `0xA9C0` (`core_checksum(12345, 5000)`, golden) |
| `g_bb_mul_test` / `g_bb_div_test` | `0x242D2080` / `0x006C6144` (`src/asm/sdcc32.s` self-tests) |
| `g_bb_world_checksum` / `g_bb_econ_checksum` | `0x9AFD` / `0xFAE3` (deterministic; no golden — sim tests use fixture levels) |
| `g_bb_save_valid`, `g_bb_done` | `1`, `1` |

`g_bb_done` flips to 1 when the seeded run finishes (about 26 frames in;
the compute before the first VBlank wait overruns the early frames,
which is fine — nothing is displayed yet).

Banks: bank 0 = bignum/economy/levels/field_build/seek/autoplay,
bank 1 = prestige/save, bank 2 = world_setup/level data, bank 3 (fixed) =
world/field/rng/core + this front-end. Per-frame code stays fixed-bank,
as on SMS.

Graphics (step 2 of the port brief) has not started.
