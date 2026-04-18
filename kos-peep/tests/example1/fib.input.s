;-------------------------------------------------------
; File Created by KCC : free open source ANSI-C Compiler
; Version 4.0.4 (Apr 17 2026) (Mac OS X ppc)
; This file was generated Fri Apr 17 21:12:35 2026
;-------------------------------------------------------
	.module fib
	.optsdcc -mz80
	
;-------------------------------------------------------
; Public variables in this module
;-------------------------------------------------------
	.globl _fib
;-------------------------------------------------------
; special function registers
;-------------------------------------------------------
	.area _RSEG (ABS)
	.org 0x0000
;-------------------------------------------------------
; ram data
;-------------------------------------------------------
	.area _DATA
;-------------------------------------------------------
; ram data
;-------------------------------------------------------
	.area _INITIALIZED
;-------------------------------------------------------
; absolute external ram data
;-------------------------------------------------------
	.area _DABS (ABS)
;-------------------------------------------------------
; global & static initialisations
;-------------------------------------------------------
	.area _CODE
	.area _GSINIT
	.area _GSFINAL
	.area _GSINIT
;-------------------------------------------------------
; Home
;-------------------------------------------------------
	.area _CODE
	.area _CODE
;-------------------------------------------------------
; code
;-------------------------------------------------------
	.area _CODE
;	---------------------------------
; Function fib
; ---------------------------------
_fib_start::
_fib:
	push	ix
	ld	ix,#0
	add	ix,sp
	ld	a,(ix + 4)
	sub	a, #0x02
	ld	a,(ix + 5)
	rla
	ccf
	rra
	sbc	a, #0x80
	jp	NC,00102$
	ld	l,(ix + 4)
	ld	h,(ix + 5)
	jp	00103$
00102$:
	ld	l,(ix + 4)
	ld	h,(ix + 5)
	dec	hl
	push	hl
	call	_fib
	pop	af
	ld	e,(ix + 4)
	ld	d,(ix + 5)
	dec	de
	dec	de
	push	hl
	push	de
	call	_fib
	pop	af
	ld	e,l
	ld	d,h
	pop	hl
	add	hl,de
00103$:
	pop	ix
	ret
	_fib_end::
.function	_fib, _fib_start, _fib_end
	.area _CODE
	.area _INITIALIZER
	.area _CABS (ABS)
