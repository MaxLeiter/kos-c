;--------------------------------------------------------
; File Created by SDCC : free open source ISO C Compiler
; Version 4.5.0 #15242 (Mac OS X ppc)
;--------------------------------------------------------
	.module _divulong
	
	.optsdcc -mz80 sdcccall(0)
;--------------------------------------------------------
; Public variables in this module
;--------------------------------------------------------
	.globl __divulong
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
;_divulong.c:333: _divulong (unsigned long x, unsigned long y) __SDCC_NONBANKED
;	---------------------------------
; Function _divulong
; ---------------------------------
__divulong::
	push	ix
	ld	ix,#0
	add	ix,sp
;_divulong.c:335: unsigned long reste = 0L;
	ld	hl,#0x0000
	ld	e,l
	ld	d,h
;_divulong.c:339: do
	ld	b, #0x20
00105$:
;_divulong.c:342: c = MSB_SET(x);
	ld	a, 7 (ix)
	rlca
	and	a, #0x01
	ld	c, a
;_divulong.c:343: x <<= 1;
	sla	4 (ix)
	rl	5 (ix)
	rl	6 (ix)
	rl	7 (ix)
;_divulong.c:344: reste <<= 1;
	add	hl, hl
	rl	e
	rl	d
;_divulong.c:345: if (c)
	bit	0, c
	jr	Z, 00102$
;_divulong.c:346: reste |= 1L;
	set	0, l
00102$:
;_divulong.c:348: if (reste >= y)
	ld	a, l
	sub	a, 8 (ix)
	ld	a, h
	sbc	a, 9 (ix)
	ld	a, e
	sbc	a, 10 (ix)
	ld	a, d
	sbc	a, 11 (ix)
	jr	C, 00106$
;_divulong.c:350: reste -= y;
	ld	a, l
	sub	a, 8 (ix)
	ld	l, a
	ld	a, h
	sbc	a, 9 (ix)
	ld	h, a
	ld	a, e
	sbc	a, 10 (ix)
	ld	e, a
	ld	a, d
	sbc	a, 11 (ix)
	ld	d, a
;_divulong.c:352: x |= 1L;
	ld	a, 4 (ix)
	ld	4 (ix), a
	set	0, 4 (ix)
00106$:
;_divulong.c:355: while (--count);
	djnz	00105$
;_divulong.c:356: return x;
	ld	l, 4 (ix)
	ld	h, 5 (ix)
	ld	e, 6 (ix)
	ld	d, 7 (ix)
;_divulong.c:357: }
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
