;; Negate HL in place.

	.module rt_neg_hl
	.area _CODE

	.globl _neg_hl

_neg_hl::
	xor	a
	sub	l
	ld	l, a
	sbc	a, a
	sub	h
	ld	h, a
	ret
