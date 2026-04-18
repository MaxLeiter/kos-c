;-------------------------------------------------------
; File Created by KCC : free open source ANSI-C Compiler
; Version 4.0.4 (Apr 17 2026) (Mac OS X ppc)
; This file was generated Fri Apr 17 21:17:01 2026
;-------------------------------------------------------
	.module stress
	.optsdcc -mz80
	
;-------------------------------------------------------
; Public variables in this module
;-------------------------------------------------------
	.globl _loop
	.globl _add
	.globl _g
;-------------------------------------------------------
; special function registers
;-------------------------------------------------------
	.area _RSEG (ABS)
	.org 0x0000
;-------------------------------------------------------
; ram data
;-------------------------------------------------------
	.area _DATA
_g::
	.ds 2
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
; Function add
; ---------------------------------
_add_start::
_add:
	ld	hl,#4
	add	hl,sp
	ld	iy,#2
	add	iy,sp
	ld	a,(iy + 0)
	add	a, (hl)
	ld	d,a
	ld	a,(iy + 1)
	inc	hl
	adc	a, (hl)
	ld	e,a
	ld	l, d
	ld	h, e
00101$:
	ret
	_add_end::
.function	_add, _add_start, _add_end
;	---------------------------------
; Function loop
; ---------------------------------
_loop_start::
_loop:
00101$:
	ret
	_loop_end::
.function	_loop, _loop_start, _loop_end
	.area _CODE
	.area _INITIALIZER
	.area _CABS (ABS)
