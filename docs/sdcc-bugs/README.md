# SDCC miscompiles found in this project

Both bugs below are wrong code generated from valid C.

| # | Bug | 4.5.24 #16497 (dev snapshot, 2026-05-03) | 4.6.0 #16555 (stable) |
|---|---|---|---|
| 1 | `uint32_t x <<= 8` on a stack variable drops a byte | ❌ miscompiled | ❌ **still miscompiled** (report upstream) |
| 2 | Wrong register in `(256u + t) * 32` | ❌ miscompiled | ✅ fixed |

The project now uses **4.6.0**. Both workarounds stay in place.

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
