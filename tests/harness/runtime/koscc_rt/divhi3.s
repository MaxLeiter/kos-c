;; __divhi3 — signed (BC / DE) -> HL.
;; Sign of quotient = xor of dividend/divisor signs; operands are
;; negated to positive before the unsigned core.

	.module rt_divhi3
	.area _CODE

	.globl ___divhi3
	.globl _udivmod16
	.globl _neg_bc
	.globl _neg_de
	.globl _neg_hl

___divhi3::
	ld	a, b
	xor	d
	push	af
	bit	7, b
	call	NZ, _neg_bc
	bit	7, d
	call	NZ, _neg_de
	call	_udivmod16
	ld	h, b
	ld	l, c
	pop	af
	and	#0x80
	ret	Z
	jp	_neg_hl
