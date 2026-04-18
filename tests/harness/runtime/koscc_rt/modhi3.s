;; __modhi3 — signed (BC % DE) -> HL.
;; C truncation semantics: remainder takes the sign of the dividend.

	.module rt_modhi3
	.area _CODE

	.globl ___modhi3
	.globl _udivmod16
	.globl _neg_bc
	.globl _neg_de
	.globl _neg_hl

___modhi3::
	ld	a, b
	push	af
	bit	7, b
	call	NZ, _neg_bc
	bit	7, d
	call	NZ, _neg_de
	call	_udivmod16
	pop	af
	and	#0x80
	ret	Z
	jp	_neg_hl
