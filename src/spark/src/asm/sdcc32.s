; sdcc32.s - replacement __mullong / __divulong for the Spark build.
;
; SDCC puts its 32-bit multiply/divide helpers in the _HOME area, which
; Spark's crt0 does not copy to RAM (and spark-bank-image rightly refuses
; to drop them): the SMS crt0 copies _HOME, Spark's does not. The core
; needs both helpers (bignum, economy), and SDCC places even a C
; definition of these names in _HOME, so they are written here in asm
; and pinned to _CODE, the fixed bank.
;
; Calling convention (sdcccall(1), as compiled C calls them):
;   param 1 (32-bit) in E,D,L,H = bytes 0..3 (LSB first)
;   param 2 (32-bit) on the stack, bytes 0..3 at 4(ix)..7(ix) after
;                     the usual push ix / ld ix,0 / add ix,sp frame
;   result in E,D,L,H; stack arguments are the caller's to clean.
;
; Bit loops only. _divulong requires a non-zero divisor, as every core
; caller already guarantees.
;
; Performance: 32 IX-relative iterations are several times slower than
; SDCC's own helpers. Current callers are rare (bignum.c, world_setup.c
; rebalance), so this is fine for now; measure in Spark.Sre before
; step 2 and only optimise (e.g. 16x16 partial products) if profiling
; shows it matters. IY is preserved, and so is EDHL (parameter 1):
; the frame is allocated with BC pushes, not HL/DE arithmetic.

	.module sdcc32

	.globl __mullong
	.globl _bb_mullong
	.globl __divulong

	.area _CODE

; __mullong: low 32 bits of a * b. Frame: ua -12..-9, ub -8..-5, r -4..-1.
; _bb_mullong is the same entry point under a C-friendly name: SDCC
; predeclares _mullong as signed long, so main.c cannot declare it
; uint32_t without conflicting with the builtin.
_bb_mullong:
__mullong:
	push ix
	ld ix, #0
	add ix, sp
	push bc
	push bc
	push bc
	push bc
	push bc
	push bc
	ld -12 (ix), e
	ld -11 (ix), d
	ld -10 (ix), l
	ld -9 (ix), h
	ld a, 4 (ix)
	ld -8 (ix), a
	ld a, 5 (ix)
	ld -7 (ix), a
	ld a, 6 (ix)
	ld -6 (ix), a
	ld a, 7 (ix)
	ld -5 (ix), a
	xor a, a
	ld -4 (ix), a
	ld -3 (ix), a
	ld -2 (ix), a
	ld -1 (ix), a
	ld c, #32
__mul_loop:
	bit 0, -8 (ix)
	jr z, __mul_next
	ld a, -4 (ix)
	add a, -12 (ix)
	ld -4 (ix), a
	ld a, -3 (ix)
	adc a, -11 (ix)
	ld -3 (ix), a
	ld a, -2 (ix)
	adc a, -10 (ix)
	ld -2 (ix), a
	ld a, -1 (ix)
	adc a, -9 (ix)
	ld -1 (ix), a
__mul_next:
	sla -12 (ix)
	rl -11 (ix)
	rl -10 (ix)
	rl -9 (ix)
	srl -5 (ix)
	rr -6 (ix)
	rr -7 (ix)
	rr -8 (ix)
	dec c
	jp nz, __mul_loop
	ld e, -4 (ix)
	ld d, -3 (ix)
	ld l, -2 (ix)
	ld h, -1 (ix)
	ld sp, ix
	pop ix
	ret

; __divulong: a / b. Frame: dividend -20..-17, divisor -16..-13,
; rem -12..-9, q -8..-5, diff -4..-1 (byte -4 also holds the current bit).
__divulong:
	push ix
	ld ix, #0
	add ix, sp
	push bc
	push bc
	push bc
	push bc
	push bc
	push bc
	push bc
	push bc
	push bc
	push bc
	ld -20 (ix), e
	ld -19 (ix), d
	ld -18 (ix), l
	ld -17 (ix), h
	ld a, 4 (ix)
	ld -16 (ix), a
	ld a, 5 (ix)
	ld -15 (ix), a
	ld a, 6 (ix)
	ld -14 (ix), a
	ld a, 7 (ix)
	ld -13 (ix), a
	xor a, a
	ld -12 (ix), a
	ld -11 (ix), a
	ld -10 (ix), a
	ld -9 (ix), a
	ld -8 (ix), a
	ld -7 (ix), a
	ld -6 (ix), a
	ld -5 (ix), a
	ld c, #32
__div_loop:
	xor a, a
	ld -4 (ix), a
	ld a, -17 (ix)
	add a, a
	rl -4 (ix)
	sla -20 (ix)
	rl -19 (ix)
	rl -18 (ix)
	rl -17 (ix)
	sla -12 (ix)
	rl -11 (ix)
	rl -10 (ix)
	rl -9 (ix)
	ld a, -12 (ix)
	or a, -4 (ix)
	ld -12 (ix), a
	sla -8 (ix)
	rl -7 (ix)
	rl -6 (ix)
	rl -5 (ix)
	ld a, -12 (ix)
	sub a, -16 (ix)
	ld -4 (ix), a
	ld a, -11 (ix)
	sbc a, -15 (ix)
	ld -3 (ix), a
	ld a, -10 (ix)
	sbc a, -14 (ix)
	ld -2 (ix), a
	ld a, -9 (ix)
	sbc a, -13 (ix)
	ld -1 (ix), a
	jr c, __div_next
	ld a, -4 (ix)
	ld -12 (ix), a
	ld a, -3 (ix)
	ld -11 (ix), a
	ld a, -2 (ix)
	ld -10 (ix), a
	ld a, -1 (ix)
	ld -9 (ix), a
	set 0, -8 (ix)
__div_next:
	dec c
	jp nz, __div_loop
	ld e, -8 (ix)
	ld d, -7 (ix)
	ld l, -6 (ix)
	ld h, -5 (ix)
	ld sp, ix
	pop ix
	ret
