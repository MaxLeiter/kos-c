;--------------------------------------------------------
; File Created by SDCC : free open source ISO C Compiler
; Version 4.5.0 #15242 (Mac OS X ppc)
;--------------------------------------------------------
	.module _mulint
	
	.optsdcc -mz80 sdcccall(0)
;--------------------------------------------------------
; Public variables in this module
;--------------------------------------------------------
	.globl __mulint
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
;_mulint.c:228: _mulint (int a, int b) __SDCC_NONBANKED
;	---------------------------------
; Function _mulint
; ---------------------------------
__mulint::
	push	ix
	ld	ix,#0
	add	ix,sp
	push	af
;_mulint.c:240: x = (union uu *)&a;
;_mulint.c:241: y = (union uu *)&b;
;_mulint.c:245: t.t = (unsigned char)a * (unsigned char)b;
	ld	h, 4 (ix)
	ld	e, 6 (ix)
	ld	l, #0x00
	ld	d, l
	ld	b, #0x08
00103$:
	add	hl, hl
	jr	NC, 00104$
	add	hl, de
00104$:
	djnz	00103$
	ex	(sp), hl
;_mulint.c:246: t.s.hi += ((unsigned char)a * y->s.hi) + (x->s.hi * (unsigned char)b);
	ld	c, -1 (ix)
	ld	e, 4 (ix)
	ld	h, 7 (ix)
	ld	l, #0x00
	ld	d, l
	ld	b, #0x08
00105$:
	add	hl, hl
	jr	NC, 00106$
	add	hl, de
00106$:
	djnz	00105$
	ld	e, l
	ld	a, 5 (ix)
	ld	h, 6 (ix)
	push	de
	ld	e, a
	ld	l, #0x00
	ld	d, l
	ld	b, #0x08
00107$:
	add	hl, hl
	jr	NC, 00108$
	add	hl, de
00108$:
	djnz	00107$
	pop	de
	add	hl, de
	add	hl, bc
	ld	-1 (ix), l
;_mulint.c:248: return t.t;
	pop	hl
	push	hl
;_mulint.c:249: }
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
