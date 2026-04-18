;
; kos_halt.s — externally-linked HALT stub for the kos-c test harness.
;
; kos_test.h's KOS_TEST_DONE() calls this instead of emitting an inline
; asm HALT. That keeps the backend off the inline-asm hook (the
; Z80AsmPrinter has no MCAsmParser) while preserving the halt-with-
; result protocol. Both KCC and kos-cc link this object.
;
; C prototype:  void kos_halt(void);
; ABI-agnostic: no args, no return value; just one opcode and a ret.
;
	.module kos_halt
	.area _CODE

	.globl _kos_halt
_kos_halt:
	halt
	ret
