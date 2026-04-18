;; Unsigned (BC / DE) -> quotient in BC, remainder in HL.
;; Restoring division: for each of 16 iterations, shift (HL:BC)
;; left by one, tentatively subtract DE from HL, and set the
;; new low bit of BC iff the subtract did not borrow.
;; DE is preserved. Trashes A.

	.module rt_udivmod16
	.area _CODE

	.globl _udivmod16

_udivmod16::
	push	de
	ld	hl, #0
	ld	a, #16
1$:
	sla	c
	rl	b
	adc	hl, hl
	or	a
	sbc	hl, de
	jr	NC, 2$
	add	hl, de
	jr	3$
2$:
	inc	c
3$:
	dec	a
	jr	NZ, 1$
	pop	de
	ret
