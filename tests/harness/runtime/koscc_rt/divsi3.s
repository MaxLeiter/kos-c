;; __divsi3 — signed 32-bit quotient. See project memory
;; `project_i32_libcalls` for stack layout and ABI.

	.module rt_divsi3
	.area _CODE

	.globl ___divsi3

___divsi3::
	push	ix
	ld	ix, #0
	add	ix, sp
	ld	a, d
	xor	7(ix)
	push	af
	bit	7, d
	jr	Z, 3$
	xor	a
	sub	c
	ld	c, a
	ld	a, #0
	sbc	a, b
	ld	b, a
	ld	a, #0
	sbc	a, e
	ld	e, a
	ld	a, #0
	sbc	a, d
	ld	d, a
3$:
	bit	7, 7(ix)
	jr	Z, 4$
	xor	a
	sub	4(ix)
	ld	4(ix), a
	ld	a, #0
	sbc	a, 5(ix)
	ld	5(ix), a
	ld	a, #0
	sbc	a, 6(ix)
	ld	6(ix), a
	ld	a, #0
	sbc	a, 7(ix)
	ld	7(ix), a
4$:
	push	de		; ix-4..-3 = a hi
	push	bc		; ix-6..-5 = a lo
	ld	hl, #0
	push	hl		; ix-8..-7 = 0
	push	hl		; ix-10..-9 = 0
	ld	b, #32
5$:
	or	a
	ld	a, -6(ix)
	rla
	ld	-6(ix), a
	ld	a, -5(ix)
	rla
	ld	-5(ix), a
	ld	a, -4(ix)
	rla
	ld	-4(ix), a
	ld	a, -3(ix)
	rla
	ld	-3(ix), a
	ld	a, -10(ix)
	rla
	ld	-10(ix), a
	ld	a, -9(ix)
	rla
	ld	-9(ix), a
	ld	a, -8(ix)
	rla
	ld	-8(ix), a
	ld	a, -7(ix)
	rla
	ld	-7(ix), a
	ld	a, -10(ix)
	sub	4(ix)
	ld	l, a
	ld	a, -9(ix)
	sbc	a, 5(ix)
	ld	h, a
	ld	a, -8(ix)
	sbc	a, 6(ix)
	ld	e, a
	ld	a, -7(ix)
	sbc	a, 7(ix)
	ld	d, a
	jr	C, 6$
	ld	-10(ix), l
	ld	-9(ix), h
	ld	-8(ix), e
	ld	-7(ix), d
	set	0, -6(ix)
6$:
	dec	b
	jp	NZ, 5$
	bit	7, -1(ix)
	jr	Z, 7$
	xor	a
	sub	-6(ix)
	ld	-6(ix), a
	ld	a, #0
	sbc	a, -5(ix)
	ld	-5(ix), a
	ld	a, #0
	sbc	a, -4(ix)
	ld	-4(ix), a
	ld	a, #0
	sbc	a, -3(ix)
	ld	-3(ix), a
7$:
	ld	l, -6(ix)
	ld	h, -5(ix)
	ld	e, -4(ix)
	ld	d, -3(ix)
	ld	sp, ix
	pop	ix
	ret
