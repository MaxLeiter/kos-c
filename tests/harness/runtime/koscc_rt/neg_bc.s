;; Negate BC in place. -x = 0 - x with borrow through the pair.

	.module rt_neg_bc
	.area _CODE

	.globl _neg_bc

_neg_bc::
	xor	a
	sub	c
	ld	c, a
	sbc	a, a
	sub	b
	ld	b, a
	ret
