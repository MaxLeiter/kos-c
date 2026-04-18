;--------------------------------------------------------
; File Created by SDCC : free open source ISO C Compiler
; Version 4.5.0 #15242 (Mac OS X ppc)
;--------------------------------------------------------
	.module _divsint
	
	.optsdcc -mz80 sdcccall(0)
;--------------------------------------------------------
; Public variables in this module
;--------------------------------------------------------
	.globl __divsint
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
;_divsint.c:207: _divsint (int x, int y) __SDCC_NONBANKED
;	---------------------------------
; Function _divsint
; ---------------------------------
__divsint::
	push	ix
	ld	ix,#0
	add	ix,sp
	push	af
;_divsint.c:211: r = (unsigned int)(x < 0 ? -x : x) / (unsigned int)(y < 0 ? -y : y);
	ld	a, 5 (ix)
	rlca
	and	a,#0x01
	ld	-2 (ix), a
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
	ld	a, 7 (ix)
	rlca
	and	a,#0x01
	ld	-1 (ix), a
	or	a, a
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
	call	__divuint
	pop	af
	pop	af
;_divsint.c:212: if ((x < 0) ^ (y < 0))
	ld	a, -2 (ix)
	xor	a,-1 (ix)
	jr	Z, 00102$
;_divsint.c:213: return -r;
	xor	a, a
	sub	a, l
	ld	l, a
	sbc	a, a
	sub	a, h
	ld	h, a
;_divsint.c:215: return r;
00102$:
;_divsint.c:216: }
	ld	sp, ix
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
