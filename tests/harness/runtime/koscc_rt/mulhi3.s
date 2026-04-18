;; __mulhi3 — (BC * DE) -> HL, low 16 bits (sign-agnostic).
;; Shift-and-add: process multiplier MSB first, HL accumulates.

	.module rt_mulhi3
	.area _CODE

	.globl ___mulhi3

___mulhi3::
	ld	hl, #0
	ld	a, #16
1$:
	add	hl, hl
	sla	c
	rl	b
	jr	NC, 2$
	add	hl, de
2$:
	dec	a
	jr	NZ, 1$
	ret
