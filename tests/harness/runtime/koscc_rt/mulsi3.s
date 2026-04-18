;; __mulsi3 — (a * b) low 32 bits. Sign-agnostic: for twos-
;; complement the low 32 bits of the product depend only on the
;; low 32 bits of each operand. See project memory `project_i32_libcalls`
;; for stack layout and ABI.

	.module rt_mulsi3
	.area _CODE

	.globl ___mulsi3

___mulsi3::
	push	ix
	ld	ix, #0
	add	ix, sp
	push	de		; ix-2..-1 = a hi half
	push	bc		; ix-4..-3 = a lo half
	ld	hl, #0
	push	hl		; ix-6..-5 = result hi = 0
	push	hl		; ix-8..-7 = result lo = 0
	ld	b, #32
1$:
	bit	0, 4(ix)
	jr	Z, 2$
	ld	a, -8(ix)
	add	a, -4(ix)
	ld	-8(ix), a
	ld	a, -7(ix)
	adc	a, -3(ix)
	ld	-7(ix), a
	ld	a, -6(ix)
	adc	a, -2(ix)
	ld	-6(ix), a
	ld	a, -5(ix)
	adc	a, -1(ix)
	ld	-5(ix), a
2$:
	or	a
	ld	a, -4(ix)
	rla
	ld	-4(ix), a
	ld	a, -3(ix)
	rla
	ld	-3(ix), a
	ld	a, -2(ix)
	rla
	ld	-2(ix), a
	ld	a, -1(ix)
	rla
	ld	-1(ix), a
	or	a
	ld	a, 7(ix)
	rra
	ld	7(ix), a
	ld	a, 6(ix)
	rra
	ld	6(ix), a
	ld	a, 5(ix)
	rra
	ld	5(ix), a
	ld	a, 4(ix)
	rra
	ld	4(ix), a
	dec	b
	jp	NZ, 1$
	ld	l, -8(ix)
	ld	h, -7(ix)
	ld	e, -6(ix)
	ld	d, -5(ix)
	ld	sp, ix
	pop	ix
	ret
