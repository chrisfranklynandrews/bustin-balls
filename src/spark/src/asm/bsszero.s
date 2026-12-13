; bsszero.s - zero the _DATA area before any core code runs.
;
; Spark's crt0 (like the SMS one) does not clear RAM, and SDCC relies on
; the platform doing it: core function-statics that assume zero-init
; (levels.c's level_pick cache, bignum.c's SCI cache) would otherwise
; start as power-on garbage on real hardware. Emulators that zero RAM
; mask this. Call bb_zero_data() as the very first thing in main().
;
; The range is the linker's s__DATA..s__DATA+l__DATA, which covers every
; file-scope variable (ours, the core's and libspark's) and nothing else:
; the stack sits above it at $1FFF. crt0's two stores before main are
; safe to zero: g_spark_rom_bank zeroes to the bank crt0 selected, and
; g_spark_last_frame is re-read from the frame counter by the wait loop.
;
; No non-zero-initialised mutable data exists in this program (checked:
; the only initialised core static outside const tables is levels.c's
; last_stage = 0), so zeroing _DATA rather than copying an initial
; image is correct here. If a non-zero-initialised variable is ever
; added, this must become a copy from the _INITIALIZER image instead.

	.module bsszero

	.globl _bb_zero_data
	.globl s__DATA
	.globl l__DATA

	.area _CODE

_bb_zero_data:
	ld hl, #s__DATA
	ld bc, #l__DATA
__bb_loop:
	xor a, a
	ld (hl), a
	inc hl
	dec bc
	ld a, c
	or a, b
	jr nz, __bb_loop
	ret
