;--------------------------------------------------------
; File Created by SDCC : free open source ISO C Compiler
; Version 4.5.0 #15242 (Mac OS X ppc)
;--------------------------------------------------------
	.module _modsint
	
	.optsdcc -mz80 sdcccall(0)
;--------------------------------------------------------
; Public variables in this module
;--------------------------------------------------------
	.globl __modsint
;--------------------------------------------------------
; special function registers
;--------------------------------------------------------
;--------------------------------------------------------
; ram data
;--------------------------------------------------------
	.area _DATA
;--------------------------------------------------------
; ram data
;--------------------------------------------------------
	.area _INITIALIZED
;--------------------------------------------------------
; absolute external ram data
;--------------------------------------------------------
	.area _DABS (ABS)
;--------------------------------------------------------
; global & static initialisations
;--------------------------------------------------------
	.area _HOME
	.area _GSINIT
	.area _GSFINAL
	.area _GSINIT
;--------------------------------------------------------
; Home
;--------------------------------------------------------
	.area _HOME
;_modsint.c:203: int _modsint (int a, int b) __SDCC_NONBANKED
;	---------------------------------
; Function _modsint
; ---------------------------------
__modsint::
	push	ix
	ld	ix,#0
	add	ix,sp
	dec	sp
;_modsint.c:207: r = (unsigned)(a < 0 ? -a : a) % (unsigned)(b < 0 ? -b : b);
	ld	a, 5 (ix)
	rlca
	and	a,#0x01
	ld	-1 (ix), a
	or	a, a
	jr	Z, 00106$
	xor	a, a
	sub	a, 4 (ix)
	ld	c, a
	sbc	a, a
	sub	a, 5 (ix)
	ld	b, a
	jr	00107$
00106$:
	ld	c, 4 (ix)
	ld	b, 5 (ix)
00107$:
	bit	7, 7 (ix)
	jr	Z, 00108$
	xor	a, a
	sub	a, 6 (ix)
	ld	e, a
	sbc	a, a
	sub	a, 7 (ix)
	ld	d, a
	jr	00109$
00108$:
	ld	e, 6 (ix)
	ld	d, 7 (ix)
00109$:
	push	de
	push	bc
	call	__moduint
	pop	af
	pop	af
;_modsint.c:209: if (a < 0)
	ld	a, -1 (ix)
	or	a, a
	jr	Z, 00102$
;_modsint.c:210: return -r;
	xor	a, a
	sub	a, l
	ld	l, a
	sbc	a, a
	sub	a, h
	ld	h, a
;_modsint.c:212: return r;
00102$:
;_modsint.c:213: }
	inc	sp
	pop	ix
	ret
	.area _HOME
;--------------------------------------------------------
; code
;--------------------------------------------------------
	.area _CODE
	.area _CODE
	.area _INITIALIZER
	.area _CABS (ABS)
