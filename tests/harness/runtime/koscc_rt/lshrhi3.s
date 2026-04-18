;; __lshrhi3 — logical right shift.

	.module rt_lshrhi3
	.area _CODE

	.globl ___lshrhi3

___lshrhi3::
	ld	h, b
	ld	l, c
	ld	a, e
	and	#0x0f
	ret	Z
1$:
	srl	h
	rr	l
	dec	a
	jr	NZ, 1$
	ret
