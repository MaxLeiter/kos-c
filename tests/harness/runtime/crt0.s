;; Minimal halt-with-result crt0 for the kos-c differential harness.
;;
;; Loaded at 0x0100 by kos_runner. On entry SP is whatever
;; asic_init left it; we reset to a known high address below the
;; result cells (0xFD00..0xFD0F), zero _DATA, copy _INITIALIZER →
;; _INITIALIZED, run _GSINIT, then call main(). When main() returns
;; we fall through to a `halt` so the runner's execute loop exits
;; even when a test program forgot to call KOS_TEST_DONE().
;;
;; The area-ordering block mirrors SDCC's shipped crt0 so l__DATA,
;; l__INITIALIZER and the _GSINIT chain resolve the same way
;; regardless of which compiler produced the other objects.

	.module crt0
	.globl _main
	.globl l__DATA
	.globl s__DATA
	.globl l__INITIALIZER
	.globl s__INITIALIZER
	.globl s__INITIALIZED

	.area _HEADER (ABS)
	.org 0x0100
	;; Stack top sits just below the result cells at 0xFD00 so pushes
	;; grow down into 0xFCFE..0x???? without trampling kos_test_result
	;; or kos_test_status. 0xFD bytes of stack is plenty for the
	;; single-threaded unit tests we run here.
	ld sp, #0xfcfe
	call gsinit
	call _main
	halt
	;; Safety belt — if the runner ever clears `halted` and resumes,
	;; keep halting so it can't run off into uninitialized memory.
	jr .-1

	;; Ordering of segments for the linker — must come before any area
	;; that our C objects emit into, so this crt0 "defines" the layout.
	.area _HOME
	.area _CODE
	.area _INITIALIZER
	.area _GSINIT
	.area _GSFINAL
	.area _DATA
	.area _INITIALIZED
	.area _BSEG
	.area _BSS
	.area _HEAP

	.area _GSINIT
gsinit::
	;; Zero the uninitialized-data (_DATA) region.
	ld bc, #l__DATA
	ld a, b
	or a, c
	jr Z, crt0_skip_zero
	ld hl, #s__DATA
	ld (hl), #0x00
	dec bc
	ld a, b
	or a, c
	jr Z, crt0_skip_zero
	ld e, l
	ld d, h
	inc de
	ldir
crt0_skip_zero:

	;; Copy initialized globals from ROM image to their RAM slots.
	ld bc, #l__INITIALIZER
	ld a, b
	or a, c
	jr Z, crt0_skip_init
	ld de, #s__INITIALIZED
	ld hl, #s__INITIALIZER
	ldir
crt0_skip_init:

	.area _GSFINAL
	ret
