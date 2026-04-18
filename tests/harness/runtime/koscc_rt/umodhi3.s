;; __umodhi3 — unsigned (BC % DE) -> HL.

	.module rt_umodhi3
	.area _CODE

	.globl ___umodhi3
	.globl _udivmod16

___umodhi3::
	call	_udivmod16
	ret
