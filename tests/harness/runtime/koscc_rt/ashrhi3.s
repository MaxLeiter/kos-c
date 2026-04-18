;; __ashrhi3 — arithmetic right shift. Value in BC, count in DE.
;; Count above 15 is masked — undefined in C, so this keeps us safe.

	.module rt_ashrhi3
	.area _CODE

	.globl ___ashrhi3

___ashrhi3::
	ld	h, b
	ld	l, c
	ld	a, e
	and	#0x0f
	ret	Z
1$:
	sra	h
	rr	l
	dec	a
	jr	NZ, 1$
	ret
