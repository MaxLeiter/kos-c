;; __udivhi3 — unsigned (BC / DE) -> HL.

	.module rt_udivhi3
	.area _CODE

	.globl ___udivhi3
	.globl _udivmod16

___udivhi3::
	call	_udivmod16
	ld	h, b
	ld	l, c
	ret
