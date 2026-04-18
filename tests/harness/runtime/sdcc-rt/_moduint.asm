;--------------------------------------------------------
; File Created by SDCC : free open source ISO C Compiler
; Version 4.5.0 #15242 (Mac OS X ppc)
;--------------------------------------------------------
	.module _moduint
	
	.optsdcc -mz80 sdcccall(0)
;--------------------------------------------------------
; Public variables in this module
;--------------------------------------------------------
	.globl __moduint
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
;_moduint.c:175: _moduint (unsigned int a, unsigned int b) __SDCC_NONBANKED
;	---------------------------------
; Function _moduint
; ---------------------------------
__moduint::
	push	ix
	ld	ix,#0
	add	ix,sp
;_moduint.c:177: unsigned char count = 0;
;_moduint.c:179: while (!MSB_SET(b))
	ld	bc, #0x0
00103$:
	ld	a, 7 (ix)
	rlca
	jr	C, 00117$
;_moduint.c:181: b <<= 1;
	sla	6 (ix)
	rl	7 (ix)
;_moduint.c:182: if (b > a)
	ld	a, 4 (ix)
	sub	a, 6 (ix)
	ld	a, 5 (ix)
	sbc	a, 7 (ix)
	jr	NC, 00102$
;_moduint.c:184: b >>=1;
	srl	7 (ix)
	rr	6 (ix)
;_moduint.c:185: break;
	jr	00117$
00102$:
;_moduint.c:187: count++;
	inc	b
	ld	c, b
	jr	00103$
;_moduint.c:189: do
00117$:
00108$:
;_moduint.c:191: if (a >= b)
	ld	a, 4 (ix)
	sub	a, 6 (ix)
	ld	a, 5 (ix)
	sbc	a, 7 (ix)
	jr	C, 00107$
;_moduint.c:192: a -= b;
	ld	a, 4 (ix)
	sub	a, 6 (ix)
	ld	4 (ix), a
	ld	a, 5 (ix)
	sbc	a, 7 (ix)
	ld	5 (ix), a
00107$:
;_moduint.c:193: b >>= 1;
	srl	7 (ix)
	rr	6 (ix)
;_moduint.c:195: while (count--);
	ld	a, c
	dec	c
	or	a, a
	jr	NZ, 00108$
;_moduint.c:196: return a;
	ld	l, 4 (ix)
	ld	h, 5 (ix)
;_moduint.c:197: }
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
