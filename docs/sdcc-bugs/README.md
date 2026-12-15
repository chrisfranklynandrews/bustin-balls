# SDCC miscompiles found in this project

All bugs below are wrong code generated from valid C.

| # | Bug | 4.5.24 #16497 (dev snapshot, 2026-05-03) | 4.6.0 #16555 (stable) |
|---|---|---|---|
| 1 | `uint32_t x <<= 8` on a stack variable drops a byte | ❌ miscompiled | ❌ **still miscompiled** (report upstream) |
| 2 | Wrong register in `(256u + t) * 32` | ❌ miscompiled | ✅ fixed |
| 3 | `--nmos-z80`: parameter used inside `__critical` read from an unloaded register | (not tested) | ❌ **miscompiled** (report upstream) |
| 4 | A struct field in an argument expression replaced by a constant (`draw_balls`) | (not tested) | ❌ **miscompiled**, no small repro yet |
| 5 | String pointer in IY clobbered by addressing a pointer variable (`prow_text`) | ❌ miscompiled | ❌ **miscompiled**, cut-down repro compiles correctly |

The project now uses **4.6.0**. All workarounds stay in place.

## 1. `uint32_t x <<= 8` on a stack variable drops a byte
- Found by: PC-vs-Z80 cross-check tests (bignum).
- Repro: [shl8_stack.c](shl8_stack.c). Expected `01234500`, got `01230000`.
- Build/run: `sdcc -mz80 shl8_stack.c && ucsim_z80 -I if=outputs[0xff] -G shl8_stack.ihx`
- Generated code copies byte3=byte2, byte2=byte1, then writes **0** into byte1 instead of copying byte0.
- Workaround: `bn_norm` shifts bit by bit.
- Status: still present in SDCC 4.6.0 #16555. Not yet reported to https://sourceforge.net/p/sdcc/bugs/.

## 2. Wrong register when computing `(256u + t) * 32`
- Found by: the ball sprites not appearing on the SMS, and the ball graphic filling the background.
- Source (`src/sms/gfx.c`): `SMS_loadTiles(tilebuf, 256u + t, 32);` in a loop over `t`.
- Generated code (4.5.24):
  ```
  ld  l, c        ; L = t
  ld  b, #0x00    ; should be: ld h, #0x00
  inc h           ; H is stale -> VRAM address is garbage
  add hl, hl      ; x5 (* 32)
  ```
- 4.6.0 generates `ld h, #0x00` correctly.
- Workaround (kept): build all ball tiles in one buffer and upload to the constant address 256 (VRAM 0x2000).

## 3. `--nmos-z80`: a parameter used inside `__critical` comes from an unloaded register
- Found by: Mesen 2 in Phase 10 ("Uninitialized memory read" warnings, then a Lua trace). Heard as missing hit ticks and random "siren" sounds since Phase 9, when `--nmos-z80` went in to fix the freeze.
- Repro: [critical_nmos.c](critical_nmos.c). Compare `sdcc -mz80 --nmos-z80 -S` with `--no-peep` added.
- `sound_play(sfx)`: `sfx` arrives in A; the generated code later reads it from C (`sfx_prio[sfx]`, `req[c] = sfx + 1`) after `call ___sdcc_critical_enter`, but the `ld c,a` that should set C was removed by the peephole optimiser, which treats C as dead across the call (the helper preserves BC, and the code generator relies on that). So every sound request stored whatever the caller left in C, often the brick count, and the player then walked a garbage step pointer through ROM and RAM.
- Workaround: no `__critical` in the project. `sound_play` doesn't need one (see the comment there); the VBlank player also ignores out-of-range requests. Keep `--nmos-z80` anyway: without it a future `__critical` could leave interrupts off for good (the Phase 9 freeze). If a critical section is ever needed, check the generated asm.
- Status: present in SDCC 4.6.0 #16555. Not yet reported to https://sourceforge.net/p/sdcc/bugs/.

## 4. A struct field in an argument expression replaced by a constant
- Found by: reading the generated asm of a `draw_balls` rewrite in Phase 10, before it ever ran.
- Source (`src/sms/main.c`, a loop over `const Ball *b`): `SMS_addSprite(BALL_PX(b->x), BALL_PX(b->y), b->type);` with `#define BALL_PX(v) ((uint8_t)((uint8_t)(((uint16_t)((uint16_t)(v) << 3)) >> 8) - 2u))`. `SMS_addSprite` is SMSlib's macro around `SMS_addSprite_f(y, (x << 8) | tile)`.
- Generated code loaded and shifted `b->x` and loaded `b->type`, but never read `b->y`: the y argument was `xor a,a / add a,#0xfe`, the constant 0 - 2. Every ball would have been drawn on line 254.
- Happens with and without the peephole optimiser (`--no-peep`) and with or without `--nmos-z80`, so it's the code generator. A cut-down copy of the loop compiles correctly; only the full `main.c` shows it.
- Workaround: compute the coordinates into locals first (`uint8_t px = ..., py = ...;`), then call `SMS_addSprite_f(py, (px << 8) | type)`. Checked in the asm.
- Lesson: when rewriting SMS-side code for speed, read the generated asm; the cross-check tests don't cover src/sms.

## 5. A string pointer in IY clobbered by addressing a pointer variable
- Found by: reading VRAM after a Spark panel rewrite (Phase 11 step 6) - every panel label rendered as its first letter followed by tile `0x12` repeated. The headless check's globals all passed; only pixels were wrong.
- Source (`src/spark/src/c/panel.c`, `prow_text`): the row being composed was held in a pointer variable `s_prow`, and the loop walked a `const char *s` storing `s_prow[x * 2u] = *s++`.
- Generated code kept `s` in IY, then used IY to read the `s_prow` variable itself (`ld iy,#_s_prow / inc iy`) and never reloaded or advanced the string pointer: iteration 2 read byte `(_s_prow + 1)` - the high byte of the row buffer's RAM address (`0x12`) - forever.
- A cut-down copy ([iy_clobber.c](iy_clobber.c)) compiles correctly, as with bug 4; only the full panel.c shows it.
- Workaround: address the destination array directly (`s_qdata[s_qcount][...]`, the `PROW` macro), as the menu's `rb_*` helpers already did. Checked in the asm: the string now stays in DE across the address computation.
- Lesson: a pointer variable held across another pointer walk is a hazard pattern; check the asm for any such loop.
