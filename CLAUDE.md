# CLAUDE.md

Incremental brick-breaker for Sega Master System (later Amiga). Read `docs/design.md` (decisions/open questions) and `docs/phases.md` (roadmap) before design work. Keep both up to date when decisions change.

## Build & test
- `make -j8 test` must pass before calling work done: it runs lint, gcc tests and the same tests on emulated Z80 (ucsim_z80).
- `make -j8 sms` builds `build/sms/ballbreaker.sms`. `make run` opens it in Emulicious (path in `local.mk`).
- Tools: MSYS2 make/gcc (`C:\msys64`), SDCC 4.5 (`C:\Program Files\SDCC\bin`). When calling MSYS2 make from Git Bash, `TMP` can arrive empty; the Makefile falls back to `build/tmp`.
- If gcc exits 1 with no message, check PATH: `C:\msys64\ucrt64\bin` must come before SDCC's bin (DLL clash).

## Core rules (src/core)
- Fixed-width types only (`uint8_t`, `int16_t`, ...). Never plain `int`/`long`/`short`: SDCC int is 16-bit, gcc's is 32-bit.
- No floating point (PC build uses `-mgeneral-regs-only`), no heap, fixed-size arrays.
- Cast narrow arithmetic back explicitly: `(uint16_t)(x << 7)`. gcc promotes to int first.
- Deterministic: the seeded RNG in `rng.c`. Golden values in `tests/test_main.c` are the cross-platform contract. Add golden tests for new simulation code.
- Prefer 8/16-bit maths in hot paths; 32-bit is expensive on Z80.
- No platform headers in core. Platform code goes in `src/sms/` and `src/pc/`.

## SMS notes
- SMSlib is compiled from the submodule's source into `build/smslib` (the prebuilt .lib's calling convention doesn't match SDCC 4.5). Don't modify files inside `third_party/devkitSMS`.
- Frame budget target is NTSC 16.67 ms even though PAL is the reference.
