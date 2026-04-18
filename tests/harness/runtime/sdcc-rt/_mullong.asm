;--------------------------------------------------------
; File Created by SDCC : free open source ISO C Compiler
; Version 4.5.0 #15242 (Mac OS X ppc)
;--------------------------------------------------------
	.module _mullong
	
	.optsdcc -mz80 sdcccall(0)
;--------------------------------------------------------
; Public variables in this module
;--------------------------------------------------------
	.globl __mullong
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
;_mullong.c:715: _mullong (long a, long b)
;	---------------------------------
; Function _mullong
; ---------------------------------
__mullong::
	push	ix
	ld	ix,#0
	add	ix,sp
;_mullong.c:719: bcast(a)->i.hi *= bcast(b)->i.lo;
	ld	c, 6 (ix)
	ld	b, 7 (ix)
	ld	e, 8 (ix)
	ld	d, 9 (ix)
	push	de
	push	bc
	call	__mulint
	pop	af
	pop	af
	ex	de, hl
	ld	6 (ix), e
	ld	7 (ix), d
;_mullong.c:720: bcast(a)->i.hi += bcast(b)->i.hi * bcast(a)->i.lo;
	ld	c, 10 (ix)
	ld	b, 11 (ix)
	ld	l, 4 (ix)
	ld	h, 5 (ix)
	push	de
	push	hl
	push	bc
	call	__mulint
	pop	af
	pop	af
	pop	de
	add	hl, de
	ld	c, l
	ld	b, h
	ld	6 (ix), c
	ld	7 (ix), b
;_mullong.c:723: bcast(a)->i.hi += bcast(a)->b.b1 * bcast(b)->b.b1;
	ld	e, 5 (ix)
	ld	h, 9 (ix)
	push	bc
	ld	l, #0x00
	ld	d, l
	ld	b, #0x08
00103$:
	add	hl, hl
	jr	NC, 00104$
	add	hl, de
00104$:
	djnz	00103$
	pop	bc
	add	hl, bc
	ld	6 (ix), l
	ld	7 (ix), h
;_mullong.c:725: i12 = bcast(b)->b.b0 * bcast(a)->b.b1;
	ld	e, 8 (ix)
	ld	h, 5 (ix)
	ld	l, #0x00
	ld	d, l
	ld	b, #0x08
00105$:
	add	hl, hl
	jr	NC, 00106$
	add	hl, de
00106$:
	djnz	00105$
	ld	c, l
	ld	b, h
;_mullong.c:726: bcast(b)->bi.i12 = bcast(a)->b.b0 * bcast(b)->b.b1;
	ld	a, 4 (ix)
	ld	e, 9 (ix)
	push	bc
	ld	h, a
	ld	l, #0x00
	ld	d, l
	ld	b, #0x08
00107$:
	add	hl, hl
	jr	NC, 00108$
	add	hl, de
00108$:
	djnz	00107$
	pop	bc
;_mullong.c:729: bcast(b)->b.b3 = ((bcast(b)->bi.i12 += i12) < i12);
	ld	9 (ix), l
	ld	10 (ix), h
	add	hl, bc
	ld	9 (ix), l
	ld	10 (ix), h
	xor	a, a
	sbc	hl, bc
	ld	a, #0x00
	rla
	ld	11 (ix), a
;_mullong.c:731: bcast(a)->i.lo  = bcast(a)->b.b0 * bcast(b)->b.b0;
	ld	e, 4 (ix)
	ld	h, 8 (ix)
	ld	l, #0x00
	ld	d, l
	ld	b, #0x08
00109$:
	add	hl, hl
	jr	NC, 00110$
	add	hl, de
00110$:
	djnz	00109$
	ld	4 (ix), l
	ld	5 (ix), h
;_mullong.c:733: bcast(b)->bi.b0 = 0;
	ld	8 (ix), #0x00
;_mullong.c:735: return a + b;
	ld	a, 4 (ix)
	add	a, 8 (ix)
	ld	l, a
	ld	a, 5 (ix)
	adc	a, 9 (ix)
	ld	h, a
	ld	a, 6 (ix)
	adc	a, 10 (ix)
	ld	e, a
	ld	a, 7 (ix)
	adc	a, 11 (ix)
	ld	d, a
;_mullong.c:736: }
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
