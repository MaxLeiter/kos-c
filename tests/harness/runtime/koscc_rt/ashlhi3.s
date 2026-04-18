;; __ashlhi3 — left shift.

	.module rt_ashlhi3
	.area _CODE

	.globl ___ashlhi3

___ashlhi3::
	ld	h, b
	ld	l, c
	ld	a, e
	and	#0x0f
	ret	Z
1$:
	add	hl, hl
	dec	a
	jr	NZ, 1$
	ret
