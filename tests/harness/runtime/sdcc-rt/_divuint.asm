;--------------------------------------------------------
; File Created by SDCC : free open source ISO C Compiler
; Version 4.5.0 #15242 (Mac OS X ppc)
;--------------------------------------------------------
	.module _divuint
	
	.optsdcc -mz80 sdcccall(0)
;--------------------------------------------------------
; Public variables in this module
;--------------------------------------------------------
	.globl __divuint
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
;_divuint.c:157: _divuint (unsigned int x, unsigned int y) __SDCC_NONBANKED
;	---------------------------------
; Function _divuint
; ---------------------------------
__divuint::
	push	ix
	ld	ix,#0
	add	ix,sp
;_divuint.c:159: unsigned int reste = 0;
	ld	hl, #0x0000
;_divuint.c:163: do
	ld	b, #0x10
00105$:
;_divuint.c:166: c = MSB_SET(x);
	ld	a, 5 (ix)
	rlca
	and	a, #0x01
	ld	c, a
;_divuint.c:167: x <<= 1;
	sla	4 (ix)
	rl	5 (ix)
;_divuint.c:168: reste <<= 1;
	add	hl, hl
;_divuint.c:169: if (c)
	bit	0, c
	jr	Z, 00102$
;_divuint.c:170: reste |= 1;
	set	0, l
00102$:
;_divuint.c:172: if (reste >= y)
	ld	a, l
	sub	a, 6 (ix)
	ld	a, h
	sbc	a, 7 (ix)
	jr	C, 00106$
;_divuint.c:174: reste -= y;
	ld	a, l
	sub	a, 6 (ix)
	ld	l, a
	ld	a, h
	sbc	a, 7 (ix)
	ld	h, a
;_divuint.c:176: x |= 1;
	ld	a, 4 (ix)
	ld	4 (ix), a
	set	0, 4 (ix)
00106$:
;_divuint.c:179: while (--count);
	djnz	00105$
;_divuint.c:180: return x;
	ld	l, 4 (ix)
	ld	h, 5 (ix)
;_divuint.c:181: }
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
