;; Negate DE in place.

	.module rt_neg_de
	.area _CODE

	.globl _neg_de

_neg_de::
	xor	a
	sub	e
	ld	e, a
	sbc	a, a
	sub	d
	ld	d, a
	ret
