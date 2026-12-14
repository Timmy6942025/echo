	.arch armv8-a+crc
	.file	"base.c"
	.text
	.align	2
	.p2align 4,,15
	.type	huff_enc_init.constprop.0, %function
huff_enc_init.constprop.0:
.LFB48:
	.cfi_startproc
	movi	v31.4s, 0
	stp	x29, x30, [sp, -192]!
	.cfi_def_cfa_offset 192
	.cfi_offset 29, -192
	.cfi_offset 30, -184
	mov	x29, sp
	mov	x2, 512
	stp	x19, x20, [sp, 16]
	.cfi_offset 19, -176
	.cfi_offset 20, -168
	add	x19, sp, 64
	add	x20, sp, 128
	stp	x21, x22, [sp, 32]
	.cfi_offset 21, -160
	.cfi_offset 22, -152
	mov	x21, x1
	mov	w1, 0
	str	x23, [sp, 48]
	.cfi_offset 23, -144
	mov	x23, x0
	stp	q31, q31, [x19]
	stp	q31, q31, [x20]
	stp	q31, q31, [x19, 32]
	stp	q31, q31, [x20, 32]
	bl	memset
	movi	v0.4s, 0
	add	x22, x23, 512
	mov	x2, 1024
	mov	w1, 0
	add	x0, x23, 768
	str	q0, [x23, 512]
	stp	q0, q0, [x22, 16]
	stp	q0, q0, [x22, 48]
	stp	q0, q0, [x22, 80]
	stp	q0, q0, [x22, 112]
	stp	q0, q0, [x22, 144]
	stp	q0, q0, [x22, 176]
	stp	q0, q0, [x22, 208]
	str	q0, [x22, 240]
	bl	memset
	mov	x6, x0
	mov	w3, 0
	mov	x2, x21
	add	x1, x21, 256
	.p2align 3,,7
.L3:
	ldrb	w4, [x2]
	cbz	w4, .L2
	ubfiz	x5, x4, 1, 8
	cmp	w3, w4
	csel	w3, w3, w4, ge
	ldrh	w7, [x19, x5]
	add	w8, w7, 1
	strh	w8, [x19, x5]
.L2:
	ldrb	w9, [x2, 1]
	add	x2, x2, 1
	cbz	w9, .L62
	ubfiz	x10, x9, 1, 8
	cmp	w3, w9
	csel	w3, w3, w9, ge
	ldrh	w11, [x19, x10]
	add	w12, w11, 1
	strh	w12, [x19, x10]
.L62:
	ldrb	w13, [x2, 1]
	cbz	w13, .L64
	ubfiz	x14, x13, 1, 8
	cmp	w3, w13
	csel	w3, w3, w13, ge
	ldrh	w15, [x19, x14]
	add	w16, w15, 1
	strh	w16, [x19, x14]
.L64:
	ldrb	w17, [x2, 2]
	cbz	w17, .L66
	ubfiz	x18, x17, 1, 8
	cmp	w3, w17
	csel	w3, w3, w17, ge
	ldrh	w30, [x19, x18]
	add	w0, w30, 1
	strh	w0, [x19, x18]
.L66:
	ldrb	w5, [x2, 3]
	cbz	w5, .L68
	ubfiz	x4, x5, 1, 8
	cmp	w3, w5
	csel	w3, w3, w5, ge
	ldrh	w7, [x19, x4]
	add	w8, w7, 1
	strh	w8, [x19, x4]
.L68:
	ldrb	w9, [x2, 4]
	cbz	w9, .L70
	ubfiz	x10, x9, 1, 8
	cmp	w3, w9
	csel	w3, w3, w9, ge
	ldrh	w11, [x19, x10]
	add	w12, w11, 1
	strh	w12, [x19, x10]
.L70:
	ldrb	w13, [x2, 5]
	cbz	w13, .L72
	ubfiz	x14, x13, 1, 8
	cmp	w3, w13
	csel	w3, w3, w13, ge
	ldrh	w15, [x19, x14]
	add	w16, w15, 1
	strh	w16, [x19, x14]
.L72:
	ldrb	w17, [x2, 6]
	cbz	w17, .L74
	ubfiz	x18, x17, 1, 8
	cmp	w3, w17
	csel	w3, w3, w17, ge
	ldrh	w30, [x19, x18]
	add	w0, w30, 1
	strh	w0, [x19, x18]
.L74:
	add	x2, x2, 7
	cmp	x1, x2
	bne	.L3
	cbz	w3, .L7
	ubfiz	x17, x3, 1, 32
	mov	x0, 0
	sub	x5, x17, #2
	mov	w1, 0
	lsr	x4, x5, 1
	add	x7, x4, 1
	ands	x8, x7, 7
	beq	.L6
	cmp	x8, 1
	beq	.L76
	cmp	x8, 2
	beq	.L77
	cmp	x8, 3
	beq	.L78
	cmp	x8, 4
	beq	.L79
	cmp	x8, 5
	beq	.L80
	cmp	x8, 6
	bne	.L118
.L81:
	add	x9, x19, x0
	add	x10, x20, x0
	ldrh	w11, [x9, 2]
	add	x0, x0, 2
	strh	w1, [x10, 2]
	add	w12, w11, w1
	lsl	w1, w12, 1
.L80:
	add	x13, x19, x0
	add	x14, x20, x0
	ldrh	w15, [x13, 2]
	add	x0, x0, 2
	strh	w1, [x14, 2]
	add	w16, w15, w1
	lsl	w1, w16, 1
.L79:
	add	x18, x19, x0
	add	x3, x20, x0
	ldrh	w30, [x18, 2]
	add	x0, x0, 2
	strh	w1, [x3, 2]
	add	w2, w30, w1
	lsl	w1, w2, 1
.L78:
	add	x5, x19, x0
	add	x4, x20, x0
	ldrh	w7, [x5, 2]
	add	x0, x0, 2
	strh	w1, [x4, 2]
	add	w8, w7, w1
	lsl	w1, w8, 1
.L77:
	add	x9, x19, x0
	add	x10, x20, x0
	ldrh	w11, [x9, 2]
	add	x0, x0, 2
	strh	w1, [x10, 2]
	add	w1, w11, w1
	lsl	w1, w1, 1
.L76:
	add	x12, x19, x0
	add	x13, x20, x0
	ldrh	w14, [x12, 2]
	add	x0, x0, 2
	cmp	x17, x0
	strh	w1, [x13, 2]
	add	w15, w14, w1
	lsl	w1, w15, 1
	beq	.L7
.L6:
	add	x16, x19, x0
	add	x30, x19, x0
	ldrh	w3, [x16, 2]
	add	x2, x19, x0
	add	x7, x19, x0
	add	x15, x20, x0
	add	x12, x19, x0
	ldrh	w8, [x30, 4]
	add	x13, x19, x0
	add	x11, x20, x0
	strh	w1, [x15, 2]
	add	x14, x20, x0
	add	x30, x20, x0
	ldrh	w16, [x2, 6]
	add	x2, x19, x0
	add	x10, x20, x0
	add	w4, w3, w1
	add	x9, x20, x0
	lsl	w18, w4, 1
	ldrh	w3, [x7, 8]
	add	w5, w8, w18
	lsl	w8, w5, 1
	ldrh	w15, [x12, 10]
	add	x12, x20, x0
	add	w1, w16, w8
	strh	w18, [x11, 4]
	lsl	w16, w1, 1
	ldrh	w4, [x13, 12]
	add	w7, w3, w16
	strh	w8, [x14, 6]
	add	x3, x19, x0
	lsl	w14, w7, 1
	ldrh	w18, [x2, 14]
	add	x8, x20, x0
	add	w5, w15, w14
	strh	w16, [x30, 8]
	add	x0, x0, 16
	lsl	w30, w5, 1
	ldrh	w13, [x3, 16]
	cmp	x17, x0
	add	w15, w4, w30
	strh	w14, [x10, 10]
	lsl	w1, w15, 1
	strh	w30, [x9, 12]
	add	w2, w18, w1
	lsl	w16, w2, 1
	strh	w1, [x8, 14]
	add	w4, w13, w16
	strh	w16, [x12, 16]
	lsl	w1, w4, 1
	bne	.L6
.L7:
	mov	x3, 0
	b	.L5
	.p2align 2,,3
.L8:
	add	x3, x3, 1
	cmp	x3, 256
	beq	.L119
.L5:
	ldrb	w19, [x21, x3]
	cbz	w19, .L8
	ubfiz	x17, x19, 1, 8
	ldrh	w1, [x20, x17]
	strh	w1, [x23, x3, lsl 1]
	add	w0, w1, 1
	ldrb	w14, [x21, x3]
	strh	w0, [x20, x17]
	strb	w14, [x22, x3]
	lsl	w7, w14, 16
	cbz	w14, .L11
	ands	w10, w14, 7
	mov	w15, 0
	mov	w5, 0
	beq	.L10
	cmp	w10, 1
	beq	.L82
	cmp	w10, 2
	beq	.L83
	cmp	w10, 3
	beq	.L84
	cmp	w10, 4
	beq	.L85
	cmp	w10, 5
	beq	.L86
	cmp	w10, 6
	beq	.L87
	and	w5, w1, 1
	mov	w15, 1
	lsr	w1, w1, 1
.L87:
	mov	w18, w1
	add	w15, w15, 1
	bfi	w18, w5, 1, 31
	lsr	w1, w1, 1
	mov	w5, w18
.L86:
	mov	w9, w1
	add	w15, w15, 1
	bfi	w9, w5, 1, 31
	lsr	w1, w1, 1
	mov	w5, w9
.L85:
	mov	w30, w1
	add	w15, w15, 1
	bfi	w30, w5, 1, 31
	lsr	w1, w1, 1
	mov	w5, w30
.L84:
	mov	w13, w1
	add	w15, w15, 1
	bfi	w13, w5, 1, 31
	lsr	w1, w1, 1
	mov	w5, w13
.L83:
	mov	w8, w1
	add	w15, w15, 1
	bfi	w8, w5, 1, 31
	lsr	w1, w1, 1
	mov	w5, w8
.L82:
	mov	w12, w1
	add	w15, w15, 1
	bfi	w12, w5, 1, 31
	cmp	w14, w15
	lsr	w1, w1, 1
	mov	w5, w12
	beq	.L114
.L10:
	mov	w2, w1
	ubfx	x16, x1, 1, 1
	bfi	w2, w5, 1, 31
	ubfx	x19, x1, 2, 1
	ubfx	x17, x1, 3, 1
	ubfx	x0, x1, 4, 1
	ubfx	x11, x1, 5, 1
	orr	w4, w16, w2, lsl 1
	ubfx	x10, x1, 6, 1
	add	w15, w15, 8
	ubfx	x18, x1, 7, 1
	cmp	w14, w15
	orr	w9, w19, w4, lsl 1
	lsr	w1, w1, 8
	orr	w30, w17, w9, lsl 1
	orr	w13, w0, w30, lsl 1
	orr	w8, w11, w13, lsl 1
	orr	w12, w10, w8, lsl 1
	orr	w5, w18, w12, lsl 1
	bne	.L10
.L114:
	orr	w11, w7, w5
	str	w11, [x6, x3, lsl 2]
.L120:
	add	x3, x3, 1
	cmp	x3, 256
	bne	.L5
.L119:
	ldr	x23, [sp, 48]
	ldp	x19, x20, [sp, 16]
	ldp	x21, x22, [sp, 32]
	ldp	x29, x30, [sp], 192
	.cfi_remember_state
	.cfi_restore 30
	.cfi_restore 29
	.cfi_restore 23
	.cfi_restore 21
	.cfi_restore 22
	.cfi_restore 19
	.cfi_restore 20
	.cfi_def_cfa_offset 0
	ret
	.p2align 2,,3
.L11:
	.cfi_restore_state
	mov	w11, 0
	str	w11, [x6, x3, lsl 2]
	b	.L120
.L118:
	ldrh	w1, [x19, 2]
	mov	x0, 2
	strh	wzr, [x20, 2]
	lsl	w1, w1, 1
	b	.L81
	.cfi_endproc
.LFE48:
	.size	huff_enc_init.constprop.0, .-huff_enc_init.constprop.0
	.align	2
	.p2align 4,,15
	.type	huff_lengths.constprop.0, %function
huff_lengths.constprop.0:
.LFB49:
	.cfi_startproc
	movi	v23.4s, 0
	mov	w18, w2
	mov	x7, x0
	mov	x9, x1
	add	x2, x0, 1024
	.p2align 3,,7
.L122:
	mov	x1, x0
	ldr	q24, [x0, 16]
	ldr	q30, [x1], 16
	ldp	q26, q27, [x0, 48]
	cmtst	v6.4s, v24.4s, v24.4s
	ldp	q28, q29, [x0, 80]
	add	x0, x0, 128
	cmtst	v0.4s, v30.4s, v30.4s
	ldr	q25, [x1, 16]
	ldr	q5, [x0, -16]
	cmp	x2, x0
	sub	v31.4s, v23.4s, v0.4s
	cmtst	v1.4s, v26.4s, v26.4s
	cmtst	v2.4s, v27.4s, v27.4s
	cmtst	v17.4s, v25.4s, v25.4s
	cmtst	v3.4s, v28.4s, v28.4s
	cmtst	v4.4s, v29.4s, v29.4s
	sub	v7.4s, v31.4s, v6.4s
	cmtst	v16.4s, v5.4s, v5.4s
	sub	v18.4s, v7.4s, v17.4s
	sub	v19.4s, v18.4s, v1.4s
	sub	v20.4s, v19.4s, v2.4s
	sub	v21.4s, v20.4s, v3.4s
	sub	v22.4s, v21.4s, v4.4s
	sub	v23.4s, v22.4s, v16.4s
	bne	.L122
	addv	s30, v23.4s
	fmov	w5, s30
	cbz	w5, .L274
	cmp	w5, 1
	beq	.L275
	mov	x12, 14448
	movi	v26.4s, 0
	mov	x15, -1
	sub	sp, sp, x12
	.cfi_def_cfa_offset 14448
	mov	x3, 6268
	mov	x6, 6256
	mov	x10, 4208
	stp	x29, x30, [sp]
	.cfi_offset 29, -14448
	.cfi_offset 30, -14440
	mov	x29, sp
	mov	w11, 0
	mov	w4, 0
	add	x8, sp, x3
	add	x1, sp, x6
	add	x0, sp, 112
	add	x12, sp, x10
	add	x14, sp, 2160
	stp	x19, x20, [sp, 16]
	mov	w13, w5
	.cfi_offset 19, -14432
	.cfi_offset 20, -14424
	mov	w20, w15
	stp	x21, x22, [sp, 32]
	.cfi_offset 21, -14416
	.cfi_offset 22, -14408
	mov	w22, 1
	stp	x23, x24, [sp, 48]
	stp	x25, x26, [sp, 64]
	stp	x27, x28, [sp, 80]
	.cfi_offset 23, -14400
	.cfi_offset 24, -14392
	.cfi_offset 25, -14384
	.cfi_offset 26, -14376
	.cfi_offset 27, -14368
	.cfi_offset 28, -14360
.L125:
	mov	x23, 0
	mov	w2, 0
	.p2align 3,,7
.L129:
	ldr	w16, [x7, x23, lsl 2]
	cbz	w16, .L128
	sbfiz	x19, x2, 4, 32
	add	w17, w16, w4
	add	x21, x1, x19
	str	w17, [x1, x19]
	str	x15, [x21, 4]
	str	w2, [x0, w2, sxtw 2]
	add	w2, w2, 1
	str	w23, [x8, x19]
.L128:
	add	x23, x23, 1
	ldr	w24, [x7, x23, lsl 2]
	cbz	w24, .L220
	sbfiz	x26, x2, 4, 32
	add	w25, w24, w4
	add	x27, x1, x26
	str	w25, [x1, x26]
	str	x15, [x27, 4]
	str	w2, [x0, w2, sxtw 2]
	add	w2, w2, 1
	str	w23, [x8, x26]
.L220:
	add	x28, x23, 1
	ldr	w30, [x7, x28, lsl 2]
	cbz	w30, .L222
	sbfiz	x3, x2, 4, 32
	add	w5, w30, w4
	add	x6, x1, x3
	str	w5, [x1, x3]
	str	x15, [x6, 4]
	str	w2, [x0, w2, sxtw 2]
	add	w2, w2, 1
	str	w28, [x8, x3]
.L222:
	add	x17, x23, 2
	ldr	w10, [x7, x17, lsl 2]
	cbz	w10, .L224
	sbfiz	x21, x2, 4, 32
	add	w19, w10, w4
	add	x16, x1, x21
	str	w19, [x1, x21]
	str	x15, [x16, 4]
	str	w2, [x0, w2, sxtw 2]
	add	w2, w2, 1
	str	w17, [x8, x21]
.L224:
	add	x24, x23, 3
	ldr	w25, [x7, x24, lsl 2]
	cbz	w25, .L226
	sbfiz	x27, x2, 4, 32
	add	w26, w25, w4
	add	x28, x1, x27
	str	w26, [x1, x27]
	str	x15, [x28, 4]
	str	w2, [x0, w2, sxtw 2]
	add	w2, w2, 1
	str	w24, [x8, x27]
.L226:
	add	x30, x23, 4
	ldr	w5, [x7, x30, lsl 2]
	cbz	w5, .L228
	sbfiz	x6, x2, 4, 32
	add	w3, w5, w4
	add	x17, x1, x6
	str	w3, [x1, x6]
	str	x15, [x17, 4]
	str	w2, [x0, w2, sxtw 2]
	add	w2, w2, 1
	str	w30, [x8, x6]
.L228:
	add	x19, x23, 5
	ldr	w10, [x7, x19, lsl 2]
	cbz	w10, .L230
	sbfiz	x24, x2, 4, 32
	add	w21, w10, w4
	add	x16, x1, x24
	str	w21, [x1, x24]
	str	x15, [x16, 4]
	str	w2, [x0, w2, sxtw 2]
	add	w2, w2, 1
	str	w19, [x8, x24]
.L230:
	add	x25, x23, 6
	ldr	w26, [x7, x25, lsl 2]
	cbz	w26, .L232
	sbfiz	x28, x2, 4, 32
	add	w27, w26, w4
	add	x30, x1, x28
	str	w27, [x1, x28]
	str	x15, [x30, 4]
	str	w2, [x0, w2, sxtw 2]
	add	w2, w2, 1
	str	w25, [x8, x28]
.L232:
	cmp	x23, 249
	add	x23, x23, 7
	bne	.L129
	asr	w4, w2, 1
	sub	w24, w4, #1
	cbz	w4, .L130
	lsl	w5, w24, 1
	add	x25, x0, w4, uxtw 2
	add	w23, w5, 1
	.p2align 3,,7
.L135:
	cmp	w2, w23
	ldr	w21, [x25, -4]
	mov	w5, w23
	ble	.L164
	sbfiz	x6, x21, 4, 32
	mov	w10, w24
	ldr	w19, [x1, x6]
	b	.L134
	.p2align 2,,3
.L276:
	ldr	w27, [x0, w26, sxtw 2]
	sbfiz	x28, x27, 4, 32
	ldr	w30, [x1, x28]
	cmp	w30, w17
	bcc	.L166
	ccmp	w27, w6, 0, eq
	cset	w4, lt
	cmp	w4, 0
	csel	w26, w26, w5, ne
	csel	w6, w27, w6, ne
.L132:
	lsl	w3, w26, 1
	cmp	w19, w17
	add	w5, w3, 1
	bhi	.L133
	ccmp	w21, w6, 4, eq
	ble	.L131
.L133:
	cmp	w5, w2
	str	w6, [x0, w10, sxtw 2]
	mov	w10, w26
	bge	.L131
.L134:
	ldr	w6, [x0, w5, sxtw 2]
	add	w17, w10, 1
	lsl	w26, w17, 1
	cmp	w26, w2
	sbfiz	x16, x6, 4, 32
	ldr	w17, [x1, x16]
	blt	.L276
	mov	w26, w5
	b	.L132
	.p2align 2,,3
.L166:
	mov	w6, w27
	mov	w17, w30
	b	.L132
.L164:
	mov	w10, w24
	.p2align 3,,7
.L131:
	sub	w24, w24, #1
	str	w21, [x0, w10, sxtw 2]
	sub	x25, x25, #4
	cmn	w24, #1
	sub	w23, w23, #2
	bne	.L135
	sub	w21, w2, #2
	sxtw	x19, w2
	add	x17, x1, w2, uxtw 4
	add	x10, x0, x21, lsl 2
	sub	x25, x19, x21
	mov	x24, x7
	lsl	w26, w2, 1
	sub	w16, w2, #2
	str	w13, [sp, 108]
	sub	x7, x10, #4
	sub	w3, w26, w2
	ldr	w19, [sp, 112]
	sub	w2, w2, #1
	mov	w30, w11
	ldr	w28, [x7, x25, lsl 2]
	cmp	w2, 1
	sbfiz	x11, x28, 4, 32
	ldr	w27, [x1, x11]
	beq	.L136
	.p2align 3,,7
.L279:
	mov	w4, 1
	mov	w13, 0
	b	.L140
	.p2align 2,,3
.L277:
	ldr	w21, [x0, w5, sxtw 2]
	sbfiz	x23, x21, 4, 32
	ldr	w23, [x1, x23]
	cmp	w23, w11
	bcc	.L170
	cmp	w21, w6
	ccmp	w23, w11, 0, lt
	cset	w23, eq
	cmp	w23, 0
	csel	w5, w5, w4, ne
	csel	w6, w21, w6, ne
.L137:
	lsl	w4, w5, 1
	cmp	w11, w27
	add	w4, w4, 1
	bcc	.L138
	cmp	w28, w6
	ccmp	w11, w27, 0, gt
	bne	.L139
.L138:
	cmp	w2, w4
	str	w6, [x0, w13, sxtw 2]
	mov	w13, w5
	ble	.L139
.L140:
	ldr	w6, [x0, w4, sxtw 2]
	add	w21, w13, 1
	lsl	w5, w21, 1
	cmp	w2, w5
	sbfiz	x23, x6, 4, 32
	ldr	w11, [x1, x23]
	bgt	.L277
	mov	w5, w4
	b	.L137
	.p2align 2,,3
.L170:
	mov	w6, w21
	mov	w11, w23
	b	.L137
	.p2align 2,,3
.L139:
	cmp	w16, 1
	str	w28, [x0, w13, sxtw 2]
	mov	w5, w16
	ldr	w27, [x10]
	ldr	w21, [sp, 112]
	beq	.L173
	sbfiz	x28, x27, 4, 32
	mov	w4, 1
	ldr	w23, [x1, x28]
	mov	w11, 0
	stp	w21, w16, [sp, 100]
	b	.L145
	.p2align 2,,3
.L278:
	ldr	w21, [x0, w6, sxtw 2]
	sbfiz	x28, x21, 4, 32
	ldr	w28, [x1, x28]
	cmp	w28, w13
	bcc	.L175
	ccmp	w21, w5, 0, eq
	cset	w28, lt
	cmp	w28, 0
	csel	w6, w6, w4, ne
	csel	w5, w21, w5, ne
.L143:
	lsl	w4, w6, 1
	cmp	w23, w13
	add	w4, w4, 1
	bhi	.L144
	cmp	w27, w5
	ccmp	w23, w13, 0, gt
	bne	.L270
.L144:
	cmp	w16, w4
	str	w5, [x0, w11, sxtw 2]
	mov	w11, w6
	ble	.L270
.L145:
	ldr	w5, [x0, w4, sxtw 2]
	add	w21, w11, 1
	lsl	w6, w21, 1
	cmp	w16, w6
	sbfiz	x13, x5, 4, 32
	ldr	w13, [x1, x13]
	bgt	.L278
	mov	w6, w4
	b	.L143
	.p2align 2,,3
.L175:
	mov	w5, w21
	mov	w13, w28
	b	.L143
	.p2align 2,,3
.L270:
	ldp	w21, w5, [sp, 100]
.L142:
	sbfiz	x23, x19, 4, 32
	sbfiz	x6, x21, 4, 32
	str	w27, [x0, w11, sxtw 2]
	ldr	w28, [x1, x6]
	ldr	w27, [x1, x23]
	stp	w21, w20, [x17, 8]
	add	w13, w27, w28
	stp	w13, w19, [x17]
	str	w3, [x10]
	b	.L150
	.p2align 2,,3
.L146:
	str	w3, [x0, x21, lsl 2]
	str	w23, [x0, w5, sxtw 2]
	mov	w5, w4
	cbz	w4, .L147
	ldr	w3, [x0, x21, lsl 2]
.L150:
	sub	w19, w5, #1
	sbfiz	x10, x3, 4, 32
	asr	w4, w19, 1
	ldr	w11, [x1, x10]
	sxtw	x21, w4
	ldr	w23, [x0, x21, lsl 2]
	sbfiz	x6, x23, 4, 32
	ldr	w27, [x1, x6]
	cmp	w27, w11
	bhi	.L146
	cmp	w23, w3
	ccmp	w27, w11, 0, gt
	beq	.L146
.L147:
	mov	x10, x7
	sub	w3, w26, w2
	ldr	w19, [sp, 112]
	sub	x7, x10, #4
	sub	w2, w2, #1
	ldr	w28, [x7, x25, lsl 2]
	cmp	w2, 1
	add	x17, x17, 16
	sub	w16, w16, #1
	sbfiz	x11, x28, 4, 32
	ldr	w27, [x1, x11]
	bne	.L279
.L136:
	sbfiz	x2, x19, 4, 32
	mov	w11, w30
	str	w3, [sp, 112]
	ldr	w13, [x1, x2]
	mov	x7, x24
	add	w10, w13, w27
	ldr	w13, [sp, 108]
	stp	w28, w20, [x17, 8]
	stp	w10, w19, [x17]
.L141:
	str	w3, [sp, 2160]
	mov	w25, 0
	mov	w6, 0
	str	wzr, [sp, 4208]
	mov	w5, 1
	mov	w19, 0
	stp	q26, q26, [x9]
	stp	q26, q26, [x9, 32]
	stp	q26, q26, [x9, 64]
	stp	q26, q26, [x9, 96]
	stp	q26, q26, [x9, 128]
	stp	q26, q26, [x9, 160]
	stp	q26, q26, [x9, 192]
	stp	q26, q26, [x9, 224]
	b	.L155
	.p2align 2,,3
.L280:
	cmp	w25, 0
	mov	w5, w19
	csinc	w4, w25, wzr, ne
	strb	w4, [x9, w21, sxtw]
	cmp	w6, w25
	sub	w19, w5, #1
	csel	w6, w6, w25, ge
	cbz	w5, .L154
.L281:
	sxtw	x17, w19
	ldr	w3, [x14, x17, lsl 2]
	ldr	w25, [x12, x17, lsl 2]
.L155:
	sbfiz	x3, x3, 4, 32
	add	w23, w25, 1
	ldr	w21, [x8, x3]
	add	x17, x1, x3
	sbfiz	x16, x19, 2, 32
	tbz	w21, #31, .L280
	ldr	d27, [x17, 4]
	str	w23, [x12, w19, sxtw 2]
	str	w23, [x12, w5, sxtw 2]
	add	w5, w5, 1
	sub	w19, w5, #1
	str	d27, [x14, x16]
	cbnz	w5, .L281
.L154:
	cmp	w18, w6
	bge	.L121
	cmp	w11, 15
	add	w25, w11, 1
	beq	.L157
	lsl	w4, w22, w11
	mov	w11, w25
	b	.L125
.L173:
	mov	w11, 0
	b	.L142
.L157:
	movi	v0.4s, 0
	cmp	w13, 2
	mov	w1, 1
	stp	q0, q0, [x9]
	stp	q0, q0, [x9, 32]
	stp	q0, q0, [x9, 64]
	stp	q0, q0, [x9, 96]
	stp	q0, q0, [x9, 128]
	stp	q0, q0, [x9, 160]
	stp	q0, q0, [x9, 192]
	stp	q0, q0, [x9, 224]
	ble	.L158
	mov	w8, w1
.L159:
	add	w1, w1, 1
	lsl	w0, w8, w1
	cmp	w0, w13
	blt	.L159
.L158:
	mov	x23, 0
.L161:
	ldr	w12, [x7, x23, lsl 2]
	cbz	w12, .L160
	strb	w1, [x9, x23]
.L160:
	add	x14, x23, 1
	ldr	w15, [x7, x14, lsl 2]
	cbz	w15, .L206
	strb	w1, [x9, x14]
.L206:
	add	x18, x14, 1
	ldr	w20, [x7, x18, lsl 2]
	cbz	w20, .L208
	strb	w1, [x9, x18]
.L208:
	add	x22, x14, 2
	ldr	w26, [x7, x22, lsl 2]
	cbz	w26, .L210
	strb	w1, [x9, x22]
.L210:
	add	x30, x14, 3
	ldr	w24, [x7, x30, lsl 2]
	cbz	w24, .L212
	strb	w1, [x9, x30]
.L212:
	add	x28, x14, 4
	ldr	w11, [x7, x28, lsl 2]
	cbz	w11, .L214
	strb	w1, [x9, x28]
.L214:
	add	x27, x14, 5
	ldr	w2, [x7, x27, lsl 2]
	cbz	w2, .L216
	strb	w1, [x9, x27]
.L216:
	add	x10, x14, 6
	ldr	w6, [x7, x10, lsl 2]
	cbz	w6, .L218
	strb	w1, [x9, x10]
.L218:
	cmp	x14, 249
	add	x23, x14, 7
	bne	.L161
.L121:
	mov	x9, 14448
	ldp	x29, x30, [sp]
	ldp	x19, x20, [sp, 16]
	ldp	x21, x22, [sp, 32]
	ldp	x23, x24, [sp, 48]
	ldp	x25, x26, [sp, 64]
	ldp	x27, x28, [sp, 80]
	add	sp, sp, x9
	.cfi_remember_state
	.cfi_restore 27
	.cfi_restore 28
	.cfi_restore 25
	.cfi_restore 26
	.cfi_restore 23
	.cfi_restore 24
	.cfi_restore 21
	.cfi_restore 22
	.cfi_restore 19
	.cfi_restore 20
	.cfi_restore 29
	.cfi_restore 30
	.cfi_def_cfa_offset 0
	ret
.L130:
	.cfi_restore_state
	ldr	w3, [sp, 112]
	b	.L141
.L274:
	.cfi_def_cfa_offset 0
	.cfi_restore 19
	.cfi_restore 20
	.cfi_restore 21
	.cfi_restore 22
	.cfi_restore 23
	.cfi_restore 24
	.cfi_restore 25
	.cfi_restore 26
	.cfi_restore 27
	.cfi_restore 28
	.cfi_restore 29
	.cfi_restore 30
	movi	v31.4s, 0
	stp	q31, q31, [x9]
	stp	q31, q31, [x9, 32]
	stp	q31, q31, [x9, 64]
	stp	q31, q31, [x9, 96]
	stp	q31, q31, [x9, 128]
	stp	q31, q31, [x9, 160]
	stp	q31, q31, [x9, 192]
	stp	q31, q31, [x9, 224]
	ret
.L275:
	movi	v1.4s, 0
	mov	x10, 0
	mov	w8, w5
	stp	q1, q1, [x9]
	stp	q1, q1, [x9, 32]
	stp	q1, q1, [x9, 64]
	stp	q1, q1, [x9, 96]
	stp	q1, q1, [x9, 128]
	stp	q1, q1, [x9, 160]
	stp	q1, q1, [x9, 192]
	stp	q1, q1, [x9, 224]
.L127:
	ldr	w1, [x7, x10, lsl 2]
	cbz	w1, .L126
	strb	w8, [x9, x10]
.L126:
	add	x0, x10, 1
	ldr	w12, [x7, x0, lsl 2]
	cbz	w12, .L192
	strb	w8, [x9, x0]
.L192:
	add	x14, x0, 1
	ldr	w15, [x7, x14, lsl 2]
	cbz	w15, .L194
	strb	w8, [x9, x14]
.L194:
	add	x18, x0, 2
	ldr	w2, [x7, x18, lsl 2]
	cbz	w2, .L196
	strb	w8, [x9, x18]
.L196:
	add	x13, x0, 3
	ldr	w3, [x7, x13, lsl 2]
	cbz	w3, .L198
	strb	w8, [x9, x13]
.L198:
	add	x4, x0, 4
	ldr	w11, [x7, x4, lsl 2]
	cbz	w11, .L200
	strb	w8, [x9, x4]
.L200:
	add	x6, x0, 5
	ldr	w5, [x7, x6, lsl 2]
	cbz	w5, .L202
	strb	w8, [x9, x6]
.L202:
	add	x17, x0, 6
	ldr	w16, [x7, x17, lsl 2]
	cbz	w16, .L204
	strb	w8, [x9, x17]
.L204:
	cmp	x0, 249
	add	x10, x0, 7
	bne	.L127
	ret
	.cfi_endproc
.LFE49:
	.size	huff_lengths.constprop.0, .-huff_lengths.constprop.0
	.align	2
	.p2align 4,,15
	.type	br_get, %function
br_get:
.LFB32:
	.cfi_startproc
	ldr	w5, [x0, 24]
	mov	x4, x0
	cmp	w5, w1
	blt	.L292
.L283:
	ldr	x3, [x4, 16]
.L285:
	sub	w17, w5, w1
	lsr	x8, x3, x1
	mov	w18, -1
	lsl	w1, w18, w1
	str	x8, [x4, 16]
	bic	w0, w3, w1
	str	w17, [x4, 24]
	ret
	.p2align 2,,3
.L292:
	cmp	w5, 31
	bgt	.L283
	ldr	x6, [x0, 16]
	ldp	x2, x7, [x0]
	b	.L286
	.p2align 2,,3
.L287:
	cmp	x7, x0
	str	x0, [x4]
	ldrb	w15, [x2]
	bls	.L289
	str	x8, [x4]
	cmp	x7, x8
	ldrb	w12, [x2, 1]
	orr	x15, x15, x12, lsl 8
	bls	.L290
	str	x9, [x4]
	cmp	x7, x9
	ldrb	w13, [x2, 2]
	orr	x15, x15, x13, lsl 16
	bls	.L291
	str	x10, [x4]
	ldrb	w14, [x2, 3]
	mov	x2, x10
	orr	x15, x15, x14, lsl 24
.L288:
	lsl	x16, x15, x5
	add	w5, w5, w11
	orr	x6, x16, x6
	cmp	w5, 31
	str	w5, [x4, 24]
	mov	x3, x6
	str	x6, [x4, 16]
	bgt	.L285
.L286:
	cmp	x7, x2
	add	x8, x2, 2
	add	x9, x2, 3
	add	x10, x2, 4
	add	x0, x2, 1
	mov	w11, 32
	bhi	.L287
	mov	x3, x6
	sub	w17, w5, w1
	lsr	x8, x3, x1
	mov	w18, -1
	lsl	w1, w18, w1
	str	w17, [x4, 24]
	bic	w0, w3, w1
	str	x8, [x4, 16]
	ret
	.p2align 2,,3
.L289:
	mov	x2, x0
	mov	w11, 8
	b	.L288
	.p2align 2,,3
.L290:
	mov	x2, x8
	mov	w11, 16
	b	.L288
	.p2align 2,,3
.L291:
	mov	x2, x9
	mov	w11, 24
	b	.L288
	.cfi_endproc
.LFE32:
	.size	br_get, .-br_get
	.align	2
	.p2align 4,,15
	.global	FLZ_error
	.type	FLZ_error, %function
FLZ_error:
.LFB8:
	.cfi_startproc
	adrp	x0, .LANCHOR0
	ldr	x0, [x0, #:lo12:.LANCHOR0]
	ret
	.cfi_endproc
.LFE8:
	.size	FLZ_error, .-FLZ_error
	.align	2
	.p2align 4,,15
	.global	FLZ_stats
	.type	FLZ_stats, %function
FLZ_stats:
.LFB9:
	.cfi_startproc
	str	xzr, [x3]
	str	xzr, [x2]
	str	xzr, [x1]
	str	xzr, [x0]
	ret
	.cfi_endproc
.LFE9:
	.size	FLZ_stats, .-FLZ_stats
	.align	2
	.p2align 4,,15
	.global	FLZ_defaults
	.type	FLZ_defaults, %function
FLZ_defaults:
.LFB10:
	.cfi_startproc
	mov	x4, 15
	mov	x3, 32
	str	wzr, [x0, 40]
	mov	x1, 4
	movk	x4, 0x2, lsl 32
	movk	x1, 0x1, lsl 32
	movk	x3, 0x4, lsl 32
	mov	x2, 2048
	stp	x4, x1, [x0]
	stp	x1, x3, [x0, 16]
	str	x2, [x0, 32]
	ret
	.cfi_endproc
.LFE10:
	.size	FLZ_defaults, .-FLZ_defaults
	.align	2
	.p2align 4,,15
	.global	FLZ_compressBound
	.type	FLZ_compressBound, %function
FLZ_compressBound:
.LFB11:
	.cfi_startproc
	add	x0, x0, 4096
	ret
	.cfi_endproc
.LFE11:
	.size	FLZ_compressBound, .-FLZ_compressBound
	.section	.rodata.str1.8,"aMS",@progbits,1
	.align	3
.LC0:
	.string	"ok"
	.align	3
.LC1:
	.string	"small buffer"
	.align	3
.LC2:
	.string	"oom lits"
	.align	3
.LC3:
	.string	"oom seq"
	.align	3
.LC4:
	.string	"oom hash"
	.align	3
.LC5:
	.string	"oom seq2"
	.align	3
.LC6:
	.string	"oom seq3"
	.align	3
.LC7:
	.string	"header space"
	.text
	.align	2
	.p2align 4,,15
	.global	FLZ_compress
	.type	FLZ_compress, %function
FLZ_compress:
.LFB41:
	.cfi_startproc
	mov	x12, 20960
	adrp	x5, .LC0
	add	x7, x5, :lo12:.LC0
	sub	sp, sp, x12
	.cfi_def_cfa_offset 20960
	adrp	x6, .LANCHOR0
	stp	x29, x30, [sp]
	.cfi_offset 29, -20960
	.cfi_offset 30, -20952
	mov	x29, sp
	str	x7, [x6, #:lo12:.LANCHOR0]
	stp	x19, x20, [sp, 16]
	.cfi_offset 19, -20944
	.cfi_offset 20, -20936
	mov	x20, x0
	stp	x25, x26, [sp, 64]
	.cfi_offset 25, -20896
	.cfi_offset 26, -20888
	mov	x26, x1
	str	x4, [sp, 280]
	stp	x2, x3, [sp, 336]
	cbz	x4, .L2758
.L298:
	ldr	x8, [sp, 344]
	cmp	x8, 31
	bhi	.L299
	adrp	x26, .LC1
	add	x7, x26, :lo12:.LC1
	adrp	x17, .LANCHOR0
	str	x7, [x17, #:lo12:.LANCHOR0]
.L300:
	mov	x19, 0
	mov	x10, 20960
	ldp	x29, x30, [sp]
	mov	x0, x19
	ldp	x19, x20, [sp, 16]
	ldp	x25, x26, [sp, 64]
	add	sp, sp, x10
	.cfi_remember_state
	.cfi_restore 25
	.cfi_restore 26
	.cfi_restore 19
	.cfi_restore 20
	.cfi_restore 29
	.cfi_restore 30
	.cfi_def_cfa_offset 0
	ret
.L299:
	.cfi_restore_state
	add	x0, x26, 1
	bl	malloc
	str	x0, [sp, 272]
	cbz	x0, .L2759
	adrp	x9, .LANCHOR1
	ldr	w10, [x9, #:lo12:.LANCHOR1]
	cbnz	w10, .L303
	adrp	x11, .LANCHOR1
	add	x13, x11, :lo12:.LANCHOR1
	adrp	x14, .LANCHOR2
	add	x15, x14, :lo12:.LANCHOR2
	mov	x7, 0
	add	x16, x13, 16
	mov	w17, 1
	.p2align 3,,7
.L306:
	add	x18, x15, x7, lsl 2
	ldr	w19, [x15, x7, lsl 2]
	mov	w5, 0
	ldr	w25, [x18, 4]
	sub	w30, w25, w19
	cmp	w30, 1
	bls	.L304
	.p2align 3,,7
.L305:
	add	w5, w5, 1
	lsl	w12, w17, w5
	cmp	w30, w12
	bhi	.L305
	and	w5, w5, 255
.L304:
	strb	w5, [x7, x16]
	add	x7, x7, 1
	cmp	x7, 49
	bne	.L306
	add	x6, x14, :lo12:.LANCHOR2
	add	x8, x13, 80
	add	x4, x6, 210
	add	x9, x13, 120
	mov	w3, 1
	.p2align 3,,7
.L309:
	ldrh	w2, [x4]
	mov	w11, 0
	ldrh	w0, [x4, -2]
	sub	w10, w2, w0
	cmp	w10, 1
	bls	.L307
	.p2align 3,,7
.L308:
	add	w11, w11, 1
	lsl	w1, w3, w11
	cmp	w10, w1
	bhi	.L308
	and	w11, w11, 255
.L307:
	strb	w11, [x8], 1
	cmp	x9, x8
	add	x4, x4, 2
	bne	.L309
	mov	w13, 1
	adrp	x14, .LANCHOR1
	str	w13, [x14, #:lo12:.LANCHOR1]
.L303:
	lsr	x15, x26, 1
	add	x16, x15, 8
	lsl	x0, x16, 4
	str	x16, [sp, 264]
	bl	malloc
	mov	x18, x0
	cbz	x0, .L2760
	ldr	x17, [sp, 280]
	mov	x10, 64
	mov	x3, 256
	stp	x21, x22, [sp, 32]
	.cfi_offset 22, -20920
	.cfi_offset 21, -20928
	mov	x21, 1
	movk	x10, 0x80, lsl 32
	movk	x21, 0x2, lsl 32
	mov	x2, 1024
	mov	x1, 4096
	mov	x0, 16384
	stp	x27, x28, [sp, 80]
	.cfi_offset 28, -20872
	.cfi_offset 27, -20880
	mov	x27, 4
	mov	x28, 16
	add	x25, x17, 8
	add	x7, x17, 24
	movk	x27, 0x8, lsl 32
	movk	x28, 0x20, lsl 32
	str	x20, [sp, 12768]
	movk	x3, 0x200, lsl 32
	movk	x2, 0x800, lsl 32
	ldp	w22, w19, [x17]
	movk	x1, 0x2000, lsl 32
	movk	x0, 0x8000, lsl 32
	str	x26, [sp, 12776]
	ldr	w5, [x17, 16]
	ldr	w8, [x17, 32]
	str	w22, [sp, 200]
	str	w19, [sp, 352]
	str	w22, [sp, 12796]
	cmp	w5, 16
	ldp	w30, w12, [x25]
	str	w5, [sp, 152]
	str	w19, [sp, 12792]
	str	w30, [sp, 184]
	str	w12, [sp, 288]
	str	w30, [sp, 12804]
	str	w12, [sp, 12808]
	ldp	w6, w9, [x7]
	str	w8, [sp, 192]
	str	w5, [sp, 12812]
	str	w8, [sp, 12820]
	str	x21, [sp, 12824]
	str	w6, [sp, 292]
	mov	w22, w9
	str	w9, [sp, 12800]
	str	w6, [sp, 12816]
	str	x27, [sp, 12832]
	str	x28, [sp, 12840]
	str	x10, [sp, 12848]
	str	x3, [sp, 12856]
	str	x2, [sp, 12864]
	str	x1, [sp, 12872]
	str	x0, [sp, 12880]
	ble	.L312
	mov	w11, 16
	str	w11, [sp, 152]
	str	w11, [sp, 12812]
.L312:
	ldrsw	x13, [sp, 352]
	mov	x1, 4
	str	x18, [sp, 128]
	ldrb	w4, [sp, 200]
	str	x13, [sp, 160]
	lsl	x0, x13, x4
	bl	calloc
	str	x0, [sp, 12784]
	mov	x28, x0
	ldr	x14, [sp, 128]
	cbz	x0, .L2761
	stp	x23, x24, [sp, 48]
	.cfi_offset 24, -20904
	.cfi_offset 23, -20912
	mov	x24, 9328
	mov	x2, 3440
	add	x19, sp, x24
	mov	w1, 0
	mov	x0, x19
	str	x14, [sp, 128]
	bl	memset
	ldrsw	x15, [sp, 184]
	ldr	x30, [sp, 128]
	cmp	x26, x15
	bcc	.L314
	ldr	w12, [sp, 152]
	mov	w23, w22
	mov	x25, 12768
	add	x8, sp, x25
	str	x30, [sp, 256]
	mov	x17, 0
	ldr	w22, [sp, 352]
	mov	w13, 0
	mov	x11, 0
	mov	x14, 0
	mov	x21, 0
	str	x17, [sp, 176]
	str	w26, [sp, 204]
	sub	w5, w12, #1
	sub	w7, w12, #2
	sxtw	x0, w5
	neg	x6, x7, lsl 2
	add	x9, x7, 1
	add	x24, x0, 14
	sub	w25, w22, #1
	str	w5, [sp, 356]
	sub	w2, w22, #2
	ldr	x22, [sp, 160]
	lsl	x30, x24, 2
	sbfiz	x3, x25, 2, 32
	sub	x16, x30, #4
	sub	x4, x3, x2, lsl 2
	add	x1, x2, 1
	add	x27, x16, x6
	add	x18, x30, x6
	lsl	x10, x9, 2
	add	x17, x8, x27
	add	x12, x8, x18
	mov	x24, x20
	sub	x5, x4, #4
	stp	x4, x15, [sp, 216]
	mov	x20, x26
	mov	x3, x19
	lsl	x26, x1, 2
	mov	x19, x28
	mov	x0, x15
	str	x5, [sp, 208]
	str	x26, [sp, 128]
	stp	x12, x10, [sp, 360]
	str	x17, [sp, 376]
	.p2align 3,,7
.L451:
	ldr	w28, [sp, 204]
	mov	w9, w21
	add	x4, x24, x21
	ldr	w7, [sp, 192]
	ldr	w10, [sp, 152]
	sub	w15, w28, w21
	ldr	w18, [x24, x21]
	cmp	w15, w7
	csel	w15, w15, w7, le
	cmp	w10, 0
	ble	.L673
	mov	x6, 0
	mov	w28, 0
	str	w23, [sp, 160]
	sxtw	x17, w10
	mov	w26, 0
	mov	w27, -1
	.p2align 3,,7
.L328:
	add	x23, x8, x6, lsl 2
	ldr	w12, [x23, 56]
	cbz	w12, .L316
	uxtw	x2, w12
	cmp	x2, x21
	bhi	.L316
	sub	x10, x21, x2
	ldr	w1, [x24, x10]
	add	x7, x24, x10
	cmp	w18, w1
	bne	.L316
	cmp	w12, w15
	csel	w16, w15, w12, cs
	cmp	w16, 7
	ble	.L318
	and	x30, x16, 4294967288
	mov	x1, 0
	sub	x5, x30, #8
	lsr	x23, x5, 3
	add	x2, x23, 1
	ands	x5, x2, 7
	beq	.L321
	cmp	x5, 1
	beq	.L1985
	cmp	x5, 2
	beq	.L1986
	cmp	x5, 3
	beq	.L1987
	cmp	x5, 4
	beq	.L1988
	cmp	x5, 5
	beq	.L1989
	cmp	x5, 6
	beq	.L1990
	ldr	x2, [x24, x10]
	ldr	x5, [x4]
	cmp	x5, x2
	bne	.L2472
	mov	x1, 8
.L1990:
	ldr	x5, [x4, x1]
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x1, 8
.L1989:
	ldr	x5, [x4, x1]
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x1, 8
.L1988:
	ldr	x5, [x4, x1]
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x1, 8
.L1987:
	ldr	x5, [x4, x1]
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x1, 8
.L1986:
	ldr	x5, [x4, x1]
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x1, 8
.L1985:
	ldr	x5, [x4, x1]
	mov	w10, w1
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x1, 8
	cmp	x30, x1
	beq	.L2600
.L321:
	ldr	x5, [x4, x1]
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x1, 8
	ldr	x5, [x4, x1]
	mov	x23, x1
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x1, 8
	ldr	x5, [x4, x1]
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x23, 16
	ldr	x5, [x4, x1]
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x23, 24
	ldr	x5, [x4, x1]
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x23, 32
	ldr	x5, [x4, x1]
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x23, 40
	ldr	x5, [x4, x1]
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x23, 48
	ldr	x5, [x4, x1]
	mov	w10, w1
	ldr	x2, [x7, x1]
	cmp	x5, x2
	bne	.L2472
	add	x1, x23, 56
	cmp	x30, x1
	bne	.L321
.L2600:
	add	w10, w10, 8
	cmp	w16, w10
	ble	.L320
.L323:
	ldrb	w30, [x4, w10, sxtw]
	ldrb	w23, [x7, w10, sxtw]
	cmp	w30, w23
	bne	.L320
	add	w1, w10, 1
	cmp	w16, w1
	ble	.L687
	ldrb	w5, [x4, w1, sxtw]
	ldrb	w2, [x7, w1, sxtw]
	cmp	w5, w2
	bne	.L687
	add	w1, w10, 2
	cmp	w16, w1
	ble	.L687
	ldrb	w30, [x4, w1, sxtw]
	ldrb	w23, [x7, w1, sxtw]
	cmp	w30, w23
	bne	.L687
	add	w1, w10, 3
	cmp	w16, w1
	ble	.L687
	ldrb	w5, [x4, w1, sxtw]
	ldrb	w2, [x7, w1, sxtw]
	cmp	w5, w2
	bne	.L687
	add	w1, w10, 4
	cmp	w16, w1
	ble	.L687
	ldrb	w30, [x4, w1, sxtw]
	ldrb	w23, [x7, w1, sxtw]
	cmp	w30, w23
	bne	.L687
	add	w1, w10, 5
	cmp	w16, w1
	ble	.L687
	ldrb	w5, [x4, w1, sxtw]
	ldrb	w2, [x7, w1, sxtw]
	cmp	w5, w2
	bne	.L687
	add	w1, w10, 6
	cmp	w16, w1
	ble	.L687
	ldrb	w30, [x4, w1, sxtw]
	ldrb	w23, [x7, w1, sxtw]
	cmp	w30, w23
	bne	.L687
	add	w1, w10, 7
	cmp	w16, w1
	ble	.L687
	ldrb	w7, [x7, w1, sxtw]
	add	w16, w10, 8
	ldrb	w5, [x4, w1, sxtw]
	cmp	w5, w7
	csel	w10, w16, w1, eq
.L320:
	cmp	w10, w26
	csel	w27, w27, w6, le
	csel	w28, w28, w12, le
	csel	w26, w26, w10, le
.L316:
	add	x6, x6, 1
	cmp	x6, x17
	bne	.L328
	cmp	w26, 23
	ldr	w23, [sp, 160]
	ble	.L315
	ldr	w15, [sp, 184]
	cmp	w15, w26
	ble	.L334
	add	x0, x21, 4
	cmp	x20, x0
	bcc	.L449
	cmp	w23, 8
	beq	.L2762
.L335:
	ldr	w28, [sp, 200]
	mov	w27, 31153
	movk	w27, 0x9e37, lsl 16
	mul	w26, w18, w27
	neg	w0, w28
	lsr	w4, w26, w0
.L447:
	uxtw	x7, w4
	cmp	w25, 0
	mul	x27, x7, x22
	add	x30, x19, x27, lsl 2
	ble	.L450
	ldr	x12, [sp, 208]
	str	w13, [sp, 168]
	ldr	x13, [sp, 216]
	str	w9, [sp, 160]
	ldr	x2, [sp, 128]
	add	x1, x30, x12
	stp	x11, x14, [sp, 232]
	add	x0, x30, x13
	str	x3, [sp, 248]
	str	x8, [sp, 296]
	bl	memmove
	ldr	x3, [sp, 248]
	ldp	x11, x14, [sp, 232]
	ldr	x8, [sp, 296]
	ldr	w9, [sp, 160]
	ldr	w13, [sp, 168]
.L450:
	add	w1, w9, 1
	str	w1, [x19, x27, lsl 2]
.L449:
	add	x21, x21, 1
.L401:
	ldr	x16, [sp, 224]
	add	x0, x21, x16
	cmp	x20, x0
	bcs	.L451
	mov	x26, x20
	ldr	x23, [sp, 176]
	mov	x28, x19
	cmp	x26, x11
	mov	x27, x11
	ldr	x30, [sp, 256]
	mov	w16, w13
	mov	x18, x14
	mov	x20, x24
	mov	x19, x3
	bls	.L455
.L453:
	mov	x6, x27
	ldp	x24, x27, [sp, 264]
	mov	x21, x18
	adrp	x11, .LC8
	adrp	x10, .LC9
	adrp	x14, .LC10
	adrp	x13, .LC11
	adrp	x4, .LC12
	str	x28, [sp, 152]
	mov	x22, x23
	ldr	q29, [x11, #:lo12:.LC8]
	mov	x25, x18
	mov	x23, x30
	cmp	x21, x24
	mov	w28, w16
	ldr	q28, [x10, #:lo12:.LC9]
	ldr	q27, [x14, #:lo12:.LC10]
	ldr	q26, [x13, #:lo12:.LC11]
	ldr	q25, [x4, #:lo12:.LC12]
	bcs	.L2763
	.p2align 3,,7
.L456:
	lsl	x30, x21, 4
	sub	x17, x26, x6
	add	x8, x23, x30
	mov	w2, -256
	cmp	x17, 8192
	mov	x3, 8192
	csel	x16, x17, x3, ls
	add	x4, x16, x6
	str	w16, [x23, x30]
	mov	w15, w16
	cmp	x4, x6
	str	xzr, [x8, 4]
	add	x18, x21, 1
	strh	w2, [x8, 12]
	strb	w28, [x8, 14]
	strb	wzr, [x8, 15]
	bls	.L457
	sub	x1, x4, x6
	sub	x11, x22, x6
	ands	x10, x1, 3
	mov	x0, x6
	ubfiz	x28, x28, 8, 1
	add	x5, x27, x11
	beq	.L458
	cmp	x10, 1
	beq	.L2019
	cmp	x10, 2
	beq	.L2020
	ldrb	w14, [x20, x6]
	add	x13, x28, w14, uxtw
	add	x0, x6, 1
	ldr	w9, [x19, x13, lsl 2]
	strb	w14, [x5, x6]
	add	w12, w9, 1
	str	w12, [x19, x13, lsl 2]
.L2020:
	ldrb	w30, [x20, x0]
	add	x7, x28, w30, uxtw
	ldr	w6, [x19, x7, lsl 2]
	strb	w30, [x5, x0]
	add	x0, x0, 1
	add	w17, w6, 1
	str	w17, [x19, x7, lsl 2]
.L2019:
	ldrb	w8, [x20, x0]
	add	x2, x28, w8, uxtw
	ldr	w3, [x19, x2, lsl 2]
	strb	w8, [x5, x0]
	add	x0, x0, 1
	cmp	x0, x4
	add	w1, w3, 1
	str	w1, [x19, x2, lsl 2]
	beq	.L2576
.L458:
	ldrb	w13, [x20, x0]
	add	x14, x28, w13, uxtw
	add	x30, x0, 1
	add	x12, x0, 2
	add	x9, x0, 3
	ldr	w7, [x19, x14, lsl 2]
	ldrb	w10, [x20, x30]
	add	x11, x28, w10, uxtw
	strb	w13, [x5, x0]
	add	x0, x0, 4
	ldrb	w17, [x20, x12]
	add	x8, x28, w17, uxtw
	cmp	x0, x4
	add	w6, w7, 1
	ldrb	w3, [x20, x9]
	add	x1, x28, w3, uxtw
	str	w6, [x19, x14, lsl 2]
	ldr	w2, [x19, x11, lsl 2]
	strb	w10, [x5, x30]
	strb	w17, [x5, x12]
	strb	w3, [x5, x9]
	add	w13, w2, 1
	str	w13, [x19, x11, lsl 2]
	ldr	w14, [x19, x8, lsl 2]
	add	w30, w14, 1
	str	w30, [x19, x8, lsl 2]
	ldr	w12, [x19, x1, lsl 2]
	add	w9, w12, 1
	str	w9, [x19, x1, lsl 2]
	bne	.L458
.L2576:
	add	x22, x22, x16
.L457:
	dup	v0.4s, w15
	cmhi	v30.4s, v29.4s, v0.4s
	umaxp	v1.4s, v30.4s, v30.4s
	fmov	x16, d1
	cbnz	x16, .L784
	cmhi	v2.4s, v28.4s, v0.4s
	umaxp	v3.4s, v2.4s, v2.4s
	fmov	x28, d3
	cbnz	x28, .L785
	cmhi	v4.4s, v27.4s, v0.4s
	umaxp	v5.4s, v4.4s, v4.4s
	fmov	x5, d5
	cbnz	x5, .L786
	cmhi	v6.4s, v26.4s, v0.4s
	umaxp	v7.4s, v6.4s, v6.4s
	fmov	x0, d7
	cbnz	x0, .L787
	cmhi	v16.4s, v25.4s, v0.4s
	umaxp	v17.4s, v16.4s, v16.4s
	fmov	x7, d17
	cbnz	x7, .L788
	adrp	x10, .LC13
	ldr	q31, [x10, #:lo12:.LC13]
	cmhi	v18.4s, v31.4s, v0.4s
	umaxp	v19.4s, v18.4s, v18.4s
	fmov	x11, d19
	cbnz	x11, .L789
	adrp	x17, .LC14
	ldr	q20, [x17, #:lo12:.LC14]
	cmhi	v21.4s, v20.4s, v0.4s
	umaxp	v22.4s, v21.4s, v21.4s
	fmov	x8, d22
	cbnz	x8, .L790
	adrp	x6, .LC15
	ldr	q23, [x6, #:lo12:.LC15]
	cmhi	v24.4s, v23.4s, v0.4s
	umaxp	v30.4s, v24.4s, v24.4s
	fmov	x2, d30
	cbnz	x2, .L791
	adrp	x3, .LC16
	ldr	q1, [x3, #:lo12:.LC16]
	cmhi	v2.4s, v1.4s, v0.4s
	umaxp	v3.4s, v2.4s, v2.4s
	fmov	x1, d3
	cbnz	x1, .L792
	adrp	x13, .LC17
	ldr	q4, [x13, #:lo12:.LC17]
	cmhi	v5.4s, v4.4s, v0.4s
	umaxp	v6.4s, v5.4s, v5.4s
	fmov	x14, d6
	cbnz	x14, .L793
	adrp	x15, .LC18
	ldr	q7, [x15, #:lo12:.LC18]
	cmhi	v16.4s, v7.4s, v0.4s
	umaxp	v17.4s, v16.4s, v16.4s
	fmov	x30, d17
	cbnz	x30, .L794
	adrp	x12, .LC19
	ldr	q31, [x12, #:lo12:.LC19]
	cmhi	v0.4s, v31.4s, v0.4s
	umaxp	v18.4s, v0.4s, v0.4s
	fmov	x9, d18
	cbnz	x9, .L795
.L798:
	mov	x5, 48
.L463:
	add	x15, x5, 512
	sub	w5, w21, w25
	ldr	w0, [x19, x15, lsl 2]
	add	w11, w5, 1
	cmp	x26, x4
	mov	w28, 0
	str	w11, [sp, 11572]
	add	w7, w0, 1
	str	w7, [x19, x15, lsl 2]
	bls	.L2764
	mov	x21, x18
	mov	x6, x4
	cmp	x21, x24
	bcc	.L456
.L2763:
	add	x24, x24, 1
	mov	x0, x23
	str	x6, [sp, 128]
	lsl	x1, x24, 4
	bl	realloc
	adrp	x9, .LC8
	adrp	x12, .LC9
	ldr	x6, [sp, 128]
	adrp	x7, .LC10
	adrp	x15, .LC11
	adrp	x5, .LC12
	ldr	q29, [x9, #:lo12:.LC8]
	ldr	q28, [x12, #:lo12:.LC9]
	ldr	q27, [x7, #:lo12:.LC10]
	ldr	q26, [x15, #:lo12:.LC11]
	ldr	q25, [x5, #:lo12:.LC12]
	cbz	x0, .L2765
	mov	x23, x0
	b	.L456
.L795:
	adrp	x16, .LC56
	ldr	q19, [x16, #:lo12:.LC56]
	str	q19, [sp, 128]
	ldrsw	x5, [sp, 128]
	b	.L463
	.p2align 2,,3
.L2472:
	eor	x2, x5, x2
	rbit	x30, x2
	clz	x23, x30
	asr	w10, w23, 3
	add	w10, w10, w1
	b	.L320
	.p2align 2,,3
.L687:
	mov	w10, w1
	b	.L320
.L330:
	ldr	w17, [sp, 184]
	cmp	w17, w26
	bgt	.L449
.L334:
	ldr	w2, [sp, 288]
	cbz	w2, .L352
	add	x15, x0, 1
	cmp	x20, x15
	bcc	.L352
	add	x0, x21, 4
	cmp	x20, x0
	bcc	.L353
	cmp	w23, 8
	beq	.L2766
	ldr	w10, [sp, 200]
	mov	w4, 31153
	movk	w4, 0x9e37, lsl 16
	mul	w18, w18, w4
	neg	w16, w10
	lsr	w17, w18, w16
.L355:
	uxtw	x1, w17
	cmp	w25, 0
	mul	x4, x1, x22
	add	x15, x19, x4, lsl 2
	ble	.L357
	ldr	x0, [sp, 208]
	stp	x11, x14, [sp, 240]
	ldr	x11, [sp, 216]
	add	x1, x15, x0
	str	w9, [sp, 160]
	ldr	x2, [sp, 128]
	str	x4, [sp, 168]
	str	w13, [sp, 232]
	add	x0, x15, x11
	stp	x3, x8, [sp, 296]
	bl	memmove
	ldr	x4, [sp, 168]
	ldp	x11, x14, [sp, 240]
	ldp	x3, x8, [sp, 296]
	ldr	w9, [sp, 160]
	ldr	w13, [sp, 232]
.L357:
	add	w2, w9, 1
	str	w2, [x19, x4, lsl 2]
.L353:
	ldr	w10, [sp, 204]
	add	x15, x21, 1
	add	x4, x24, x15
	ldr	w18, [sp, 192]
	str	w15, [sp, 240]
	ldr	w17, [sp, 288]
	sub	w16, w10, w15
	ldr	w12, [x24, x15]
	cmp	w16, w18
	csel	w10, w16, w18, le
	ldr	w5, [sp, 152]
	cmp	w17, 3
	beq	.L2767
	cmp	w5, 0
	ble	.L709
	mov	w1, 0
	mov	w0, -1
	str	w23, [sp, 160]
	mov	x7, 0
	sxtw	x17, w5
	str	x22, [sp, 232]
	mov	w30, 0
	mov	w22, w1
	str	x19, [sp, 168]
	mov	w23, w0
	str	w13, [sp, 248]
	.p2align 3,,7
.L384:
	add	x19, x8, x7, lsl 2
	ldr	w13, [x19, 56]
	cbz	w13, .L372
	uxtw	x2, w13
	cmp	x2, x15
	bhi	.L372
	sub	x18, x15, x2
	ldr	w16, [x24, x18]
	add	x6, x24, x18
	cmp	w16, w12
	bne	.L372
	cmp	w13, w10
	csel	w16, w10, w13, cs
	cmp	w16, 7
	ble	.L374
	and	x19, x16, 4294967288
	mov	x0, 0
	sub	x5, x19, #8
	lsr	x1, x5, 3
	add	x2, x1, 1
	ands	x5, x2, 7
	beq	.L377
	cmp	x5, 1
	beq	.L2003
	cmp	x5, 2
	beq	.L2004
	cmp	x5, 3
	beq	.L2005
	cmp	x5, 4
	beq	.L2006
	cmp	x5, 5
	beq	.L2007
	cmp	x5, 6
	beq	.L2008
	ldr	x1, [x24, x18]
	ldr	x2, [x4]
	cmp	x2, x1
	bne	.L2480
	mov	x0, 8
.L2008:
	ldr	x2, [x4, x0]
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x0, 8
.L2007:
	ldr	x2, [x4, x0]
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x0, 8
.L2006:
	ldr	x2, [x4, x0]
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x0, 8
.L2005:
	ldr	x2, [x4, x0]
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x0, 8
.L2004:
	ldr	x2, [x4, x0]
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x0, 8
.L2003:
	ldr	x2, [x4, x0]
	mov	w5, w0
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x0, 8
	cmp	x0, x19
	beq	.L2598
.L377:
	ldr	x2, [x4, x0]
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x0, 8
	ldr	x2, [x4, x0]
	mov	x18, x0
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x0, 8
	ldr	x2, [x4, x0]
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x18, 16
	ldr	x2, [x4, x0]
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x18, 24
	ldr	x2, [x4, x0]
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x18, 32
	ldr	x2, [x4, x0]
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x18, 40
	ldr	x2, [x4, x0]
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x18, 48
	ldr	x2, [x4, x0]
	mov	w5, w0
	ldr	x1, [x6, x0]
	cmp	x2, x1
	bne	.L2480
	add	x0, x18, 56
	cmp	x0, x19
	bne	.L377
.L2598:
	add	w5, w5, 8
	cmp	w16, w5
	ble	.L376
.L379:
	ldrb	w19, [x4, w5, sxtw]
	ldrb	w18, [x6, w5, sxtw]
	cmp	w19, w18
	bne	.L376
	add	w0, w5, 1
	cmp	w16, w0
	ble	.L723
	ldrb	w2, [x4, w0, sxtw]
	ldrb	w1, [x6, w0, sxtw]
	cmp	w2, w1
	bne	.L723
	add	w0, w5, 2
	cmp	w16, w0
	ble	.L723
	ldrb	w19, [x4, w0, sxtw]
	ldrb	w18, [x6, w0, sxtw]
	cmp	w19, w18
	bne	.L723
	add	w0, w5, 3
	cmp	w16, w0
	ble	.L723
	ldrb	w2, [x4, w0, sxtw]
	ldrb	w1, [x6, w0, sxtw]
	cmp	w2, w1
	bne	.L723
	add	w0, w5, 4
	cmp	w16, w0
	ble	.L723
	ldrb	w19, [x4, w0, sxtw]
	ldrb	w18, [x6, w0, sxtw]
	cmp	w19, w18
	bne	.L723
	add	w0, w5, 5
	cmp	w16, w0
	ble	.L723
	ldrb	w2, [x4, w0, sxtw]
	ldrb	w1, [x6, w0, sxtw]
	cmp	w2, w1
	bne	.L723
	add	w0, w5, 6
	cmp	w16, w0
	ble	.L723
	ldrb	w19, [x4, w0, sxtw]
	ldrb	w18, [x6, w0, sxtw]
	cmp	w19, w18
	bne	.L723
	add	w0, w5, 7
	cmp	w16, w0
	ble	.L723
	ldrb	w6, [x6, w0, sxtw]
	add	w16, w5, 8
	ldrb	w2, [x4, w0, sxtw]
	cmp	w2, w6
	csel	w5, w16, w0, eq
.L376:
	cmp	w5, w30
	csel	w23, w23, w7, le
	csel	w22, w22, w13, le
	csel	w30, w30, w5, le
.L372:
	add	x7, x7, 1
	cmp	x7, x17
	bne	.L384
	ldr	x19, [sp, 168]
	cmp	w30, 23
	str	w22, [sp, 168]
	ldr	x22, [sp, 232]
	str	w23, [sp, 232]
	ldr	w13, [sp, 248]
	ldr	w23, [sp, 160]
	ble	.L371
.L385:
	ldr	w4, [sp, 288]
	cmp	w4, 2
	cset	w7, lt
	add	w10, w7, 1
.L359:
	ldr	w4, [sp, 184]
	sub	w12, w30, w26
	cmp	w12, w10
	ccmp	w4, w30, 0, ge
	ble	.L2768
	.p2align 3,,7
.L352:
	ldr	x15, [sp, 264]
	cmp	x15, x14
	bls	.L2769
.L402:
	ldr	x2, [sp, 256]
	sub	w6, w9, w11
	lsl	x9, x14, 4
	add	x14, x14, 1
	str	x14, [sp, 232]
	add	x4, x2, x9
	str	w6, [x2, x9]
	stp	w26, w28, [x4, 4]
	strb	wzr, [x4, 15]
	tbnz	w27, #31, .L403
	and	w15, w27, 255
	strb	w15, [x4, 12]
.L404:
	cmp	x21, x11
	strb	w15, [x4, 13]
	strb	w13, [x4, 14]
	bls	.L425
	ubfiz	x18, x13, 8, 1
	ldr	x13, [sp, 176]
	sub	x30, x21, x11
	ands	x10, x30, 3
	mov	x0, x11
	ldr	x9, [sp, 272]
	sub	x1, x13, x11
	add	x16, x9, x1
	beq	.L426
	cmp	x10, 1
	beq	.L2015
	cmp	x10, 2
	beq	.L2016
	ldrb	w14, [x24, x11]
	add	x7, x18, w14, uxtw
	add	x0, x11, 1
	ldr	w5, [x3, x7, lsl 2]
	strb	w14, [x16, x11]
	add	w2, w5, 1
	str	w2, [x3, x7, lsl 2]
.L2016:
	ldrb	w17, [x24, x0]
	add	x12, x18, w17, uxtw
	ldr	w15, [x3, x12, lsl 2]
	strb	w17, [x16, x0]
	add	x0, x0, 1
	add	w30, w15, 1
	str	w30, [x3, x12, lsl 2]
.L2015:
	ldrb	w10, [x24, x0]
	add	x13, x18, w10, uxtw
	ldr	w9, [x3, x13, lsl 2]
	strb	w10, [x16, x0]
	add	x0, x0, 1
	cmp	x0, x21
	add	w1, w9, 1
	str	w1, [x3, x13, lsl 2]
	beq	.L2595
.L426:
	ldrb	w14, [x24, x0]
	add	x2, x18, w14, uxtw
	add	x7, x0, 1
	add	x17, x0, 2
	add	x15, x0, 3
	ldr	w5, [x3, x2, lsl 2]
	ldrb	w30, [x24, x7]
	add	x10, x18, w30, uxtw
	strb	w14, [x16, x0]
	add	x0, x0, 4
	ldrb	w1, [x24, x17]
	add	x14, x18, w1, uxtw
	cmp	x0, x21
	add	w12, w5, 1
	str	w12, [x3, x2, lsl 2]
	ldr	w13, [x3, x10, lsl 2]
	strb	w30, [x16, x7]
	strb	w1, [x16, x17]
	ldrb	w17, [x24, x15]
	add	x7, x18, w17, uxtw
	add	w9, w13, 1
	str	w9, [x3, x10, lsl 2]
	ldr	w2, [x3, x14, lsl 2]
	strb	w17, [x16, x15]
	add	w5, w2, 1
	str	w5, [x3, x14, lsl 2]
	ldr	w12, [x3, x7, lsl 2]
	add	w15, w12, 1
	str	w15, [x3, x7, lsl 2]
	bne	.L426
.L2595:
	ldr	x18, [sp, 176]
	add	x16, x21, x18
	sub	x11, x16, x11
	str	x11, [sp, 176]
.L425:
	mov	w30, 524287
	mov	w2, 48
	cmp	w6, w30
	bhi	.L427
	dup	v31.4s, w6
	adrp	x0, .LC8
	ldr	q30, [x0, #:lo12:.LC8]
	cmhi	v0.4s, v30.4s, v31.4s
	umaxp	v1.4s, v0.4s, v0.4s
	fmov	x10, d1
	cbnz	x10, .L749
	adrp	x13, .LC9
	ldr	q2, [x13, #:lo12:.LC9]
	cmhi	v3.4s, v2.4s, v31.4s
	umaxp	v4.4s, v3.4s, v3.4s
	fmov	x9, d4
	cbnz	x9, .L750
	adrp	x1, .LC10
	ldr	q5, [x1, #:lo12:.LC10]
	cmhi	v6.4s, v5.4s, v31.4s
	umaxp	v7.4s, v6.4s, v6.4s
	fmov	x14, d7
	cbnz	x14, .L751
	adrp	x2, .LC11
	ldr	q16, [x2, #:lo12:.LC11]
	cmhi	v17.4s, v16.4s, v31.4s
	umaxp	v18.4s, v17.4s, v17.4s
	fmov	x17, d18
	cbnz	x17, .L752
	adrp	x7, .LC12
	ldr	q19, [x7, #:lo12:.LC12]
	cmhi	v20.4s, v19.4s, v31.4s
	umaxp	v21.4s, v20.4s, v20.4s
	fmov	x5, d21
	cbnz	x5, .L753
	adrp	x12, .LC13
	ldr	q22, [x12, #:lo12:.LC13]
	cmhi	v23.4s, v22.4s, v31.4s
	umaxp	v24.4s, v23.4s, v23.4s
	fmov	x15, d24
	cbnz	x15, .L754
	adrp	x18, .LC14
	ldr	q25, [x18, #:lo12:.LC14]
	cmhi	v26.4s, v25.4s, v31.4s
	umaxp	v27.4s, v26.4s, v26.4s
	fmov	x16, d27
	cbnz	x16, .L755
	adrp	x11, .LC15
	ldr	q28, [x11, #:lo12:.LC15]
	cmhi	v29.4s, v28.4s, v31.4s
	umaxp	v30.4s, v29.4s, v29.4s
	fmov	x30, d30
	cbnz	x30, .L756
	adrp	x0, .LC16
	ldr	q0, [x0, #:lo12:.LC16]
	cmhi	v1.4s, v0.4s, v31.4s
	umaxp	v2.4s, v1.4s, v1.4s
	fmov	x10, d2
	cbnz	x10, .L757
	adrp	x13, .LC17
	ldr	q3, [x13, #:lo12:.LC17]
	cmhi	v4.4s, v3.4s, v31.4s
	umaxp	v5.4s, v4.4s, v4.4s
	fmov	x9, d5
	cbnz	x9, .L758
	adrp	x1, .LC18
	ldr	q6, [x1, #:lo12:.LC18]
	cmhi	v7.4s, v6.4s, v31.4s
	umaxp	v16.4s, v7.4s, v7.4s
	fmov	x14, d16
	cbnz	x14, .L759
	adrp	x2, .LC19
	ldr	q17, [x2, #:lo12:.LC19]
	cmhi	v31.4s, v17.4s, v31.4s
	umaxp	v18.4s, v31.4s, v31.4s
	fmov	x17, d18
	cbnz	x17, .L760
.L763:
	mov	w2, 48
.L427:
	sxtw	x6, w2
	mov	w11, 65534
	add	x30, x6, 512
	cmp	w26, w11
	ldr	w10, [x3, x30, lsl 2]
	mov	x0, 39
	add	w13, w10, 1
	str	w13, [x3, x30, lsl 2]
	bhi	.L430
	dup	v20.4s, w26
	adrp	x0, .LC20
	adrp	x9, .LC21
	ldr	q19, [x0, #:lo12:.LC20]
	ldr	q21, [x9, #:lo12:.LC21]
	cmhi	v23.4s, v19.4s, v20.4s
	cmhi	v22.4s, v21.4s, v20.4s
	orr	v24.16b, v22.16b, v23.16b
	umaxp	v25.4s, v24.4s, v24.4s
	fmov	x14, d25
	cbnz	x14, .L766
	adrp	x2, .LC22
	adrp	x1, .LC23
	ldr	q26, [x2, #:lo12:.LC22]
	ldr	q27, [x1, #:lo12:.LC23]
	cmhi	v28.4s, v26.4s, v20.4s
	cmhi	v29.4s, v27.4s, v20.4s
	orr	v30.16b, v28.16b, v29.16b
	umaxp	v0.4s, v30.4s, v30.4s
	fmov	x17, d0
	cbnz	x17, .L767
	adrp	x7, .LC24
	adrp	x18, .LC25
	ldr	q1, [x7, #:lo12:.LC24]
	ldr	q2, [x18, #:lo12:.LC25]
	cmhi	v3.4s, v1.4s, v20.4s
	cmhi	v4.4s, v2.4s, v20.4s
	orr	v5.16b, v3.16b, v4.16b
	umaxp	v6.4s, v5.4s, v5.4s
	fmov	x5, d6
	cbnz	x5, .L768
	adrp	x12, .LC26
	adrp	x15, .LC27
	ldr	q7, [x12, #:lo12:.LC26]
	ldr	q16, [x15, #:lo12:.LC27]
	cmhi	v17.4s, v7.4s, v20.4s
	cmhi	v31.4s, v16.4s, v20.4s
	orr	v18.16b, v17.16b, v31.16b
	umaxp	v19.4s, v18.4s, v18.4s
	fmov	x16, d19
	cbnz	x16, .L2770
	mov	w6, 24575
	cmp	w26, w6
	bls	.L770
	mov	w11, 32767
	cmp	w26, w11
	bls	.L2771
	mov	w30, 49151
	cmp	w26, w30
	bls	.L891
	mov	w10, 36
	mov	w13, 7
	mov	w9, 33
	adrp	x16, .LANCHOR2
.L663:
	add	x17, x16, :lo12:.LANCHOR2
	add	w18, w9, 4
	add	x12, x17, 208
	sxtw	x7, w18
	ldrh	w5, [x12, w18, sxtw 1]
	cmp	w26, w5
	bcc	.L2772
	cmp	w13, 4
	beq	.L780
	add	w15, w9, 5
	ldrh	w16, [x12, w15, sxtw 1]
	sxtw	x0, w15
	cmp	w26, w16
	bcc	.L776
	cmp	w13, 5
	beq	.L780
	add	w6, w9, 6
	ldrh	w11, [x12, w6, sxtw 1]
	sxtw	x30, w6
	cmp	w26, w11
	bcc	.L430
	cmp	w13, 6
	beq	.L780
	add	w10, w9, 7
	ldrh	w14, [x12, w10, sxtw 1]
	sxtw	x0, w10
	cmp	w26, w14
	bcc	.L779
	cmp	w13, 7
	beq	.L780
	add	w13, w9, 8
	mov	x9, 39
	ldrh	w2, [x12, w13, sxtw 1]
	cmp	w26, w2
	csel	x0, x0, x9, cc
.L430:
	ldrb	w17, [x4, 12]
	mov	x4, 9332
	add	x12, x0, 560
	add	x1, sp, x4
	cmp	w27, 0
	ldr	w18, [x1, x12, lsl 2]
	add	x7, x17, 600
	ldr	w5, [x1, x7, lsl 2]
	add	w15, w18, 1
	str	w15, [x1, x12, lsl 2]
	add	w16, w5, 1
	str	w16, [x1, x7, lsl 2]
	blt	.L2773
	bne	.L2774
.L437:
	ldr	w4, [sp, 292]
	cmp	w4, w26
	csel	w18, w4, w26, le
	cmp	w18, 0
	ble	.L446
	ldr	w5, [sp, 200]
	mov	w15, 64
	mov	w7, 32
	add	x4, x21, 4
	ands	x1, x18, 3
	add	x6, x4, w18, sxtw
	str	x6, [sp, 160]
	sub	x28, x24, #4
	sub	w16, w15, w5
	sub	w27, w7, w5
	str	w16, [sp, 168]
	beq	.L2713
	cmp	x1, 1
	beq	.L2017
	cmp	x1, 2
	beq	.L2018
	cmp	x20, x4
	bcc	.L1774
	cmp	w23, 8
	beq	.L2775
	ldr	w11, [x28, x4]
	mov	w30, 31153
	movk	w30, 0x9e37, lsl 16
	mul	w10, w11, w30
	lsr	w17, w10, w27
.L2579:
	uxtw	x12, w17
	cmp	w25, 0
	mul	x15, x12, x22
	add	x18, x19, x15, lsl 2
	ble	.L2578
	ldr	x7, [sp, 208]
	stp	x3, x8, [sp, 296]
	ldr	x8, [sp, 216]
	add	x1, x18, x7
	stp	x4, x15, [sp, 240]
	ldr	x2, [sp, 128]
	add	x0, x18, x8
	bl	memmove
	ldp	x4, x15, [sp, 240]
	ldp	x3, x8, [sp, 296]
.L2578:
	sub	w2, w4, #3
	str	w2, [x19, x15, lsl 2]
.L1774:
	add	x4, x4, 1
.L2018:
	cmp	x20, x4
	bcc	.L1779
	cmp	w23, 8
	beq	.L2776
	ldr	w1, [x28, x4]
	mov	w5, 31153
	movk	w5, 0x9e37, lsl 16
	mul	w16, w1, w5
	lsr	w14, w16, w27
.L2582:
	uxtw	x13, w14
	cmp	w25, 0
	mul	x12, x13, x22
	add	x0, x19, x12, lsl 2
	ble	.L2581
	ldr	x9, [sp, 208]
	stp	x3, x8, [sp, 296]
	ldr	x3, [sp, 216]
	add	x1, x0, x9
	stp	x4, x12, [sp, 240]
	ldr	x2, [sp, 128]
	add	x0, x0, x3
	bl	memmove
	ldp	x4, x12, [sp, 240]
	ldp	x3, x8, [sp, 296]
.L2581:
	sub	w17, w4, #3
	str	w17, [x19, x12, lsl 2]
.L1779:
	add	x4, x4, 1
.L2017:
	cmp	x20, x4
	bcc	.L1784
	cmp	w23, 8
	beq	.L2777
	ldr	w18, [x28, x4]
	mov	w7, 31153
	movk	w7, 0x9e37, lsl 16
	mul	w15, w18, w7
	lsr	w6, w15, w27
.L2585:
	uxtw	x11, w6
	cmp	w25, 0
	mul	x14, x11, x22
	add	x30, x19, x14, lsl 2
	ble	.L2584
	ldr	x10, [sp, 208]
	stp	x4, x14, [sp, 240]
	ldr	x4, [sp, 216]
	add	x1, x30, x10
	stp	x3, x8, [sp, 296]
	ldr	x2, [sp, 128]
	add	x0, x30, x4
	bl	memmove
	ldp	x4, x14, [sp, 240]
	ldp	x3, x8, [sp, 296]
.L2584:
	sub	w13, w4, #3
	str	w13, [x19, x14, lsl 2]
.L1784:
	ldr	x0, [sp, 160]
	add	x4, x4, 1
	cmp	x4, x0
	beq	.L446
.L2713:
	str	x21, [sp, 296]
	mov	x21, x28
	str	w26, [sp, 304]
	mov	x26, x20
	mov	x20, x19
	mov	w19, w27
	ldp	x27, x28, [sp, 208]
	stp	x24, x3, [sp, 312]
	mov	x24, x4
	str	x8, [sp, 328]
	b	.L445
	.p2align 2,,3
.L441:
	ldr	w8, [x21, x24]
	mov	w9, 31153
	movk	w9, 0x9e37, lsl 16
	mul	w3, w8, w9
	lsr	w12, w3, w19
.L442:
	uxtw	x2, w12
	cmp	w25, 0
	mul	x6, x2, x22
	add	x5, x20, x6, lsl 2
	ble	.L444
	ldr	x2, [sp, 128]
	add	x1, x5, x27
	add	x0, x5, x28
	str	x6, [sp, 240]
	bl	memmove
	ldr	x6, [sp, 240]
.L444:
	sub	w1, w24, #3
	str	w1, [x20, x6, lsl 2]
.L440:
	add	x24, x24, 1
	cmp	x26, x24
	bcc	.L1789
	cmp	w23, 8
	beq	.L2778
	ldr	w16, [x21, x24]
	mov	w11, 31153
	movk	w11, 0x9e37, lsl 16
	mul	w30, w16, w11
	lsr	w0, w30, w19
.L2588:
	uxtw	x8, w0
	cmp	w25, 0
	mul	x3, x8, x22
	add	x9, x20, x3, lsl 2
	ble	.L2587
	ldr	x2, [sp, 128]
	add	x1, x9, x27
	add	x0, x9, x28
	str	x3, [sp, 240]
	bl	memmove
	ldr	x3, [sp, 240]
.L2587:
	sub	w12, w24, #3
	str	w12, [x20, x3, lsl 2]
.L1789:
	add	x18, x24, 1
	cmp	x26, x18
	bcc	.L1793
	cmp	w23, 8
	beq	.L2779
	ldr	w17, [x21, x18]
	mov	w7, 31153
	movk	w7, 0x9e37, lsl 16
	mul	w15, w17, w7
	lsr	w16, w15, w19
.L2591:
	uxtw	x11, w16
	cmp	w25, 0
	mul	x10, x11, x22
	add	x30, x20, x10, lsl 2
	ble	.L2590
	ldr	x2, [sp, 128]
	add	x1, x30, x27
	add	x0, x30, x28
	stp	x18, x10, [sp, 240]
	bl	memmove
	ldp	x18, x10, [sp, 240]
.L2590:
	sub	w14, w18, #3
	str	w14, [x20, x10, lsl 2]
.L1793:
	add	x13, x24, 2
	cmp	x26, x13
	bcc	.L1797
	cmp	w23, 8
	beq	.L2780
	ldr	w4, [x21, x13]
	mov	w0, 31153
	movk	w0, 0x9e37, lsl 16
	mul	w8, w4, w0
	lsr	w17, w8, w19
.L2594:
	uxtw	x7, w17
	cmp	w25, 0
	mul	x5, x7, x22
	add	x15, x20, x5, lsl 2
	ble	.L2593
	ldr	x2, [sp, 128]
	add	x1, x15, x27
	add	x0, x15, x28
	stp	x13, x5, [sp, 240]
	bl	memmove
	ldp	x13, x5, [sp, 240]
.L2593:
	sub	w2, w13, #3
	str	w2, [x20, x5, lsl 2]
.L1797:
	ldr	x6, [sp, 160]
	add	x24, x24, 3
	cmp	x24, x6
	beq	.L2781
.L445:
	cmp	x26, x24
	bcc	.L440
	cmp	w23, 8
	bne	.L441
	ldr	x17, [x21, x24]
	mov	x18, 51847
	movk	x18, 0x85eb, lsl 16
	movk	x18, 0x79b1, lsl 32
	movk	x18, 0x9e37, lsl 48
	ldrb	w15, [sp, 168]
	mul	x7, x17, x18
	lsr	x12, x7, x15
	b	.L442
.L673:
	mov	w28, 0
	mov	w26, 0
	mov	w27, -1
.L315:
	add	x12, x21, 4
	cmp	x20, x12
	bcc	.L330
	cmp	w23, 8
	beq	.L2782
	ldr	w16, [sp, 200]
	mov	w1, 31153
	movk	w1, 0x9e37, lsl 16
	ldr	w5, [sp, 352]
	mul	w7, w18, w1
	neg	w2, w16
	lsr	w30, w7, w2
	uxtw	x10, w30
	cmp	w5, 0
	mul	x6, x10, x22
	ble	.L2783
.L332:
	add	x10, x22, x6
	add	x2, x19, x6, lsl 2
	mov	w17, w23
	add	x16, x19, x10, lsl 2
	.p2align 3,,7
.L349:
	ldr	w23, [x2]
	cbz	w23, .L337
	sub	w12, w23, #1
	sub	w6, w23, #1
	cmp	x12, x21
	bcs	.L337
	ldr	w1, [x24, w6, uxtw]
	add	x5, x24, x12
	cmp	w18, w1
	bne	.L337
	sub	w23, w9, w6
	cmp	w23, w15
	csel	w12, w15, w23, cs
	cmp	w12, 7
	ble	.L339
	and	x30, x12, 4294967288
	mov	x1, 0
	sub	x7, x30, #8
	lsr	x10, x7, 3
	add	x7, x10, 1
	ands	x10, x7, 7
	beq	.L2736
	cmp	x10, 1
	beq	.L1991
	cmp	x10, 2
	beq	.L1992
	cmp	x10, 3
	beq	.L1993
	cmp	x10, 4
	beq	.L1994
	cmp	x10, 5
	beq	.L1995
	cmp	x10, 6
	beq	.L1996
	ldr	x6, [x24, w6, uxtw]
	ldr	x7, [x4]
	cmp	x7, x6
	bne	.L2475
	mov	x1, 8
.L1996:
	ldr	x7, [x4, x1]
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x1, 8
.L1995:
	ldr	x7, [x4, x1]
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x1, 8
.L1994:
	ldr	x7, [x4, x1]
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x1, 8
.L1993:
	ldr	x7, [x4, x1]
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x1, 8
.L1992:
	ldr	x7, [x4, x1]
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x1, 8
.L1991:
	ldr	x7, [x4, x1]
	mov	w10, w1
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x1, 8
	cmp	x1, x30
	beq	.L2599
.L2736:
	mov	w10, w12
.L342:
	ldr	x7, [x4, x1]
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x1, 8
	ldr	x7, [x4, x1]
	mov	x12, x1
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x1, 8
	ldr	x7, [x4, x1]
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x12, 16
	ldr	x7, [x4, x1]
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x12, 24
	ldr	x7, [x4, x1]
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x12, 32
	ldr	x7, [x4, x1]
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x12, 40
	ldr	x7, [x4, x1]
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x12, 48
	ldr	x7, [x4, x1]
	str	w1, [sp, 160]
	ldr	x6, [x5, x1]
	cmp	x7, x6
	bne	.L2475
	add	x1, x12, 56
	cmp	x1, x30
	bne	.L342
	mov	w12, w10
	ldr	w10, [sp, 160]
.L2599:
	add	w10, w10, 8
	cmp	w12, w10
	ble	.L341
.L344:
	ldrb	w30, [x4, w10, sxtw]
	ldrb	w7, [x5, w10, sxtw]
	cmp	w30, w7
	bne	.L341
	add	w1, w10, 1
	cmp	w12, w1
	ble	.L701
	ldrb	w30, [x4, w1, sxtw]
	ldrb	w6, [x5, w1, sxtw]
	cmp	w30, w6
	bne	.L701
	add	w1, w10, 2
	cmp	w12, w1
	ble	.L701
	ldrb	w7, [x4, w1, sxtw]
	ldrb	w30, [x5, w1, sxtw]
	cmp	w7, w30
	bne	.L701
	add	w1, w10, 3
	cmp	w12, w1
	ble	.L701
	ldrb	w7, [x4, w1, sxtw]
	ldrb	w6, [x5, w1, sxtw]
	cmp	w7, w6
	bne	.L701
	add	w1, w10, 4
	cmp	w12, w1
	ble	.L701
	ldrb	w30, [x4, w1, sxtw]
	ldrb	w7, [x5, w1, sxtw]
	cmp	w30, w7
	bne	.L701
	add	w1, w10, 5
	cmp	w12, w1
	ble	.L701
	ldrb	w30, [x4, w1, sxtw]
	ldrb	w6, [x5, w1, sxtw]
	cmp	w30, w6
	bne	.L701
	add	w1, w10, 6
	cmp	w12, w1
	ble	.L701
	ldrb	w7, [x4, w1, sxtw]
	ldrb	w30, [x5, w1, sxtw]
	cmp	w7, w30
	bne	.L701
	add	w1, w10, 7
	cmp	w12, w1
	ble	.L701
	ldrb	w12, [x5, w1, sxtw]
	add	w5, w10, 8
	ldrb	w6, [x4, w1, sxtw]
	cmp	w6, w12
	csel	w10, w5, w1, eq
.L341:
	cmp	w10, w26
	bgt	.L702
	cmp	w10, 0
	ccmp	w10, w26, 0, ne
	bne	.L337
	cmp	w27, 0
	ccmp	w23, w28, 2, ge
	cset	w1, cc
	cmp	w1, 0
	csel	w28, w23, w28, ne
	csel	w26, w10, w26, ne
	csinv	w27, w27, wzr, eq
	.p2align 3,,7
.L337:
	add	x2, x2, 4
	cmp	x2, x16
	bne	.L349
	ldr	w15, [sp, 184]
	mov	w23, w17
	cmp	w15, w26
	ble	.L334
	cmp	w23, 8
	bne	.L335
.L2762:
	ldr	x10, [x4]
.L336:
	mov	x16, 51847
	movk	x16, 0x85eb, lsl 16
	ldr	w5, [sp, 200]
	movk	x16, 0x79b1, lsl 32
	movk	x16, 0x9e37, lsl 48
	mul	x17, x10, x16
	neg	w6, w5
	lsr	x4, x17, x6
	b	.L447
.L2781:
	ldr	x21, [sp, 296]
	mov	x19, x20
	mov	x20, x26
	ldp	x24, x3, [sp, 312]
	ldr	x8, [sp, 328]
	ldr	w26, [sp, 304]
.L446:
	add	x21, x21, w26, sxtw
	mov	w13, 1
	mov	x11, x21
	ldr	x14, [sp, 232]
	b	.L401
.L403:
	ldr	x7, [sp, 280]
	sub	w1, w28, #1
	ldr	w16, [sp, 152]
	add	x5, x7, 36
	ldp	w17, w12, [x5]
	cmp	w12, 0
	cset	w15, ne
	add	w2, w16, w15, lsl 2
	cmp	w1, 199
	ccmp	w17, 1, 0, ls
	beq	.L2754
	cmp	w1, 511
	ccmp	w17, 2, 0, ls
	beq	.L2784
	cmp	w1, 1023
	ccmp	w17, 3, 0, ls
	beq	.L2785
	orr	w0, w1, 1
	mov	w30, 31
	clz	w10, w0
	cmp	w17, 1
	cset	w18, gt
	mov	w14, 200
	lsl	w9, w18, 7
	csel	w16, w9, w14, ne
	sub	w1, w30, w10
	add	w2, w16, w2
.L2754:
	add	w17, w2, w1
	strb	w17, [x4, 12]
	cbz	w12, .L424
.L406:
	ldr	w12, [sp, 152]
	cmp	w12, 0
	ble	.L424
	ldr	w15, [sp, 12824]
	subs	w0, w28, w15
	ccmn	w0, #16, 1, ne
	blt	.L412
	cmp	w0, 0
	csneg	w14, w0, w0, ge
	cmp	w14, 16
	ccmp	w0, 15, 0, le
	bgt	.L412
	ldr	w16, [sp, 152]
	mov	w7, 0
	strb	w0, [x4, 15]
	cmp	w16, 1
	beq	.L415
	ldr	w2, [sp, 12828]
	subs	w18, w28, w2
	add	w7, w18, 16
	ccmp	w7, 31, 2, ne
	bhi	.L417
	cmp	w18, 0
	csneg	w5, w18, w18, ge
	cmp	w5, w14
	blt	.L2786
.L417:
	ldr	w17, [sp, 152]
	mov	w7, 0
	cmp	w17, 2
	beq	.L420
.L419:
	ldr	w15, [sp, 12832]
	subs	w30, w28, w15
	add	w10, w30, 16
	ccmp	w10, 31, 2, ne
	bhi	.L421
	cmp	w30, 0
	csneg	w18, w30, w30, ge
	cmp	w18, w14
	bge	.L421
	ldr	w0, [sp, 152]
	strb	w30, [x4, 15]
	cmp	w0, 3
	beq	.L2787
	ldr	w14, [sp, 12836]
	mov	w7, 2
	subs	w5, w28, w14
	ccmn	w5, #16, 1, ne
	bge	.L2788
.L415:
	ldr	w17, [sp, 152]
	add	w12, w7, w17
	strb	w12, [x4, 12]
.L424:
	mov	w15, 255
	b	.L404
	.p2align 2,,3
.L412:
	ldr	w30, [sp, 152]
	cmp	w30, 1
	beq	.L424
	ldr	w10, [sp, 12828]
	subs	w18, w28, w10
	add	w1, w18, 16
	ccmp	w1, 31, 2, ne
	bhi	.L2789
	cmp	w18, 0
	csneg	w14, w18, w18, ge
.L668:
	ldr	w12, [sp, 152]
	mov	w7, 1
	strb	w18, [x4, 15]
	cmp	w12, 2
	bne	.L419
	b	.L415
	.p2align 2,,3
.L702:
	mov	w28, w23
	mov	w26, w10
	mov	w27, -1
	b	.L337
.L2475:
	eor	x7, x7, x6
	rbit	x30, x7
	clz	x10, x30
	asr	w12, w10, 3
	add	w10, w12, w1
	b	.L341
.L2779:
	ldr	x2, [x21, x18]
	mov	x5, 51847
	movk	x5, 0x85eb, lsl 16
	movk	x5, 0x79b1, lsl 32
	movk	x5, 0x9e37, lsl 48
	ldrb	w1, [sp, 168]
	mul	x6, x2, x5
	lsr	x16, x6, x1
	b	.L2591
.L2778:
	ldr	x10, [x21, x24]
	mov	x14, 51847
	movk	x14, 0x85eb, lsl 16
	movk	x14, 0x79b1, lsl 32
	movk	x14, 0x9e37, lsl 48
	ldrb	w4, [sp, 168]
	mul	x13, x10, x14
	lsr	x0, x13, x4
	b	.L2588
.L2780:
	ldr	x9, [x21, x13]
	mov	x3, 51847
	movk	x3, 0x85eb, lsl 16
	movk	x3, 0x79b1, lsl 32
	movk	x3, 0x9e37, lsl 48
	ldrb	w18, [sp, 168]
	mul	x12, x9, x3
	lsr	x17, x12, x18
	b	.L2594
.L318:
	cmp	w16, 0
	mov	w10, 0
	bgt	.L323
	b	.L316
	.p2align 2,,3
.L2769:
	lsl	x18, x15, 1
	ldr	x0, [sp, 256]
	lsl	x1, x15, 5
	str	w9, [sp, 168]
	str	x18, [sp, 160]
	str	w13, [sp, 232]
	stp	x11, x14, [sp, 240]
	stp	x3, x8, [sp, 296]
	bl	realloc
	ldr	x1, [sp, 160]
	ldp	x11, x14, [sp, 240]
	ldp	x3, x8, [sp, 296]
	ldr	w9, [sp, 168]
	ldr	w13, [sp, 232]
	cbz	x0, .L2790
	stp	x0, x1, [sp, 256]
	b	.L402
.L2480:
	eor	x1, x2, x1
	rbit	x19, x1
	clz	x18, x19
	asr	w5, w18, 3
	add	w5, w5, w0
	b	.L376
.L701:
	mov	w10, w1
	b	.L341
.L2774:
	sxtw	x28, w27
	sub	w6, w27, #1
	mov	x9, 12776
	add	w11, w28, 14
	add	x2, sp, x9
	sxtw	x30, w6
	add	x13, x28, 12
	neg	x14, x30, lsl 2
	lsl	x10, x11, 2
	ldr	w28, [x2, x13, lsl 2]
	sub	x0, x10, #4
	ubfiz	x2, x27, 2, 32
	add	x17, x0, x14
	add	x12, x14, x10
	stp	x8, x3, [sp, 160]
	add	x1, x8, x17
	add	x0, x8, x12
	bl	memmove
	ldp	x8, x3, [sp, 160]
	str	w28, [sp, 12824]
	b	.L437
.L2773:
	ldr	w27, [sp, 356]
	cmp	w27, 0
	ble	.L438
	ldr	x1, [sp, 376]
	ldp	x0, x2, [sp, 360]
	stp	x3, x8, [sp, 160]
	bl	memmove
	ldp	x3, x8, [sp, 160]
.L438:
	str	w28, [sp, 12824]
	b	.L437
.L2782:
	ldr	x10, [x4]
	mov	x7, 51847
	movk	x7, 0x85eb, lsl 16
	movk	x7, 0x79b1, lsl 32
	movk	x7, 0x9e37, lsl 48
	ldr	w12, [sp, 200]
	ldr	w1, [sp, 352]
	mul	x16, x10, x7
	neg	w17, w12
	lsr	x5, x16, x17
	and	x2, x5, 4294967295
	cmp	w1, 0
	mul	x6, x2, x22
	bgt	.L332
	ldr	w30, [sp, 184]
	cmp	w30, w26
	ble	.L334
	b	.L336
	.p2align 2,,3
.L2777:
	ldr	x2, [x28, x4]
	mov	x1, 51847
	movk	x1, 0x85eb, lsl 16
	movk	x1, 0x79b1, lsl 32
	movk	x1, 0x9e37, lsl 48
	ldrb	w16, [sp, 168]
	mul	x5, x2, x1
	lsr	x6, x5, x16
	b	.L2585
.L2784:
	add	w5, w2, w1, lsr 2
	strb	w5, [x4, 12]
	cbnz	w12, .L406
	mov	w15, 255
	b	.L404
.L723:
	mov	w5, w0
	b	.L376
.L2764:
	ldr	x28, [sp, 152]
	mov	x30, x23
.L455:
	mov	x0, x28
	str	x18, [sp, 128]
	str	x30, [sp, 152]
	bl	free
	ldr	x18, [sp, 128]
	ldr	x10, [sp, 152]
	str	x18, [sp, 12760]
	cbz	x10, .L2791
.L454:
	movi	v6.4s, 0
	add	x17, sp, 624
	add	x8, sp, 880
	mov	x1, x17
	mov	w2, 11
	str	x18, [sp, 128]
	mov	x0, x19
	str	x10, [sp, 152]
	add	x24, sp, 432
	stp	x8, x17, [sp, 184]
	stp	q6, q6, [sp, 624]
	stp	q6, q6, [sp, 656]
	stp	q6, q6, [sp, 688]
	stp	q6, q6, [sp, 720]
	stp	q6, q6, [sp, 752]
	stp	q6, q6, [sp, 784]
	stp	q6, q6, [sp, 816]
	stp	q6, q6, [sp, 848]
	stp	q6, q6, [sp, 880]
	stp	q6, q6, [sp, 912]
	stp	q6, q6, [sp, 944]
	stp	q6, q6, [sp, 976]
	stp	q6, q6, [sp, 1008]
	str	q6, [sp, 1040]
	str	q6, [sp, 1056]
	str	q6, [sp, 1072]
	str	q6, [sp, 1088]
	str	q6, [sp, 1104]
	str	q6, [sp, 1120]
	str	q6, [sp, 1136]
	str	q6, [sp, 1152]
	str	q6, [sp, 1168]
	str	q6, [sp, 1184]
	str	q6, [sp, 1200]
	str	q6, [sp, 1216]
	str	q6, [sp, 1232]
	str	q6, [sp, 1248]
	str	q6, [sp, 1264]
	str	q6, [sp, 1280]
	str	q6, [sp, 1296]
	stp	q6, q6, [sp, 432]
	stp	q6, q6, [sp, 464]
	stp	q6, q6, [sp, 496]
	stp	q6, q6, [sp, 528]
	str	q6, [sp, 1312]
	str	q6, [sp, 1328]
	str	q6, [sp, 1344]
	str	q6, [sp, 1360]
	str	q6, [sp, 1376]
	bl	huff_lengths.constprop.0
	ldr	x1, [sp, 280]
	ldr	x15, [sp, 128]
	ldr	x5, [sp, 152]
	ldr	w4, [x1, 20]
	cbnz	w4, .L2792
.L465:
	ldr	q16, [sp, 11376]
	movi	v7.4s, 0x1
	ldr	q17, [sp, 11392]
	ldr	q0, [sp, 11408]
	cmeq	v31.4s, v16.4s, #0
	ldr	q18, [sp, 11424]
	cmtst	v24.4s, v17.4s, v17.4s
	ldr	q19, [sp, 11440]
	cmtst	v30.4s, v0.4s, v0.4s
	ldr	q20, [sp, 11456]
	bic	v3.16b, v7.16b, v31.16b
	cmtst	v22.4s, v18.4s, v18.4s
	ldr	q21, [sp, 11472]
	cmtst	v23.4s, v19.4s, v19.4s
	ldr	q1, [sp, 11488]
	sub	v4.4s, v3.4s, v24.4s
	cmtst	v5.4s, v20.4s, v20.4s
	ldr	q2, [sp, 11504]
	cmtst	v25.4s, v21.4s, v21.4s
	ldr	q18, [sp, 11520]
	sub	v28.4s, v4.4s, v30.4s
	cmtst	v26.4s, v1.4s, v1.4s
	ldr	q19, [sp, 11536]
	cmtst	v27.4s, v2.4s, v2.4s
	ldr	q20, [sp, 11552]
	sub	v29.4s, v28.4s, v22.4s
	cmtst	v21.4s, v18.4s, v18.4s
	ldr	w20, [sp, 11568]
	cmtst	v1.4s, v19.4s, v19.4s
	sub	v6.4s, v29.4s, v23.4s
	cmtst	v2.4s, v20.4s, v20.4s
	sub	v7.4s, v6.4s, v5.4s
	sub	v16.4s, v7.4s, v25.4s
	sub	v17.4s, v16.4s, v26.4s
	sub	v0.4s, v17.4s, v27.4s
	sub	v31.4s, v0.4s, v21.4s
	sub	v24.4s, v31.4s, v1.4s
	sub	v30.4s, v24.4s, v2.4s
	addv	s3, v30.4s
	fmov	w25, s3
	cbnz	w20, .L466
	cbz	w25, .L2793
.L468:
	cmp	w25, 1
	beq	.L2794
	movi	v23.4s, 0
	mov	x6, 12768
	mov	x14, -1
	mov	x2, 12780
	mov	x13, 7280
	mov	x30, 5232
	add	x21, sp, x6
	mov	w4, 0
	mov	w3, 0
	mov	w27, w14
	add	x6, sp, x2
	add	x20, sp, 3184
	add	x22, sp, x13
	add	x23, sp, x30
	mov	x8, x5
	mov	w7, w25
.L470:
	mov	x11, 0
	mov	w0, 0
	.p2align 3,,7
.L474:
	add	x12, x19, x11, lsl 2
	ldr	w9, [x12, 2048]
	cbz	w9, .L473
	sbfiz	x5, x0, 4, 32
	add	w16, w9, w3
	add	x28, x21, x5
	str	w16, [x21, x5]
	str	x14, [x28, 4]
	str	w0, [x20, w0, sxtw 2]
	add	w0, w0, 1
	str	w11, [x6, x5]
.L473:
	add	x11, x11, 1
	add	x18, x19, x11, lsl 2
	ldr	w10, [x18, 2048]
	cbz	w10, .L1753
	sbfiz	x1, x0, 4, 32
	add	w17, w10, w3
	add	x25, x21, x1
	str	w17, [x21, x1]
	str	x14, [x25, 4]
	str	w0, [x20, w0, sxtw 2]
	add	w0, w0, 1
	str	w11, [x6, x1]
.L1753:
	add	x13, x11, 1
	add	x2, x19, x13, lsl 2
	ldr	w30, [x2, 2048]
	cbz	w30, .L1755
	sbfiz	x9, x0, 4, 32
	add	w12, w30, w3
	add	x16, x21, x9
	str	w12, [x21, x9]
	str	x14, [x16, 4]
	str	w0, [x20, w0, sxtw 2]
	add	w0, w0, 1
	str	w13, [x6, x9]
.L1755:
	add	x5, x11, 2
	add	x28, x19, x5, lsl 2
	ldr	w18, [x28, 2048]
	cbz	w18, .L1757
	sbfiz	x1, x0, 4, 32
	add	w17, w18, w3
	add	x10, x21, x1
	str	w17, [x21, x1]
	str	x14, [x10, 4]
	str	w0, [x20, w0, sxtw 2]
	add	w0, w0, 1
	str	w5, [x6, x1]
.L1757:
	add	x25, x11, 3
	add	x13, x19, x25, lsl 2
	ldr	w2, [x13, 2048]
	cbz	w2, .L1759
	sbfiz	x12, x0, 4, 32
	add	w30, w2, w3
	add	x9, x21, x12
	str	w30, [x21, x12]
	str	x14, [x9, 4]
	str	w0, [x20, w0, sxtw 2]
	add	w0, w0, 1
	str	w25, [x6, x12]
.L1759:
	add	x16, x11, 4
	add	x5, x19, x16, lsl 2
	ldr	w28, [x5, 2048]
	cbz	w28, .L1761
	sbfiz	x17, x0, 4, 32
	add	w18, w28, w3
	add	x1, x21, x17
	str	w18, [x21, x17]
	str	x14, [x1, 4]
	str	w0, [x20, w0, sxtw 2]
	add	w0, w0, 1
	str	w16, [x6, x17]
.L1761:
	add	x25, x11, 5
	add	x10, x19, x25, lsl 2
	ldr	w13, [x10, 2048]
	cbz	w13, .L1763
	sbfiz	x30, x0, 4, 32
	add	w2, w13, w3
	add	x12, x21, x30
	str	w2, [x21, x30]
	str	x14, [x12, 4]
	str	w0, [x20, w0, sxtw 2]
	add	w0, w0, 1
	str	w25, [x6, x30]
.L1763:
	cmp	x11, 43
	add	x11, x11, 6
	bne	.L474
	asr	w9, w0, 1
	sub	w10, w9, #1
	cbz	w9, .L475
	lsl	w3, w10, 1
	add	x13, x20, w9, uxtw 2
	add	w3, w3, 1
	.p2align 3,,7
.L480:
	cmp	w0, w3
	ldr	w28, [x13, -4]
	mov	w1, w3
	ble	.L802
	sbfiz	x16, x28, 4, 32
	mov	w17, w10
	ldr	w25, [x21, x16]
	b	.L479
	.p2align 2,,3
.L2795:
	ldr	w30, [x20, w2, sxtw 2]
	sbfiz	x12, x30, 4, 32
	ldr	w11, [x21, x12]
	cmp	w11, w18
	bcc	.L804
	ccmp	w30, w9, 0, eq
	cset	w16, lt
	cmp	w16, 0
	csel	w2, w2, w1, ne
	csel	w9, w30, w9, ne
.L477:
	lsl	w1, w2, 1
	cmp	w25, w18
	add	w1, w1, 1
	bhi	.L478
	ccmp	w28, w9, 4, eq
	ble	.L476
.L478:
	cmp	w1, w0
	str	w9, [x20, w17, sxtw 2]
	mov	w17, w2
	bge	.L476
.L479:
	ldr	w9, [x20, w1, sxtw 2]
	add	w5, w17, 1
	lsl	w2, w5, 1
	cmp	w2, w0
	sbfiz	x18, x9, 4, 32
	ldr	w18, [x21, x18]
	blt	.L2795
	mov	w2, w1
	b	.L477
	.p2align 2,,3
.L804:
	mov	w9, w30
	mov	w18, w11
	b	.L477
.L802:
	mov	w17, w10
	.p2align 3,,7
.L476:
	sub	w10, w10, #1
	str	w28, [x20, w17, sxtw 2]
	sub	x13, x13, #4
	cmn	w10, #1
	sub	w3, w3, #2
	bne	.L480
	sub	w28, w0, #2
	sxtw	x17, w0
	stp	x15, x8, [sp, 160]
	add	x9, x20, x28, lsl 2
	sub	x18, x17, x28
	lsl	w25, w0, 1
	sub	w10, w0, #2
	sub	w1, w25, w0
	add	x11, x21, w0, uxtw 4
	sub	x8, x9, #4
	sub	w0, w0, #1
	ldr	w12, [sp, 3184]
	mov	w15, w4
	cmp	w0, 1
	ldr	w30, [x8, x18, lsl 2]
	mov	w28, w7
	sbfiz	x4, x30, 4, 32
	ldr	w17, [x21, x4]
	beq	.L481
	.p2align 3,,7
.L2798:
	mov	w2, 1
	mov	w5, 0
	b	.L485
	.p2align 2,,3
.L2796:
	ldr	w13, [x20, w3, sxtw 2]
	sbfiz	x16, x13, 4, 32
	ldr	w16, [x21, x16]
	cmp	w16, w7
	bcc	.L808
	ccmp	w13, w4, 0, eq
	cset	w16, lt
	cmp	w16, 0
	csel	w3, w3, w2, ne
	csel	w4, w13, w4, ne
.L482:
	lsl	w2, w3, 1
	cmp	w7, w17
	add	w2, w2, 1
	bcc	.L483
	ccmp	w30, w4, 4, eq
	ble	.L484
.L483:
	cmp	w0, w2
	str	w4, [x20, w5, sxtw 2]
	mov	w5, w3
	ble	.L484
.L485:
	ldr	w4, [x20, w2, sxtw 2]
	add	w13, w5, 1
	lsl	w3, w13, 1
	cmp	w0, w3
	sbfiz	x7, x4, 4, 32
	ldr	w7, [x21, x7]
	bgt	.L2796
	mov	w3, w2
	b	.L482
	.p2align 2,,3
.L808:
	mov	w4, w13
	mov	w7, w16
	b	.L482
	.p2align 2,,3
.L484:
	cmp	w10, 1
	str	w30, [x20, w5, sxtw 2]
	mov	w3, w10
	ldr	w17, [x9]
	ldr	w13, [sp, 3184]
	beq	.L811
	sbfiz	x30, x17, 4, 32
	mov	w2, 1
	str	w13, [sp, 128]
	ldr	w16, [x21, x30]
	mov	w7, 0
	str	w10, [sp, 152]
	b	.L490
	.p2align 2,,3
.L2797:
	ldr	w13, [x20, w4, sxtw 2]
	sbfiz	x30, x13, 4, 32
	ldr	w30, [x21, x30]
	cmp	w30, w5
	bcc	.L813
	ccmp	w13, w3, 0, eq
	cset	w30, lt
	cmp	w30, 0
	csel	w4, w4, w2, ne
	csel	w3, w13, w3, ne
.L488:
	lsl	w2, w4, 1
	cmp	w16, w5
	add	w2, w2, 1
	bhi	.L489
	ccmp	w17, w3, 4, eq
	ble	.L2611
.L489:
	cmp	w10, w2
	str	w3, [x20, w7, sxtw 2]
	mov	w7, w4
	ble	.L2611
.L490:
	ldr	w3, [x20, w2, sxtw 2]
	add	w13, w7, 1
	lsl	w4, w13, 1
	cmp	w10, w4
	sbfiz	x5, x3, 4, 32
	ldr	w5, [x21, x5]
	bgt	.L2797
	mov	w4, w2
	b	.L488
	.p2align 2,,3
.L813:
	mov	w3, w13
	mov	w5, w30
	b	.L488
	.p2align 2,,3
.L2611:
	ldr	w13, [sp, 128]
	ldr	w3, [sp, 152]
.L487:
	sbfiz	x16, x12, 4, 32
	sbfiz	x4, x13, 4, 32
	str	w17, [x20, w7, sxtw 2]
	ldr	w30, [x21, x4]
	ldr	w17, [x21, x16]
	stp	w13, w27, [x11, 8]
	add	w5, w17, w30
	stp	w5, w12, [x11]
	str	w1, [x9]
	b	.L495
	.p2align 2,,3
.L491:
	str	w1, [x20, x13, lsl 2]
	str	w16, [x20, w3, sxtw 2]
	mov	w3, w2
	cbz	w2, .L492
	ldr	w1, [x20, x13, lsl 2]
.L495:
	sub	w12, w3, #1
	sbfiz	x9, x1, 4, 32
	asr	w2, w12, 1
	ldr	w7, [x21, x9]
	sxtw	x13, w2
	ldr	w16, [x20, x13, lsl 2]
	sbfiz	x4, x16, 4, 32
	ldr	w17, [x21, x4]
	cmp	w17, w7
	bhi	.L491
	ccmp	w16, w1, 4, eq
	bgt	.L491
.L492:
	mov	x9, x8
	sub	w1, w25, w0
	ldr	w12, [sp, 3184]
	sub	x8, x9, #4
	sub	w0, w0, #1
	ldr	w30, [x8, x18, lsl 2]
	cmp	w0, 1
	add	x11, x11, 16
	sub	w10, w10, #1
	sbfiz	x4, x30, 4, 32
	ldr	w17, [x21, x4]
	bne	.L2798
.L481:
	sbfiz	x0, x12, 4, 32
	mov	w7, w28
	str	w1, [sp, 3184]
	ldr	w5, [x21, x0]
	mov	w4, w15
	ldp	x15, x8, [sp, 160]
	stp	w30, w27, [x11, 8]
	add	w2, w5, w17
	stp	w2, w12, [x11]
.L486:
	str	w1, [sp, 5232]
	mov	w28, 0
	mov	w12, 0
	str	wzr, [sp, 7280]
	mov	w13, 1
	mov	w18, 0
	stp	q23, q23, [x24]
	str	q23, [x24, 32]
	strb	wzr, [x24, 48]
	b	.L500
	.p2align 2,,3
.L2799:
	cmp	w28, 0
	mov	w13, w18
	csinc	w3, w28, wzr, ne
	strb	w3, [x24, w10, sxtw]
	cmp	w12, w28
	sub	w18, w13, #1
	csel	w12, w12, w28, ge
	cbz	w13, .L499
.L2800:
	sxtw	x25, w18
	ldr	w1, [x23, x25, lsl 2]
	ldr	w28, [x22, x25, lsl 2]
.L500:
	sbfiz	x1, x1, 4, 32
	add	w16, w28, 1
	ldr	w10, [x6, x1]
	sbfiz	x9, x18, 2, 32
	add	x11, x21, x1
	tbz	w10, #31, .L2799
	ldr	d4, [x11, 4]
	str	w16, [x22, w18, sxtw 2]
	str	d4, [x23, x9]
	str	w16, [x22, w13, sxtw 2]
	add	w13, w13, 1
	sub	w18, w13, #1
	cbnz	w13, .L2800
.L499:
	cmp	w12, 10
	ble	.L2612
	cmp	w4, 15
	add	w25, w4, 1
	beq	.L502
	mov	w5, 1
	lsl	w3, w5, w4
	mov	w4, w25
	b	.L470
.L811:
	mov	w7, 0
	b	.L487
.L784:
	mov	w10, 0
	mov	w17, 1
	mov	w1, 49
	adrp	x11, .LANCHOR2
.L459:
	add	w6, w10, 2
	add	x3, x11, :lo12:.LANCHOR2
	sxtw	x2, w6
	sxtw	x5, w17
	ldr	w13, [x3, x2, lsl 2]
	cmp	w15, w13
	bcc	.L463
	cmp	w1, 2
	beq	.L798
	add	w14, w10, 3
	sxtw	x30, w14
	ldr	w12, [x3, x30, lsl 2]
	cmp	w15, w12
	bcc	.L797
	cmp	w1, 3
	beq	.L798
	add	w9, w10, 4
	mov	x16, 48
	ldr	w28, [x3, w9, sxtw 2]
	cmp	w15, w28
	csel	x5, x30, x16, cc
	b	.L463
.L785:
	adrp	x0, .LC21
	adrp	x5, .LC36
	ldr	q5, [x0, #:lo12:.LC21]
	ldr	q21, [x5, #:lo12:.LC36]
	umov	x10, v5.d[0]
	.p2align 3,,7
.L460:
	adrp	x11, .LANCHOR2
	add	x7, x11, :lo12:.LANCHOR2
	add	w17, w10, 1
	ldr	w8, [x7, w17, sxtw 2]
	fmov	w1, s21
	cmp	w15, w8
	bcs	.L459
	sxtw	x5, w10
	b	.L463
	.p2align 2,,3
.L786:
	adrp	x28, .LC38
	adrp	x16, .LC37
	ldr	q4, [x28, #:lo12:.LC38]
	ldr	q21, [x16, #:lo12:.LC37]
	umov	x10, v4.d[0]
	b	.L460
.L2785:
	add	w7, w2, w1, lsr 3
	strb	w7, [x4, 12]
	cbnz	w12, .L406
	mov	w15, 255
	b	.L404
	.p2align 2,,3
.L2776:
	ldr	x6, [x28, x4]
	mov	x11, 51847
	movk	x11, 0x85eb, lsl 16
	movk	x11, 0x79b1, lsl 32
	movk	x11, 0x9e37, lsl 48
	ldrb	w10, [sp, 168]
	mul	x30, x6, x11
	lsr	x14, x30, x10
	b	.L2582
.L787:
	adrp	x9, .LC40
	adrp	x12, .LC39
	ldr	q3, [x9, #:lo12:.LC40]
	ldr	q21, [x12, #:lo12:.LC39]
	umov	x10, v3.d[0]
	b	.L460
.L788:
	adrp	x30, .LC42
	adrp	x14, .LC41
	ldr	q2, [x30, #:lo12:.LC42]
	ldr	q21, [x14, #:lo12:.LC41]
	umov	x10, v2.d[0]
	b	.L460
.L709:
	mov	w6, -1
	mov	w30, 0
	str	wzr, [sp, 168]
	str	w6, [sp, 232]
.L371:
	add	x17, x21, 5
	cmp	x20, x17
	bcc	.L385
	cmp	w23, 8
	beq	.L2801
	ldr	w16, [sp, 200]
	mov	w0, 31153
	movk	w0, 0x9e37, lsl 16
	mul	w6, w12, w0
	neg	w2, w16
	lsr	w1, w6, w2
.L387:
	ldr	w2, [sp, 352]
	uxtw	x6, w1
	mul	x16, x6, x22
	cmp	w2, 0
	ble	.L385
	add	x1, x22, x16
	add	x18, x19, x16, lsl 2
	str	x3, [sp, 248]
	add	x7, x19, x1, lsl 2
.L400:
	ldr	w3, [x18]
	cbz	w3, .L388
	sub	w5, w3, #1
	sub	w0, w3, #1
	cmp	x5, x15
	bcs	.L388
	ldr	w17, [x24, w0, uxtw]
	add	x2, x24, x5
	cmp	w17, w12
	bne	.L388
	ldr	w6, [sp, 240]
	sub	w16, w6, w0
	cmp	w16, w10
	csel	w6, w10, w16, cs
	cmp	w6, 7
	ble	.L390
	and	x17, x6, 4294967288
	mov	x1, 0
	sub	x3, x17, #8
	lsr	x5, x3, 3
	add	x3, x5, 1
	ands	x5, x3, 7
	beq	.L2722
	cmp	x5, 1
	beq	.L2009
	cmp	x5, 2
	beq	.L2010
	cmp	x5, 3
	beq	.L2011
	cmp	x5, 4
	beq	.L2012
	cmp	x5, 5
	beq	.L2013
	cmp	x5, 6
	bne	.L2802
.L2014:
	ldr	x5, [x4, x1]
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2482
	add	x1, x1, 8
.L2013:
	ldr	x5, [x4, x1]
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2482
	add	x1, x1, 8
.L2012:
	ldr	x5, [x4, x1]
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2482
	add	x1, x1, 8
.L2011:
	ldr	x5, [x4, x1]
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2482
	add	x1, x1, 8
.L2010:
	ldr	x5, [x4, x1]
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2482
	add	x1, x1, 8
.L2009:
	ldr	x5, [x4, x1]
	mov	w3, w1
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2482
	add	x1, x1, 8
	cmp	x1, x17
	beq	.L2597
.L2722:
	str	w23, [sp, 160]
.L393:
	ldr	x5, [x4, x1]
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2728
	add	x1, x1, 8
	ldr	x5, [x4, x1]
	mov	x23, x1
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2728
	add	x1, x1, 8
	ldr	x5, [x4, x1]
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2728
	add	x1, x23, 16
	ldr	x5, [x4, x1]
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2728
	add	x1, x23, 24
	ldr	x5, [x4, x1]
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2728
	add	x1, x23, 32
	ldr	x5, [x4, x1]
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2728
	add	x1, x23, 40
	ldr	x5, [x4, x1]
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2728
	add	x1, x23, 48
	ldr	x5, [x4, x1]
	mov	w3, w1
	ldr	x0, [x2, x1]
	cmp	x5, x0
	bne	.L2728
	add	x1, x23, 56
	cmp	x1, x17
	bne	.L393
	ldr	w23, [sp, 160]
.L2597:
	add	w0, w3, 8
	cmp	w6, w0
	ble	.L392
.L395:
	ldrb	w17, [x4, w0, sxtw]
	ldrb	w5, [x2, w0, sxtw]
	cmp	w17, w5
	bne	.L392
	add	w1, w0, 1
	cmp	w6, w1
	ble	.L737
	ldrb	w3, [x4, w1, sxtw]
	ldrb	w17, [x2, w1, sxtw]
	cmp	w3, w17
	bne	.L737
	add	w1, w0, 2
	cmp	w6, w1
	ble	.L737
	ldrb	w3, [x4, w1, sxtw]
	ldrb	w5, [x2, w1, sxtw]
	cmp	w3, w5
	bne	.L737
	add	w1, w0, 3
	cmp	w6, w1
	ble	.L737
	ldrb	w17, [x4, w1, sxtw]
	ldrb	w3, [x2, w1, sxtw]
	cmp	w17, w3
	bne	.L737
	add	w1, w0, 4
	cmp	w6, w1
	ble	.L737
	ldrb	w17, [x4, w1, sxtw]
	ldrb	w5, [x2, w1, sxtw]
	cmp	w17, w5
	bne	.L737
	add	w1, w0, 5
	cmp	w6, w1
	ble	.L737
	ldrb	w3, [x4, w1, sxtw]
	ldrb	w17, [x2, w1, sxtw]
	cmp	w3, w17
	bne	.L737
	add	w1, w0, 6
	cmp	w6, w1
	ble	.L737
	ldrb	w3, [x4, w1, sxtw]
	ldrb	w5, [x2, w1, sxtw]
	cmp	w3, w5
	bne	.L737
	add	w1, w0, 7
	cmp	w6, w1
	ble	.L737
	ldrb	w2, [x2, w1, sxtw]
	add	w6, w0, 8
	ldrb	w17, [x4, w1, sxtw]
	cmp	w17, w2
	csel	w0, w6, w1, eq
	b	.L392
.L2767:
	cmp	w5, 0
	ble	.L704
	mov	x17, 0
	mov	w30, 0
	str	x3, [sp, 160]
	ubfiz	x18, x5, 2, 32
	.p2align 3,,7
.L370:
	add	x0, x8, x17
	ldr	w2, [x0, 56]
	cbz	w2, .L360
	uxtw	x6, w2
	cmp	x6, x15
	bhi	.L360
	sub	x3, x15, x6
	ldr	w1, [x24, x3]
	add	x6, x24, x3
	cmp	w1, w12
	bne	.L360
	cmp	w2, w10
	csel	w2, w10, w2, cs
	cmp	w2, 7
	ble	.L706
	and	x16, x2, 4294967288
	mov	x1, 0
	sub	x5, x16, #8
	lsr	x7, x5, 3
	add	x0, x7, 1
	ands	x5, x0, 7
	beq	.L365
	cmp	x5, 1
	beq	.L1997
	cmp	x5, 2
	beq	.L1998
	cmp	x5, 3
	beq	.L1999
	cmp	x5, 4
	beq	.L2000
	cmp	x5, 5
	beq	.L2001
	cmp	x5, 6
	beq	.L2002
	ldr	x0, [x24, x3]
	ldr	x5, [x4]
	cmp	x5, x0
	bne	.L2478
	mov	x1, 8
.L2002:
	ldr	x5, [x4, x1]
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x1, 8
.L2001:
	ldr	x5, [x4, x1]
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x1, 8
.L2000:
	ldr	x5, [x4, x1]
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x1, 8
.L1999:
	ldr	x5, [x4, x1]
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x1, 8
.L1998:
	ldr	x5, [x4, x1]
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x1, 8
.L1997:
	ldr	x5, [x4, x1]
	mov	w3, w1
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x1, 8
	cmp	x1, x16
	beq	.L2596
.L365:
	ldr	x5, [x4, x1]
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x1, 8
	ldr	x5, [x4, x1]
	mov	x7, x1
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x1, 8
	ldr	x5, [x4, x1]
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x7, 16
	ldr	x5, [x4, x1]
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x7, 24
	ldr	x5, [x4, x1]
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x7, 32
	ldr	x5, [x4, x1]
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x7, 40
	ldr	x5, [x4, x1]
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x7, 48
	ldr	x5, [x4, x1]
	mov	w3, w1
	ldr	x0, [x6, x1]
	cmp	x5, x0
	bne	.L2478
	add	x1, x7, 56
	cmp	x1, x16
	bne	.L365
.L2596:
	add	w16, w3, 8
.L362:
	cmp	w2, w16
	ble	.L707
	ldrb	w7, [x4, w16, sxtw]
	ldrb	w5, [x6, w16, sxtw]
	cmp	w7, w5
	bne	.L707
	add	w3, w16, 1
	cmp	w2, w3
	ble	.L364
	ldrb	w0, [x4, w3, sxtw]
	ldrb	w1, [x6, w3, sxtw]
	cmp	w0, w1
	bne	.L364
	add	w3, w16, 2
	cmp	w2, w3
	ble	.L364
	ldrb	w7, [x4, w3, sxtw]
	ldrb	w5, [x6, w3, sxtw]
	cmp	w7, w5
	bne	.L364
	add	w3, w16, 3
	cmp	w2, w3
	ble	.L364
	ldrb	w0, [x4, w3, sxtw]
	ldrb	w1, [x6, w3, sxtw]
	cmp	w0, w1
	bne	.L364
	add	w3, w16, 4
	cmp	w2, w3
	ble	.L364
	ldrb	w7, [x4, w3, sxtw]
	ldrb	w5, [x6, w3, sxtw]
	cmp	w7, w5
	bne	.L364
	add	w3, w16, 5
	cmp	w2, w3
	ble	.L364
	ldrb	w0, [x4, w3, sxtw]
	ldrb	w1, [x6, w3, sxtw]
	cmp	w0, w1
	bne	.L364
	add	w3, w16, 6
	cmp	w2, w3
	ble	.L364
	ldrb	w7, [x4, w3, sxtw]
	ldrb	w5, [x6, w3, sxtw]
	cmp	w7, w5
	bne	.L364
	add	w3, w16, 7
	cmp	w2, w3
	ble	.L364
	ldrb	w6, [x6, w3, sxtw]
	add	w2, w16, 8
	ldrb	w16, [x4, w3, sxtw]
	cmp	w16, w6
	csel	w3, w2, w3, eq
.L364:
	cmp	w30, w3
	csel	w30, w30, w3, ge
	.p2align 3,,7
.L360:
	add	x17, x17, 4
	cmp	x17, x18
	bne	.L370
	ldr	w4, [sp, 184]
	mov	w10, 1
	sub	w12, w30, w26
	cmp	w12, w10
	ldr	x3, [sp, 160]
	ccmp	w4, w30, 0, ge
	bgt	.L352
.L2768:
	mov	x21, x15
	b	.L401
.L789:
	adrp	x13, .LC44
	adrp	x1, .LC43
	ldr	q1, [x13, #:lo12:.LC44]
	ldr	q21, [x1, #:lo12:.LC43]
	umov	x10, v1.d[0]
	b	.L460
.L2478:
	eor	x3, x5, x0
	rbit	x0, x3
	clz	x7, x0
	asr	w5, w7, 3
	add	w3, w5, w1
	cmp	w30, w3
	csel	w30, w30, w3, ge
	b	.L360
.L790:
	adrp	x3, .LC46
	adrp	x2, .LC45
	ldr	q30, [x3, #:lo12:.LC46]
	ldr	q21, [x2, #:lo12:.LC45]
	umov	x10, v30.d[0]
	b	.L460
.L792:
	adrp	x17, .LC50
	adrp	x11, .LC49
	ldr	q23, [x17, #:lo12:.LC50]
	ldr	q21, [x11, #:lo12:.LC49]
	umov	x10, v23.d[0]
	b	.L460
.L791:
	adrp	x6, .LC48
	adrp	x8, .LC47
	ldr	q24, [x6, #:lo12:.LC48]
	ldr	q21, [x8, #:lo12:.LC47]
	umov	x10, v24.d[0]
	b	.L460
.L2758:
	.cfi_restore 21
	.cfi_restore 22
	.cfi_restore 23
	.cfi_restore 24
	.cfi_restore 27
	.cfi_restore 28
	mov	x3, 15
	mov	x0, 4
	str	wzr, [sp, 424]
	mov	x2, 32
	movk	x0, 0x1, lsl 32
	movk	x3, 0x2, lsl 32
	movk	x2, 0x4, lsl 32
	mov	x1, 2048
	add	x4, sp, 384
	stp	x3, x0, [sp, 384]
	str	x4, [sp, 280]
	stp	x0, x2, [sp, 400]
	str	x1, [sp, 416]
	b	.L298
.L797:
	.cfi_offset 21, -20928
	.cfi_offset 22, -20920
	.cfi_offset 23, -20912
	.cfi_offset 24, -20904
	.cfi_offset 27, -20880
	.cfi_offset 28, -20872
	mov	x5, x2
	b	.L463
.L475:
	ldr	w1, [sp, 3184]
	b	.L486
.L794:
	adrp	x28, .LC54
	ldr	q20, [x28, #:lo12:.LC54]
	str	q20, [sp, 128]
	ldrsw	x5, [sp, 128]
	b	.L463
.L793:
	adrp	x7, .LC52
	adrp	x0, .LC51
	ldr	q22, [x7, #:lo12:.LC52]
	ldr	q21, [x0, #:lo12:.LC51]
	umov	x10, v22.d[0]
	b	.L460
.L2766:
	ldr	x30, [x4]
	mov	x5, 51847
	movk	x5, 0x85eb, lsl 16
	movk	x5, 0x79b1, lsl 32
	movk	x5, 0x9e37, lsl 48
	ldr	w6, [sp, 200]
	mul	x12, x30, x5
	neg	w7, w6
	lsr	x17, x12, x7
	b	.L355
.L339:
	cmp	w12, 0
	mov	w10, 0
	bgt	.L344
	b	.L337
	.p2align 2,,3
.L2775:
	ldr	x14, [x28, x4]
	mov	x13, 51847
	movk	x13, 0x85eb, lsl 16
	movk	x13, 0x79b1, lsl 32
	movk	x13, 0x9e37, lsl 48
	ldrb	w9, [sp, 168]
	mul	x0, x14, x13
	lsr	x17, x0, x9
	b	.L2579
.L466:
	add	w25, w25, 1
	b	.L468
.L780:
	mov	x0, 39
	b	.L430
.L760:
	adrp	x7, .LC55
	adrp	x5, .LC56
	ldr	q19, [x7, #:lo12:.LC55]
	ldr	q20, [x5, #:lo12:.LC56]
	umov	x12, v19.d[0]
	umov	x15, v20.d[0]
.L428:
	adrp	x13, .LANCHOR2
	add	x9, x13, :lo12:.LANCHOR2
	add	w14, w15, 1
	ldr	w1, [x9, w14, sxtw 2]
	mov	w2, w15
	cmp	w1, w6
	bhi	.L427
	add	w17, w15, 2
	ldr	w7, [x9, w17, sxtw 2]
	cmp	w6, w7
	bcc	.L2803
	cmp	w12, 2
	beq	.L763
	add	w18, w15, 3
	ldr	w5, [x9, w18, sxtw 2]
	cmp	w6, w5
	bcc	.L762
	cmp	w12, 3
	beq	.L763
	add	w12, w15, 4
	mov	w15, 48
	ldr	w16, [x9, w12, sxtw 2]
	cmp	w6, w16
	csel	w2, w18, w15, cc
	b	.L427
.L2793:
	movi	v22.4s, 0
	mov	x21, 12768
	mov	x22, 7280
	mov	x23, 5232
	add	x21, sp, x21
	strb	wzr, [x24, 48]
	add	x20, sp, 3184
	add	x22, sp, x22
	add	x23, sp, x23
	stp	q22, q22, [sp, 432]
	str	q22, [sp, 464]
.L469:
	mov	x28, 11520
	movi	v6.4s, 0x1
	add	x30, sp, x28
	ldr	q7, [x30, 52]
	ldr	q16, [x30, 68]
	ldr	q17, [x30, 84]
	cmeq	v19.4s, v7.4s, #0
	ldr	q0, [x30, 100]
	cmtst	v20.4s, v16.4s, v16.4s
	ldr	q18, [x30, 116]
	cmtst	v21.4s, v17.4s, v17.4s
	ldr	q26, [x30, 132]
	bic	v1.16b, v6.16b, v19.16b
	cmtst	v2.4s, v0.4s, v0.4s
	ldr	q27, [x30, 148]
	cmtst	v24.4s, v18.4s, v18.4s
	ldr	q28, [x30, 164]
	sub	v31.4s, v1.4s, v20.4s
	cmtst	v30.4s, v26.4s, v26.4s
	ldr	q29, [x30, 180]
	cmtst	v3.4s, v27.4s, v27.4s
	ldr	q18, [x30, 196]
	sub	v22.4s, v31.4s, v21.4s
	cmtst	v23.4s, v28.4s, v28.4s
	cmtst	v4.4s, v29.4s, v29.4s
	sub	v5.4s, v22.4s, v2.4s
	cmtst	v26.4s, v18.4s, v18.4s
	sub	v25.4s, v5.4s, v24.4s
	sub	v7.4s, v25.4s, v30.4s
	sub	v16.4s, v7.4s, v3.4s
	sub	v17.4s, v16.4s, v23.4s
	sub	v0.4s, v17.4s, v4.4s
	sub	v27.4s, v0.4s, v26.4s
	addv	s28, v27.4s
	fmov	w7, s28
	cbz	w7, .L2804
	cmp	w7, 1
	beq	.L2805
	mov	x16, -1
	mov	x13, 12780
	str	s6, [sp, 200]
	mov	w8, w7
	mov	w2, 0
	mov	w4, 0
	mov	w27, w16
	add	x6, sp, x13
	add	x25, sp, 496
	mov	x7, x24
.L509:
	mov	x14, 0
	mov	w0, 0
	.p2align 3,,7
.L513:
	add	x24, x19, x14, lsl 2
	ldr	w17, [x24, 2244]
	cbz	w17, .L512
	sbfiz	x12, x0, 4, 32
	add	w3, w17, w4
	add	x11, x21, x12
	str	w3, [x21, x12]
	str	x16, [x11, 4]
	str	w0, [x20, w0, sxtw 2]
	add	w0, w0, 1
	str	w14, [x6, x12]
.L512:
	add	x14, x14, 1
	add	x10, x19, x14, lsl 2
	ldr	w9, [x10, 2244]
	cbz	w9, .L1713
	sbfiz	x1, x0, 4, 32
	add	w18, w9, w4
	add	x28, x21, x1
	str	w18, [x21, x1]
	str	x16, [x28, 4]
	str	w0, [x20, w0, sxtw 2]
	add	w0, w0, 1
	str	w14, [x6, x1]
.L1713:
	add	x30, x14, 1
	add	x13, x19, x30, lsl 2
	ldr	w24, [x13, 2244]
	cbz	w24, .L1715
	sbfiz	x3, x0, 4, 32
	add	w17, w24, w4
	add	x12, x21, x3
	str	w17, [x21, x3]
	str	x16, [x12, 4]
	str	w0, [x20, w0, sxtw 2]
	add	w0, w0, 1
	str	w30, [x6, x3]
.L1715:
	add	x9, x14, 2
	add	x11, x19, x9, lsl 2
	ldr	w10, [x11, 2244]
	cbz	w10, .L1717
	sbfiz	x1, x0, 4, 32
	add	w18, w10, w4
	add	x28, x21, x1
	str	w18, [x21, x1]
	str	x16, [x28, 4]
	str	w0, [x20, w0, sxtw 2]
	add	w0, w0, 1
	str	w9, [x6, x1]
.L1717:
	add	x30, x14, 3
	add	x13, x19, x30, lsl 2
	ldr	w24, [x13, 2244]
	cbz	w24, .L1719
	sbfiz	x3, x0, 4, 32
	add	w17, w24, w4
	add	x12, x21, x3
	str	w17, [x21, x3]
	str	x16, [x12, 4]
	str	w0, [x20, w0, sxtw 2]
	add	w0, w0, 1
	str	w30, [x6, x3]
.L1719:
	cmp	x14, 36
	add	x14, x14, 4
	bne	.L513
	asr	w9, w0, 1
	sub	w13, w9, #1
	cbz	w9, .L514
	lsl	w4, w13, 1
	add	x14, x20, w9, uxtw 2
	add	w4, w4, 1
	.p2align 3,,7
.L519:
	cmp	w0, w4
	ldr	w28, [x14, -4]
	mov	w1, w4
	ble	.L819
	sbfiz	x10, x28, 4, 32
	mov	w11, w13
	ldr	w30, [x21, x10]
	b	.L518
	.p2align 2,,3
.L2806:
	ldr	w3, [x20, w17, sxtw 2]
	sbfiz	x12, x3, 4, 32
	ldr	w18, [x21, x12]
	cmp	w18, w9
	bcc	.L821
	ccmp	w3, w10, 0, eq
	cset	w24, lt
	cmp	w24, 0
	csel	w17, w17, w1, ne
	csel	w10, w3, w10, ne
.L516:
	lsl	w1, w17, 1
	cmp	w30, w9
	add	w1, w1, 1
	bhi	.L517
	ccmp	w28, w10, 4, eq
	ble	.L515
.L517:
	cmp	w1, w0
	str	w10, [x20, w11, sxtw 2]
	mov	w11, w17
	bge	.L515
.L518:
	ldr	w10, [x20, w1, sxtw 2]
	add	w18, w11, 1
	lsl	w17, w18, 1
	cmp	w17, w0
	sbfiz	x24, x10, 4, 32
	ldr	w9, [x21, x24]
	blt	.L2806
	mov	w17, w1
	b	.L516
	.p2align 2,,3
.L821:
	mov	w10, w3
	mov	w9, w18
	b	.L516
.L819:
	mov	w11, w13
	.p2align 3,,7
.L515:
	sub	w13, w13, #1
	str	w28, [x20, w11, sxtw 2]
	sub	x14, x14, #4
	cmn	w13, #1
	sub	w4, w4, #2
	bne	.L519
	sub	w28, w0, #2
	sxtw	x11, w0
	stp	x15, x5, [sp, 160]
	add	x9, x20, x28, lsl 2
	sub	x18, x11, x28
	lsl	w24, w0, 1
	sub	w10, w0, #2
	sub	w1, w24, w0
	add	x11, x21, w0, uxtw 4
	sub	x13, x9, #4
	sub	w0, w0, #1
	str	w8, [sp, 176]
	ldr	w30, [x13, x18, lsl 2]
	cmp	w0, 1
	mov	x15, x26
	mov	w28, w2
	ldr	w12, [sp, 3184]
	sbfiz	x5, x30, 4, 32
	ldr	w26, [x21, x5]
	beq	.L520
	.p2align 3,,7
.L2809:
	mov	w2, 1
	mov	w5, 0
	b	.L524
	.p2align 2,,3
.L2807:
	ldr	w14, [x20, w3, sxtw 2]
	sbfiz	x17, x14, 4, 32
	ldr	w17, [x21, x17]
	cmp	w17, w8
	bcc	.L825
	ccmp	w14, w4, 0, eq
	cset	w17, lt
	cmp	w17, 0
	csel	w3, w3, w2, ne
	csel	w4, w14, w4, ne
.L521:
	lsl	w2, w3, 1
	cmp	w8, w26
	add	w2, w2, 1
	bcc	.L522
	ccmp	w30, w4, 4, eq
	ble	.L523
.L522:
	cmp	w0, w2
	str	w4, [x20, w5, sxtw 2]
	mov	w5, w3
	ble	.L523
.L524:
	ldr	w4, [x20, w2, sxtw 2]
	add	w8, w5, 1
	lsl	w3, w8, 1
	cmp	w0, w3
	sbfiz	x17, x4, 4, 32
	ldr	w8, [x21, x17]
	bgt	.L2807
	mov	w3, w2
	b	.L521
	.p2align 2,,3
.L825:
	mov	w4, w14
	mov	w8, w17
	b	.L521
	.p2align 2,,3
.L523:
	cmp	w10, 1
	str	w30, [x20, w5, sxtw 2]
	mov	w3, w10
	ldr	w26, [x9]
	ldr	w5, [sp, 3184]
	beq	.L828
	sbfiz	x30, x26, 4, 32
	mov	w2, 1
	str	w24, [sp, 128]
	ldr	w17, [x21, x30]
	mov	w8, 0
	str	w5, [sp, 152]
	b	.L529
	.p2align 2,,3
.L2808:
	ldr	w24, [x20, w4, sxtw 2]
	sbfiz	x30, x24, 4, 32
	ldr	w30, [x21, x30]
	cmp	w30, w14
	bcc	.L830
	ccmp	w24, w5, 0, eq
	cset	w30, lt
	cmp	w30, 0
	csel	w4, w4, w2, ne
	csel	w5, w24, w5, ne
.L527:
	lsl	w2, w4, 1
	cmp	w17, w14
	add	w2, w2, 1
	bhi	.L528
	ccmp	w26, w5, 4, eq
	ble	.L2615
.L528:
	cmp	w10, w2
	str	w5, [x20, w8, sxtw 2]
	mov	w8, w4
	ble	.L2615
.L529:
	ldr	w5, [x20, w2, sxtw 2]
	add	w24, w8, 1
	lsl	w4, w24, 1
	cmp	w10, w4
	sbfiz	x14, x5, 4, 32
	ldr	w14, [x21, x14]
	bgt	.L2808
	mov	w4, w2
	b	.L527
	.p2align 2,,3
.L830:
	mov	w5, w24
	mov	w14, w30
	b	.L527
	.p2align 2,,3
.L2615:
	ldr	w24, [sp, 128]
	ldr	w5, [sp, 152]
.L526:
	sbfiz	x17, x12, 4, 32
	sbfiz	x4, x5, 4, 32
	str	w26, [x20, w8, sxtw 2]
	ldr	w30, [x21, x4]
	ldr	w26, [x21, x17]
	stp	w5, w27, [x11, 8]
	add	w14, w26, w30
	stp	w14, w12, [x11]
	str	w1, [x9]
	b	.L534
	.p2align 2,,3
.L530:
	str	w1, [x20, x17, lsl 2]
	str	w5, [x20, w3, sxtw 2]
	mov	w3, w2
	cbz	w2, .L531
	ldr	w1, [x20, x17, lsl 2]
.L534:
	sub	w9, w3, #1
	sbfiz	x12, x1, 4, 32
	asr	w2, w9, 1
	ldr	w8, [x21, x12]
	sxtw	x17, w2
	ldr	w5, [x20, x17, lsl 2]
	sbfiz	x4, x5, 4, 32
	ldr	w26, [x21, x4]
	cmp	w26, w8
	bhi	.L530
	ccmp	w5, w1, 4, eq
	bgt	.L530
.L531:
	mov	x9, x13
	sub	w1, w24, w0
	ldr	w12, [sp, 3184]
	sub	x13, x9, #4
	sub	w0, w0, #1
	ldr	w30, [x13, x18, lsl 2]
	cmp	w0, 1
	add	x11, x11, 16
	sub	w10, w10, #1
	sbfiz	x5, x30, 4, 32
	ldr	w26, [x21, x5]
	bne	.L2809
.L520:
	sbfiz	x0, x12, 4, 32
	mov	w8, w26
	str	w1, [sp, 3184]
	ldr	w17, [x21, x0]
	mov	w2, w28
	mov	x26, x15
	ldp	x15, x5, [sp, 160]
	add	w3, w17, w8
	ldr	w8, [sp, 176]
	stp	w30, w27, [x11, 8]
	stp	w3, w12, [x11]
.L525:
	mov	w13, 0
	mov	w24, 0
	stp	xzr, xzr, [x25]
	mov	w4, 1
	mov	w18, 0
	stp	xzr, xzr, [x25, 16]
	str	xzr, [x25, 32]
	str	w1, [sp, 5232]
	str	wzr, [sp, 7280]
	b	.L539
	.p2align 2,,3
.L2810:
	cmp	w13, 0
	mov	w4, w18
	csinc	w11, w13, wzr, ne
	strb	w11, [x25, w14, sxtw]
	cmp	w24, w13
	sub	w18, w4, #1
	csel	w24, w24, w13, ge
	cbz	w4, .L538
.L2811:
	sxtw	x28, w18
	ldr	w1, [x23, x28, lsl 2]
	ldr	w13, [x22, x28, lsl 2]
.L539:
	sbfiz	x1, x1, 4, 32
	add	w10, w13, 1
	ldr	w14, [x6, x1]
	sbfiz	x9, x18, 2, 32
	add	x12, x21, x1
	tbz	w14, #31, .L2810
	ldr	d6, [x12, 4]
	str	w10, [x22, w18, sxtw 2]
	str	d6, [x23, x9]
	str	w10, [x22, w4, sxtw 2]
	add	w4, w4, 1
	sub	w18, w4, #1
	cbnz	w4, .L2811
.L538:
	cmp	w24, 10
	ble	.L2616
	cmp	w2, 15
	add	w28, w2, 1
	beq	.L541
	ldr	w24, [sp, 200]
	lsl	w4, w24, w2
	mov	w2, w28
	b	.L509
.L738:
	mov	w5, -1
	mov	w30, w0
	str	w16, [sp, 168]
	str	w5, [sp, 232]
.L388:
	add	x18, x18, 4
	cmp	x18, x7
	bne	.L400
	ldr	x3, [sp, 248]
	b	.L385
.L828:
	mov	w8, 0
	b	.L526
.L421:
	ldr	w1, [sp, 152]
	cmp	w1, 3
	beq	.L423
	ldr	w9, [sp, 12836]
	subs	w5, w28, w9
	ccmn	w5, #16, 1, ne
	blt	.L423
	cmp	w5, 0
	csneg	w16, w5, w5, ge
	cmp	w14, w16
	ccmp	w5, 15, 0, gt
	bgt	.L423
.L645:
	mov	w7, 3
	strb	w5, [x4, 15]
	b	.L415
.L514:
	ldr	w1, [sp, 3184]
	b	.L525
.L423:
	cmn	w7, #1
	beq	.L424
.L420:
	and	w7, w7, 255
.L2843:
	ldr	w17, [sp, 152]
	add	w12, w7, w17
	strb	w12, [x4, 12]
	b	.L424
.L2728:
	ldr	w23, [sp, 160]
.L2482:
	eor	x3, x5, x0
	rbit	x5, x3
	clz	x0, x5
	asr	w2, w0, 3
	add	w0, w2, w1
.L392:
	cmp	w0, w30
	bgt	.L738
	cmp	w0, 0
	ccmp	w0, w30, 0, ne
	bne	.L388
	ldr	w17, [sp, 232]
	ldr	w6, [sp, 168]
	cmp	w17, 0
	ccmp	w16, w6, 2, ge
	cset	w1, cc
	cmp	w1, 0
	csel	w16, w16, w6, ne
	csinv	w3, w17, wzr, eq
	csel	w30, w0, w30, ne
	str	w16, [sp, 168]
	str	w3, [sp, 232]
	b	.L388
.L766:
	adrp	x12, .LC28
	adrp	x15, .LC8
	ldr	q26, [x12, #:lo12:.LC28]
	ldr	q27, [x15, #:lo12:.LC8]
	umov	x17, v26.d[0]
	umov	x18, v27.d[0]
.L431:
	adrp	x16, .LANCHOR2
	add	x6, x16, :lo12:.LANCHOR2
	add	w30, w18, 1
	add	x11, x6, 208
	sxtw	x13, w30
	ldrh	w10, [x11, w30, sxtw 1]
	sxtw	x0, w18
	cmp	w26, w10
	bcc	.L430
	add	w9, w18, 2
	ldrh	w14, [x11, w9, sxtw 1]
	sxtw	x2, w9
	cmp	w26, w14
	bcc	.L2812
	cmp	w17, 2
	mov	w13, w17
	mov	x0, 39
	beq	.L430
	add	w10, w18, 3
	ldrh	w1, [x11, w10, sxtw 1]
	cmp	w26, w1
	bcc	.L773
	cmp	w17, 3
	beq	.L430
	mov	w9, w18
	b	.L663
.L751:
	adrp	x18, .LC37
	adrp	x16, .LC38
	ldr	q6, [x18, #:lo12:.LC37]
	ldr	q7, [x16, #:lo12:.LC38]
	umov	x12, v6.d[0]
	umov	x15, v7.d[0]
	b	.L428
.L750:
	adrp	x11, .LC36
	adrp	x30, .LC21
	ldr	q16, [x11, #:lo12:.LC36]
	ldr	q17, [x30, #:lo12:.LC21]
	umov	x12, v16.d[0]
	umov	x15, v17.d[0]
	b	.L428
.L749:
	adrp	x0, .LC34
	adrp	x10, .LC35
	ldr	q31, [x0, #:lo12:.LC34]
	ldr	q18, [x10, #:lo12:.LC35]
	umov	x12, v31.d[0]
	umov	x15, v18.d[0]
	b	.L428
.L2783:
	ldr	w15, [sp, 184]
	cmp	w15, w26
	ble	.L334
	b	.L335
.L768:
	adrp	x2, .LC30
	adrp	x1, .LC31
	ldr	q22, [x2, #:lo12:.LC30]
	ldr	q23, [x1, #:lo12:.LC31]
	umov	x17, v22.d[0]
	umov	x18, v23.d[0]
	b	.L431
.L767:
	adrp	x7, .LC29
	adrp	x5, .LC10
	ldr	q24, [x7, #:lo12:.LC29]
	ldr	q25, [x5, #:lo12:.LC10]
	umov	x17, v24.d[0]
	umov	x18, v25.d[0]
	b	.L431
.L753:
	adrp	x7, .LC41
	adrp	x5, .LC42
	ldr	q2, [x7, #:lo12:.LC41]
	ldr	q3, [x5, #:lo12:.LC42]
	umov	x12, v2.d[0]
	umov	x15, v3.d[0]
	b	.L428
.L752:
	adrp	x12, .LC39
	adrp	x15, .LC40
	ldr	q4, [x12, #:lo12:.LC39]
	ldr	q5, [x15, #:lo12:.LC40]
	umov	x12, v4.d[0]
	umov	x15, v5.d[0]
	b	.L428
.L374:
	cmp	w16, 0
	mov	w5, 0
	bgt	.L379
	b	.L372
	.p2align 2,,3
.L770:
	mov	x0, 33
	b	.L430
.L2770:
	adrp	x0, .LC32
	adrp	x14, .LC33
	ldr	q20, [x0, #:lo12:.LC32]
	ldr	q21, [x14, #:lo12:.LC33]
	umov	x17, v20.d[0]
	umov	x18, v21.d[0]
	b	.L431
.L755:
	adrp	x1, .LC45
	adrp	x14, .LC46
	ldr	q29, [x1, #:lo12:.LC45]
	ldr	q30, [x14, #:lo12:.LC46]
	umov	x12, v29.d[0]
	umov	x15, v30.d[0]
	b	.L428
.L754:
	adrp	x2, .LC43
	adrp	x17, .LC44
	ldr	q0, [x2, #:lo12:.LC43]
	ldr	q1, [x17, #:lo12:.LC44]
	umov	x12, v0.d[0]
	umov	x15, v1.d[0]
	b	.L428
.L891:
	mov	x0, 35
	b	.L430
.L2771:
	mov	x0, 34
	b	.L430
.L502:
	movi	v5.4s, 0
	strb	wzr, [x24, 48]
	cmp	w7, 2
	mov	x5, x8
	mov	w14, 1
	stp	q5, q5, [sp, 432]
	str	q5, [sp, 464]
	beq	.L503
	mov	w6, w14
.L504:
	add	w14, w14, 1
	lsl	w27, w6, w14
	cmp	w27, w7
	blt	.L504
.L503:
	ldr	w28, [x19, 2048]
	cbz	w28, .L1737
	strb	w14, [x24]
.L1737:
	mov	x17, 2
.L506:
	add	x8, x19, x17, lsl 2
	ldr	w30, [x8, 2044]
	cbz	w30, .L505
	add	x4, x24, x17
	strb	w14, [x4, -1]
.L505:
	add	x17, x17, 1
	add	x0, x19, x17, lsl 2
	ldr	w2, [x0, 2044]
	cbz	w2, .L1739
	add	x12, x24, x17
	strb	w14, [x12, -1]
.L1739:
	add	x16, x17, 1
	add	x9, x19, x16, lsl 2
	ldr	w1, [x9, 2044]
	cbz	w1, .L1741
	add	x11, x24, x16
	strb	w14, [x11, -1]
.L1741:
	add	x10, x17, 2
	add	x13, x19, x10, lsl 2
	ldr	w3, [x13, 2044]
	cbz	w3, .L1743
	add	x18, x24, x10
	strb	w14, [x18, -1]
.L1743:
	add	x25, x17, 3
	add	x7, x19, x25, lsl 2
	ldr	w6, [x7, 2044]
	cbz	w6, .L1745
	add	x27, x24, x25
	strb	w14, [x27, -1]
.L1745:
	add	x28, x17, 4
	add	x8, x19, x28, lsl 2
	ldr	w30, [x8, 2044]
	cbz	w30, .L1747
	add	x4, x24, x28
	strb	w14, [x4, -1]
.L1747:
	add	x0, x17, 5
	add	x2, x19, x0, lsl 2
	ldr	w12, [x2, 2044]
	cbz	w12, .L1749
	add	x16, x24, x0
	strb	w14, [x16, -1]
.L1749:
	add	x9, x17, 6
	add	x1, x19, x9, lsl 2
	ldr	w11, [x1, 2044]
	cbz	w11, .L1751
	add	x10, x24, x9
	strb	w14, [x10, -1]
.L1751:
	cmp	x17, 43
	add	x17, x17, 7
	bne	.L506
	b	.L469
.L2792:
	ldr	x1, [sp, 184]
	mov	w2, 11
	add	x0, x19, 1024
	bl	huff_lengths.constprop.0
	ldr	x15, [sp, 128]
	ldr	x5, [sp, 152]
	b	.L465
.L2803:
	mov	w2, w14
	b	.L427
.L541:
	add	x2, sp, 512
	stp	xzr, xzr, [sp, 496]
	cmp	w8, 2
	mov	x24, x7
	mov	w7, 1
	stp	xzr, xzr, [x2]
	str	xzr, [sp, 528]
	ble	.L542
	mov	w6, w7
.L543:
	add	w7, w7, 1
	lsl	w16, w6, w7
	cmp	w16, w8
	blt	.L543
.L542:
	mov	x0, 1
.L545:
	add	x27, x19, x0, lsl 2
	ldr	w13, [x27, 2240]
	cbz	w13, .L544
	add	x30, x25, x0
	strb	w7, [x30, -1]
.L544:
	add	x0, x0, 1
	add	x17, x19, x0, lsl 2
	ldr	w3, [x17, 2240]
	cbz	w3, .L1699
	add	x10, x25, x0
	strb	w7, [x10, -1]
.L1699:
	add	x9, x0, 1
	add	x1, x19, x9, lsl 2
	ldr	w12, [x1, 2240]
	cbz	w12, .L1701
	add	x14, x25, x9
	strb	w7, [x14, -1]
.L1701:
	add	x4, x0, 2
	add	x11, x19, x4, lsl 2
	ldr	w18, [x11, 2240]
	cbz	w18, .L1703
	add	x28, x25, x4
	strb	w7, [x28, -1]
.L1703:
	add	x8, x0, 3
	add	x2, x19, x8, lsl 2
	ldr	w6, [x2, 2240]
	cbz	w6, .L1705
	add	x16, x25, x8
	strb	w7, [x16, -1]
.L1705:
	add	x27, x0, 4
	add	x13, x19, x27, lsl 2
	ldr	w30, [x13, 2240]
	cbz	w30, .L1707
	add	x17, x25, x27
	strb	w7, [x17, -1]
.L1707:
	add	x10, x0, 5
	add	x3, x19, x10, lsl 2
	ldr	w9, [x3, 2240]
	cbz	w9, .L1709
	add	x1, x25, x10
	strb	w7, [x1, -1]
.L1709:
	add	x12, x0, 6
	add	x14, x19, x12, lsl 2
	ldr	w4, [x14, 2240]
	cbz	w4, .L1711
	add	x11, x25, x12
	strb	w7, [x11, -1]
.L1711:
	cmp	x0, 34
	add	x0, x0, 7
	bne	.L545
.L508:
	add	x27, sp, 1136
	mov	w2, 10
	str	x15, [sp, 128]
	add	x0, x19, 2404
	mov	x1, x27
	str	x5, [sp, 152]
	add	x19, sp, 1392
	bl	huff_lengths.constprop.0
	ldr	x1, [sp, 192]
	mov	x0, x19
	bl	huff_enc_init.constprop.0
	ldr	x1, [sp, 184]
	mov	x0, x20
	bl	huff_enc_init.constprop.0
	movi	v29.4s, 0
	mov	x2, 512
	mov	x0, x23
	mov	w1, 0
	str	q29, [sp, 7280]
	str	q29, [sp, 7296]
	str	q29, [sp, 7312]
	str	q29, [sp, 7328]
	str	q29, [sp, 12768]
	str	q29, [sp, 12784]
	str	q29, [sp, 12800]
	str	q29, [sp, 12816]
	bl	memset
	movi	v19.4s, 0
	add	x15, x23, 512
	mov	x2, 1024
	add	x0, x23, 768
	mov	w1, 0
	str	q19, [sp, 5744]
	stp	q19, q19, [x15, 16]
	stp	q19, q19, [x15, 48]
	stp	q19, q19, [x15, 80]
	stp	q19, q19, [x15, 112]
	stp	q19, q19, [x15, 144]
	stp	q19, q19, [x15, 176]
	stp	q19, q19, [x15, 208]
	str	q19, [x23, 752]
	bl	memset
	mov	x3, x24
	ldr	x18, [sp, 128]
	mov	w2, 0
	ldrb	w12, [x3], 49
	ldr	x5, [sp, 152]
	cbz	w12, .L1669
	ubfiz	x11, x12, 1, 8
	mov	w2, w12
	ldrh	w10, [x22, x11]
	add	w9, w10, 1
	strh	w9, [x22, x11]
.L1669:
	add	x30, x24, 1
	.p2align 3,,7
.L547:
	ldrb	w6, [x30]
	cbz	w6, .L546
	ubfiz	x16, x6, 1, 8
	cmp	w2, w6
	csel	w2, w2, w6, ge
	ldrh	w28, [x22, x16]
	add	w1, w28, 1
	strh	w1, [x22, x16]
.L546:
	ldrb	w13, [x30, 1]
	add	x30, x30, 1
	cbz	w13, .L1671
	ubfiz	x14, x13, 1, 8
	cmp	w2, w13
	csel	w2, w2, w13, ge
	ldrh	w8, [x22, x14]
	add	w17, w8, 1
	strh	w17, [x22, x14]
.L1671:
	ldrb	w0, [x30, 1]
	cbz	w0, .L1673
	ubfiz	x4, x0, 1, 8
	cmp	w2, w0
	csel	w2, w2, w0, ge
	ldrh	w7, [x22, x4]
	add	w15, w7, 1
	strh	w15, [x22, x4]
.L1673:
	ldrb	w12, [x30, 2]
	cbz	w12, .L1675
	ubfiz	x11, x12, 1, 8
	cmp	w2, w12
	csel	w2, w2, w12, ge
	ldrh	w10, [x22, x11]
	add	w9, w10, 1
	strh	w9, [x22, x11]
.L1675:
	ldrb	w6, [x30, 3]
	cbz	w6, .L1677
	ubfiz	x16, x6, 1, 8
	cmp	w2, w6
	csel	w2, w2, w6, ge
	ldrh	w28, [x22, x16]
	add	w1, w28, 1
	strh	w1, [x22, x16]
.L1677:
	ldrb	w13, [x30, 4]
	cbz	w13, .L1679
	ubfiz	x14, x13, 1, 8
	cmp	w2, w13
	csel	w2, w2, w13, ge
	ldrh	w8, [x22, x14]
	add	w17, w8, 1
	strh	w17, [x22, x14]
.L1679:
	ldrb	w0, [x30, 5]
	cbz	w0, .L1681
	ubfiz	x4, x0, 1, 8
	cmp	w2, w0
	csel	w2, w2, w0, ge
	ldrh	w7, [x22, x4]
	add	w15, w7, 1
	strh	w15, [x22, x4]
.L1681:
	ldrb	w12, [x30, 6]
	cbz	w12, .L1683
	ubfiz	x11, x12, 1, 8
	cmp	w2, w12
	csel	w2, w2, w12, ge
	ldrh	w10, [x22, x11]
	add	w9, w10, 1
	strh	w9, [x22, x11]
.L1683:
	add	x30, x30, 7
	cmp	x3, x30
	bne	.L547
	cbz	w2, .L551
	ubfiz	x16, x2, 1, 32
	mov	x0, 0
	sub	x3, x16, #2
	mov	w11, 0
	lsr	x6, x3, 1
	add	x28, x6, 1
	ands	x13, x28, 7
	beq	.L550
	cmp	x13, 1
	beq	.L2021
	cmp	x13, 2
	beq	.L2022
	cmp	x13, 3
	beq	.L2023
	cmp	x13, 4
	beq	.L2024
	cmp	x13, 5
	beq	.L2025
	cmp	x13, 6
	bne	.L2813
.L2026:
	add	x14, x22, x0
	add	x8, x21, x0
	ldrh	w17, [x14, 2]
	add	x0, x0, 2
	strh	w11, [x8, 2]
	add	w4, w17, w11
	lsl	w11, w4, 1
.L2025:
	add	x7, x22, x0
	add	x15, x21, x0
	ldrh	w12, [x7, 2]
	add	x0, x0, 2
	strh	w11, [x15, 2]
	add	w11, w12, w11
	lsl	w11, w11, 1
.L2024:
	add	x2, x22, x0
	add	x10, x21, x0
	ldrh	w9, [x2, 2]
	add	x0, x0, 2
	strh	w11, [x10, 2]
	add	w30, w9, w11
	lsl	w11, w30, 1
.L2023:
	add	x3, x22, x0
	add	x6, x21, x0
	ldrh	w28, [x3, 2]
	add	x0, x0, 2
	strh	w11, [x6, 2]
	add	w13, w28, w11
	lsl	w11, w13, 1
.L2022:
	add	x14, x22, x0
	add	x8, x21, x0
	ldrh	w17, [x14, 2]
	add	x0, x0, 2
	strh	w11, [x8, 2]
	add	w1, w17, w11
	lsl	w11, w1, 1
.L2021:
	add	x7, x22, x0
	add	x4, x21, x0
	ldrh	w15, [x7, 2]
	add	x0, x0, 2
	cmp	x16, x0
	strh	w11, [x4, 2]
	add	w12, w15, w11
	lsl	w11, w12, 1
	beq	.L551
.L550:
	add	x2, x22, x0
	add	x6, x22, x0
	ldrh	w30, [x2, 2]
	add	x14, x22, x0
	add	x10, x21, x0
	add	x1, x22, x0
	add	x28, x21, x0
	ldrh	w13, [x6, 4]
	add	x17, x21, x0
	add	x6, x22, x0
	strh	w11, [x10, 2]
	add	x2, x21, x0
	add	x9, x21, x0
	ldrh	w7, [x14, 6]
	add	x14, x21, x0
	add	w4, w30, w11
	lsl	w15, w4, 1
	ldrh	w12, [x1, 8]
	add	w11, w13, w15
	lsl	w30, w11, 1
	ldrh	w10, [x6, 10]
	strh	w15, [x28, 4]
	add	w28, w7, w30
	add	x15, x21, x0
	strh	w30, [x17, 6]
	add	x17, x22, x0
	lsl	w3, w28, 1
	ldrh	w4, [x17, 12]
	add	w8, w12, w3
	add	x12, x22, x0
	lsl	w1, w8, 1
	strh	w3, [x2, 8]
	add	x28, x21, x0
	ldrh	w2, [x12, 14]
	add	w11, w10, w1
	add	x10, x22, x0
	lsl	w30, w11, 1
	strh	w1, [x14, 10]
	add	x0, x0, 16
	ldrh	w14, [x10, 16]
	cmp	x16, x0
	add	w13, w4, w30
	strh	w30, [x15, 12]
	lsl	w17, w13, 1
	add	w3, w2, w17
	lsl	w8, w3, 1
	strh	w17, [x9, 14]
	add	w4, w14, w8
	strh	w8, [x28, 16]
	lsl	w11, w4, 1
	bne	.L550
.L551:
	mov	x2, 1
	b	.L549
.L552:
	add	x2, x2, 1
	cmp	x2, 50
	beq	.L2814
.L549:
	add	x16, x24, x2
	ldrb	w7, [x16, -1]
	cbz	w7, .L552
	ubfiz	x15, x7, 1, 8
	add	x12, x23, x2, lsl 1
	add	x30, x23, x2
	ldrh	w0, [x21, x15]
	ands	w6, w7, 7
	lsl	w9, w7, 16
	mov	w8, 0
	mov	w1, 0
	add	w11, w0, 1
	strh	w0, [x12, -2]
	strb	w7, [x30, 511]
	strh	w11, [x21, x15]
	beq	.L553
	cmp	w6, 1
	beq	.L2027
	cmp	w6, 2
	beq	.L2028
	cmp	w6, 3
	beq	.L2029
	cmp	w6, 4
	beq	.L2030
	cmp	w6, 5
	beq	.L2031
	cmp	w6, 6
	beq	.L2032
	and	w1, w0, 1
	mov	w8, 1
	lsr	w0, w0, 1
.L2032:
	mov	w10, w0
	add	w8, w8, 1
	bfi	w10, w1, 1, 31
	lsr	w0, w0, 1
	mov	w1, w10
.L2031:
	mov	w28, w0
	add	w8, w8, 1
	bfi	w28, w1, 1, 31
	lsr	w0, w0, 1
	mov	w1, w28
.L2030:
	mov	w13, w0
	add	w8, w8, 1
	bfi	w13, w1, 1, 31
	lsr	w0, w0, 1
	mov	w1, w13
.L2029:
	mov	w14, w0
	add	w8, w8, 1
	bfi	w14, w1, 1, 31
	lsr	w0, w0, 1
	mov	w1, w14
.L2028:
	mov	w17, w0
	add	w8, w8, 1
	bfi	w17, w1, 1, 31
	lsr	w0, w0, 1
	mov	w1, w17
.L2027:
	mov	w3, w0
	add	w8, w8, 1
	bfi	w3, w1, 1, 31
	cmp	w7, w8
	lsr	w0, w0, 1
	mov	w1, w3
	beq	.L2571
.L553:
	mov	w16, w0
	ubfx	x4, x0, 1, 1
	bfi	w16, w1, 1, 31
	ubfx	x15, x0, 2, 1
	ubfx	x30, x0, 3, 1
	ubfx	x10, x0, 4, 1
	ubfx	x6, x0, 5, 1
	orr	w12, w4, w16, lsl 1
	ubfx	x13, x0, 6, 1
	add	w8, w8, 8
	ubfx	x17, x0, 7, 1
	cmp	w7, w8
	orr	w11, w15, w12, lsl 1
	lsr	w0, w0, 8
	orr	w28, w30, w11, lsl 1
	orr	w14, w10, w28, lsl 1
	orr	w3, w6, w14, lsl 1
	orr	w1, w13, w3, lsl 1
	orr	w1, w17, w1, lsl 1
	bne	.L553
.L2571:
	add	x7, x23, x2, lsl 2
	orr	w9, w9, w1
	add	x2, x2, 1
	cmp	x2, 50
	str	w9, [x7, 764]
	bne	.L549
.L2814:
	movi	v20.4s, 0
	mov	x2, 512
	mov	w1, 0
	mov	x0, x22
	str	x5, [sp, 128]
	mov	x28, x25
	str	x18, [sp, 152]
	stp	q20, q20, [sp, 560]
	stp	q20, q20, [sp, 592]
	str	q20, [sp, 12768]
	str	q20, [sp, 12784]
	str	q20, [sp, 12800]
	str	q20, [sp, 12816]
	bl	memset
	movi	v21.4s, 0
	add	x18, x22, 512
	mov	w1, 0
	add	x0, x22, 768
	mov	x2, 1024
	str	q21, [sp, 7792]
	stp	q21, q21, [x18, 16]
	stp	q21, q21, [x18, 48]
	stp	q21, q21, [x18, 80]
	stp	q21, q21, [x18, 112]
	stp	q21, q21, [x18, 144]
	stp	q21, q21, [x18, 176]
	stp	q21, q21, [x18, 208]
	str	q21, [x22, 752]
	bl	memset
	mov	x8, 0
	ldr	x5, [sp, 128]
	add	x12, x25, 40
	mov	x1, x25
	add	x11, sp, 560
	ldr	x15, [sp, 152]
	mov	w0, 0
	cbz	x8, .L555
	ldrb	w16, [x25]
	cbz	w16, .L1592
	ubfiz	x4, x16, 1, 8
	mov	w0, w16
	ldrh	w30, [x11, x4]
	add	w10, w30, 1
	strh	w10, [x11, x4]
.L1592:
	ldrb	w13, [x25, 1]
	add	x6, x25, 1
	cbnz	w13, .L2815
.L1595:
	ldrb	w9, [x6, 1]
	add	x1, x6, 1
	cbz	w9, .L1598
	ubfiz	x7, x9, 1, 8
	cmp	w0, w9
	csel	w0, w0, w9, ge
	ldrh	w2, [x11, x7]
	add	w18, w2, 1
	strh	w18, [x11, x7]
.L1598:
	ldrb	w16, [x1, 1]
	add	x8, x1, 1
	cbz	w16, .L1601
	ubfiz	x30, x16, 1, 8
	cmp	w0, w16
	csel	w0, w0, w16, ge
	ldrh	w4, [x11, x30]
	add	w10, w4, 1
	strh	w10, [x11, x30]
.L1601:
	ldrb	w13, [x8, 1]
	add	x6, x8, 1
	cbz	w13, .L1604
	ubfiz	x14, x13, 1, 8
	cmp	w0, w13
	csel	w0, w0, w13, ge
	ldrh	w17, [x11, x14]
	add	w3, w17, 1
	strh	w3, [x11, x14]
.L1604:
	ldrb	w9, [x6, 1]
	add	x1, x6, 1
	cbz	w9, .L1607
	ubfiz	x7, x9, 1, 8
	cmp	w0, w9
	csel	w0, w0, w9, ge
	ldrh	w2, [x11, x7]
	add	w18, w2, 1
	strh	w18, [x11, x7]
.L1607:
	ldrb	w16, [x1, 1]
	add	x8, x1, 1
	cbz	w16, .L1610
	ubfiz	x30, x16, 1, 8
	cmp	w0, w16
	csel	w0, w0, w16, ge
	ldrh	w4, [x11, x30]
	add	w10, w4, 1
	strh	w10, [x11, x30]
.L1610:
	add	x1, x8, 1
	cmp	x12, x1
	beq	.L2570
.L555:
	ldrb	w6, [x1]
	cbz	w6, .L554
	ubfiz	x13, x6, 1, 8
	cmp	w0, w6
	csel	w0, w0, w6, ge
	ldrh	w14, [x11, x13]
	add	w17, w14, 1
	strh	w17, [x11, x13]
.L554:
	ldrb	w3, [x1, 1]
	add	x1, x1, 1
	cbz	w3, .L1613
	ubfiz	x9, x3, 1, 8
	cmp	w0, w3
	csel	w0, w0, w3, ge
	ldrh	w7, [x11, x9]
	add	w2, w7, 1
	strh	w2, [x11, x9]
.L1613:
	ldrb	w18, [x1, 1]
	cbz	w18, .L1615
	ubfiz	x8, x18, 1, 8
	cmp	w0, w18
	csel	w0, w0, w18, ge
	ldrh	w16, [x11, x8]
	add	w30, w16, 1
	strh	w30, [x11, x8]
.L1615:
	ldrb	w4, [x1, 2]
	cbz	w4, .L1617
	ubfiz	x10, x4, 1, 8
	cmp	w0, w4
	csel	w0, w0, w4, ge
	ldrh	w6, [x11, x10]
	add	w13, w6, 1
	strh	w13, [x11, x10]
.L1617:
	ldrb	w14, [x1, 3]
	cbz	w14, .L1619
	ubfiz	x17, x14, 1, 8
	cmp	w0, w14
	csel	w0, w0, w14, ge
	ldrh	w3, [x11, x17]
	add	w9, w3, 1
	strh	w9, [x11, x17]
.L1619:
	ldrb	w2, [x1, 4]
	cbz	w2, .L1621
	ubfiz	x7, x2, 1, 8
	cmp	w0, w2
	csel	w0, w0, w2, ge
	ldrh	w18, [x11, x7]
	add	w8, w18, 1
	strh	w8, [x11, x7]
.L1621:
	ldrb	w16, [x1, 5]
	cbz	w16, .L1623
	ubfiz	x30, x16, 1, 8
	cmp	w0, w16
	csel	w0, w0, w16, ge
	ldrh	w4, [x11, x30]
	add	w10, w4, 1
	strh	w10, [x11, x30]
.L1623:
	ldrb	w6, [x1, 6]
	cbz	w6, .L1625
	ubfiz	x13, x6, 1, 8
	cmp	w0, w6
	csel	w0, w0, w6, ge
	ldrh	w14, [x11, x13]
	add	w17, w14, 1
	strh	w17, [x11, x13]
.L1625:
	add	x1, x1, 7
	cmp	x12, x1
	bne	.L555
.L2570:
	cbz	w0, .L559
	ubfiz	x2, x0, 1, 32
	mov	x1, 0
	sub	x12, x2, #2
	mov	w3, 0
	lsr	x11, x12, 1
	add	x18, sp, 560
	add	x9, x11, 1
	ands	x7, x9, 7
	beq	.L558
	cmp	x7, 1
	beq	.L2039
	cmp	x7, 2
	beq	.L2040
	cmp	x7, 3
	beq	.L2041
	cmp	x7, 4
	beq	.L2042
	cmp	x7, 5
	beq	.L2043
	cmp	x7, 6
	bne	.L2816
.L2044:
	add	x8, x18, x1
	add	x16, x21, x1
	ldrh	w30, [x8, 2]
	add	x1, x1, 2
	strh	w3, [x16, 2]
	add	w4, w30, w3
	lsl	w3, w4, 1
.L2043:
	add	x10, x18, x1
	add	x13, x21, x1
	ldrh	w6, [x10, 2]
	add	x1, x1, 2
	strh	w3, [x13, 2]
	add	w0, w6, w3
	lsl	w3, w0, 1
.L2042:
	add	x14, x18, x1
	add	x17, x21, x1
	ldrh	w12, [x14, 2]
	add	x1, x1, 2
	strh	w3, [x17, 2]
	add	w11, w12, w3
	lsl	w3, w11, 1
.L2041:
	add	x9, x18, x1
	add	x7, x21, x1
	ldrh	w8, [x9, 2]
	add	x1, x1, 2
	strh	w3, [x7, 2]
	add	w3, w8, w3
	lsl	w3, w3, 1
.L2040:
	add	x16, x18, x1
	add	x30, x21, x1
	ldrh	w4, [x16, 2]
	add	x1, x1, 2
	strh	w3, [x30, 2]
	add	w10, w4, w3
	lsl	w3, w10, 1
.L2039:
	add	x13, x18, x1
	add	x0, x21, x1
	ldrh	w6, [x13, 2]
	add	x1, x1, 2
	cmp	x2, x1
	strh	w3, [x0, 2]
	add	w14, w6, w3
	lsl	w3, w14, 1
	beq	.L559
.L558:
	add	x17, x18, x1
	add	x9, x18, x1
	ldrh	w8, [x17, 2]
	add	x4, x18, x1
	add	x16, x21, x1
	add	x11, x21, x1
	add	x14, x18, x1
	ldrh	w7, [x9, 4]
	add	x13, x21, x1
	add	x12, x18, x1
	strh	w3, [x16, 2]
	add	x16, x21, x1
	ldrh	w0, [x4, 6]
	add	w6, w8, w3
	lsl	w17, w6, 1
	ldrh	w3, [x14, 8]
	add	w8, w7, w17
	lsl	w9, w8, 1
	strh	w17, [x11, 4]
	add	x11, x18, x1
	ldrh	w30, [x11, 10]
	add	w7, w0, w9
	add	x0, x21, x1
	lsl	w10, w7, 1
	strh	w9, [x13, 6]
	add	x13, x18, x1
	ldrh	w14, [x13, 12]
	add	w6, w3, w10
	add	x11, x21, x1
	strh	w10, [x16, 8]
	add	x16, x18, x1
	lsl	w17, w6, 1
	ldrh	w4, [x16, 14]
	add	w8, w30, w17
	add	x30, x21, x1
	strh	w17, [x0, 10]
	lsl	w10, w8, 1
	ldrh	w13, [x12, 16]
	add	x0, x21, x1
	add	w7, w14, w10
	add	x1, x1, 16
	lsl	w14, w7, 1
	strh	w10, [x11, 12]
	cmp	x2, x1
	add	w6, w4, w14
	lsl	w17, w6, 1
	strh	w14, [x30, 14]
	add	w3, w13, w17
	strh	w17, [x0, 16]
	lsl	w3, w3, 1
	bne	.L558
.L559:
	mov	x3, 1
	b	.L557
.L560:
	add	x3, x3, 1
	cmp	x3, 41
	beq	.L2817
.L557:
	add	x2, x25, x3
	ldrb	w18, [x2, -1]
	cbz	w18, .L560
	ubfiz	x16, x18, 1, 8
	add	x11, x22, x3, lsl 1
	add	x4, x22, x3
	ldrh	w0, [x21, x16]
	ands	w8, w18, 7
	lsl	w30, w18, 16
	mov	w9, 0
	mov	w1, 0
	add	w10, w0, 1
	strh	w0, [x11, -2]
	strb	w18, [x4, 511]
	strh	w10, [x21, x16]
	beq	.L561
	cmp	w8, 1
	beq	.L2045
	cmp	w8, 2
	beq	.L2046
	cmp	w8, 3
	beq	.L2047
	cmp	w8, 4
	beq	.L2048
	cmp	w8, 5
	beq	.L2049
	cmp	w8, 6
	beq	.L2050
	and	w1, w0, 1
	mov	w9, 1
	lsr	w0, w0, 1
.L2050:
	mov	w12, w0
	add	w9, w9, 1
	bfi	w12, w1, 1, 31
	lsr	w0, w0, 1
	mov	w1, w12
.L2049:
	mov	w7, w0
	add	w9, w9, 1
	bfi	w7, w1, 1, 31
	lsr	w0, w0, 1
	mov	w1, w7
.L2048:
	mov	w13, w0
	add	w9, w9, 1
	bfi	w13, w1, 1, 31
	lsr	w0, w0, 1
	mov	w1, w13
.L2047:
	mov	w14, w0
	add	w9, w9, 1
	bfi	w14, w1, 1, 31
	lsr	w0, w0, 1
	mov	w1, w14
.L2046:
	mov	w6, w0
	add	w9, w9, 1
	bfi	w6, w1, 1, 31
	lsr	w0, w0, 1
	mov	w1, w6
.L2045:
	mov	w17, w0
	add	w9, w9, 1
	bfi	w17, w1, 1, 31
	cmp	w18, w9
	lsr	w0, w0, 1
	mov	w1, w17
	beq	.L2569
.L561:
	mov	w2, w0
	ubfx	x16, x0, 1, 1
	bfi	w2, w1, 1, 31
	ubfx	x11, x0, 2, 1
	ubfx	x8, x0, 3, 1
	ubfx	x12, x0, 4, 1
	ubfx	x7, x0, 5, 1
	orr	w4, w16, w2, lsl 1
	ubfx	x14, x0, 6, 1
	add	w9, w9, 8
	ubfx	x17, x0, 7, 1
	cmp	w18, w9
	orr	w10, w11, w4, lsl 1
	lsr	w0, w0, 8
	orr	w13, w8, w10, lsl 1
	orr	w6, w12, w13, lsl 1
	orr	w1, w7, w6, lsl 1
	orr	w2, w14, w1, lsl 1
	orr	w1, w17, w2, lsl 1
	bne	.L561
.L2569:
	add	x18, x22, x3, lsl 2
	orr	w30, w30, w1
	add	x3, x3, 1
	cmp	x3, 41
	str	w30, [x18, 764]
	bne	.L557
.L2817:
	mov	x0, x21
	mov	x1, x27
	str	x28, [sp, 128]
	stp	x5, x15, [sp, 152]
	mov	w25, 19526
	movk	w25, 0x315a, lsl 16
	bl	huff_enc_init.constprop.0
	ldr	x28, [sp, 336]
	stp	w25, w26, [x28]
	mov	x26, 4106
	ldr	x5, [sp, 280]
	add	x15, x28, x26
	str	xzr, [x28, 8]
	ldr	x9, [sp, 344]
	ldr	x2, [sp, 128]
	add	x0, x5, 36
	ldp	w11, w4, [x0]
	add	x3, x28, x9
	ldr	w7, [x5, 20]
	ubfiz	w8, w11, 1, 2
	cmp	w4, 0
	cset	w10, ne
	orr	w12, w8, w10, lsl 6
	cmp	w7, 0
	cset	w13, ne
	orr	w14, w13, w12
	cmp	x3, x15
	strb	w14, [x28, 8]
	ldr	w6, [x5, 16]
	strb	w6, [x28, 9]
	ldp	x26, x25, [sp, 152]
	bcc	.L2818
	mov	w15, 0
	stp	d14, d15, [sp, 112]
	.cfi_offset 79, -20840
	.cfi_offset 78, -20848
	ldp	q15, q1, [sp, 624]
	stp	d12, d13, [sp, 96]
	.cfi_offset 77, -20856
	.cfi_offset 76, -20864
	movi	v13.4s, 0x1
	ldp	q24, q2, [sp, 656]
	ldp	q31, q3, [sp, 688]
	ldp	q12, q14, [sp, 720]
	ldp	q19, q22, [sp, 784]
	cmtst	v30.16b, v15.16b, v15.16b
	cmtst	v4.16b, v1.16b, v1.16b
	ldp	q23, q17, [sp, 752]
	cmtst	v5.16b, v24.16b, v24.16b
	cmtst	v16.16b, v2.16b, v2.16b
	ldr	x16, [sp, 336]
	sxtl	v7.8h, v30.8b
	cmtst	v26.16b, v31.16b, v31.16b
	sxtl2	v28.8h, v30.16b
	cmtst	v6.16b, v3.16b, v3.16b
	ldr	x1, [sp, 192]
	sxtl	v25.8h, v4.8b
	cmtst	v21.16b, v12.16b, v12.16b
	sxtl2	v27.8h, v4.16b
	cmtst	v15.16b, v14.16b, v14.16b
	sxtl	v18.4s, v7.4h
	cmtst	v22.16b, v22.16b, v22.16b
	add	x6, x16, 12
	sxtl	v3.8h, v26.8b
	sxtl2	v12.8h, v21.16b
	cmtst	v23.16b, v23.16b, v23.16b
	sxtl2	v30.8h, v26.16b
	and	v20.16b, v13.16b, v18.16b
	sxtl	v29.8h, v5.8b
	sxtl2	v0.8h, v5.16b
	cmtst	v18.16b, v17.16b, v17.16b
	sxtl	v1.8h, v16.8b
	sxtl2	v2.8h, v16.16b
	ssubw2	v24.4s, v20.4s, v7.8h
	sxtl	v7.8h, v21.8b
	cmtst	v20.16b, v19.16b, v19.16b
	ldp	q19, q26, [sp, 816]
	sxtl	v4.8h, v6.8b
	sxtl2	v5.8h, v6.16b
	ssubw	v31.4s, v24.4s, v28.4h
	sxtl	v6.8h, v23.8b
	sxtl2	v16.8h, v23.16b
	sxtl	v13.8h, v15.8b
	sxtl2	v14.8h, v15.16b
	ssubw2	v28.4s, v31.4s, v28.8h
	sxtl	v17.8h, v18.8b
	sxtl2	v15.8h, v18.16b
	cmtst	v24.16b, v19.16b, v19.16b
	sxtl	v18.8h, v20.8b
	sxtl2	v20.8h, v20.16b
	cmtst	v26.16b, v26.16b, v26.16b
	ssubw	v21.4s, v28.4s, v25.4h
	sxtl	v28.8h, v22.8b
	sxtl2	v22.8h, v22.16b
	sxtl	v23.8h, v24.8b
	sxtl2	v19.8h, v24.16b
	ssubw2	v25.4s, v21.4s, v25.8h
	ssubw	v31.4s, v25.4s, v27.4h
	ssubw2	v27.4s, v31.4s, v27.8h
	ssubw	v24.4s, v27.4s, v29.4h
	ssubw2	v29.4s, v24.4s, v29.8h
	ssubw	v21.4s, v29.4s, v0.4h
	ssubw2	v0.4s, v21.4s, v0.8h
	ssubw	v25.4s, v0.4s, v1.4h
	ssubw2	v1.4s, v25.4s, v1.8h
	ssubw	v31.4s, v1.4s, v2.4h
	ssubw2	v2.4s, v31.4s, v2.8h
	ssubw	v27.4s, v2.4s, v3.4h
	ssubw2	v3.4s, v27.4s, v3.8h
	ssubw	v24.4s, v3.4s, v30.4h
	ssubw2	v30.4s, v24.4s, v30.8h
	ssubw	v29.4s, v30.4s, v4.4h
	ssubw2	v4.4s, v29.4s, v4.8h
	ssubw	v21.4s, v4.4s, v5.4h
	ssubw2	v5.4s, v21.4s, v5.8h
	ssubw	v0.4s, v5.4s, v7.4h
	ssubw2	v7.4s, v0.4s, v7.8h
	ssubw	v25.4s, v7.4s, v12.4h
	ssubw2	v12.4s, v25.4s, v12.8h
	ldp	q7, q25, [sp, 848]
	ssubw	v1.4s, v12.4s, v13.4h
	ssubw2	v13.4s, v1.4s, v13.8h
	cmtst	v12.16b, v7.16b, v7.16b
	cmtst	v1.16b, v25.16b, v25.16b
	ssubw	v31.4s, v13.4s, v14.4h
	sxtl	v13.8h, v26.8b
	ssubw2	v14.4s, v31.4s, v14.8h
	ssubw	v2.4s, v14.4s, v6.4h
	sxtl2	v14.8h, v26.16b
	ssubw2	v6.4s, v2.4s, v6.8h
	sxtl	v2.8h, v12.8b
	ssubw	v27.4s, v6.4s, v16.4h
	sxtl2	v6.8h, v12.16b
	ssubw2	v16.4s, v27.4s, v16.8h
	sxtl	v27.8h, v1.8b
	ssubw	v3.4s, v16.4s, v17.4h
	sxtl2	v16.8h, v1.16b
	ssubw2	v17.4s, v3.4s, v17.8h
	ssubw	v24.4s, v17.4s, v15.4h
	ssubw2	v15.4s, v24.4s, v15.8h
	ssubw	v30.4s, v15.4s, v18.4h
	ssubw2	v18.4s, v30.4s, v18.8h
	ssubw	v29.4s, v18.4s, v20.4h
	ssubw2	v20.4s, v29.4s, v20.8h
	ssubw	v4.4s, v20.4s, v28.4h
	ssubw2	v28.4s, v4.4s, v28.8h
	ssubw	v21.4s, v28.4s, v22.4h
	ssubw2	v22.4s, v21.4s, v22.8h
	ssubw	v5.4s, v22.4s, v23.4h
	ssubw2	v23.4s, v5.4s, v23.8h
	ssubw	v0.4s, v23.4s, v19.4h
	ssubw2	v19.4s, v0.4s, v19.8h
	ssubw	v31.4s, v19.4s, v13.4h
	ssubw2	v3.4s, v31.4s, v13.8h
	ssubw	v17.4s, v3.4s, v14.4h
	ssubw2	v24.4s, v17.4s, v14.8h
	ssubw	v15.4s, v24.4s, v2.4h
	ssubw2	v30.4s, v15.4s, v2.8h
	ssubw	v18.4s, v30.4s, v6.4h
	ssubw2	v29.4s, v18.4s, v6.8h
	ssubw	v20.4s, v29.4s, v27.4h
	ssubw2	v4.4s, v20.4s, v27.8h
	ssubw	v28.4s, v4.4s, v16.4h
	ssubw2	v21.4s, v28.4s, v16.8h
	addv	s22, v21.4s
	fmov	w17, s22
	str	h22, [x16, 10]
.L564:
	ldrb	w18, [x1]
	cbz	w18, .L563
	mov	x30, x6
	strb	w15, [x30], 2
	strb	w18, [x6, 1]
	mov	x6, x30
.L563:
	ldrb	w28, [x1, 1]
	add	w15, w15, 1
	add	x1, x1, 1
	cbz	w28, .L1536
	mov	x5, x6
	strb	w15, [x5], 2
	strb	w28, [x6, 1]
	mov	x6, x5
.L1536:
	ldrb	w0, [x1, 1]
	add	w9, w15, 1
	cbz	w0, .L1538
	mov	x11, x6
	strb	w9, [x11], 2
	strb	w0, [x6, 1]
	mov	x6, x11
.L1538:
	ldrb	w4, [x1, 2]
	add	w10, w15, 2
	cbz	w4, .L1540
	mov	x8, x6
	strb	w10, [x8], 2
	strb	w4, [x6, 1]
	mov	x6, x8
.L1540:
	ldrb	w12, [x1, 3]
	add	w7, w15, 3
	cbz	w12, .L1542
	mov	x13, x6
	strb	w7, [x13], 2
	strb	w12, [x6, 1]
	mov	x6, x13
.L1542:
	ldrb	w14, [x1, 4]
	add	w16, w15, 4
	cbz	w14, .L1544
	mov	x18, x6
	strb	w16, [x18], 2
	strb	w14, [x6, 1]
	mov	x6, x18
.L1544:
	ldrb	w30, [x1, 5]
	add	w28, w15, 5
	cbz	w30, .L1546
	mov	x5, x6
	strb	w28, [x5], 2
	strb	w30, [x6, 1]
	mov	x6, x5
.L1546:
	ldrb	w0, [x1, 6]
	add	w9, w15, 6
	cbz	w0, .L1548
	mov	x11, x6
	strb	w9, [x11], 2
	strb	w0, [x6, 1]
	mov	x6, x11
.L1548:
	cmp	w15, 249
	add	x1, x1, 7
	add	w15, w15, 7
	bne	.L564
	ldr	x10, [sp, 280]
	mov	x4, 12
	add	x17, x4, w17, uxtw 1
	ldr	x8, [sp, 336]
	ldr	w12, [x10, 20]
	add	x7, x8, x17
	cbnz	w12, .L2819
.L565:
	ldp	q6, q22, [sp, 432]
	movi	v20.4s, 0x1
	mov	x0, x7
	ldr	q24, [sp, 464]
	ldrb	w17, [sp, 480]
	ldrb	w4, [x24]
	cmtst	v23.16b, v24.16b, v24.16b
	cmtst	v7.16b, v6.16b, v6.16b
	cmtst	v0.16b, v22.16b, v22.16b
	cmp	w17, 0
	sxtl	v28.8h, v23.8b
	sxtl	v12.8h, v7.8b
	sxtl2	v13.8h, v7.16b
	sxtl	v1.8h, v0.8b
	sxtl2	v14.8h, v0.16b
	sxtl	v15.4s, v12.4h
	sxtl2	v25.8h, v23.16b
	and	v26.16b, v20.16b, v15.16b
	ssubw2	v31.4s, v26.4s, v12.8h
	ssubw	v17.4s, v31.4s, v13.4h
	ssubw2	v3.4s, v17.4s, v13.8h
	ssubw	v30.4s, v3.4s, v1.4h
	ssubw2	v27.4s, v30.4s, v1.8h
	ssubw	v18.4s, v27.4s, v14.4h
	ssubw2	v4.4s, v18.4s, v14.8h
	ssubw	v19.4s, v4.4s, v28.4h
	ssubw2	v21.4s, v19.4s, v28.8h
	ssubw	v16.4s, v21.4s, v25.4h
	ssubw2	v5.4s, v16.4s, v25.8h
	addv	s2, v5.4s
	fmov	w8, s2
	cinc	w12, w8, ne
	strh	w12, [x0], 2
	cbz	w4, .L1506
	mov	x10, x0
	strb	wzr, [x10], 2
	strb	w4, [x0, 1]
	mov	x0, x10
.L1506:
	add	x30, x24, 1
	mov	w18, 1
.L569:
	ldrb	w24, [x30]
	cbz	w24, .L571
	mov	x13, x0
	strb	w18, [x13], 2
	strb	w24, [x0, 1]
	mov	x0, x13
.L571:
	ldrb	w16, [x30, 1]
	add	w18, w18, 1
	add	x30, x30, 1
	cbz	w16, .L1508
	mov	x11, x0
	strb	w18, [x11], 2
	strb	w16, [x0, 1]
	mov	x0, x11
.L1508:
	ldrb	w6, [x30, 1]
	add	w15, w18, 1
	cbz	w6, .L1510
	mov	x9, x0
	strb	w15, [x9], 2
	strb	w6, [x0, 1]
	mov	x0, x9
.L1510:
	ldrb	w1, [x30, 2]
	add	w28, w18, 2
	cbz	w1, .L1512
	mov	x5, x0
	strb	w28, [x5], 2
	strb	w1, [x0, 1]
	mov	x0, x5
.L1512:
	ldrb	w14, [x30, 3]
	add	w17, w18, 3
	cbz	w14, .L1514
	mov	x4, x0
	strb	w17, [x4], 2
	strb	w14, [x0, 1]
	mov	x0, x4
.L1514:
	ldrb	w8, [x30, 4]
	add	w10, w18, 4
	cbz	w8, .L1516
	mov	x24, x0
	strb	w10, [x24], 2
	strb	w8, [x0, 1]
	mov	x0, x24
.L1516:
	ldrb	w13, [x30, 5]
	add	w16, w18, 5
	cbz	w13, .L1518
	mov	x11, x0
	strb	w16, [x11], 2
	strb	w13, [x0, 1]
	mov	x0, x11
.L1518:
	ldrb	w6, [x30, 6]
	add	w15, w18, 6
	cbz	w6, .L1520
	mov	x9, x0
	strb	w15, [x9], 2
	strb	w6, [x0, 1]
	mov	x0, x9
.L1520:
	cmp	w18, 42
	add	x30, x30, 7
	add	w18, w18, 7
	bne	.L569
	ldp	q29, q6, [sp, 496]
	movi	v20.4s, 0x1
	add	w12, w12, 1
	add	x28, x7, x12, lsl 1
	mov	w1, 0
	ldrb	w7, [sp, 528]
	mov	x0, x28
	ldrb	w5, [sp, 529]
	ldrb	w14, [sp, 530]
	cmp	w7, 0
	ldrb	w17, [sp, 531]
	cmtst	v22.16b, v29.16b, v29.16b
	cmtst	v24.16b, v6.16b, v6.16b
	ldrb	w10, [sp, 532]
	ldrb	w24, [sp, 533]
	sxtl	v7.8h, v22.8b
	sxtl2	v0.8h, v22.16b
	ldrb	w8, [sp, 534]
	sxtl	v12.8h, v24.8b
	sxtl2	v23.8h, v24.16b
	ldrb	w13, [sp, 535]
	sxtl	v13.4s, v7.4h
	and	v1.16b, v20.16b, v13.16b
	ssubw2	v14.4s, v1.4s, v7.8h
	ssubw	v15.4s, v14.4s, v0.4h
	ssubw2	v28.4s, v15.4s, v0.8h
	ssubw	v25.4s, v28.4s, v12.4h
	ssubw2	v26.4s, v25.4s, v12.8h
	ssubw	v31.4s, v26.4s, v23.4h
	ssubw2	v17.4s, v31.4s, v23.8h
	addv	s3, v17.4s
	fmov	w4, s3
	cinc	w16, w4, ne
	cmp	w5, 0
	cinc	w11, w16, ne
	cmp	w14, 0
	cinc	w6, w11, ne
	cmp	w17, 0
	cinc	w15, w6, ne
	cmp	w10, 0
	cinc	w9, w15, ne
	cmp	w24, 0
	cinc	w18, w9, ne
	cmp	w8, 0
	cinc	w30, w18, ne
	cmp	w13, 0
	cinc	w12, w30, ne
	strh	w12, [x0], 2
.L580:
	ldrb	w7, [x2]
	cbz	w7, .L582
	mov	x5, x0
	strb	w1, [x5], 2
	strb	w7, [x0, 1]
	mov	x0, x5
.L582:
	ldrb	w14, [x2, 1]
	add	w1, w1, 1
	add	x2, x2, 1
	cbz	w14, .L1492
	mov	x17, x0
	strb	w1, [x17], 2
	strb	w14, [x0, 1]
	mov	x0, x17
.L1492:
	ldrb	w10, [x2, 1]
	add	w24, w1, 1
	cbz	w10, .L1494
	mov	x8, x0
	strb	w24, [x8], 2
	strb	w10, [x0, 1]
	mov	x0, x8
.L1494:
	ldrb	w13, [x2, 2]
	add	w4, w1, 2
	cbz	w13, .L1496
	mov	x16, x0
	strb	w4, [x16], 2
	strb	w13, [x0, 1]
	mov	x0, x16
.L1496:
	ldrb	w11, [x2, 3]
	add	w6, w1, 3
	cbz	w11, .L1498
	mov	x15, x0
	strb	w6, [x15], 2
	strb	w11, [x0, 1]
	mov	x0, x15
.L1498:
	ldrb	w18, [x2, 4]
	add	w9, w1, 4
	cbz	w18, .L1500
	mov	x30, x0
	strb	w9, [x30], 2
	strb	w18, [x0, 1]
	mov	x0, x30
.L1500:
	ldrb	w7, [x2, 5]
	add	w5, w1, 5
	cbz	w7, .L1502
	mov	x14, x0
	strb	w5, [x14], 2
	strb	w7, [x0, 1]
	mov	x0, x14
.L1502:
	ldrb	w17, [x2, 6]
	add	w10, w1, 6
	cbz	w17, .L1504
	mov	x24, x0
	strb	w10, [x24], 2
	strb	w17, [x0, 1]
	mov	x0, x24
.L1504:
	cmp	w1, 33
	add	x2, x2, 7
	add	w1, w1, 7
	bne	.L580
	ldr	q30, [sp, 1136]
	movi	v19.4s, 0x1
	add	w12, w12, 1
	lsl	x8, x12, 1
	mov	x15, x27
	ldr	q21, [sp, 1168]
	add	x27, x28, x8
	mov	w2, 0
	add	x4, x27, 2
	ldr	q6, [sp, 1248]
	cmtst	v7.16b, v30.16b, v30.16b
	ldr	q27, [sp, 1152]
	cmtst	v12.16b, v21.16b, v21.16b
	ldr	q29, [sp, 1200]
	sxtl	v23.8h, v7.8b
	cmtst	v21.16b, v6.16b, v6.16b
	ldr	q4, [sp, 1232]
	sxtl2	v28.8h, v7.16b
	cmtst	v0.16b, v27.16b, v27.16b
	ldr	q16, [sp, 1264]
	sxtl	v27.8h, v12.8b
	sxtl	v14.4s, v23.4h
	ldr	q20, [sp, 1296]
	cmtst	v26.16b, v29.16b, v29.16b
	sxtl2	v29.8h, v12.16b
	sxtl	v25.8h, v0.8b
	ldr	q5, [sp, 1184]
	sxtl2	v30.8h, v0.16b
	and	v31.16b, v19.16b, v14.16b
	cmtst	v16.16b, v16.16b, v16.16b
	ldr	q2, [sp, 1216]
	cmtst	v19.16b, v4.16b, v4.16b
	sxtl	v15.8h, v26.8b
	cmtst	v20.16b, v20.16b, v20.16b
	sxtl2	v0.8h, v26.16b
	ldr	q18, [sp, 1280]
	sxtl2	v14.8h, v21.16b
	ssubw2	v6.4s, v31.4s, v23.8h
	sxtl	v7.8h, v16.8b
	ldr	q22, [sp, 1312]
	sxtl	v3.8h, v19.8b
	cmtst	v1.16b, v5.16b, v5.16b
	sxtl2	v4.8h, v19.16b
	ldr	q24, [sp, 1328]
	cmtst	v17.16b, v2.16b, v2.16b
	sxtl2	v26.8h, v16.16b
	ssubw	v23.4s, v6.4s, v28.4h
	sxtl	v19.8h, v20.8b
	sxtl2	v16.8h, v20.16b
	cmtst	v18.16b, v18.16b, v18.16b
	cmtst	v22.16b, v22.16b, v22.16b
	sxtl	v13.8h, v1.8b
	sxtl2	v12.8h, v1.16b
	ssubw2	v28.4s, v23.4s, v28.8h
	cmtst	v24.16b, v24.16b, v24.16b
	sxtl	v1.8h, v17.8b
	sxtl2	v2.8h, v17.16b
	sxtl	v5.8h, v21.8b
	ssubw	v31.4s, v28.4s, v25.4h
	sxtl	v17.8h, v18.8b
	sxtl2	v6.8h, v18.16b
	sxtl	v21.8h, v22.8b
	sxtl2	v18.8h, v22.16b
	ssubw2	v25.4s, v31.4s, v25.8h
	sxtl	v23.8h, v24.8b
	sxtl2	v22.8h, v24.16b
	ssubw	v20.4s, v25.4s, v30.4h
	ssubw2	v30.4s, v20.4s, v30.8h
	ssubw	v28.4s, v30.4s, v27.4h
	ssubw2	v27.4s, v28.4s, v27.8h
	ssubw	v24.4s, v27.4s, v29.4h
	ssubw2	v29.4s, v24.4s, v29.8h
	ssubw	v31.4s, v29.4s, v13.4h
	ssubw2	v13.4s, v31.4s, v13.8h
	ssubw	v25.4s, v13.4s, v12.4h
	ssubw2	v12.4s, v25.4s, v12.8h
	ssubw	v20.4s, v12.4s, v15.4h
	ssubw2	v15.4s, v20.4s, v15.8h
	ssubw	v30.4s, v15.4s, v0.4h
	ssubw2	v0.4s, v30.4s, v0.8h
	ssubw	v28.4s, v0.4s, v1.4h
	ssubw2	v1.4s, v28.4s, v1.8h
	ssubw	v27.4s, v1.4s, v2.4h
	ssubw2	v2.4s, v27.4s, v2.8h
	ssubw	v24.4s, v2.4s, v3.4h
	ssubw2	v3.4s, v24.4s, v3.8h
	ldr	q24, [sp, 1344]
	ssubw	v29.4s, v3.4s, v4.4h
	ldr	q3, [sp, 1360]
	ssubw2	v4.4s, v29.4s, v4.8h
	ldr	q29, [sp, 1376]
	ssubw	v31.4s, v4.4s, v5.4h
	cmtst	v4.16b, v24.16b, v24.16b
	ssubw2	v5.4s, v31.4s, v5.8h
	cmtst	v31.16b, v3.16b, v3.16b
	ssubw	v13.4s, v5.4s, v14.4h
	cmtst	v5.16b, v29.16b, v29.16b
	ssubw2	v14.4s, v13.4s, v14.8h
	sxtl	v13.8h, v4.8b
	ssubw	v25.4s, v14.4s, v7.4h
	sxtl2	v14.8h, v4.16b
	ssubw2	v7.4s, v25.4s, v7.8h
	sxtl	v25.8h, v31.8b
	ssubw	v12.4s, v7.4s, v26.4h
	sxtl2	v7.8h, v31.16b
	ssubw2	v26.4s, v12.4s, v26.8h
	sxtl	v12.8h, v5.8b
	ssubw	v20.4s, v26.4s, v17.4h
	sxtl2	v26.8h, v5.16b
	ssubw2	v17.4s, v20.4s, v17.8h
	ssubw	v15.4s, v17.4s, v6.4h
	ssubw2	v6.4s, v15.4s, v6.8h
	ssubw	v30.4s, v6.4s, v19.4h
	ssubw2	v19.4s, v30.4s, v19.8h
	ssubw	v0.4s, v19.4s, v16.4h
	ssubw2	v16.4s, v0.4s, v16.8h
	ssubw	v28.4s, v16.4s, v21.4h
	ssubw2	v21.4s, v28.4s, v21.8h
	ssubw	v1.4s, v21.4s, v18.4h
	ssubw2	v18.4s, v1.4s, v18.8h
	ssubw	v27.4s, v18.4s, v23.4h
	ssubw2	v23.4s, v27.4s, v23.8h
	ssubw	v2.4s, v23.4s, v22.4h
	ssubw2	v22.4s, v2.4s, v22.8h
	ssubw	v20.4s, v22.4s, v13.4h
	ssubw2	v17.4s, v20.4s, v13.8h
	ssubw	v15.4s, v17.4s, v14.4h
	ssubw2	v6.4s, v15.4s, v14.8h
	ssubw	v30.4s, v6.4s, v25.4h
	ssubw2	v19.4s, v30.4s, v25.8h
	ssubw	v0.4s, v19.4s, v7.4h
	ssubw2	v16.4s, v0.4s, v7.8h
	ssubw	v28.4s, v16.4s, v12.4h
	ssubw2	v21.4s, v28.4s, v12.8h
	ssubw	v1.4s, v21.4s, v26.4h
	ssubw2	v18.4s, v1.4s, v26.8h
	addv	s27, v18.4s
	fmov	w13, s27
	str	h27, [x28, x8]
.L584:
	ldrb	w28, [x15]
	cbz	w28, .L583
	mov	x16, x4
	strb	w2, [x16], 2
	strb	w28, [x4, 1]
	mov	x4, x16
.L583:
	ldrb	w11, [x15, 1]
	add	w2, w2, 1
	add	x15, x15, 1
	cbz	w11, .L1478
	mov	x6, x4
	strb	w2, [x6], 2
	strb	w11, [x4, 1]
	mov	x4, x6
.L1478:
	ldrb	w18, [x15, 1]
	add	w9, w2, 1
	cbz	w18, .L1480
	mov	x30, x4
	strb	w9, [x30], 2
	strb	w18, [x4, 1]
	mov	x4, x30
.L1480:
	ldrb	w7, [x15, 2]
	add	w5, w2, 2
	cbz	w7, .L1482
	mov	x14, x4
	strb	w5, [x14], 2
	strb	w7, [x4, 1]
	mov	x4, x14
.L1482:
	ldrb	w17, [x15, 3]
	add	w10, w2, 3
	cbz	w17, .L1484
	mov	x24, x4
	strb	w10, [x24], 2
	strb	w17, [x4, 1]
	mov	x4, x24
.L1484:
	ldrb	w0, [x15, 4]
	add	w1, w2, 4
	cbz	w0, .L1486
	mov	x12, x4
	strb	w1, [x12], 2
	strb	w0, [x4, 1]
	mov	x4, x12
.L1486:
	ldrb	w28, [x15, 5]
	add	w16, w2, 5
	cbz	w28, .L1488
	mov	x8, x4
	strb	w16, [x8], 2
	strb	w28, [x4, 1]
	mov	x4, x8
.L1488:
	ldrb	w11, [x15, 6]
	add	w6, w2, 6
	cbz	w11, .L1490
	mov	x18, x4
	strb	w6, [x18], 2
	strb	w11, [x4, 1]
	mov	x4, x18
.L1490:
	cmp	w2, 249
	add	x15, x15, 7
	add	w2, w2, 7
	bne	.L584
	add	w13, w13, 1
	add	x1, x27, x13, lsl 1
	cbz	x25, .L585
	ldr	w5, [sp, 8048]
	adrp	x27, .LANCHOR1
	add	x30, x27, :lo12:.LANCHOR1
	adrp	x9, .LC8
	add	x16, x26, x25, lsl 4
	adrp	x7, .LC9
	adrp	x17, .LC11
	adrp	x10, .LC12
	str	x26, [sp, 152]
	adrp	x24, .LC13
	adrp	x11, .LC14
	ldr	q29, [x9, #:lo12:.LC8]
	adrp	x18, .LC15
	adrp	x2, .LC16
	adrp	x27, .LC17
	mov	x6, x26
	ldr	q26, [x7, #:lo12:.LC9]
	adrp	x26, .LC10
	adrp	x25, .LANCHOR2
	add	x9, x25, :lo12:.LANCHOR2
	ldr	q28, [x17, #:lo12:.LC11]
	add	x15, x30, 16
	mov	x25, x20
	adrp	x7, .LC18
	str	w5, [sp, 128]
	ldr	q27, [x26, #:lo12:.LC10]
	mov	x20, x30
	adrp	x26, .LC20
	and	x30, x5, 65535
	adrp	x17, .LC21
	ldr	q22, [x10, #:lo12:.LC12]
	adrp	x5, .LC19
	adrp	x10, .LC22
	mov	w4, 0
	mov	x0, 0
	ldr	q23, [x24, #:lo12:.LC13]
	adrp	x24, .LC23
	mov	x8, 0
	add	x12, x9, 208
	mov	w14, 524287
	ldr	q24, [x11, #:lo12:.LC14]
	adrp	x11, .LC25
	mov	w28, 48
	ldr	q25, [x18, #:lo12:.LC15]
	adrp	x18, .LC24
	ldr	q6, [x2, #:lo12:.LC16]
	adrp	x2, .LC26
	ldr	q7, [x27, #:lo12:.LC17]
	adrp	x27, .LC27
	ldr	q12, [x7, #:lo12:.LC18]
	ldr	q13, [x5, #:lo12:.LC19]
	ldr	q14, [x26, #:lo12:.LC20]
	ldr	q15, [x17, #:lo12:.LC21]
	ldr	q16, [x10, #:lo12:.LC22]
	ldr	q17, [x24, #:lo12:.LC23]
	ldr	q18, [x11, #:lo12:.LC25]
	ldr	q19, [x18, #:lo12:.LC24]
	ldr	q20, [x2, #:lo12:.LC26]
	ldr	q21, [x27, #:lo12:.LC27]
	ldr	x13, [sp, 280]
.L644:
	mov	w5, 48
	ldr	w7, [x6]
	cmp	w7, w14
	bhi	.L586
	dup	v2.4s, w7
	cmhi	v3.4s, v29.4s, v2.4s
	umaxp	v4.4s, v3.4s, v3.4s
	fmov	x26, d4
	cbnz	x26, .L836
	cmhi	v31.4s, v26.4s, v2.4s
	umaxp	v5.4s, v31.4s, v31.4s
	fmov	x17, d5
	cbnz	x17, .L837
	cmhi	v30.4s, v27.4s, v2.4s
	umaxp	v0.4s, v30.4s, v30.4s
	fmov	x10, d0
	cbnz	x10, .L838
	cmhi	v1.4s, v28.4s, v2.4s
	umaxp	v3.4s, v1.4s, v1.4s
	fmov	x24, d3
	cbnz	x24, .L839
	cmhi	v4.4s, v22.4s, v2.4s
	umaxp	v31.4s, v4.4s, v4.4s
	fmov	x11, d31
	cbnz	x11, .L840
	cmhi	v5.4s, v23.4s, v2.4s
	umaxp	v30.4s, v5.4s, v5.4s
	fmov	x18, d30
	cbnz	x18, .L841
	cmhi	v0.4s, v24.4s, v2.4s
	umaxp	v1.4s, v0.4s, v0.4s
	fmov	x2, d1
	cbnz	x2, .L842
	cmhi	v3.4s, v25.4s, v2.4s
	umaxp	v4.4s, v3.4s, v3.4s
	fmov	x27, d4
	cbnz	x27, .L843
	cmhi	v31.4s, v6.4s, v2.4s
	umaxp	v5.4s, v31.4s, v31.4s
	fmov	x26, d5
	cbnz	x26, .L844
	cmhi	v30.4s, v7.4s, v2.4s
	umaxp	v0.4s, v30.4s, v30.4s
	fmov	x17, d0
	cbnz	x17, .L845
	cmhi	v1.4s, v12.4s, v2.4s
	umaxp	v3.4s, v1.4s, v1.4s
	fmov	x10, d3
	cbnz	x10, .L846
	cmhi	v2.4s, v13.4s, v2.4s
	umaxp	v4.4s, v2.4s, v2.4s
	fmov	x24, d4
	cbnz	x24, .L847
.L586:
	sxtw	x5, w5
	add	x10, x5, 192
	ldr	w18, [x23, x10, lsl 2]
	add	w17, w4, w18, lsr 16
	and	x2, x18, 65535
	lsl	x4, x2, x4
	cmp	w17, 7
	orr	x2, x4, x0
	ble	.L852
	sub	x26, x3, x1
	sub	w0, w17, #8
	ands	x24, x26, 7
	beq	.L658
	cmp	x3, x1
	bhi	.L2820
.L590:
	cmp	w0, 7
	mov	w17, w0
	lsr	x2, x2, 8
	mov	w4, w0
	bls	.L852
	sub	w11, w0, #8
	lsr	w27, w11, 3
	add	w10, w27, 1
	ands	w18, w10, 7
	beq	.L593
	cmp	w18, 1
	beq	.L2052
	cmp	w18, 2
	beq	.L2053
	cmp	w18, 3
	beq	.L2054
	cmp	w18, 4
	beq	.L2055
	cmp	w18, 5
	beq	.L2056
	cmp	w18, 6
	beq	.L2057
	lsr	x2, x2, 8
	mov	w4, w11
.L2057:
	lsr	x2, x2, 8
	sub	w4, w4, #8
.L2056:
	lsr	x2, x2, 8
	sub	w4, w4, #8
.L2055:
	lsr	x2, x2, 8
	sub	w4, w4, #8
.L2054:
	lsr	x2, x2, 8
	sub	w4, w4, #8
.L2053:
	lsr	x2, x2, 8
	sub	w4, w4, #8
.L2052:
	sub	w4, w4, #8
	lsr	x2, x2, 8
	cmp	w4, 7
	bls	.L2563
.L593:
	sub	w4, w4, #64
	mov	x2, 0
	cmp	w4, 7
	bhi	.L593
.L2563:
	and	w17, w0, 7
	mov	x11, x1
	ldrb	w0, [x15, x5]
	ldr	w1, [x9, x5, lsl 2]
	add	w0, w0, w17
	cmp	w0, 7
	sub	w5, w7, w1
	lsl	x27, x5, x17
	orr	x1, x27, x2
	bgt	.L2821
.L854:
	ldr	w4, [x13, 20]
	mov	x2, x11
	mov	x10, x19
	cbnz	w4, .L2822
.L599:
	cbz	w7, .L600
	ldr	x18, [sp, 272]
	add	x5, x18, x8
	add	x26, x5, w7, uxtw
	.p2align 3,,7
.L606:
	ldrb	w24, [x5]
	add	x27, x24, 192
	ldr	w17, [x10, x27, lsl 2]
	and	x4, x17, 65535
	lsl	x11, x4, x0
	add	w0, w0, w17, lsr 16
	orr	x1, x1, x11
	cmp	w0, 7
	ble	.L601
	sub	x18, x3, x2
	sub	w4, w0, #8
	ands	x24, x18, 7
	mov	x0, x2
	beq	.L656
	cmp	x3, x2
	bhi	.L2823
.L602:
	cmp	w4, 7
	lsr	x1, x1, 8
	mov	w0, w4
	mov	w17, w4
	bls	.L601
	sub	w27, w4, #8
	lsr	w11, w27, 3
	add	w18, w11, 1
	ands	w0, w18, 7
	beq	.L605
	cmp	w0, 1
	beq	.L2066
	cmp	w0, 2
	beq	.L2067
	cmp	w0, 3
	beq	.L2068
	cmp	w0, 4
	beq	.L2069
	cmp	w0, 5
	beq	.L2070
	cmp	w0, 6
	beq	.L2071
	lsr	x1, x1, 8
	mov	w17, w27
.L2071:
	lsr	x1, x1, 8
	sub	w17, w17, #8
.L2070:
	lsr	x1, x1, 8
	sub	w17, w17, #8
.L2069:
	lsr	x1, x1, 8
	sub	w17, w17, #8
.L2068:
	lsr	x1, x1, 8
	sub	w17, w17, #8
.L2067:
	lsr	x1, x1, 8
	sub	w17, w17, #8
.L2066:
	sub	w17, w17, #8
	lsr	x1, x1, 8
	cmp	w17, 7
	bls	.L2561
	.p2align 3,,7
.L605:
	sub	w17, w17, #64
	mov	x1, 0
	cmp	w17, 7
	bhi	.L605
.L2561:
	and	w0, w4, 7
	.p2align 3,,7
.L601:
	add	x5, x5, 1
	cmp	x26, x5
	bne	.L606
	add	x8, x8, 1
	sub	w7, w7, #1
	add	x8, x7, x8
.L600:
	ldr	w7, [x6, 4]
	cbz	w7, .L2824
	mov	w10, 65534
	mov	x4, 39
	cmp	w7, w10
	bhi	.L613
	dup	v31.4s, w7
	cmhi	v30.4s, v14.4s, v31.4s
	cmhi	v5.4s, v15.4s, v31.4s
	orr	v0.16b, v30.16b, v5.16b
	umaxp	v1.4s, v0.4s, v0.4s
	fmov	x26, d1
	cbnz	x26, .L862
	cmhi	v3.4s, v16.4s, v31.4s
	cmhi	v2.4s, v17.4s, v31.4s
	orr	v4.16b, v3.16b, v2.16b
	umaxp	v30.4s, v4.4s, v4.4s
	fmov	x4, d30
	cbnz	x4, .L863
	cmhi	v0.4s, v18.4s, v31.4s
	cmhi	v5.4s, v19.4s, v31.4s
	orr	v1.16b, v0.16b, v5.16b
	umaxp	v3.4s, v1.4s, v1.4s
	fmov	x24, d3
	cbnz	x24, .L864
	cmhi	v2.4s, v20.4s, v31.4s
	cmhi	v31.4s, v21.4s, v31.4s
	orr	v4.16b, v2.16b, v31.16b
	umaxp	v30.4s, v4.4s, v4.4s
	fmov	x27, d30
	cbnz	x27, .L2825
	mov	w17, 24575
	cmp	w7, w17
	bls	.L866
	mov	w11, 32767
	cmp	w7, w11
	bls	.L2826
	mov	w18, 49151
	cmp	w7, w18
	bls	.L887
	mov	w10, 33
	mov	w27, 7
	mov	w5, 36
.L653:
	add	w26, w10, 4
	sxtw	x4, w5
	ldrh	w18, [x12, w26, sxtw 1]
	sxtw	x24, w26
	cmp	w7, w18
	bcc	.L613
	cmp	w27, 4
	beq	.L876
	add	w4, w10, 5
	ldrh	w5, [x12, w4, sxtw 1]
	sxtw	x4, w4
	cmp	w7, w5
	bcc	.L872
	cmp	w27, 5
	beq	.L876
	add	w17, w10, 6
	ldrh	w11, [x12, w17, sxtw 1]
	sxtw	x5, w17
	cmp	w7, w11
	bcc	.L613
	cmp	w27, 6
	beq	.L876
	add	w26, w10, 7
	ldrh	w18, [x12, w26, sxtw 1]
	sxtw	x24, w26
	cmp	w7, w18
	bcc	.L888
	cmp	w27, 7
	beq	.L876
	add	w10, w10, 8
	mov	x27, 39
	ldrh	w4, [x12, w10, sxtw 1]
	cmp	w7, w4
	csel	x4, x24, x27, cc
.L613:
	add	x5, x4, 192
	ldr	w17, [x22, x5, lsl 2]
	add	w24, w0, w17, lsr 16
	and	x11, x17, 65535
	lsl	x0, x11, x0
	cmp	w24, 7
	orr	x0, x0, x1
	ble	.L877
	sub	x26, x3, x2
	sub	w1, w24, #8
	ands	x18, x26, 7
	beq	.L652
	cmp	x3, x2
	bhi	.L2827
.L619:
	cmp	w1, 7
	mov	w24, w1
	lsr	x0, x0, 8
	mov	w5, w1
	bls	.L877
	sub	w27, w1, #8
	lsr	w10, w27, 3
	add	w17, w10, 1
	ands	w11, w17, 7
	beq	.L622
	cmp	w11, 1
	beq	.L2080
	cmp	w11, 2
	beq	.L2081
	cmp	w11, 3
	beq	.L2082
	cmp	w11, 4
	beq	.L2083
	cmp	w11, 5
	beq	.L2084
	cmp	w11, 6
	beq	.L2085
	lsr	x0, x0, 8
	mov	w5, w27
.L2085:
	lsr	x0, x0, 8
	sub	w5, w5, #8
.L2084:
	lsr	x0, x0, 8
	sub	w5, w5, #8
.L2083:
	lsr	x0, x0, 8
	sub	w5, w5, #8
.L2082:
	lsr	x0, x0, 8
	sub	w5, w5, #8
.L2081:
	lsr	x0, x0, 8
	sub	w5, w5, #8
.L2080:
	sub	w5, w5, #8
	lsr	x0, x0, 8
	cmp	w5, 7
	bls	.L2560
.L622:
	sub	w5, w5, #64
	mov	x0, 0
	cmp	w5, 7
	bhi	.L622
.L2560:
	and	w24, w1, 7
	mov	x27, x2
	b	.L618
.L2815:
	.cfi_restore 76
	.cfi_restore 77
	.cfi_restore 78
	.cfi_restore 79
	ubfiz	x14, x13, 1, 8
	cmp	w0, w13
	csel	w0, w0, w13, ge
	ldrh	w17, [x11, x14]
	add	w3, w17, 1
	strh	w3, [x11, x14]
	b	.L1595
	.p2align 2,,3
.L2820:
	.cfi_offset 76, -20864
	.cfi_offset 77, -20856
	.cfi_offset 78, -20848
	.cfi_offset 79, -20840
	mov	x11, x1
	cmp	w0, 7
	strb	w2, [x11], 1
	lsr	x2, x2, 8
	bhi	.L2828
.L2548:
	mov	w17, w0
.L589:
	ldr	w1, [x9, x5, lsl 2]
	ldrb	w0, [x15, x5]
	sub	w5, w7, w1
	lsl	x27, x5, x17
	add	w0, w0, w17
	orr	x1, x27, x2
	cmp	w0, 7
	ble	.L854
.L2821:
	sub	x17, x3, x11
	sub	w4, w0, #8
	ands	x18, x17, 7
	beq	.L657
	cmp	x3, x11
	bhi	.L2829
.L595:
	cmp	w4, 7
	mov	w0, w4
	lsr	x1, x1, 8
	mov	w2, w4
	bls	.L854
	sub	w26, w4, #8
	lsr	w24, w26, 3
	add	w0, w24, 1
	ands	w5, w0, 7
	beq	.L598
	cmp	w5, 1
	beq	.L2059
	cmp	w5, 2
	beq	.L2060
	cmp	w5, 3
	beq	.L2061
	cmp	w5, 4
	beq	.L2062
	cmp	w5, 5
	beq	.L2063
	cmp	w5, 6
	beq	.L2064
	lsr	x1, x1, 8
	mov	w2, w26
.L2064:
	lsr	x1, x1, 8
	sub	w2, w2, #8
.L2063:
	lsr	x1, x1, 8
	sub	w2, w2, #8
.L2062:
	lsr	x1, x1, 8
	sub	w2, w2, #8
.L2061:
	lsr	x1, x1, 8
	sub	w2, w2, #8
.L2060:
	lsr	x1, x1, 8
	sub	w2, w2, #8
.L2059:
	sub	w2, w2, #8
	lsr	x1, x1, 8
	cmp	w2, 7
	bls	.L2562
.L598:
	sub	w2, w2, #64
	mov	x1, 0
	cmp	w2, 7
	bhi	.L598
.L2562:
	and	w0, w4, 7
	mov	x2, x11
	b	.L594
.L2828:
	cmp	x24, 1
	sub	w0, w0, #8
	mov	x1, x11
	beq	.L658
	cmp	x24, 2
	beq	.L2142
	cmp	x24, 3
	beq	.L2143
	cmp	x24, 4
	beq	.L2144
	cmp	x24, 5
	beq	.L2145
	cmp	x24, 6
	beq	.L2146
	cmp	w0, 7
	strb	w2, [x11]
	add	x11, x11, 1
	lsr	x2, x2, 8
	bls	.L2548
	sub	w0, w0, #8
	mov	x1, x11
.L2146:
	cmp	w0, 7
	strb	w2, [x1]
	add	x11, x11, 1
	lsr	x2, x2, 8
	bls	.L2548
	sub	w0, w0, #8
	mov	x1, x11
.L2145:
	cmp	w0, 7
	strb	w2, [x1]
	add	x11, x11, 1
	lsr	x2, x2, 8
	bls	.L2548
	sub	w0, w0, #8
	mov	x1, x11
.L2144:
	cmp	w0, 7
	strb	w2, [x1]
	add	x11, x11, 1
	lsr	x2, x2, 8
	bls	.L2548
	sub	w0, w0, #8
	mov	x1, x11
.L2143:
	cmp	w0, 7
	strb	w2, [x1]
	add	x11, x11, 1
	lsr	x2, x2, 8
	bls	.L2548
	sub	w0, w0, #8
	mov	x1, x11
.L2142:
	cmp	w0, 7
	strb	w2, [x1]
	add	x11, x11, 1
	lsr	x2, x2, 8
	bls	.L2548
	sub	w0, w0, #8
	mov	x1, x11
.L658:
	cmp	x3, x1
	bls	.L590
	mov	x11, x1
	cmp	w0, 7
	strb	w2, [x11], 1
	lsr	x2, x2, 8
	bls	.L2548
	mov	x26, x11
	sub	w0, w0, #8
	cmp	w0, 7
	add	x11, x11, 1
	strb	w2, [x26]
	mov	w24, w0
	lsr	x2, x2, 8
	bls	.L2548
	sub	w0, w0, #8
	strb	w2, [x26, 1]
	add	x11, x26, 2
	cmp	w0, 7
	lsr	x2, x2, 8
	bls	.L2548
	sub	w0, w24, #16
	strb	w2, [x1, 3]
	add	x11, x1, 4
	cmp	w0, 7
	lsr	x2, x2, 8
	bls	.L2548
	sub	w0, w24, #24
	strb	w2, [x1, 4]
	add	x11, x1, 5
	cmp	w0, 7
	lsr	x2, x2, 8
	bls	.L2548
	sub	w0, w24, #32
	strb	w2, [x1, 5]
	add	x11, x1, 6
	cmp	w0, 7
	lsr	x2, x2, 8
	bls	.L2548
	sub	w0, w24, #40
	strb	w2, [x1, 6]
	add	x11, x1, 7
	cmp	w0, 7
	lsr	x2, x2, 8
	bls	.L2548
	sub	w0, w24, #48
	strb	w2, [x1, 7]
	add	x11, x1, 8
	cmp	w0, 7
	lsr	x2, x2, 8
	bls	.L2548
	sub	w0, w24, #56
	mov	x1, x11
	b	.L658
	.p2align 2,,3
.L2829:
	mov	x2, x11
	cmp	w4, 7
	strb	w1, [x2], 1
	lsr	x1, x1, 8
	bhi	.L2830
.L2547:
	mov	w0, w4
.L594:
	ldr	w4, [x13, 20]
	mov	x10, x19
	cbz	w4, .L599
.L2822:
	ldrb	w11, [x6, 14]
	cmp	w11, 0
	csel	x10, x25, x19, ne
	b	.L599
.L2830:
	cmp	x18, 1
	sub	w4, w4, #8
	mov	x11, x2
	beq	.L657
	cmp	x18, 2
	beq	.L2137
	cmp	x18, 3
	beq	.L2138
	cmp	x18, 4
	beq	.L2139
	cmp	x18, 5
	beq	.L2140
	cmp	x18, 6
	beq	.L2141
	cmp	w4, 7
	strb	w1, [x2]
	add	x2, x2, 1
	lsr	x1, x1, 8
	bls	.L2547
	sub	w4, w4, #8
	mov	x11, x2
.L2141:
	cmp	w4, 7
	strb	w1, [x11]
	add	x2, x2, 1
	lsr	x1, x1, 8
	bls	.L2547
	sub	w4, w4, #8
	mov	x11, x2
.L2140:
	cmp	w4, 7
	strb	w1, [x11]
	add	x2, x2, 1
	lsr	x1, x1, 8
	bls	.L2547
	sub	w4, w4, #8
	mov	x11, x2
.L2139:
	cmp	w4, 7
	strb	w1, [x11]
	add	x2, x2, 1
	lsr	x1, x1, 8
	bls	.L2547
	sub	w4, w4, #8
	mov	x11, x2
.L2138:
	cmp	w4, 7
	strb	w1, [x11]
	add	x2, x2, 1
	lsr	x1, x1, 8
	bls	.L2547
	sub	w4, w4, #8
	mov	x11, x2
.L2137:
	cmp	w4, 7
	strb	w1, [x11]
	add	x2, x2, 1
	lsr	x1, x1, 8
	bls	.L2547
	sub	w4, w4, #8
	mov	x11, x2
.L657:
	cmp	x3, x11
	bls	.L595
	mov	x2, x11
	cmp	w4, 7
	strb	w1, [x2], 1
	lsr	x1, x1, 8
	bls	.L2547
	mov	x27, x2
	sub	w4, w4, #8
	cmp	w4, 7
	add	x2, x2, 1
	strb	w1, [x27]
	mov	w17, w4
	lsr	x1, x1, 8
	bls	.L2547
	sub	w4, w4, #8
	strb	w1, [x27, 1]
	add	x2, x27, 2
	cmp	w4, 7
	lsr	x1, x1, 8
	bls	.L2547
	sub	w4, w17, #16
	strb	w1, [x11, 3]
	add	x2, x11, 4
	cmp	w4, 7
	lsr	x1, x1, 8
	bls	.L2547
	sub	w4, w17, #24
	strb	w1, [x11, 4]
	add	x2, x11, 5
	cmp	w4, 7
	lsr	x1, x1, 8
	bls	.L2547
	sub	w4, w17, #32
	strb	w1, [x11, 5]
	add	x2, x11, 6
	cmp	w4, 7
	lsr	x1, x1, 8
	bls	.L2547
	sub	w4, w17, #40
	strb	w1, [x11, 6]
	add	x2, x11, 7
	cmp	w4, 7
	lsr	x1, x1, 8
	bls	.L2547
	sub	w4, w17, #48
	strb	w1, [x11, 7]
	add	x2, x11, 8
	cmp	w4, 7
	lsr	x1, x1, 8
	bls	.L2547
	sub	w4, w17, #56
	mov	x11, x2
	b	.L657
	.p2align 2,,3
.L2823:
	cmp	w4, 7
	strb	w1, [x2]
	add	x2, x2, 1
	lsr	x1, x1, 8
	bhi	.L2831
.L2546:
	mov	w0, w4
	b	.L601
	.p2align 2,,3
.L2831:
	cmp	x24, 1
	sub	w4, w4, #8
	mov	x0, x2
	beq	.L656
	cmp	x24, 2
	beq	.L2132
	cmp	x24, 3
	beq	.L2133
	cmp	x24, 4
	beq	.L2134
	cmp	x24, 5
	beq	.L2135
	cmp	x24, 6
	beq	.L2136
	cmp	w4, 7
	strb	w1, [x2]
	add	x2, x2, 1
	lsr	x1, x1, 8
	bls	.L2546
	sub	w4, w4, #8
	mov	x0, x2
.L2136:
	cmp	w4, 7
	strb	w1, [x0]
	add	x2, x2, 1
	lsr	x1, x1, 8
	bls	.L2546
	sub	w4, w4, #8
	mov	x0, x2
.L2135:
	cmp	w4, 7
	strb	w1, [x0]
	add	x2, x2, 1
	lsr	x1, x1, 8
	bls	.L2546
	sub	w4, w4, #8
	mov	x0, x2
.L2134:
	cmp	w4, 7
	strb	w1, [x0]
	add	x2, x2, 1
	lsr	x1, x1, 8
	bls	.L2546
	sub	w4, w4, #8
	mov	x0, x2
.L2133:
	cmp	w4, 7
	strb	w1, [x0]
	add	x2, x2, 1
	lsr	x1, x1, 8
	bls	.L2546
	sub	w4, w4, #8
	mov	x0, x2
.L2132:
	cmp	w4, 7
	strb	w1, [x0]
	add	x2, x2, 1
	lsr	x1, x1, 8
	bls	.L2546
	sub	w4, w4, #8
	mov	x0, x2
.L656:
	cmp	x3, x2
	bls	.L602
	add	x2, x2, 1
	cmp	w4, 7
	strb	w1, [x0]
	mov	x24, x2
	lsr	x1, x1, 8
	bls	.L2546
	sub	w4, w4, #8
	strb	w1, [x2]
	add	x2, x2, 1
	cmp	w4, 7
	lsr	x1, x1, 8
	mov	w27, w4
	bls	.L2546
	mov	x11, x2
	sub	w4, w4, #8
	cmp	w4, 7
	add	x2, x24, 2
	strb	w1, [x11]
	lsr	x1, x1, 8
	bls	.L2546
	mov	x18, x2
	sub	w4, w27, #16
	cmp	w4, 7
	add	x2, x24, 3
	strb	w1, [x18]
	lsr	x1, x1, 8
	bls	.L2546
	mov	x0, x2
	sub	w4, w27, #24
	cmp	w4, 7
	add	x2, x24, 4
	strb	w1, [x0]
	lsr	x1, x1, 8
	bls	.L2546
	mov	x17, x2
	sub	w4, w27, #32
	cmp	w4, 7
	add	x2, x24, 5
	strb	w1, [x17]
	lsr	x1, x1, 8
	bls	.L2546
	mov	x11, x2
	sub	w4, w27, #40
	cmp	w4, 7
	add	x2, x24, 6
	strb	w1, [x11]
	lsr	x1, x1, 8
	bls	.L2546
	mov	x18, x2
	sub	w4, w27, #48
	cmp	w4, 7
	add	x2, x24, 7
	strb	w1, [x18]
	lsr	x1, x1, 8
	bls	.L2546
	sub	w4, w27, #56
	mov	x0, x2
	b	.L656
	.p2align 2,,3
.L2824:
	ldr	w5, [sp, 128]
	lsl	x27, x30, x0
	add	w4, w0, w5, lsr 16
	orr	x0, x27, x1
	cmp	w4, 7
	ble	.L859
	sub	x18, x3, x2
	sub	w5, w4, #8
	ands	x4, x18, 7
	beq	.L648
	cmp	x3, x2
	bhi	.L2832
.L609:
	cmp	w5, 7
	mov	w4, w5
	lsr	x0, x0, 8
	mov	w24, w5
	bls	.L859
	sub	w26, w5, #8
	lsr	w7, w26, 3
	add	w17, w7, 1
	ands	w10, w17, 7
	beq	.L612
	cmp	w10, 1
	beq	.L2073
	cmp	w10, 2
	beq	.L2074
	cmp	w10, 3
	beq	.L2075
	cmp	w10, 4
	beq	.L2076
	cmp	w10, 5
	beq	.L2077
	cmp	w10, 6
	beq	.L2078
	lsr	x0, x0, 8
	mov	w24, w26
.L2078:
	lsr	x0, x0, 8
	sub	w24, w24, #8
.L2077:
	lsr	x0, x0, 8
	sub	w24, w24, #8
.L2076:
	lsr	x0, x0, 8
	sub	w24, w24, #8
.L2075:
	lsr	x0, x0, 8
	sub	w24, w24, #8
.L2074:
	lsr	x0, x0, 8
	sub	w24, w24, #8
.L2073:
	sub	w24, w24, #8
	lsr	x0, x0, 8
	cmp	w24, 7
	bls	.L2556
.L612:
	sub	w24, w24, #64
	mov	x0, 0
	cmp	w24, 7
	bhi	.L612
.L2556:
	and	w4, w5, 7
	mov	x1, x2
	b	.L608
.L2827:
	mov	x27, x2
	cmp	w1, 7
	strb	w0, [x27], 1
	lsr	x0, x0, 8
	bhi	.L2833
.L2543:
	mov	w24, w1
.L618:
	add	x2, x20, 80
	ldrh	w1, [x12, x4, lsl 1]
	ldrb	w4, [x2, x4]
	sub	w7, w7, w1
	lsl	x10, x7, x24
	add	w26, w4, w24
	orr	x1, x10, x0
	cmp	w26, 7
	ble	.L879
	sub	x24, x3, x27
	sub	w0, w26, #8
	ands	x11, x24, 7
	beq	.L651
	cmp	x3, x27
	bhi	.L2834
.L624:
	cmp	w0, 7
	mov	w26, w0
	lsr	x1, x1, 8
	mov	w4, w0
	bls	.L879
	sub	w5, w0, #8
	lsr	w18, w5, 3
	add	w2, w18, 1
	ands	w7, w2, 7
	beq	.L627
	cmp	w7, 1
	beq	.L2087
	cmp	w7, 2
	beq	.L2088
	cmp	w7, 3
	beq	.L2089
	cmp	w7, 4
	beq	.L2090
	cmp	w7, 5
	beq	.L2091
	cmp	w7, 6
	beq	.L2092
	lsr	x1, x1, 8
	mov	w4, w5
.L2092:
	lsr	x1, x1, 8
	sub	w4, w4, #8
.L2091:
	lsr	x1, x1, 8
	sub	w4, w4, #8
.L2090:
	lsr	x1, x1, 8
	sub	w4, w4, #8
.L2089:
	lsr	x1, x1, 8
	sub	w4, w4, #8
.L2088:
	lsr	x1, x1, 8
	sub	w4, w4, #8
.L2087:
	sub	w4, w4, #8
	lsr	x1, x1, 8
	cmp	w4, 7
	bls	.L2559
.L627:
	sub	w4, w4, #64
	mov	x1, 0
	cmp	w4, 7
	bhi	.L627
.L2559:
	and	w26, w0, 7
	mov	x17, x27
	b	.L623
.L2833:
	cmp	x18, 1
	sub	w1, w1, #8
	mov	x2, x27
	beq	.L652
	cmp	x18, 2
	beq	.L2127
	cmp	x18, 3
	beq	.L2128
	cmp	x18, 4
	beq	.L2129
	cmp	x18, 5
	beq	.L2130
	cmp	x18, 6
	beq	.L2131
	cmp	w1, 7
	strb	w0, [x27]
	add	x27, x27, 1
	lsr	x0, x0, 8
	bls	.L2543
	sub	w1, w1, #8
	mov	x2, x27
.L2131:
	cmp	w1, 7
	strb	w0, [x2]
	add	x27, x27, 1
	lsr	x0, x0, 8
	bls	.L2543
	sub	w1, w1, #8
	mov	x2, x27
.L2130:
	cmp	w1, 7
	strb	w0, [x2]
	add	x27, x27, 1
	lsr	x0, x0, 8
	bls	.L2543
	sub	w1, w1, #8
	mov	x2, x27
.L2129:
	cmp	w1, 7
	strb	w0, [x2]
	add	x27, x27, 1
	lsr	x0, x0, 8
	bls	.L2543
	sub	w1, w1, #8
	mov	x2, x27
.L2128:
	cmp	w1, 7
	strb	w0, [x2]
	add	x27, x27, 1
	lsr	x0, x0, 8
	bls	.L2543
	sub	w1, w1, #8
	mov	x2, x27
.L2127:
	cmp	w1, 7
	strb	w0, [x2]
	add	x27, x27, 1
	lsr	x0, x0, 8
	bls	.L2543
	sub	w1, w1, #8
	mov	x2, x27
.L652:
	cmp	x3, x2
	bls	.L619
	mov	x27, x2
	cmp	w1, 7
	strb	w0, [x27], 1
	lsr	x0, x0, 8
	bls	.L2543
	mov	x26, x27
	sub	w1, w1, #8
	cmp	w1, 7
	add	x27, x27, 1
	strb	w0, [x26]
	mov	w18, w1
	lsr	x0, x0, 8
	bls	.L2543
	sub	w1, w1, #8
	strb	w0, [x26, 1]
	add	x27, x26, 2
	cmp	w1, 7
	lsr	x0, x0, 8
	bls	.L2543
	sub	w1, w18, #16
	strb	w0, [x2, 3]
	add	x27, x2, 4
	cmp	w1, 7
	lsr	x0, x0, 8
	bls	.L2543
	sub	w1, w18, #24
	strb	w0, [x2, 4]
	add	x27, x2, 5
	cmp	w1, 7
	lsr	x0, x0, 8
	bls	.L2543
	sub	w1, w18, #32
	strb	w0, [x2, 5]
	add	x27, x2, 6
	cmp	w1, 7
	lsr	x0, x0, 8
	bls	.L2543
	sub	w1, w18, #40
	strb	w0, [x2, 6]
	add	x27, x2, 7
	cmp	w1, 7
	lsr	x0, x0, 8
	bls	.L2543
	sub	w1, w18, #48
	strb	w0, [x2, 7]
	add	x27, x2, 8
	cmp	w1, 7
	lsr	x0, x0, 8
	bls	.L2543
	sub	w1, w18, #56
	mov	x2, x27
	b	.L652
	.p2align 2,,3
.L2834:
	mov	x17, x27
	cmp	w0, 7
	strb	w1, [x17], 1
	lsr	x1, x1, 8
	bhi	.L2835
.L2542:
	mov	w26, w0
.L623:
	ldrb	w27, [x6, 12]
	add	x0, x27, 192
	mov	x11, x27
	ldr	w5, [x21, x0, lsl 2]
	add	w4, w26, w5, lsr 16
	and	x18, x5, 65535
	lsl	x26, x18, x26
	cmp	w4, 7
	orr	x0, x26, x1
	ble	.L881
	sub	x7, x3, x17
	sub	w2, w4, #8
	ands	x10, x7, 7
	beq	.L650
	cmp	x3, x17
	bhi	.L2836
.L629:
	cmp	w2, 7
	mov	w4, w2
	lsr	x0, x0, 8
	mov	w1, w2
	bls	.L881
	sub	w24, w2, #8
	lsr	w27, w24, 3
	add	w5, w27, 1
	ands	w18, w5, 7
	beq	.L632
	cmp	w18, 1
	beq	.L2094
	cmp	w18, 2
	beq	.L2095
	cmp	w18, 3
	beq	.L2096
	cmp	w18, 4
	beq	.L2097
	cmp	w18, 5
	beq	.L2098
	cmp	w18, 6
	beq	.L2099
	lsr	x0, x0, 8
	mov	w1, w24
.L2099:
	lsr	x0, x0, 8
	sub	w1, w1, #8
.L2098:
	lsr	x0, x0, 8
	sub	w1, w1, #8
.L2097:
	lsr	x0, x0, 8
	sub	w1, w1, #8
.L2096:
	lsr	x0, x0, 8
	sub	w1, w1, #8
.L2095:
	lsr	x0, x0, 8
	sub	w1, w1, #8
.L2094:
	sub	w1, w1, #8
	lsr	x0, x0, 8
	cmp	w1, 7
	bls	.L2558
.L632:
	sub	w1, w1, #64
	mov	x0, 0
	cmp	w1, 7
	bhi	.L632
.L2558:
	and	w4, w2, 7
	ldrb	w2, [x6, 13]
	mov	x1, x17
	cmp	w2, 255
	bne	.L608
.L2840:
	ldrsb	w17, [x6, 15]
	cbnz	w17, .L2837
	ldr	w10, [x13, 16]
	cmp	w11, w10
	blt	.L608
	ldp	w5, w24, [x13, 36]
	cmp	w24, 0
	cset	w27, ne
	add	w18, w10, w27, lsl 2
	cmp	w5, 1
	beq	.L635
	bgt	.L636
.L2757:
	cmp	w11, w18
	blt	.L608
.L637:
	subs	w5, w11, w18
	beq	.L608
	mov	w11, -1
	lsl	w26, w11, w5
	mvn	w7, w26
.L639:
	ldr	w2, [x6, 8]
	sub	w17, w2, #1
	and	w10, w17, w7
	lsl	x24, x10, x4
	add	w4, w4, w5
	cmp	w4, 7
	orr	x0, x0, x24
	ble	.L608
	sub	x27, x3, x1
	sub	w2, w4, #8
	ands	x18, x27, 7
	mov	x7, x1
	beq	.L649
	cmp	x3, x1
	bhi	.L2838
.L640:
	cmp	w2, 7
	lsr	x0, x0, 8
	mov	w4, w2
	mov	w5, w2
	bls	.L608
	sub	w11, w2, #8
	lsr	w4, w11, 3
	add	w26, w4, 1
	ands	w7, w26, 7
	beq	.L643
	cmp	w7, 1
	beq	.L2101
	cmp	w7, 2
	beq	.L2102
	cmp	w7, 3
	beq	.L2103
	cmp	w7, 4
	beq	.L2104
	cmp	w7, 5
	beq	.L2105
	cmp	w7, 6
	beq	.L2106
	lsr	x0, x0, 8
	mov	w5, w11
.L2106:
	lsr	x0, x0, 8
	sub	w5, w5, #8
.L2105:
	lsr	x0, x0, 8
	sub	w5, w5, #8
.L2104:
	lsr	x0, x0, 8
	sub	w5, w5, #8
.L2103:
	lsr	x0, x0, 8
	sub	w5, w5, #8
.L2102:
	lsr	x0, x0, 8
	sub	w5, w5, #8
.L2101:
	sub	w5, w5, #8
	lsr	x0, x0, 8
	cmp	w5, 7
	bls	.L2557
.L643:
	sub	w5, w5, #64
	mov	x0, 0
	cmp	w5, 7
	bhi	.L643
.L2557:
	and	w4, w2, 7
	b	.L608
.L2835:
	cmp	x11, 1
	sub	w0, w0, #8
	mov	x27, x17
	beq	.L651
	cmp	x11, 2
	beq	.L2122
	cmp	x11, 3
	beq	.L2123
	cmp	x11, 4
	beq	.L2124
	cmp	x11, 5
	beq	.L2125
	cmp	x11, 6
	beq	.L2126
	cmp	w0, 7
	strb	w1, [x17]
	add	x17, x17, 1
	lsr	x1, x1, 8
	bls	.L2542
	sub	w0, w0, #8
	mov	x27, x17
.L2126:
	cmp	w0, 7
	strb	w1, [x27]
	add	x17, x17, 1
	lsr	x1, x1, 8
	bls	.L2542
	sub	w0, w0, #8
	mov	x27, x17
.L2125:
	cmp	w0, 7
	strb	w1, [x27]
	add	x17, x17, 1
	lsr	x1, x1, 8
	bls	.L2542
	sub	w0, w0, #8
	mov	x27, x17
.L2124:
	cmp	w0, 7
	strb	w1, [x27]
	add	x17, x17, 1
	lsr	x1, x1, 8
	bls	.L2542
	sub	w0, w0, #8
	mov	x27, x17
.L2123:
	cmp	w0, 7
	strb	w1, [x27]
	add	x17, x17, 1
	lsr	x1, x1, 8
	bls	.L2542
	sub	w0, w0, #8
	mov	x27, x17
.L2122:
	cmp	w0, 7
	strb	w1, [x27]
	add	x17, x17, 1
	lsr	x1, x1, 8
	bls	.L2542
	sub	w0, w0, #8
	mov	x27, x17
.L651:
	cmp	x3, x27
	bls	.L624
	mov	x17, x27
	cmp	w0, 7
	strb	w1, [x17], 1
	lsr	x1, x1, 8
	bls	.L2542
	mov	x10, x17
	sub	w0, w0, #8
	cmp	w0, 7
	add	x17, x17, 1
	strb	w1, [x10]
	mov	w24, w0
	lsr	x1, x1, 8
	bls	.L2542
	sub	w0, w0, #8
	strb	w1, [x10, 1]
	add	x17, x10, 2
	cmp	w0, 7
	lsr	x1, x1, 8
	bls	.L2542
	sub	w0, w24, #16
	strb	w1, [x27, 3]
	add	x17, x27, 4
	cmp	w0, 7
	lsr	x1, x1, 8
	bls	.L2542
	sub	w0, w24, #24
	strb	w1, [x27, 4]
	add	x17, x27, 5
	cmp	w0, 7
	lsr	x1, x1, 8
	bls	.L2542
	sub	w0, w24, #32
	strb	w1, [x27, 5]
	add	x17, x27, 6
	cmp	w0, 7
	lsr	x1, x1, 8
	bls	.L2542
	sub	w0, w24, #40
	strb	w1, [x27, 6]
	add	x17, x27, 7
	cmp	w0, 7
	lsr	x1, x1, 8
	bls	.L2542
	sub	w0, w24, #48
	strb	w1, [x27, 7]
	add	x17, x27, 8
	cmp	w0, 7
	lsr	x1, x1, 8
	bls	.L2542
	sub	w0, w24, #56
	mov	x27, x17
	b	.L651
	.p2align 2,,3
.L2836:
	mov	x1, x17
	cmp	w2, 7
	strb	w0, [x1], 1
	lsr	x0, x0, 8
	bhi	.L2839
.L2541:
	mov	w4, w2
.L628:
	ldrb	w2, [x6, 13]
	cmp	w2, 255
	beq	.L2840
	.p2align 3,,7
.L608:
	add	x6, x6, 16
	cmp	x6, x16
	bne	.L644
	cmp	w4, 0
	ldr	x26, [sp, 152]
	ble	.L585
	cmp	x3, x1
	bls	.L585
	strb	w0, [x1], 1
.L585:
	ldr	x21, [sp, 336]
	mov	x0, x26
	sub	x19, x1, x21
	bl	free
	ldr	x0, [sp, 272]
	bl	free
	mov	x10, 20960
	ldp	d12, d13, [sp, 96]
	.cfi_remember_state
	.cfi_restore 77
	.cfi_restore 76
	ldp	x21, x22, [sp, 32]
	.cfi_restore 22
	.cfi_restore 21
	mov	x0, x19
	ldp	x23, x24, [sp, 48]
	.cfi_restore 24
	.cfi_restore 23
	ldp	x27, x28, [sp, 80]
	.cfi_restore 28
	.cfi_restore 27
	ldp	x29, x30, [sp]
	ldp	x19, x20, [sp, 16]
	ldp	x25, x26, [sp, 64]
	ldp	d14, d15, [sp, 112]
	.cfi_restore 79
	.cfi_restore 78
	add	sp, sp, x10
	.cfi_restore 25
	.cfi_restore 26
	.cfi_restore 19
	.cfi_restore 20
	.cfi_restore 29
	.cfi_restore 30
	.cfi_def_cfa_offset 0
	ret
.L2839:
	.cfi_restore_state
	cmp	x10, 1
	sub	w2, w2, #8
	mov	x17, x1
	beq	.L650
	cmp	x10, 2
	beq	.L2117
	cmp	x10, 3
	beq	.L2118
	cmp	x10, 4
	beq	.L2119
	cmp	x10, 5
	beq	.L2120
	cmp	x10, 6
	beq	.L2121
	cmp	w2, 7
	strb	w0, [x1]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L2541
	sub	w2, w2, #8
	mov	x17, x1
.L2121:
	cmp	w2, 7
	strb	w0, [x17]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L2541
	sub	w2, w2, #8
	mov	x17, x1
.L2120:
	cmp	w2, 7
	strb	w0, [x17]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L2541
	sub	w2, w2, #8
	mov	x17, x1
.L2119:
	cmp	w2, 7
	strb	w0, [x17]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L2541
	sub	w2, w2, #8
	mov	x17, x1
.L2118:
	cmp	w2, 7
	strb	w0, [x17]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L2541
	sub	w2, w2, #8
	mov	x17, x1
.L2117:
	cmp	w2, 7
	strb	w0, [x17]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L2541
	sub	w2, w2, #8
	mov	x17, x1
.L650:
	cmp	x3, x17
	bls	.L629
	mov	x1, x17
	cmp	w2, 7
	strb	w0, [x1], 1
	lsr	x0, x0, 8
	bls	.L2541
	mov	x26, x1
	sub	w2, w2, #8
	cmp	w2, 7
	add	x1, x1, 1
	strb	w0, [x26]
	mov	w7, w2
	lsr	x0, x0, 8
	bls	.L2541
	sub	w2, w2, #8
	strb	w0, [x26, 1]
	add	x1, x26, 2
	cmp	w2, 7
	lsr	x0, x0, 8
	bls	.L2541
	sub	w2, w7, #16
	strb	w0, [x17, 3]
	add	x1, x17, 4
	cmp	w2, 7
	lsr	x0, x0, 8
	bls	.L2541
	sub	w2, w7, #24
	strb	w0, [x17, 4]
	add	x1, x17, 5
	cmp	w2, 7
	lsr	x0, x0, 8
	bls	.L2541
	sub	w2, w7, #32
	strb	w0, [x17, 5]
	add	x1, x17, 6
	cmp	w2, 7
	lsr	x0, x0, 8
	bls	.L2541
	sub	w2, w7, #40
	strb	w0, [x17, 6]
	add	x1, x17, 7
	cmp	w2, 7
	lsr	x0, x0, 8
	bls	.L2541
	sub	w2, w7, #48
	strb	w0, [x17, 7]
	add	x1, x17, 8
	cmp	w2, 7
	lsr	x0, x0, 8
	bls	.L2541
	sub	w2, w7, #56
	mov	x17, x1
	b	.L650
	.p2align 2,,3
.L2832:
	mov	x1, x2
	cmp	w5, 7
	strb	w0, [x1], 1
	lsr	x0, x0, 8
	bhi	.L2841
.L883:
	mov	w4, w5
	b	.L608
.L2841:
	cmp	x4, 1
	sub	w5, w5, #8
	mov	x2, x1
	beq	.L648
	cmp	x4, 2
	beq	.L2107
	cmp	x4, 3
	beq	.L2108
	cmp	x4, 4
	beq	.L2109
	cmp	x4, 5
	beq	.L2110
	cmp	x4, 6
	beq	.L2111
	cmp	w5, 7
	strb	w0, [x1]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L883
	sub	w5, w5, #8
	mov	x2, x1
.L2111:
	cmp	w5, 7
	strb	w0, [x2]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L883
	sub	w5, w5, #8
	mov	x2, x1
.L2110:
	cmp	w5, 7
	strb	w0, [x2]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L883
	sub	w5, w5, #8
	mov	x2, x1
.L2109:
	cmp	w5, 7
	strb	w0, [x2]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L883
	sub	w5, w5, #8
	mov	x2, x1
.L2108:
	cmp	w5, 7
	strb	w0, [x2]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L883
	sub	w5, w5, #8
	mov	x2, x1
.L2107:
	cmp	w5, 7
	strb	w0, [x2]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L883
	sub	w5, w5, #8
	mov	x2, x1
.L648:
	cmp	x3, x2
	bls	.L609
	mov	x1, x2
	cmp	w5, 7
	strb	w0, [x1], 1
	lsr	x0, x0, 8
	bls	.L883
	mov	x27, x1
	sub	w5, w5, #8
	cmp	w5, 7
	add	x1, x1, 1
	strb	w0, [x27]
	mov	w18, w5
	lsr	x0, x0, 8
	bls	.L883
	sub	w5, w5, #8
	strb	w0, [x27, 1]
	add	x1, x27, 2
	cmp	w5, 7
	lsr	x0, x0, 8
	bls	.L883
	sub	w5, w18, #16
	strb	w0, [x2, 3]
	add	x1, x2, 4
	cmp	w5, 7
	lsr	x0, x0, 8
	bls	.L883
	sub	w5, w18, #24
	strb	w0, [x2, 4]
	add	x1, x2, 5
	cmp	w5, 7
	lsr	x0, x0, 8
	bls	.L883
	sub	w5, w18, #32
	strb	w0, [x2, 5]
	add	x1, x2, 6
	cmp	w5, 7
	lsr	x0, x0, 8
	bls	.L883
	sub	w5, w18, #40
	strb	w0, [x2, 6]
	add	x1, x2, 7
	cmp	w5, 7
	lsr	x0, x0, 8
	bls	.L883
	sub	w5, w18, #48
	strb	w0, [x2, 7]
	add	x1, x2, 8
	cmp	w5, 7
	lsr	x0, x0, 8
	bls	.L883
	sub	w5, w18, #56
	mov	x2, x1
	b	.L648
	.p2align 2,,3
.L852:
	mov	x11, x1
	b	.L589
.L877:
	mov	x27, x2
	b	.L618
.L881:
	mov	x1, x17
	b	.L628
.L879:
	mov	x17, x27
	b	.L623
.L2612:
	.cfi_restore 76
	.cfi_restore 77
	.cfi_restore 78
	.cfi_restore 79
	mov	x5, x8
	b	.L469
.L2818:
	mov	x0, x26
	adrp	x22, .LC7
	add	x23, x22, :lo12:.LC7
	bl	free
	ldr	x0, [sp, 272]
	bl	free
	adrp	x3, .LANCHOR0
	ldp	x21, x22, [sp, 32]
	.cfi_remember_state
	.cfi_restore 22
	.cfi_restore 21
	str	x23, [x3, #:lo12:.LANCHOR0]
	ldp	x27, x28, [sp, 80]
	.cfi_restore 28
	.cfi_restore 27
	ldp	x23, x24, [sp, 48]
	.cfi_restore 24
	.cfi_restore 23
	b	.L300
.L2616:
	.cfi_restore_state
	mov	x24, x7
	b	.L508
.L762:
	mov	w2, w17
	b	.L427
.L2837:
	.cfi_offset 76, -20864
	.cfi_offset 77, -20856
	.cfi_offset 78, -20848
	.cfi_offset 79, -20840
	add	w17, w17, 16
	add	w5, w4, 5
	and	x10, x17, 31
	cmp	w5, 7
	lsl	x24, x10, x4
	orr	x0, x0, x24
	ble	.L883
	cmp	x3, x1
	bls	.L634
	strb	w0, [x1], 1
.L634:
	lsr	x0, x0, 8
	sub	w4, w4, #3
	b	.L608
.L759:
	.cfi_restore 76
	.cfi_restore 77
	.cfi_restore 78
	.cfi_restore 79
	adrp	x18, .LC53
	adrp	x16, .LC54
	ldr	q21, [x18, #:lo12:.LC53]
	ldr	q22, [x16, #:lo12:.LC54]
	umov	x12, v21.d[0]
	umov	x15, v22.d[0]
	b	.L428
.L758:
	adrp	x11, .LC51
	adrp	x30, .LC52
	ldr	q23, [x11, #:lo12:.LC51]
	ldr	q24, [x30, #:lo12:.LC52]
	umov	x12, v23.d[0]
	umov	x15, v24.d[0]
	b	.L428
.L757:
	adrp	x0, .LC49
	adrp	x10, .LC50
	ldr	q25, [x0, #:lo12:.LC49]
	ldr	q26, [x10, #:lo12:.LC50]
	umov	x12, v25.d[0]
	umov	x15, v26.d[0]
	b	.L428
.L756:
	adrp	x13, .LC47
	adrp	x9, .LC48
	ldr	q27, [x13, #:lo12:.LC47]
	ldr	q28, [x9, #:lo12:.LC48]
	umov	x12, v27.d[0]
	umov	x15, v28.d[0]
	b	.L428
.L776:
	mov	x0, x7
	b	.L430
.L2772:
	sxtw	x0, w10
	b	.L430
.L2791:
	ldp	x21, x22, [sp, 32]
	.cfi_restore 22
	.cfi_restore 21
	ldp	x23, x24, [sp, 48]
	.cfi_restore 24
	.cfi_restore 23
	ldp	x27, x28, [sp, 80]
	.cfi_restore 28
	.cfi_restore 27
.L311:
	ldr	x0, [sp, 272]
	bl	free
	b	.L300
.L779:
	.cfi_offset 21, -20928
	.cfi_offset 22, -20920
	.cfi_offset 23, -20912
	.cfi_offset 24, -20904
	.cfi_offset 27, -20880
	.cfi_offset 28, -20872
	mov	x0, x30
	b	.L430
.L2804:
	add	x7, sp, 512
	stp	xzr, xzr, [sp, 496]
	add	x25, sp, 496
	stp	xzr, xzr, [x7]
	str	xzr, [sp, 528]
	b	.L508
.L636:
	.cfi_offset 76, -20864
	.cfi_offset 77, -20856
	.cfi_offset 78, -20848
	.cfi_offset 79, -20840
	add	w18, w18, 128
	cmp	w11, w18
	bge	.L637
	cmp	w5, 2
	mov	w7, 3
	beq	.L639
	mov	w7, 7
	mov	w5, 3
	b	.L639
.L737:
	.cfi_restore 76
	.cfi_restore 77
	.cfi_restore 78
	.cfi_restore 79
	mov	w0, w1
	b	.L392
.L859:
	.cfi_offset 76, -20864
	.cfi_offset 77, -20856
	.cfi_offset 78, -20848
	.cfi_offset 79, -20840
	mov	x1, x2
	b	.L608
.L2819:
	ldp	q23, q19, [sp, 880]
	movi	v5.4s, 0x1
	mov	w28, 0
	add	x1, x7, 2
	ldp	q0, q7, [sp, 912]
	ldp	q1, q13, [sp, 944]
	ldr	q21, [sp, 1056]
	ldp	q12, q14, [sp, 976]
	cmtst	v25.16b, v23.16b, v23.16b
	cmtst	v26.16b, v19.16b, v19.16b
	ldp	q16, q17, [sp, 1008]
	cmtst	v6.16b, v0.16b, v0.16b
	cmtst	v2.16b, v7.16b, v7.16b
	ldr	q20, [sp, 1040]
	sxtl	v15.8h, v25.8b
	cmtst	v22.16b, v13.16b, v13.16b
	sxtl2	v30.8h, v25.16b
	ldr	q24, [sp, 1072]
	cmtst	v18.16b, v1.16b, v1.16b
	sxtl	v28.8h, v26.8b
	sxtl2	v27.8h, v26.16b
	ldr	x5, [sp, 184]
	sxtl	v31.4s, v15.4h
	cmtst	v19.16b, v12.16b, v12.16b
	sxtl	v29.8h, v6.8b
	cmtst	v20.16b, v20.16b, v20.16b
	sxtl2	v0.8h, v6.16b
	cmtst	v16.16b, v16.16b, v16.16b
	sxtl2	v6.8h, v22.16b
	cmtst	v24.16b, v24.16b, v24.16b
	and	v23.16b, v5.16b, v31.16b
	sxtl	v5.8h, v22.8b
	cmtst	v22.16b, v21.16b, v21.16b
	sxtl	v1.8h, v2.8b
	sxtl2	v25.8h, v2.16b
	cmtst	v2.16b, v17.16b, v17.16b
	sxtl	v3.8h, v18.8b
	cmtst	v14.16b, v14.16b, v14.16b
	ssubw2	v26.4s, v23.4s, v15.8h
	sxtl2	v4.8h, v18.16b
	sxtl	v7.8h, v19.8b
	sxtl2	v12.8h, v19.16b
	sxtl	v15.8h, v16.8b
	ssubw	v31.4s, v26.4s, v30.4h
	sxtl	v17.8h, v2.8b
	sxtl2	v26.8h, v16.16b
	sxtl	v18.8h, v20.8b
	sxtl2	v19.8h, v20.16b
	ssubw2	v21.4s, v31.4s, v30.8h
	sxtl	v16.8h, v22.8b
	sxtl2	v30.8h, v2.16b
	sxtl	v20.8h, v24.8b
	sxtl2	v2.8h, v22.16b
	ssubw	v23.4s, v21.4s, v28.4h
	sxtl2	v22.8h, v24.16b
	sxtl	v13.8h, v14.8b
	sxtl2	v14.8h, v14.16b
	ssubw2	v28.4s, v23.4s, v28.8h
	ssubw	v31.4s, v28.4s, v27.4h
	ssubw2	v27.4s, v31.4s, v27.8h
	ssubw	v21.4s, v27.4s, v29.4h
	ssubw2	v29.4s, v21.4s, v29.8h
	ssubw	v24.4s, v29.4s, v0.4h
	ssubw2	v0.4s, v24.4s, v0.8h
	ssubw	v23.4s, v0.4s, v1.4h
	ssubw2	v1.4s, v23.4s, v1.8h
	ssubw	v28.4s, v1.4s, v25.4h
	ssubw2	v25.4s, v28.4s, v25.8h
	ssubw	v31.4s, v25.4s, v3.4h
	ssubw2	v3.4s, v31.4s, v3.8h
	ssubw	v27.4s, v3.4s, v4.4h
	ssubw2	v4.4s, v27.4s, v4.8h
	ssubw	v21.4s, v4.4s, v5.4h
	ssubw2	v5.4s, v21.4s, v5.8h
	ssubw	v29.4s, v5.4s, v6.4h
	ssubw2	v6.4s, v29.4s, v6.8h
	ssubw	v24.4s, v6.4s, v7.4h
	ssubw2	v7.4s, v24.4s, v7.8h
	ldr	q24, [sp, 1088]
	ssubw	v0.4s, v7.4s, v12.4h
	ldr	q7, [sp, 1104]
	ssubw2	v12.4s, v0.4s, v12.8h
	ldr	q0, [sp, 1120]
	ssubw	v23.4s, v12.4s, v13.4h
	cmtst	v12.16b, v24.16b, v24.16b
	ssubw2	v13.4s, v23.4s, v13.8h
	cmtst	v23.16b, v7.16b, v7.16b
	ssubw	v1.4s, v13.4s, v14.4h
	cmtst	v13.16b, v0.16b, v0.16b
	ssubw2	v14.4s, v1.4s, v14.8h
	sxtl	v1.8h, v12.8b
	ssubw	v28.4s, v14.4s, v15.4h
	sxtl2	v14.8h, v12.16b
	ssubw2	v15.4s, v28.4s, v15.8h
	sxtl2	v28.8h, v23.16b
	ssubw	v25.4s, v15.4s, v26.4h
	sxtl	v15.8h, v23.8b
	ssubw2	v26.4s, v25.4s, v26.8h
	sxtl	v25.8h, v13.8b
	ssubw	v31.4s, v26.4s, v17.4h
	sxtl2	v26.8h, v13.16b
	ssubw2	v17.4s, v31.4s, v17.8h
	ssubw	v3.4s, v17.4s, v30.4h
	ssubw2	v30.4s, v3.4s, v30.8h
	ssubw	v27.4s, v30.4s, v18.4h
	ssubw2	v18.4s, v27.4s, v18.8h
	ssubw	v4.4s, v18.4s, v19.4h
	ssubw2	v19.4s, v4.4s, v19.8h
	ssubw	v21.4s, v19.4s, v16.4h
	ssubw2	v16.4s, v21.4s, v16.8h
	ssubw	v5.4s, v16.4s, v2.4h
	ssubw2	v2.4s, v5.4s, v2.8h
	ssubw	v29.4s, v2.4s, v20.4h
	ssubw2	v20.4s, v29.4s, v20.8h
	ssubw	v6.4s, v20.4s, v22.4h
	ssubw2	v22.4s, v6.4s, v22.8h
	ssubw	v31.4s, v22.4s, v1.4h
	ssubw2	v17.4s, v31.4s, v1.8h
	ssubw	v3.4s, v17.4s, v14.4h
	ssubw2	v30.4s, v3.4s, v14.8h
	ssubw	v27.4s, v30.4s, v15.4h
	ssubw2	v18.4s, v27.4s, v15.8h
	ssubw	v4.4s, v18.4s, v28.4h
	ssubw2	v19.4s, v4.4s, v28.8h
	ssubw	v21.4s, v19.4s, v25.4h
	ssubw2	v16.4s, v21.4s, v25.8h
	ssubw	v5.4s, v16.4s, v26.4h
	ssubw2	v2.4s, v5.4s, v26.8h
	addv	s29, v2.4s
	fmov	w14, s29
	str	h29, [x8, x17]
.L567:
	ldrb	w16, [x5]
	cbz	w16, .L566
	mov	x18, x1
	strb	w28, [x18], 2
	strb	w16, [x1, 1]
	mov	x1, x18
.L566:
	ldrb	w30, [x5, 1]
	add	w28, w28, 1
	add	x5, x5, 1
	cbz	w30, .L1522
	mov	x0, x1
	strb	w28, [x0], 2
	strb	w30, [x1, 1]
	mov	x1, x0
.L1522:
	ldrb	w11, [x5, 1]
	add	w6, w28, 1
	cbz	w11, .L1524
	mov	x9, x1
	strb	w6, [x9], 2
	strb	w11, [x1, 1]
	mov	x1, x9
.L1524:
	ldrb	w15, [x5, 2]
	add	w4, w28, 2
	cbz	w15, .L1526
	mov	x17, x1
	strb	w4, [x17], 2
	strb	w15, [x1, 1]
	mov	x1, x17
.L1526:
	ldrb	w8, [x5, 3]
	add	w10, w28, 3
	cbz	w8, .L1528
	mov	x12, x1
	strb	w10, [x12], 2
	strb	w8, [x1, 1]
	mov	x1, x12
.L1528:
	ldrb	w13, [x5, 4]
	add	w16, w28, 4
	cbz	w13, .L1530
	mov	x18, x1
	strb	w16, [x18], 2
	strb	w13, [x1, 1]
	mov	x1, x18
.L1530:
	ldrb	w30, [x5, 5]
	add	w0, w28, 5
	cbz	w30, .L1532
	mov	x11, x1
	strb	w0, [x11], 2
	strb	w30, [x1, 1]
	mov	x1, x11
.L1532:
	ldrb	w6, [x5, 6]
	add	w15, w28, 6
	cbz	w6, .L1534
	mov	x9, x1
	strb	w15, [x9], 2
	strb	w6, [x1, 1]
	mov	x1, x9
.L1534:
	cmp	w28, 249
	add	x5, x5, 7
	add	w28, w28, 7
	bne	.L567
	add	w14, w14, 1
	add	x7, x7, x14, lsl 1
	b	.L565
.L841:
	adrp	x26, .LC43
	adrp	x17, .LC44
	ldr	q1, [x26, #:lo12:.LC43]
	ldr	q3, [x17, #:lo12:.LC44]
	umov	x11, v1.d[0]
	umov	x27, v3.d[0]
.L587:
	add	w24, w27, 1
	ldr	w18, [x9, w24, sxtw 2]
	mov	w5, w27
	cmp	w7, w18
	bcc	.L586
	add	w2, w27, 2
	ldr	w26, [x9, w2, sxtw 2]
	cmp	w7, w26
	bcc	.L2842
	cmp	w11, 2
	beq	.L850
	add	w24, w27, 3
	ldr	w17, [x9, w24, sxtw 2]
	cmp	w7, w17
	bcc	.L849
	cmp	w11, 3
	beq	.L850
	add	w11, w27, 4
	ldr	w27, [x9, w11, sxtw 2]
	cmp	w7, w27
	csel	w5, w24, w28, cc
	b	.L586
.L840:
	adrp	x10, .LC41
	adrp	x24, .LC42
	ldr	q2, [x10, #:lo12:.LC41]
	ldr	q4, [x24, #:lo12:.LC42]
	umov	x11, v2.d[0]
	umov	x27, v4.d[0]
	b	.L587
.L839:
	adrp	x5, .LC39
	adrp	x18, .LC40
	ldr	q31, [x5, #:lo12:.LC39]
	ldr	q5, [x18, #:lo12:.LC40]
	umov	x11, v31.d[0]
	umov	x27, v5.d[0]
	b	.L587
.L838:
	adrp	x11, .LC37
	adrp	x27, .LC38
	ldr	q30, [x11, #:lo12:.LC37]
	ldr	q0, [x27, #:lo12:.LC38]
	umov	x11, v30.d[0]
	umov	x27, v0.d[0]
	b	.L587
.L837:
	adrp	x2, .LC36
	adrp	x26, .LC21
	ldr	q1, [x2, #:lo12:.LC36]
	ldr	q3, [x26, #:lo12:.LC21]
	umov	x11, v1.d[0]
	umov	x27, v3.d[0]
	b	.L587
.L836:
	adrp	x17, .LC34
	adrp	x10, .LC35
	ldr	q2, [x17, #:lo12:.LC34]
	ldr	q4, [x10, #:lo12:.LC35]
	umov	x11, v2.d[0]
	umov	x27, v4.d[0]
	b	.L587
.L846:
	adrp	x2, .LC53
	adrp	x26, .LC54
	ldr	q30, [x2, #:lo12:.LC53]
	ldr	q0, [x26, #:lo12:.LC54]
	umov	x11, v30.d[0]
	umov	x27, v0.d[0]
	b	.L587
.L845:
	adrp	x17, .LC51
	adrp	x10, .LC52
	ldr	q1, [x17, #:lo12:.LC51]
	ldr	q3, [x10, #:lo12:.LC52]
	umov	x11, v1.d[0]
	umov	x27, v3.d[0]
	b	.L587
.L844:
	adrp	x24, .LC49
	adrp	x5, .LC50
	ldr	q2, [x24, #:lo12:.LC49]
	ldr	q4, [x5, #:lo12:.LC50]
	umov	x11, v2.d[0]
	umov	x27, v4.d[0]
	b	.L587
.L876:
	mov	x4, 39
	b	.L613
.L843:
	adrp	x11, .LC47
	adrp	x18, .LC48
	ldr	q31, [x11, #:lo12:.LC47]
	ldr	q5, [x18, #:lo12:.LC48]
	umov	x11, v31.d[0]
	umov	x27, v5.d[0]
	b	.L587
.L842:
	adrp	x27, .LC45
	adrp	x2, .LC46
	ldr	q30, [x27, #:lo12:.LC45]
	ldr	q0, [x2, #:lo12:.LC46]
	umov	x11, v30.d[0]
	umov	x27, v0.d[0]
	b	.L587
.L849:
	mov	w5, w2
	b	.L586
.L2842:
	mov	w5, w24
	b	.L586
.L2801:
	.cfi_restore 76
	.cfi_restore 77
	.cfi_restore 78
	.cfi_restore 79
	ldr	x18, [x24, x15]
	mov	x5, 51847
	movk	x5, 0x85eb, lsl 16
	movk	x5, 0x79b1, lsl 32
	movk	x5, 0x9e37, lsl 48
	ldr	w17, [sp, 200]
	mul	x7, x18, x5
	neg	w0, w17
	lsr	x1, x7, x0
	b	.L387
.L863:
	.cfi_offset 76, -20864
	.cfi_offset 77, -20856
	.cfi_offset 78, -20848
	.cfi_offset 79, -20840
	adrp	x11, .LC29
	adrp	x18, .LC10
	ldr	q2, [x11, #:lo12:.LC29]
	ldr	q31, [x18, #:lo12:.LC10]
	umov	x26, v2.d[0]
	umov	x10, v31.d[0]
.L614:
	adrp	x4, .LANCHOR2
	add	x24, x4, :lo12:.LANCHOR2
	add	w17, w10, 1
	add	x11, x24, 208
	sxtw	x5, w17
	ldrh	w18, [x11, w17, sxtw 1]
	sxtw	x4, w10
	cmp	w7, w18
	bcc	.L613
	add	w27, w10, 2
	ldrh	w24, [x11, w27, sxtw 1]
	sxtw	x17, w27
	cmp	w7, w24
	bcc	.L888
	cmp	w26, 2
	mov	w27, w26
	mov	x4, 39
	beq	.L613
	add	w5, w10, 3
	ldrh	w11, [x11, w5, sxtw 1]
	cmp	w7, w11
	bcc	.L869
	cmp	w26, 3
	beq	.L613
	b	.L653
.L862:
	adrp	x27, .LC28
	adrp	x5, .LC8
	ldr	q4, [x27, #:lo12:.LC28]
	ldr	q30, [x5, #:lo12:.LC8]
	umov	x26, v4.d[0]
	umov	x10, v30.d[0]
	b	.L614
.L2816:
	.cfi_restore 76
	.cfi_restore 77
	.cfi_restore 78
	.cfi_restore 79
	ldrh	w3, [x18, 2]
	mov	x1, 2
	strh	wzr, [x21, 2]
	lsl	w3, w3, 1
	b	.L2044
.L2813:
	ldrh	w1, [x22, 2]
	mov	x0, 2
	strh	wzr, [x21, 2]
	lsl	w11, w1, 1
	b	.L2026
.L2789:
	ldr	w9, [sp, 152]
	mov	w14, 17
	mov	w7, -1
	cmp	w9, 2
	bne	.L419
	mov	w15, 255
	b	.L404
	.p2align 2,,3
.L2788:
	cmp	w5, 0
	csneg	w2, w5, w5, ge
	cmp	w2, w18
	ccmp	w5, 15, 0, lt
	ble	.L645
	and	w7, w7, 255
	b	.L2843
.L2802:
	ldr	x0, [x24, w0, uxtw]
	ldr	x5, [x4]
	cmp	x5, x0
	bne	.L2482
	mov	x1, 8
	b	.L2014
.L635:
	.cfi_offset 76, -20864
	.cfi_offset 77, -20856
	.cfi_offset 78, -20848
	.cfi_offset 79, -20840
	add	w18, w18, 200
	b	.L2757
.L850:
	mov	w5, 48
	b	.L586
.L847:
	adrp	x5, .LC55
	adrp	x18, .LC56
	ldr	q31, [x5, #:lo12:.LC55]
	ldr	q5, [x18, #:lo12:.LC56]
	umov	x11, v31.d[0]
	umov	x27, v5.d[0]
	b	.L587
.L2786:
	.cfi_restore 76
	.cfi_restore 77
	.cfi_restore 78
	.cfi_restore 79
	mov	w14, w5
	b	.L668
.L866:
	.cfi_offset 76, -20864
	.cfi_offset 77, -20856
	.cfi_offset 78, -20848
	.cfi_offset 79, -20840
	mov	x4, 33
	b	.L613
.L2825:
	adrp	x10, .LC32
	adrp	x4, .LC33
	ldr	q0, [x10, #:lo12:.LC32]
	ldr	q5, [x4, #:lo12:.LC33]
	umov	x26, v0.d[0]
	umov	x10, v5.d[0]
	b	.L614
.L864:
	adrp	x24, .LC30
	adrp	x17, .LC31
	ldr	q1, [x24, #:lo12:.LC30]
	ldr	q3, [x17, #:lo12:.LC31]
	umov	x26, v1.d[0]
	umov	x10, v3.d[0]
	b	.L614
.L2826:
	mov	x4, 34
	b	.L613
.L2838:
	cmp	w2, 7
	strb	w0, [x1]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bhi	.L2844
.L2540:
	mov	w4, w2
	b	.L608
.L2844:
	cmp	x18, 1
	sub	w2, w2, #8
	mov	x7, x1
	beq	.L649
	cmp	x18, 2
	beq	.L2112
	cmp	x18, 3
	beq	.L2113
	cmp	x18, 4
	beq	.L2114
	cmp	x18, 5
	beq	.L2115
	cmp	x18, 6
	beq	.L2116
	cmp	w2, 7
	strb	w0, [x1]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L2540
	sub	w2, w2, #8
	mov	x7, x1
.L2116:
	cmp	w2, 7
	strb	w0, [x7]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L2540
	sub	w2, w2, #8
	mov	x7, x1
.L2115:
	cmp	w2, 7
	strb	w0, [x7]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L2540
	sub	w2, w2, #8
	mov	x7, x1
.L2114:
	cmp	w2, 7
	strb	w0, [x7]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L2540
	sub	w2, w2, #8
	mov	x7, x1
.L2113:
	cmp	w2, 7
	strb	w0, [x7]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L2540
	sub	w2, w2, #8
	mov	x7, x1
.L2112:
	cmp	w2, 7
	strb	w0, [x7]
	add	x1, x1, 1
	lsr	x0, x0, 8
	bls	.L2540
	sub	w2, w2, #8
	mov	x7, x1
.L649:
	cmp	x3, x1
	bls	.L640
	add	x1, x1, 1
	cmp	w2, 7
	strb	w0, [x7]
	mov	x17, x1
	lsr	x0, x0, 8
	bls	.L2540
	sub	w2, w2, #8
	strb	w0, [x1]
	add	x1, x1, 1
	cmp	w2, 7
	lsr	x0, x0, 8
	mov	w10, w2
	bls	.L2540
	mov	x24, x1
	sub	w2, w2, #8
	cmp	w2, 7
	add	x1, x17, 2
	strb	w0, [x24]
	lsr	x0, x0, 8
	bls	.L2540
	mov	x27, x1
	sub	w2, w10, #16
	cmp	w2, 7
	add	x1, x17, 3
	strb	w0, [x27]
	lsr	x0, x0, 8
	bls	.L2540
	mov	x18, x1
	sub	w2, w10, #24
	cmp	w2, 7
	add	x1, x17, 4
	strb	w0, [x18]
	lsr	x0, x0, 8
	bls	.L2540
	mov	x11, x1
	sub	w2, w10, #32
	cmp	w2, 7
	add	x1, x17, 5
	strb	w0, [x11]
	lsr	x0, x0, 8
	bls	.L2540
	mov	x4, x1
	sub	w2, w10, #40
	cmp	w2, 7
	add	x1, x17, 6
	strb	w0, [x4]
	lsr	x0, x0, 8
	bls	.L2540
	mov	x26, x1
	sub	w2, w10, #48
	cmp	w2, 7
	add	x1, x17, 7
	strb	w0, [x26]
	lsr	x0, x0, 8
	bls	.L2540
	sub	w2, w10, #56
	mov	x7, x1
	b	.L649
	.p2align 2,,3
.L887:
	mov	x4, 35
	b	.L613
.L888:
	mov	x4, x5
	b	.L613
.L872:
	mov	x4, x24
	b	.L613
.L2805:
	.cfi_restore 76
	.cfi_restore 77
	.cfi_restore 78
	.cfi_restore 79
	add	x18, sp, 512
	mov	x0, 1
	stp	xzr, xzr, [sp, 496]
	add	x25, sp, 496
	stp	xzr, xzr, [x18]
	str	xzr, [sp, 528]
.L511:
	add	x6, x19, x0, lsl 2
	ldr	w16, [x6, 2240]
	cbz	w16, .L510
	add	x27, x25, x0
	strb	w7, [x27, -1]
.L510:
	add	x0, x0, 1
	add	x28, x19, x0, lsl 2
	ldr	w1, [x28, 2240]
	cbz	w1, .L1685
	add	x13, x25, x0
	strb	w7, [x13, -1]
.L1685:
	add	x30, x0, 1
	add	x14, x19, x30, lsl 2
	ldr	w2, [x14, 2240]
	cbz	w2, .L1687
	add	x8, x25, x30
	strb	w7, [x8, -1]
.L1687:
	add	x17, x0, 2
	add	x4, x19, x17, lsl 2
	ldr	w3, [x4, 2240]
	cbz	w3, .L1689
	add	x12, x25, x17
	strb	w7, [x12, -1]
.L1689:
	add	x11, x0, 3
	add	x10, x19, x11, lsl 2
	ldr	w9, [x10, 2240]
	cbz	w9, .L1691
	add	x18, x25, x11
	strb	w7, [x18, -1]
.L1691:
	add	x6, x0, 4
	add	x16, x19, x6, lsl 2
	ldr	w27, [x16, 2240]
	cbz	w27, .L1693
	add	x28, x25, x6
	strb	w7, [x28, -1]
.L1693:
	add	x1, x0, 5
	add	x13, x19, x1, lsl 2
	ldr	w30, [x13, 2240]
	cbz	w30, .L1695
	add	x14, x25, x1
	strb	w7, [x14, -1]
.L1695:
	add	x2, x0, 6
	add	x8, x19, x2, lsl 2
	ldr	w17, [x8, 2240]
	cbz	w17, .L1697
	add	x4, x25, x2
	strb	w7, [x4, -1]
.L1697:
	cmp	x0, 34
	add	x0, x0, 7
	bne	.L511
	b	.L508
.L390:
	cmp	w6, 0
	mov	w0, 0
	bgt	.L395
	b	.L388
	.p2align 2,,3
.L2794:
	movi	v25.4s, 0
	strb	wzr, [x24, 48]
	mov	w20, w25
	ldr	w21, [x19, 2048]
	stp	q25, q25, [sp, 432]
	str	q25, [sp, 464]
	cbz	w21, .L1721
	strb	w25, [x24]
.L1721:
	mov	x18, 2
.L472:
	add	x22, x19, x18, lsl 2
	ldr	w23, [x22, 2044]
	cbz	w23, .L471
	add	x14, x24, x18
	strb	w20, [x14, -1]
.L471:
	add	x18, x18, 1
	add	x6, x19, x18, lsl 2
	ldr	w27, [x6, 2044]
	cbz	w27, .L1723
	add	x8, x24, x18
	strb	w20, [x8, -1]
.L1723:
	add	x0, x18, 1
	add	x25, x19, x0, lsl 2
	ldr	w1, [x25, 2044]
	cbz	w1, .L1725
	add	x28, x24, x0
	strb	w20, [x28, -1]
.L1725:
	add	x30, x18, 2
	add	x2, x19, x30, lsl 2
	ldr	w7, [x2, 2044]
	cbz	w7, .L1727
	add	x13, x24, x30
	strb	w20, [x13, -1]
.L1727:
	add	x16, x18, 3
	add	x4, x19, x16, lsl 2
	ldr	w17, [x4, 2044]
	cbz	w17, .L1729
	add	x3, x24, x16
	strb	w20, [x3, -1]
.L1729:
	add	x12, x18, 4
	add	x11, x19, x12, lsl 2
	ldr	w10, [x11, 2044]
	cbz	w10, .L1731
	add	x9, x24, x12
	strb	w20, [x9, -1]
.L1731:
	add	x21, x18, 5
	add	x22, x19, x21, lsl 2
	ldr	w23, [x22, 2044]
	cbz	w23, .L1733
	add	x14, x24, x21
	strb	w20, [x14, -1]
.L1733:
	add	x6, x18, 6
	add	x27, x19, x6, lsl 2
	ldr	w8, [x27, 2044]
	cbz	w8, .L1735
	add	x0, x24, x6
	strb	w20, [x0, -1]
.L1735:
	cmp	x18, 43
	add	x18, x18, 7
	bne	.L472
	mov	x20, 12768
	mov	x25, 7280
	mov	x1, 5232
	add	x21, sp, x20
	add	x22, sp, x25
	add	x20, sp, 3184
	add	x23, sp, x1
	b	.L469
.L314:
	cbz	x26, .L2845
	mov	x23, 0
	mov	w16, 0
	mov	x27, 0
	mov	x18, 0
	b	.L453
.L704:
	mov	w30, 0
	mov	w10, 1
	b	.L359
.L707:
	mov	w3, w16
	b	.L364
.L706:
	mov	w16, 0
	b	.L362
.L2845:
	mov	x0, x28
	str	x30, [sp, 128]
	bl	free
	ldr	x10, [sp, 128]
	mov	x18, 0
	str	xzr, [sp, 12760]
	b	.L454
.L869:
	.cfi_offset 76, -20864
	.cfi_offset 77, -20856
	.cfi_offset 78, -20848
	.cfi_offset 79, -20840
	mov	x4, x17
	b	.L613
.L2790:
	.cfi_restore 76
	.cfi_restore 77
	.cfi_restore 78
	.cfi_restore 79
	ldr	x0, [sp, 256]
	bl	free
	mov	x0, x19
	bl	free
	adrp	x1, .LC5
	add	x9, x1, :lo12:.LC5
.L2755:
	adrp	x12, .LANCHOR0
	ldp	x21, x22, [sp, 32]
	.cfi_restore 22
	.cfi_restore 21
	ldp	x23, x24, [sp, 48]
	.cfi_restore 24
	.cfi_restore 23
	ldp	x27, x28, [sp, 80]
	.cfi_restore 28
	.cfi_restore 27
	str	x9, [x12, #:lo12:.LANCHOR0]
	b	.L311
.L2759:
	adrp	x8, .LC2
	add	x2, x8, :lo12:.LC2
	adrp	x11, .LANCHOR0
	str	x2, [x11, #:lo12:.LANCHOR0]
	b	.L300
.L2760:
	adrp	x16, .LC3
	add	x25, x16, :lo12:.LC3
	adrp	x30, .LANCHOR0
	str	x25, [x30, #:lo12:.LANCHOR0]
	b	.L311
.L2761:
	.cfi_offset 21, -20928
	.cfi_offset 22, -20920
	.cfi_offset 27, -20880
	.cfi_offset 28, -20872
	mov	x0, x14
	bl	free
	adrp	x13, .LC4
	add	x14, x13, :lo12:.LC4
	ldp	x21, x22, [sp, 32]
	.cfi_restore 22
	.cfi_restore 21
	adrp	x15, .LANCHOR0
	ldp	x27, x28, [sp, 80]
	.cfi_restore 28
	.cfi_restore 27
	str	x14, [x15, #:lo12:.LANCHOR0]
	b	.L311
.L2765:
	.cfi_offset 21, -20928
	.cfi_offset 22, -20920
	.cfi_offset 23, -20912
	.cfi_offset 24, -20904
	.cfi_offset 27, -20880
	.cfi_offset 28, -20872
	ldr	x20, [sp, 152]
	mov	x0, x23
	bl	free
	mov	x0, x20
	bl	free
	adrp	x6, .LC6
	add	x9, x6, :lo12:.LC6
	b	.L2755
.L773:
	mov	x0, x2
	b	.L430
.L2812:
	mov	x0, x13
	b	.L430
.L2787:
	mov	w7, 2
	b	.L415
	.cfi_endproc
.LFE41:
	.size	FLZ_compress, .-FLZ_compress
	.section	.rodata.str1.8
	.align	3
.LC57:
	.string	"bad symbol"
	.align	3
.LC58:
	.string	"bad table"
	.align	3
.LC59:
	.string	"bad OF"
	.align	3
.LC60:
	.string	"bad distance"
	.align	3
.LC61:
	.string	"ml overflow"
	.align	3
.LC62:
	.string	"bad LL"
	.align	3
.LC63:
	.string	"lit overflow"
	.align	3
.LC64:
	.string	"bad ML"
	.align	3
.LC65:
	.string	"empty sequence"
	.align	3
.LC66:
	.string	"bad magic"
	.align	3
.LC67:
	.string	"dst too small"
	.align	3
.LC68:
	.string	"bad reps"
	.align	3
.LC69:
	.string	"oom padded"
	.text
	.align	2
	.p2align 4,,15
	.global	FLZ_decompress
	.type	FLZ_decompress, %function
FLZ_decompress:
.LFB42:
	.cfi_startproc
	mov	x12, 25600
	adrp	x4, .LC0
	add	x6, x4, :lo12:.LC0
	sub	sp, sp, x12
	.cfi_def_cfa_offset 25600
	mov	x7, x3
	stp	x29, x30, [sp]
	.cfi_offset 29, -25600
	.cfi_offset 30, -25592
	mov	x29, sp
	stp	x21, x22, [sp, 32]
	.cfi_offset 21, -25568
	.cfi_offset 22, -25560
	adrp	x22, .LANCHOR0
	stp	x23, x24, [sp, 48]
	.cfi_offset 23, -25552
	.cfi_offset 24, -25544
	adrp	x23, .LANCHOR1
	mov	x24, x1
	ldr	w5, [x23, #:lo12:.LANCHOR1]
	str	x6, [x22, #:lo12:.LANCHOR0]
	stp	x19, x20, [sp, 16]
	.cfi_offset 19, -25584
	.cfi_offset 20, -25576
	mov	x20, x2
	stp	x27, x28, [sp, 80]
	.cfi_offset 27, -25520
	.cfi_offset 28, -25512
	mov	x28, x0
	cbnz	w5, .L2847
	add	x3, x23, :lo12:.LANCHOR1
	adrp	x10, .LANCHOR2
	add	x2, x10, :lo12:.LANCHOR2
	mov	x0, 0
	add	x11, x3, 16
	mov	w8, 1
	.p2align 3,,7
.L2850:
	add	x1, x2, x0, lsl 2
	ldr	w9, [x2, x0, lsl 2]
	mov	w16, 0
	ldr	w13, [x1, 4]
	sub	w14, w13, w9
	cmp	w14, 1
	bls	.L2848
	.p2align 3,,7
.L2849:
	add	w16, w16, 1
	lsl	w15, w8, w16
	cmp	w14, w15
	bhi	.L2849
	and	w16, w16, 255
.L2848:
	strb	w16, [x0, x11]
	add	x0, x0, 1
	cmp	x0, 49
	bne	.L2850
	add	x17, x10, :lo12:.LANCHOR2
	add	x18, x3, 80
	add	x4, x17, 210
	add	x19, x3, 120
	mov	w21, 1
	.p2align 3,,7
.L2853:
	ldrh	w27, [x4]
	mov	w5, 0
	ldrh	w30, [x4, -2]
	sub	w12, w27, w30
	cmp	w12, 1
	bls	.L2851
	.p2align 3,,7
.L2852:
	add	w5, w5, 1
	lsl	w6, w21, w5
	cmp	w12, w6
	bhi	.L2852
	and	w5, w5, 255
.L2851:
	strb	w5, [x18], 1
	cmp	x19, x18
	add	x4, x4, 2
	bne	.L2853
	mov	w3, 1
	str	w3, [x23, #:lo12:.LANCHOR1]
.L2847:
	cmp	x24, 15
	bls	.L2854
	ldrb	w10, [x28]
	cmp	w10, 70
	beq	.L3826
.L2854:
	adrp	x23, .LC66
	add	x28, x23, :lo12:.LC66
	str	x28, [x22, #:lo12:.LANCHOR0]
.L2856:
	mov	x28, 0
.L2846:
	mov	x11, 25600
	ldp	x29, x30, [sp]
	mov	x0, x28
	ldp	x19, x20, [sp, 16]
	ldp	x21, x22, [sp, 32]
	ldp	x23, x24, [sp, 48]
	ldp	x27, x28, [sp, 80]
	add	sp, sp, x11
	.cfi_remember_state
	.cfi_restore 27
	.cfi_restore 28
	.cfi_restore 23
	.cfi_restore 24
	.cfi_restore 21
	.cfi_restore 22
	.cfi_restore 19
	.cfi_restore 20
	.cfi_restore 29
	.cfi_restore 30
	.cfi_def_cfa_offset 0
	ret
.L3826:
	.cfi_restore_state
	ldrb	w2, [x28, 1]
	cmp	w2, 76
	bne	.L2854
	ldrb	w11, [x28, 2]
	cmp	w11, 90
	bne	.L2854
	ldrb	w8, [x28, 3]
	cmp	w8, 49
	bne	.L2854
	ldr	w1, [x28, 4]
	cmp	x1, x7
	str	x1, [sp, 112]
	bhi	.L3827
	ldrb	w21, [x28, 9]
	cmp	w21, 16
	bls	.L2859
	adrp	x2, .LC68
	add	x20, x2, :lo12:.LC68
	str	x20, [x22, #:lo12:.LANCHOR0]
	b	.L2856
.L3827:
	adrp	x27, .LC67
	add	x5, x27, :lo12:.LC67
	str	x5, [x22, #:lo12:.LANCHOR0]
	b	.L2856
.L2859:
	ldrb	w7, [x28, 8]
	add	x0, x24, 32
	str	x0, [sp, 104]
	str	w7, [sp, 120]
	bl	malloc
	str	x0, [sp, 136]
	cbz	x0, .L3828
	mov	x2, x24
	mov	x1, x28
	bl	memcpy
	ldr	x14, [sp, 136]
	movi	v31.4s, 0
	add	x18, sp, 1136
	add	x13, sp, 624
	str	q31, [x18, -248]
	add	x15, x14, x24
	str	q31, [x18, -232]
	sub	x24, x24, #10
	str	q31, [x18, -216]
	str	q31, [x18, -200]
	str	q31, [x18, -184]
	str	q31, [x18, -168]
	str	q31, [x18, -152]
	str	q31, [x18, -136]
	str	q31, [x18, -120]
	str	q31, [x18, -104]
	str	q31, [x18, -88]
	str	q31, [x18, -72]
	stp	xzr, xzr, [x15]
	str	q31, [x13, 104]
	str	q31, [x13, 120]
	str	q31, [x13, 136]
	str	q31, [x13, 152]
	str	q31, [x13, 168]
	str	q31, [x13, 184]
	str	q31, [x13, 200]
	str	q31, [x13, 216]
	str	q31, [x13, 232]
	str	q31, [x13, 248]
	stp	q31, q31, [sp, 208]
	stp	q31, q31, [sp, 240]
	stp	q31, q31, [sp, 272]
	stp	q31, q31, [sp, 304]
	ldrh	w19, [x28, 10]
	str	q31, [x18, -56]
	str	q31, [x18, -40]
	stp	xzr, xzr, [x15, 16]
	add	w27, w19, 1
	cmp	w19, 256
	ubfiz	x12, x27, 1, 17
	str	q31, [x18, -24]
	ccmp	x24, x12, 0, le
	str	q31, [x18, -8]
	str	q31, [x18, 8]
	str	q31, [x18, 24]
	str	q31, [x18, 40]
	str	q31, [x18, 56]
	str	q31, [x18, 72]
	str	q31, [x18, 88]
	bcc	.L2870
	add	x16, sp, 624
	str	q31, [x16, -152]
	str	q31, [x16, -136]
	str	q31, [x16, -120]
	str	q31, [x16, -104]
	str	q31, [x16, -88]
	str	q31, [x16, -72]
	str	q31, [x16, -56]
	str	q31, [x16, -40]
	str	q31, [x16, -24]
	str	q31, [x16, -8]
	str	q31, [x16, 8]
	str	q31, [x16, 24]
	str	q31, [x16, 40]
	str	q31, [x16, 56]
	str	q31, [x16, 72]
	str	q31, [x16, 88]
	cbz	w19, .L3822
	add	w17, w19, 6
	add	x0, x28, 12
	ubfiz	x30, x17, 1, 17
	add	x4, sp, 472
	add	x3, x28, x30
	sub	x6, x3, x0
	sub	x5, x6, #2
	lsr	x10, x5, 1
	add	x2, x10, 1
	ands	x11, x2, 3
	beq	.L2867
	cmp	x11, 1
	beq	.L3488
	cmp	x11, 2
	beq	.L3489
	ldrb	w8, [x28, 13]
	ldrb	w7, [x0]
	add	x0, x28, 14
	sub	w1, w8, #1
	and	w9, w1, 255
	cmp	w9, 10
	bhi	.L2872
	strb	w8, [x4, w7, uxtw]
.L3489:
	ldrb	w13, [x0], 2
	ldrb	w14, [x0, -1]
	sub	w15, w14, #1
	and	w18, w15, 255
	cmp	w18, 10
	bhi	.L2872
	strb	w14, [x4, w13, uxtw]
.L3488:
	ldrb	w7, [x0], 2
	ldrb	w19, [x0, -1]
	sub	w27, w19, #1
	and	w16, w27, 255
	cmp	w16, 10
	bhi	.L2872
.L3829:
	cmp	x0, x3
	strb	w19, [x4, w7, uxtw]
	beq	.L3822
.L2867:
	mov	x11, x0
	ldrb	w9, [x11], 2
	ldrb	w13, [x11, -1]
	sub	w6, w13, #1
	and	w16, w6, 255
	cmp	w16, 10
	bhi	.L2872
	ldrb	w15, [x11, 1]
	strb	w13, [x4, w9, uxtw]
	ldrb	w10, [x0, 2]
	sub	w19, w15, #1
	and	w14, w19, 255
	cmp	w14, 10
	bhi	.L2872
	ldrb	w17, [x0, 5]
	strb	w15, [x4, w10, uxtw]
	ldrb	w8, [x11, 2]
	sub	w1, w17, #1
	and	w30, w1, 255
	cmp	w30, 10
	bhi	.L2872
	ldrb	w7, [x0, 6]
	add	x0, x0, 8
	strb	w17, [x4, w8, uxtw]
	ldrb	w19, [x0, -1]
	sub	w27, w19, #1
	and	w16, w27, 255
	cmp	w16, 10
	bls	.L3829
.L2872:
	adrp	x4, .LC57
	add	x23, x4, :lo12:.LC57
.L2862:
	ldr	x0, [sp, 136]
	str	x23, [x22, #:lo12:.LANCHOR0]
	bl	free
	b	.L2856
.L3822:
	sub	x2, x24, x12
	ldr	w24, [sp, 120]
	stp	x25, x26, [sp, 64]
	.cfi_offset 26, -25528
	.cfi_offset 25, -25536
	add	x26, x12, 10
	add	x27, x28, x26
	and	w0, w24, 1
	mov	w25, w0
	str	w0, [sp, 200]
	tbz	x24, 0, .L2865
	cmp	x2, 1
	bls	.L3825
	ldrh	w12, [x28, x26]
	add	w17, w12, 1
	cmp	w12, 256
	ubfiz	x30, x17, 1, 17
	ccmp	x2, x30, 0, le
	bcc	.L3800
	movi	v0.4s, 0
	add	x4, sp, 624
	add	x3, sp, 1136
	add	x0, x27, 2
	add	x6, x27, x30
	str	q0, [x4, 104]
	str	q0, [x4, 120]
	str	q0, [x4, 136]
	str	q0, [x4, 152]
	str	q0, [x4, 168]
	str	q0, [x4, 184]
	str	q0, [x4, 200]
	str	q0, [x4, 216]
	str	q0, [x4, 232]
	str	q0, [x4, 248]
	str	q0, [x3, -248]
	str	q0, [x3, -232]
	str	q0, [x3, -216]
	str	q0, [x3, -200]
	str	q0, [x3, -184]
	str	q0, [x3, -168]
	cbz	w12, .L2874
	sub	x5, x6, x0
	add	x10, sp, 728
	sub	x11, x5, #2
	lsr	x8, x11, 1
	add	x7, x8, 1
	ands	x1, x7, 3
	beq	.L2873
	cmp	x1, 1
	beq	.L3490
	cmp	x1, 2
	beq	.L3491
	ldrb	w9, [x0], 2
	ldrb	w13, [x0, -1]
	sub	w14, w13, #1
	and	w15, w14, 255
	cmp	w15, 10
	bhi	.L3821
	strb	w13, [x10, w9, uxtw]
.L3491:
	ldrb	w18, [x0], 2
	ldrb	w19, [x0, -1]
	sub	w16, w19, #1
	and	w26, w16, 255
	cmp	w26, 10
	bhi	.L3821
	strb	w19, [x10, w18, uxtw]
.L3490:
	ldrb	w24, [x0], 2
	ldrb	w12, [x0, -1]
	sub	w17, w12, #1
	and	w4, w17, 255
	cmp	w4, 10
	bhi	.L3821
	cmp	x6, x0
	strb	w12, [x10, w24, uxtw]
	beq	.L2874
.L2873:
	mov	x5, x0
	ldrb	w11, [x5], 2
	ldrb	w8, [x5, -1]
	sub	w3, w8, #1
	and	w7, w3, 255
	cmp	w7, 10
	bhi	.L3821
	ldrb	w1, [x5, 1]
	strb	w8, [x10, w11, uxtw]
	ldrb	w9, [x0, 2]
	sub	w13, w1, #1
	and	w14, w13, 255
	cmp	w14, 10
	bhi	.L3821
	ldrb	w15, [x0, 5]
	strb	w1, [x10, w9, uxtw]
	ldrb	w18, [x5, 2]
	sub	w19, w15, #1
	and	w16, w19, 255
	cmp	w16, 10
	bhi	.L3821
	ldrb	w26, [x0, 6]
	add	x0, x0, 8
	strb	w15, [x10, w18, uxtw]
	ldrb	w24, [x0, -1]
	sub	w12, w24, #1
	and	w17, w12, 255
	cmp	w17, 10
	bhi	.L3821
	cmp	x6, x0
	strb	w24, [x10, w26, uxtw]
	bne	.L2873
.L2874:
	add	x27, x27, x30
	sub	x2, x2, x30
.L2865:
	cmp	x2, 1
	bls	.L3825
	ldrh	w30, [x27]
	add	w6, w30, 1
	cmp	w30, 49
	ubfiz	x10, x6, 1, 17
	ccmp	x2, x10, 0, le
	bcc	.L3800
	movi	v1.4s, 0
	strb	wzr, [sp, 256]
	add	x0, x27, 2
	add	x5, x27, x10
	stp	q1, q1, [sp, 208]
	str	q1, [sp, 240]
	cbz	w30, .L2878
	sub	x11, x5, x0
	add	x4, sp, 208
	sub	x8, x11, #2
	lsr	x3, x8, 1
	add	x7, x3, 1
	ands	x1, x7, 3
	beq	.L2877
	cmp	x1, 1
	beq	.L3492
	cmp	x1, 2
	beq	.L3493
	ldrb	w9, [x0], 2
	ldrb	w13, [x0, -1]
	cmp	w9, 48
	sub	w14, w13, #1
	and	w15, w14, 255
	ccmp	w15, 10, 2, ls
	bhi	.L3821
	strb	w13, [x4, w9, uxtw]
.L3493:
	ldrb	w18, [x0], 2
	ldrb	w19, [x0, -1]
	cmp	w18, 48
	sub	w16, w19, #1
	and	w26, w16, 255
	ccmp	w26, 10, 2, ls
	bhi	.L3821
	strb	w19, [x4, w18, uxtw]
.L3492:
	ldrb	w24, [x0], 2
	ldrb	w12, [x0, -1]
	cmp	w24, 48
	sub	w17, w12, #1
	and	w30, w17, 255
	ccmp	w30, 10, 2, ls
	bhi	.L3821
	cmp	x0, x5
	strb	w12, [x4, w24, uxtw]
	beq	.L2878
.L2877:
	mov	x6, x0
	ldrb	w11, [x6], 2
	ldrb	w8, [x6, -1]
	cmp	w11, 48
	sub	w3, w8, #1
	and	w7, w3, 255
	ccmp	w7, 10, 2, ls
	bhi	.L3821
	ldrb	w1, [x6, 1]
	strb	w8, [x4, w11, uxtw]
	ldrb	w9, [x0, 2]
	sub	w13, w1, #1
	and	w14, w13, 255
	cmp	w9, 48
	ccmp	w14, 10, 2, ls
	bhi	.L3821
	ldrb	w15, [x0, 5]
	strb	w1, [x4, w9, uxtw]
	ldrb	w18, [x6, 2]
	sub	w19, w15, #1
	and	w16, w19, 255
	cmp	w18, 48
	ccmp	w16, 10, 2, ls
	bhi	.L3821
	ldrb	w26, [x0, 6]
	add	x0, x0, 8
	strb	w15, [x4, w18, uxtw]
	ldrb	w24, [x0, -1]
	cmp	w26, 48
	sub	w12, w24, #1
	and	w17, w12, 255
	ccmp	w17, 10, 2, ls
	bhi	.L3821
	cmp	x0, x5
	strb	w24, [x4, w26, uxtw]
	bne	.L2877
.L2878:
	sub	x2, x2, x10
	add	x27, x27, x10
	cmp	x2, 1
	bls	.L3825
	ldrh	w10, [x27]
	add	w5, w10, 1
	cmp	w10, 40
	ubfiz	x30, x5, 1, 17
	ccmp	x2, x30, 0, le
	bcc	.L3800
	stp	xzr, xzr, [sp, 272]
	add	x0, x27, 2
	add	x6, x27, x30
	stp	xzr, xzr, [sp, 288]
	str	xzr, [sp, 304]
	cbz	w10, .L2882
	sub	x11, x6, x0
	add	x4, sp, 272
	sub	x8, x11, #2
	lsr	x3, x8, 1
	add	x7, x3, 1
	ands	x1, x7, 3
	beq	.L2881
	cmp	x1, 1
	beq	.L3494
	cmp	x1, 2
	beq	.L3495
	ldrb	w9, [x0], 2
	ldrb	w13, [x0, -1]
	cmp	w9, 39
	sub	w14, w13, #1
	and	w15, w14, 255
	ccmp	w15, 10, 2, ls
	bhi	.L3821
	strb	w13, [x4, w9, uxtw]
.L3495:
	ldrb	w18, [x0], 2
	ldrb	w19, [x0, -1]
	cmp	w18, 39
	sub	w16, w19, #1
	and	w26, w16, 255
	ccmp	w26, 10, 2, ls
	bhi	.L3821
	strb	w19, [x4, w18, uxtw]
.L3494:
	ldrb	w24, [x0], 2
	ldrb	w12, [x0, -1]
	cmp	w24, 39
	sub	w17, w12, #1
	and	w10, w17, 255
	ccmp	w10, 10, 2, ls
	bhi	.L3821
	cmp	x6, x0
	strb	w12, [x4, w24, uxtw]
	beq	.L2882
.L2881:
	mov	x5, x0
	ldrb	w11, [x5], 2
	ldrb	w8, [x5, -1]
	cmp	w11, 39
	sub	w3, w8, #1
	and	w7, w3, 255
	ccmp	w7, 10, 2, ls
	bhi	.L3821
	ldrb	w1, [x5, 1]
	strb	w8, [x4, w11, uxtw]
	ldrb	w9, [x0, 2]
	sub	w13, w1, #1
	and	w14, w13, 255
	cmp	w9, 39
	ccmp	w14, 10, 2, ls
	bhi	.L3821
	ldrb	w15, [x0, 5]
	strb	w1, [x4, w9, uxtw]
	ldrb	w18, [x5, 2]
	sub	w19, w15, #1
	and	w16, w19, 255
	cmp	w18, 39
	ccmp	w16, 10, 2, ls
	bhi	.L3821
	ldrb	w26, [x0, 6]
	add	x0, x0, 8
	strb	w15, [x4, w18, uxtw]
	ldrb	w24, [x0, -1]
	cmp	w26, 39
	sub	w12, w24, #1
	and	w17, w12, 255
	ccmp	w17, 10, 2, ls
	bhi	.L3821
	cmp	x6, x0
	strb	w24, [x4, w26, uxtw]
	bne	.L2881
.L2882:
	sub	x2, x2, x30
	add	x27, x27, x30
	cmp	x2, 1
	bls	.L3825
	ldrh	w30, [x27]
	add	w6, w30, 1
	cmp	w30, 256
	ubfiz	x4, x6, 1, 17
	ccmp	x2, x4, 0, le
	bcc	.L3800
	movi	v2.4s, 0
	add	x5, sp, 1136
	add	x0, x27, 2
	add	x10, x27, x4
	str	q2, [x5, -152]
	str	q2, [x5, -136]
	str	q2, [x5, -120]
	str	q2, [x5, -104]
	str	q2, [x5, -88]
	str	q2, [x5, -72]
	str	q2, [x5, -56]
	str	q2, [x5, -40]
	str	q2, [x5, -24]
	str	q2, [x5, -8]
	str	q2, [x5, 8]
	str	q2, [x5, 24]
	str	q2, [x5, 40]
	str	q2, [x5, 56]
	str	q2, [x5, 72]
	str	q2, [x5, 88]
	cbz	w30, .L3722
	sub	x11, x10, x0
	add	x9, sp, 984
	sub	x8, x11, #2
	lsr	x3, x8, 1
	add	x7, x3, 1
	ands	x1, x7, 3
	beq	.L2884
	cmp	x1, 1
	beq	.L3496
	cmp	x1, 2
	beq	.L3497
	ldrb	w13, [x0], 2
	ldrb	w14, [x0, -1]
	sub	w15, w14, #1
	and	w18, w15, 255
	cmp	w18, 10
	bhi	.L3821
	strb	w14, [x9, w13, uxtw]
.L3497:
	ldrb	w19, [x0], 2
	ldrb	w16, [x0, -1]
	sub	w26, w16, #1
	and	w24, w26, 255
	cmp	w24, 10
	bhi	.L3821
	strb	w16, [x9, w19, uxtw]
.L3496:
	ldrb	w12, [x0], 2
	ldrb	w17, [x0, -1]
	sub	w2, w17, #1
	and	w30, w2, 255
	cmp	w30, 10
	bhi	.L3821
	cmp	x0, x10
	strb	w17, [x9, w12, uxtw]
	mov	x19, x9
	beq	.L3749
.L2884:
	mov	x5, x0
	mov	x19, x9
	ldrb	w11, [x5], 2
	ldrb	w8, [x5, -1]
	sub	w6, w8, #1
	and	w3, w6, 255
	cmp	w3, 10
	bhi	.L3821
	ldrb	w1, [x5, 1]
	strb	w8, [x9, w11, uxtw]
	ldrb	w7, [x0, 2]
	sub	w13, w1, #1
	and	w14, w13, 255
	cmp	w14, 10
	bhi	.L3821
	ldrb	w15, [x0, 5]
	strb	w1, [x9, w7, uxtw]
	ldrb	w18, [x5, 2]
	sub	w16, w15, #1
	and	w26, w16, 255
	cmp	w26, 10
	bhi	.L3821
	ldrb	w24, [x0, 6]
	add	x0, x0, 8
	strb	w15, [x9, w18, uxtw]
	ldrb	w12, [x0, -1]
	sub	w17, w12, #1
	and	w2, w17, 255
	cmp	w2, 10
	bhi	.L3821
	cmp	x0, x10
	strb	w12, [x9, w24, uxtw]
	bne	.L2884
.L3749:
	add	x27, x27, x4
	b	.L2869
.L3828:
	.cfi_restore 25
	.cfi_restore 26
	adrp	x18, .LC69
	add	x12, x18, :lo12:.LC69
	str	x12, [x22, #:lo12:.LANCHOR0]
	b	.L2856
	.p2align 2,,3
.L3800:
	.cfi_offset 25, -25536
	.cfi_offset 26, -25528
	ldp	x25, x26, [sp, 64]
	.cfi_restore 26
	.cfi_restore 25
.L2870:
	adrp	x3, .LC58
	add	x23, x3, :lo12:.LC58
	b	.L2862
.L3821:
	.cfi_offset 25, -25536
	.cfi_offset 26, -25528
	ldp	x25, x26, [sp, 64]
	.cfi_remember_state
	.cfi_restore 26
	.cfi_restore 25
	b	.L2872
.L3722:
	.cfi_restore_state
	mov	x27, x0
.L3825:
	add	x19, sp, 984
.L2869:
	add	x24, sp, 1240
	mov	w4, 11
	mov	x10, 15856
	mov	x2, 4096
	mov	w1, 0
	mov	x0, x24
	str	x24, [sp, 152]
	add	x26, sp, x10
	str	w4, [sp, 6104]
	bl	memset
	mov	w1, 0
	add	x0, x24, 4096
	mov	x2, 512
	bl	memset
	movi	v3.4s, 0
	mov	x6, 20592
	mov	x11, 4608
	add	x3, sp, x6
	add	x8, x24, x11
	add	x7, sp, 472
	mov	w0, 0
	mov	x1, x7
	add	x5, x7, 256
	str	q3, [x3, 136]
	str	q3, [x3, 152]
	str	q3, [x3, 168]
	str	q3, [x3, 184]
	str	q3, [sp, 15856]
	str	q3, [sp, 15872]
	str	q3, [sp, 15888]
	str	q3, [sp, 15904]
	stp	q3, q3, [x8, 16]
	stp	q3, q3, [x8, 48]
	stp	q3, q3, [x8, 80]
	stp	q3, q3, [x8, 112]
	stp	q3, q3, [x8, 144]
	stp	q3, q3, [x8, 176]
	stp	q3, q3, [x8, 208]
	str	q3, [x24, 4608]
	str	q3, [x24, 4848]
.L2886:
	ldrb	w30, [x1]
	cbz	w30, .L2885
	ubfiz	x13, x30, 1, 8
	cmp	w0, w30
	csel	w0, w0, w30, ge
	ldrh	w14, [x26, x13]
	add	w15, w14, 1
	strh	w15, [x26, x13]
.L2885:
	ldrb	w18, [x1, 1]
	add	x1, x1, 1
	cbz	w18, .L3423
	ubfiz	x16, x18, 1, 8
	cmp	w0, w18
	csel	w0, w0, w18, ge
	ldrh	w12, [x26, x16]
	add	w17, w12, 1
	strh	w17, [x26, x16]
.L3423:
	ldrb	w2, [x1, 1]
	cbz	w2, .L3425
	ubfiz	x4, x2, 1, 8
	cmp	w0, w2
	csel	w0, w0, w2, ge
	ldrh	w10, [x26, x4]
	add	w9, w10, 1
	strh	w9, [x26, x4]
.L3425:
	ldrb	w24, [x1, 2]
	cbz	w24, .L3427
	ubfiz	x11, x24, 1, 8
	cmp	w0, w24
	csel	w0, w0, w24, ge
	ldrh	w8, [x26, x11]
	add	w6, w8, 1
	strh	w6, [x26, x11]
.L3427:
	ldrb	w30, [x1, 3]
	cbz	w30, .L3429
	ubfiz	x3, x30, 1, 8
	cmp	w0, w30
	csel	w0, w0, w30, ge
	ldrh	w13, [x26, x3]
	add	w14, w13, 1
	strh	w14, [x26, x3]
.L3429:
	ldrb	w15, [x1, 4]
	cbz	w15, .L3431
	ubfiz	x18, x15, 1, 8
	cmp	w0, w15
	csel	w0, w0, w15, ge
	ldrh	w16, [x26, x18]
	add	w12, w16, 1
	strh	w12, [x26, x18]
.L3431:
	ldrb	w17, [x1, 5]
	cbz	w17, .L3433
	ubfiz	x4, x17, 1, 8
	cmp	w0, w17
	csel	w0, w0, w17, ge
	ldrh	w2, [x26, x4]
	add	w10, w2, 1
	strh	w10, [x26, x4]
.L3433:
	ldrb	w9, [x1, 6]
	cbz	w9, .L3435
	ubfiz	x24, x9, 1, 8
	cmp	w0, w9
	csel	w0, w0, w9, ge
	ldrh	w11, [x26, x24]
	add	w8, w11, 1
	strh	w8, [x26, x24]
.L3435:
	add	x1, x1, 7
	cmp	x1, x5
	bne	.L2886
	cbz	w0, .L3830
	ubfiz	x30, x0, 1, 32
	mov	x3, 20728
	sub	x6, x30, #2
	mov	x0, 0
	lsr	x13, x6, 1
	mov	w11, 0
	add	x14, x13, 1
	add	x24, sp, x3
	ands	x15, x14, 7
	beq	.L2889
	cmp	x15, 1
	beq	.L3498
	cmp	x15, 2
	beq	.L3499
	cmp	x15, 3
	beq	.L3500
	cmp	x15, 4
	beq	.L3501
	cmp	x15, 5
	beq	.L3502
	cmp	x15, 6
	beq	.L3503
	ldrh	w18, [x26, 2]
	mov	x0, 2
	strh	wzr, [x24, 2]
	lsl	w11, w18, 1
.L3503:
	add	x16, x26, x0
	add	x12, x24, x0
	ldrh	w17, [x16, 2]
	add	x0, x0, 2
	strh	w11, [x12, 2]
	add	w4, w17, w11
	lsl	w11, w4, 1
.L3502:
	add	x2, x26, x0
	add	x10, x24, x0
	ldrh	w9, [x2, 2]
	add	x0, x0, 2
	strh	w11, [x10, 2]
	add	w11, w9, w11
	lsl	w11, w11, 1
.L3501:
	add	x8, x26, x0
	add	x5, x24, x0
	ldrh	w6, [x8, 2]
	add	x0, x0, 2
	strh	w11, [x5, 2]
	add	w1, w6, w11
	lsl	w11, w1, 1
.L3500:
	add	x3, x26, x0
	add	x13, x24, x0
	ldrh	w14, [x3, 2]
	add	x0, x0, 2
	strh	w11, [x13, 2]
	add	w15, w14, w11
	lsl	w11, w15, 1
.L3499:
	add	x18, x26, x0
	add	x16, x24, x0
	ldrh	w12, [x18, 2]
	add	x0, x0, 2
	strh	w11, [x16, 2]
	add	w17, w12, w11
	lsl	w11, w17, 1
.L3498:
	add	x4, x26, x0
	add	x10, x24, x0
	ldrh	w2, [x4, 2]
	add	x0, x0, 2
	cmp	x0, x30
	strh	w11, [x10, 2]
	add	w9, w2, w11
	lsl	w11, w9, 1
	beq	.L2890
.L2889:
	add	x8, x26, x0
	add	x3, x26, x0
	ldrh	w1, [x8, 2]
	add	x18, x26, x0
	add	x13, x24, x0
	add	x10, x26, x0
	add	x6, x24, x0
	ldrh	w15, [x3, 4]
	add	x16, x24, x0
	add	x9, x24, x0
	strh	w11, [x13, 2]
	add	x13, x24, x0
	ldrh	w17, [x18, 6]
	add	x18, x24, x0
	add	w4, w1, w11
	add	x1, x26, x0
	lsl	w2, w4, 1
	ldrh	w8, [x10, 8]
	add	x4, x26, x0
	add	w11, w15, w2
	lsl	w5, w11, 1
	ldrh	w14, [x1, 10]
	add	x1, x26, x0
	strh	w2, [x6, 4]
	add	w3, w17, w5
	add	x11, x24, x0
	strh	w5, [x16, 6]
	add	x16, x26, x0
	lsl	w15, w3, 1
	ldrh	w17, [x16, 12]
	add	w12, w8, w15
	add	x6, x24, x0
	lsl	w10, w12, 1
	strh	w15, [x13, 8]
	add	x0, x0, 16
	ldrh	w2, [x4, 14]
	add	w13, w14, w10
	cmp	x0, x30
	lsl	w14, w13, 1
	strh	w10, [x18, 10]
	ldrh	w15, [x1, 16]
	add	w3, w17, w14
	strh	w14, [x11, 12]
	lsl	w18, w3, 1
	add	w16, w2, w18
	lsl	w12, w16, 1
	strh	w18, [x9, 14]
	add	w17, w15, w12
	strh	w12, [x6, 16]
	lsl	w11, w17, 1
	bne	.L2889
	b	.L2890
.L3830:
	mov	x5, 20728
	add	x24, sp, x5
.L2890:
	ldr	x11, [sp, 152]
	mov	x8, 1
	mov	x0, 4607
	mov	w9, 0
	mov	w30, w8
	mov	w10, -1
	add	x4, x11, x0
	b	.L2888
.L2893:
	add	x8, x8, 1
	add	w9, w9, 32
	cmp	x8, 257
	and	w9, w9, 65535
	beq	.L3831
.L2888:
	add	x2, x7, x8
	ldrb	w13, [x2, -1]
	cbz	w13, .L2893
	cmp	w13, 11
	bgt	.L2893
	ubfiz	x14, x13, 1, 8
	add	x1, x11, x8, lsl 1
	cmp	w13, 1
	ldrh	w15, [x24, x14]
	lsl	w5, w30, w13
	add	w6, w15, 1
	strh	w15, [x1, 4094]
	and	w0, w15, 1
	strb	w13, [x8, x4]
	lsr	w3, w15, 1
	strh	w6, [x24, x14]
	beq	.L2894
	bfi	w3, w0, 1, 31
	cmp	w13, 2
	lsr	w18, w15, 2
	mov	w0, w3
	beq	.L2894
	bfi	w18, w3, 1, 31
	cmp	w13, 3
	lsr	w16, w15, 3
	mov	w0, w18
	beq	.L2894
	bfi	w16, w18, 1, 31
	cmp	w13, 4
	lsr	w12, w15, 4
	mov	w0, w16
	beq	.L2894
	bfi	w12, w16, 1, 31
	cmp	w13, 5
	lsr	w17, w15, 5
	mov	w0, w12
	beq	.L2894
	bfi	w17, w12, 1, 31
	cmp	w13, 6
	lsr	w2, w15, 6
	mov	w0, w17
	beq	.L2894
	bfi	w2, w17, 1, 31
	cmp	w13, 7
	lsr	w14, w15, 7
	mov	w0, w2
	beq	.L2894
	bfi	w14, w2, 1, 31
	cmp	w13, 8
	lsr	w1, w15, 8
	mov	w0, w14
	beq	.L2894
	and	w6, w1, 1
	cmp	w13, 9
	orr	w0, w6, w14, lsl 1
	lsr	w3, w15, 9
	beq	.L2894
	and	w18, w3, 1
	cmp	w13, 11
	orr	w0, w18, w0, lsl 1
	lsr	w15, w15, 10
	bne	.L2894
	and	w16, w15, 1
	orr	w0, w16, w0, lsl 1
.L2894:
	lsl	w12, w10, w13
	orr	w13, w13, w9
	bic	w17, w0, w12
.L2895:
	strh	w13, [x11, w17, uxtw 1]
	add	w17, w17, w5
	cmp	w17, 2047
	bls	.L2895
	b	.L2893
.L3831:
	cbnz	w25, .L3832
.L2896:
	mov	x25, 10984
	mov	w14, 10
	add	x25, sp, x25
	mov	x2, 4096
	mov	w1, 0
	mov	x0, x25
	str	w14, [sp, 15848]
	str	x25, [sp, 160]
	bl	memset
	mov	x2, 512
	add	x0, x25, 4096
	mov	w1, 0
	bl	memset
	movi	v5.4s, 0
	mov	x4, 20592
	mov	x17, 4608
	add	x12, sp, x4
	add	x11, x25, x17
	add	x13, sp, 208
	mov	w8, 0
	mov	x15, x13
	str	q5, [x12, 136]
	str	q5, [x12, 152]
	str	q5, [x12, 168]
	str	q5, [x12, 184]
	str	q5, [sp, 15856]
	str	q5, [sp, 15872]
	str	q5, [sp, 15888]
	str	q5, [sp, 15904]
	ldrb	w2, [x15], 49
	stp	q5, q5, [x11, 16]
	stp	q5, q5, [x11, 48]
	stp	q5, q5, [x11, 80]
	stp	q5, q5, [x11, 112]
	stp	q5, q5, [x11, 144]
	stp	q5, q5, [x11, 176]
	stp	q5, q5, [x11, 208]
	str	q5, [x25, 4608]
	str	q5, [x25, 4848]
	cbz	w2, .L3351
	ubfiz	x16, x2, 1, 8
	mov	w8, w2
	ldrh	w30, [x26, x16]
	add	w1, w30, 1
	strh	w1, [x26, x16]
.L3351:
	add	x0, x13, 1
.L2909:
	ldrb	w6, [x0]
	cbz	w6, .L2908
	ubfiz	x18, x6, 1, 8
	cmp	w8, w6
	csel	w8, w8, w6, ge
	ldrh	w5, [x26, x18]
	add	w10, w5, 1
	strh	w10, [x26, x18]
.L2908:
	ldrb	w9, [x0, 1]
	add	x0, x0, 1
	cbz	w9, .L3353
	ubfiz	x3, x9, 1, 8
	cmp	w8, w9
	csel	w8, w8, w9, ge
	ldrh	w14, [x26, x3]
	add	w7, w14, 1
	strh	w7, [x26, x3]
.L3353:
	ldrb	w25, [x0, 1]
	cbz	w25, .L3355
	ubfiz	x17, x25, 1, 8
	cmp	w8, w25
	csel	w8, w8, w25, ge
	ldrh	w11, [x26, x17]
	add	w2, w11, 1
	strh	w2, [x26, x17]
.L3355:
	ldrb	w4, [x0, 2]
	cbz	w4, .L3357
	ubfiz	x12, x4, 1, 8
	cmp	w8, w4
	csel	w8, w8, w4, ge
	ldrh	w16, [x26, x12]
	add	w30, w16, 1
	strh	w30, [x26, x12]
.L3357:
	ldrb	w1, [x0, 3]
	cbz	w1, .L3359
	ubfiz	x6, x1, 1, 8
	cmp	w8, w1
	csel	w8, w8, w1, ge
	ldrh	w18, [x26, x6]
	add	w5, w18, 1
	strh	w5, [x26, x6]
.L3359:
	ldrb	w10, [x0, 4]
	cbz	w10, .L3361
	ubfiz	x9, x10, 1, 8
	cmp	w8, w10
	csel	w8, w8, w10, ge
	ldrh	w3, [x26, x9]
	add	w14, w3, 1
	strh	w14, [x26, x9]
.L3361:
	ldrb	w7, [x0, 5]
	cbz	w7, .L3363
	ubfiz	x25, x7, 1, 8
	cmp	w8, w7
	csel	w8, w8, w7, ge
	ldrh	w17, [x26, x25]
	add	w11, w17, 1
	strh	w11, [x26, x25]
.L3363:
	ldrb	w2, [x0, 6]
	cbz	w2, .L3365
	ubfiz	x4, x2, 1, 8
	cmp	w8, w2
	csel	w8, w8, w2, ge
	ldrh	w12, [x26, x4]
	add	w16, w12, 1
	strh	w16, [x26, x4]
.L3365:
	add	x0, x0, 7
	cmp	x0, x15
	bne	.L2909
	cbz	w8, .L2913
	ubfiz	x15, x8, 1, 32
	mov	x0, 0
	sub	x30, x15, #2
	mov	w11, 0
	lsr	x6, x30, 1
	add	x18, x6, 1
	ands	x5, x18, 7
	beq	.L2912
	cmp	x5, 1
	beq	.L3510
	cmp	x5, 2
	beq	.L3511
	cmp	x5, 3
	beq	.L3512
	cmp	x5, 4
	beq	.L3513
	cmp	x5, 5
	beq	.L3514
	cmp	x5, 6
	beq	.L3515
	ldrh	w1, [x26, 2]
	mov	x0, 2
	strh	wzr, [x24, 2]
	lsl	w11, w1, 1
.L3515:
	add	x10, x26, x0
	add	x9, x24, x0
	ldrh	w3, [x10, 2]
	add	x0, x0, 2
	strh	w11, [x9, 2]
	add	w14, w3, w11
	lsl	w11, w14, 1
.L3514:
	add	x7, x26, x0
	add	x25, x24, x0
	ldrh	w17, [x7, 2]
	add	x0, x0, 2
	strh	w11, [x25, 2]
	add	w11, w17, w11
	lsl	w11, w11, 1
.L3513:
	add	x2, x26, x0
	add	x4, x24, x0
	ldrh	w8, [x2, 2]
	add	x0, x0, 2
	strh	w11, [x4, 2]
	add	w12, w8, w11
	lsl	w11, w12, 1
.L3512:
	add	x16, x26, x0
	add	x30, x24, x0
	ldrh	w6, [x16, 2]
	add	x0, x0, 2
	strh	w11, [x30, 2]
	add	w18, w6, w11
	lsl	w11, w18, 1
.L3511:
	add	x5, x26, x0
	add	x10, x24, x0
	ldrh	w9, [x5, 2]
	add	x0, x0, 2
	strh	w11, [x10, 2]
	add	w1, w9, w11
	lsl	w11, w1, 1
.L3510:
	add	x3, x26, x0
	add	x14, x24, x0
	ldrh	w7, [x3, 2]
	add	x0, x0, 2
	cmp	x0, x15
	strh	w11, [x14, 2]
	add	w25, w7, w11
	lsl	w11, w25, 1
	beq	.L2913
.L2912:
	add	x17, x26, x0
	add	x8, x26, x0
	ldrh	w4, [x17, 2]
	add	x18, x26, x0
	add	x1, x26, x0
	add	x12, x24, x0
	add	x2, x26, x0
	ldrh	w6, [x8, 4]
	add	x16, x24, x0
	add	x5, x24, x0
	strh	w11, [x12, 2]
	add	x17, x24, x0
	ldrh	w14, [x18, 6]
	add	x18, x24, x0
	add	w9, w4, w11
	add	x11, x24, x0
	lsl	w7, w9, 1
	ldrh	w25, [x1, 8]
	add	x9, x24, x0
	add	w3, w6, w7
	add	x6, x26, x0
	ldrh	w4, [x2, 10]
	lsl	w8, w3, 1
	add	x2, x26, x0
	add	w12, w14, w8
	strh	w7, [x16, 4]
	add	x7, x26, x0
	lsl	w30, w12, 1
	ldrh	w14, [x6, 12]
	strh	w8, [x5, 6]
	add	w5, w25, w30
	lsl	w10, w5, 1
	ldrh	w25, [x7, 14]
	strh	w30, [x17, 8]
	add	w17, w4, w10
	add	x4, x24, x0
	lsl	w8, w17, 1
	ldrh	w16, [x2, 16]
	add	x0, x0, 16
	add	w12, w14, w8
	strh	w10, [x18, 10]
	cmp	x0, x15
	lsl	w30, w12, 1
	strh	w8, [x9, 12]
	add	w18, w25, w30
	lsl	w6, w18, 1
	strh	w30, [x11, 14]
	add	w5, w16, w6
	strh	w6, [x4, 16]
	lsl	w11, w5, 1
	bne	.L2912
.L2913:
	ldr	x7, [sp, 160]
	mov	x8, 1
	mov	x15, 4607
	mov	w9, 0
	mov	w14, w8
	mov	w10, -1
	add	x25, x7, x15
	b	.L2911
.L2916:
	add	x8, x8, 1
	add	w9, w9, 32
	cmp	x8, 50
	and	w9, w9, 65535
	beq	.L3833
.L2911:
	add	x0, x13, x8
	ldrb	w1, [x0, -1]
	cbz	w1, .L2916
	cmp	w1, 10
	bgt	.L2916
	ubfiz	x17, x1, 1, 8
	add	x11, x7, x8, lsl 1
	cmp	w1, 1
	ldrh	w2, [x24, x17]
	lsl	w4, w14, w1
	add	w3, w2, 1
	strh	w2, [x11, 4094]
	and	w0, w2, 1
	strb	w1, [x8, x25]
	lsr	w12, w2, 1
	strh	w3, [x24, x17]
	beq	.L2917
	bfi	w12, w0, 1, 31
	cmp	w1, 2
	lsr	w16, w2, 2
	mov	w0, w12
	beq	.L2917
	bfi	w16, w12, 1, 31
	cmp	w1, 3
	lsr	w30, w2, 3
	mov	w0, w16
	beq	.L2917
	bfi	w30, w16, 1, 31
	cmp	w1, 4
	lsr	w18, w2, 4
	mov	w0, w30
	beq	.L2917
	bfi	w18, w30, 1, 31
	cmp	w1, 5
	lsr	w6, w2, 5
	mov	w0, w18
	beq	.L2917
	bfi	w6, w18, 1, 31
	cmp	w1, 6
	lsr	w5, w2, 6
	mov	w0, w6
	beq	.L2917
	bfi	w5, w6, 1, 31
	cmp	w1, 7
	lsr	w15, w2, 7
	mov	w0, w5
	beq	.L2917
	bfi	w15, w5, 1, 31
	cmp	w1, 8
	lsr	w17, w2, 8
	mov	w0, w15
	beq	.L2917
	and	w11, w17, 1
	cmp	w1, 10
	orr	w0, w11, w15, lsl 1
	lsr	w2, w2, 9
	bne	.L2917
	and	w3, w2, 1
	orr	w0, w3, w0, lsl 1
.L2917:
	lsl	w12, w10, w1
	orr	w1, w1, w9
	bic	w16, w0, w12
.L2918:
	strh	w1, [x7, w16, uxtw 1]
	add	w16, w16, w4
	cmp	w16, 1023
	bls	.L2918
	b	.L2916
.L3832:
	mov	x25, 6112
	mov	w7, 11
	add	x25, sp, x25
	mov	x2, 4096
	mov	w1, 0
	mov	x0, x25
	str	w7, [sp, 10976]
	bl	memset
	mov	x2, 512
	mov	w1, 0
	add	x0, x25, 4096
	bl	memset
	movi	v4.4s, 0
	mov	x5, 20592
	mov	x11, 4608
	add	x2, sp, x5
	add	x4, x25, x11
	add	x14, sp, 728
	mov	w0, 0
	mov	x1, x14
	add	x10, x14, 256
	str	q4, [x2, 136]
	str	q4, [x2, 152]
	str	q4, [x2, 168]
	str	q4, [x2, 184]
	str	q4, [sp, 15856]
	str	q4, [sp, 15872]
	str	q4, [sp, 15888]
	str	q4, [sp, 15904]
	stp	q4, q4, [x4, 16]
	stp	q4, q4, [x4, 48]
	stp	q4, q4, [x4, 80]
	stp	q4, q4, [x4, 112]
	stp	q4, q4, [x4, 144]
	stp	q4, q4, [x4, 176]
	stp	q4, q4, [x4, 208]
	str	q4, [x25, 4608]
	str	q4, [x25, 4848]
.L2898:
	ldrb	w30, [x1]
	cbz	w30, .L2897
	ubfiz	x6, x30, 1, 8
	cmp	w0, w30
	csel	w0, w0, w30, ge
	ldrh	w3, [x26, x6]
	add	w18, w3, 1
	strh	w18, [x26, x6]
.L2897:
	ldrb	w15, [x1, 1]
	add	x1, x1, 1
	cbz	w15, .L3388
	ubfiz	x16, x15, 1, 8
	cmp	w0, w15
	csel	w0, w0, w15, ge
	ldrh	w12, [x26, x16]
	add	w13, w12, 1
	strh	w13, [x26, x16]
.L3388:
	ldrb	w17, [x1, 1]
	cbz	w17, .L3390
	ubfiz	x8, x17, 1, 8
	cmp	w0, w17
	csel	w0, w0, w17, ge
	ldrh	w9, [x26, x8]
	add	w7, w9, 1
	strh	w7, [x26, x8]
.L3390:
	ldrb	w11, [x1, 2]
	cbz	w11, .L3392
	ubfiz	x4, x11, 1, 8
	cmp	w0, w11
	csel	w0, w0, w11, ge
	ldrh	w5, [x26, x4]
	add	w2, w5, 1
	strh	w2, [x26, x4]
.L3392:
	ldrb	w30, [x1, 3]
	cbz	w30, .L3394
	ubfiz	x6, x30, 1, 8
	cmp	w0, w30
	csel	w0, w0, w30, ge
	ldrh	w3, [x26, x6]
	add	w18, w3, 1
	strh	w18, [x26, x6]
.L3394:
	ldrb	w15, [x1, 4]
	cbz	w15, .L3396
	ubfiz	x16, x15, 1, 8
	cmp	w0, w15
	csel	w0, w0, w15, ge
	ldrh	w12, [x26, x16]
	add	w13, w12, 1
	strh	w13, [x26, x16]
.L3396:
	ldrb	w17, [x1, 5]
	cbz	w17, .L3398
	ubfiz	x8, x17, 1, 8
	cmp	w0, w17
	csel	w0, w0, w17, ge
	ldrh	w9, [x26, x8]
	add	w7, w9, 1
	strh	w7, [x26, x8]
.L3398:
	ldrb	w11, [x1, 6]
	cbz	w11, .L3400
	ubfiz	x4, x11, 1, 8
	cmp	w0, w11
	csel	w0, w0, w11, ge
	ldrh	w5, [x26, x4]
	add	w2, w5, 1
	strh	w2, [x26, x4]
.L3400:
	add	x1, x1, 7
	cmp	x1, x10
	bne	.L2898
	cbz	w0, .L2902
	ubfiz	x30, x0, 1, 32
	mov	w11, 0
	sub	x10, x30, #2
	mov	x0, 0
	lsr	x6, x10, 1
	add	x3, x6, 1
	ands	x18, x3, 7
	beq	.L2901
	cmp	x18, 1
	beq	.L3504
	cmp	x18, 2
	beq	.L3505
	cmp	x18, 3
	beq	.L3506
	cmp	x18, 4
	beq	.L3507
	cmp	x18, 5
	beq	.L3508
	cmp	x18, 6
	beq	.L3509
	ldrh	w15, [x26, 2]
	mov	x0, 2
	strh	wzr, [x24, 2]
	lsl	w11, w15, 1
.L3509:
	add	x16, x26, x0
	add	x12, x24, x0
	ldrh	w13, [x16, 2]
	add	x0, x0, 2
	strh	w11, [x12, 2]
	add	w17, w13, w11
	lsl	w11, w17, 1
.L3508:
	add	x8, x26, x0
	add	x9, x24, x0
	ldrh	w7, [x8, 2]
	add	x0, x0, 2
	strh	w11, [x9, 2]
	add	w11, w7, w11
	lsl	w11, w11, 1
.L3507:
	add	x4, x26, x0
	add	x5, x24, x0
	ldrh	w2, [x4, 2]
	add	x0, x0, 2
	strh	w11, [x5, 2]
	add	w1, w2, w11
	lsl	w11, w1, 1
.L3506:
	add	x10, x26, x0
	add	x6, x24, x0
	ldrh	w3, [x10, 2]
	add	x0, x0, 2
	strh	w11, [x6, 2]
	add	w18, w3, w11
	lsl	w11, w18, 1
.L3505:
	add	x15, x26, x0
	add	x16, x24, x0
	ldrh	w12, [x15, 2]
	add	x0, x0, 2
	strh	w11, [x16, 2]
	add	w13, w12, w11
	lsl	w11, w13, 1
.L3504:
	add	x17, x26, x0
	add	x8, x24, x0
	ldrh	w9, [x17, 2]
	add	x0, x0, 2
	cmp	x0, x30
	strh	w11, [x8, 2]
	add	w7, w9, w11
	lsl	w11, w7, 1
	beq	.L2902
.L2901:
	add	x4, x26, x0
	add	x5, x0, 2
	ldrh	w1, [x4, 2]
	add	x3, x26, x5
	add	x2, x0, 4
	add	x15, x26, x2
	add	x12, x0, 6
	ldrh	w18, [x3, 2]
	add	x10, x24, x0
	add	x8, x26, x12
	add	x9, x0, 8
	add	x6, x24, x5
	ldrh	w13, [x15, 2]
	add	x16, x24, x2
	add	x4, x26, x9
	add	w17, w1, w11
	strh	w11, [x10, 2]
	add	x10, x24, x12
	lsl	w7, w17, 1
	ldrh	w5, [x8, 2]
	add	x8, x0, 12
	add	w11, w18, w7
	add	x15, x24, x9
	lsl	w1, w11, 1
	ldrh	w18, [x4, 2]
	add	x9, x24, x8
	strh	w7, [x6, 2]
	add	x6, x0, 10
	add	w3, w13, w1
	strh	w1, [x16, 2]
	add	x16, x26, x6
	lsl	w2, w3, 1
	ldrh	w13, [x16, 2]
	add	w12, w5, w2
	add	x5, x26, x8
	lsl	w17, w12, 1
	add	x1, x0, 14
	strh	w2, [x10, 2]
	ldrh	w11, [x5, 2]
	add	w10, w18, w17
	add	x18, x26, x1
	lsl	w4, w10, 1
	strh	w17, [x15, 2]
	add	x7, x24, x6
	ldrh	w15, [x18, 2]
	add	x6, x24, x1
	add	x0, x0, 16
	add	w3, w13, w4
	strh	w4, [x7, 2]
	cmp	x0, x30
	lsl	w16, w3, 1
	add	w2, w11, w16
	lsl	w12, w2, 1
	strh	w16, [x9, 2]
	add	w13, w15, w12
	strh	w12, [x6, 2]
	lsl	w11, w13, 1
	bne	.L2901
.L2902:
	mov	x8, 1
	mov	x30, 4607
	mov	w9, 0
	add	x17, x25, x30
	mov	w7, w8
	mov	w11, -1
	b	.L2900
.L2905:
	add	x8, x8, 1
	add	w9, w9, 32
	cmp	x8, 257
	and	w9, w9, 65535
	beq	.L2896
.L2900:
	add	x0, x14, x8
	ldrb	w10, [x0, -1]
	cbz	w10, .L2905
	cmp	w10, 11
	bgt	.L2905
	ubfiz	x1, x10, 1, 8
	add	x18, x25, x8, lsl 1
	cmp	w10, 1
	ldrh	w6, [x24, x1]
	lsl	w4, w7, w10
	add	w5, w6, 1
	strh	w6, [x18, 4094]
	and	w0, w6, 1
	strb	w10, [x8, x17]
	lsr	w3, w6, 1
	strh	w5, [x24, x1]
	beq	.L2906
	and	w15, w3, 1
	cmp	w10, 2
	orr	w0, w15, w0, lsl 1
	lsr	w16, w6, 2
	beq	.L2906
	and	w2, w16, 1
	cmp	w10, 3
	orr	w0, w2, w0, lsl 1
	lsr	w12, w6, 3
	beq	.L2906
	and	w13, w12, 1
	cmp	w10, 4
	orr	w0, w13, w0, lsl 1
	lsr	w30, w6, 4
	beq	.L2906
	and	w1, w30, 1
	cmp	w10, 5
	orr	w0, w1, w0, lsl 1
	lsr	w18, w6, 5
	beq	.L2906
	and	w5, w18, 1
	cmp	w10, 6
	orr	w0, w5, w0, lsl 1
	lsr	w3, w6, 6
	beq	.L2906
	and	w15, w3, 1
	cmp	w10, 7
	orr	w0, w15, w0, lsl 1
	lsr	w16, w6, 7
	beq	.L2906
	and	w2, w16, 1
	cmp	w10, 8
	orr	w0, w2, w0, lsl 1
	lsr	w12, w6, 8
	beq	.L2906
	and	w13, w12, 1
	cmp	w10, 9
	orr	w0, w13, w0, lsl 1
	lsr	w30, w6, 9
	beq	.L2906
	and	w1, w30, 1
	cmp	w10, 11
	orr	w0, w1, w0, lsl 1
	lsr	w6, w6, 10
	bne	.L2906
	and	w18, w6, 1
	orr	w0, w18, w0, lsl 1
.L2906:
	lsl	w5, w11, w10
	orr	w10, w10, w9
	bic	w3, w0, w5
.L2907:
	strh	w10, [x25, w3, uxtw 1]
	add	w3, w3, w4
	cmp	w3, 2047
	bls	.L2907
	b	.L2905
.L3833:
	mov	x14, 16496
	mov	w13, 10
	add	x10, sp, x14
	mov	x2, 4096
	mov	w1, 0
	mov	x0, x26
	str	w13, [x10, 4224]
	bl	memset
	add	x0, x26, 4096
	mov	x2, 512
	mov	w1, 0
	bl	memset
	movi	v6.4s, 0
	mov	x5, 20592
	mov	x4, 4608
	add	x15, sp, x5
	add	x18, x26, x4
	add	x7, sp, 272
	mov	w8, 0
	mov	x0, x7
	add	x25, x7, 40
	str	q6, [x15, 136]
	add	x6, sp, 400
	str	q6, [x15, 152]
	str	q6, [x15, 168]
	str	q6, [x15, 184]
	stp	q6, q6, [sp, 400]
	stp	q6, q6, [sp, 432]
	stp	q6, q6, [x18, 16]
	stp	q6, q6, [x18, 48]
	stp	q6, q6, [x18, 80]
	stp	q6, q6, [x18, 112]
	stp	q6, q6, [x18, 144]
	stp	q6, q6, [x18, 176]
	stp	q6, q6, [x18, 208]
	str	q6, [x26, 4608]
	str	q6, [x26, 4848]
.L2920:
	ldrb	w30, [x0]
	cbz	w30, .L2919
	ubfiz	x17, x30, 1, 8
	cmp	w8, w30
	csel	w8, w8, w30, ge
	ldrh	w11, [x6, x17]
	add	w2, w11, 1
	strh	w2, [x6, x17]
.L2919:
	ldrb	w12, [x0, 1]
	add	x0, x0, 1
	cbz	w12, .L3316
	ubfiz	x3, x12, 1, 8
	cmp	w8, w12
	csel	w8, w8, w12, ge
	ldrh	w1, [x6, x3]
	add	w16, w1, 1
	strh	w16, [x6, x3]
.L3316:
	ldrb	w9, [x0, 1]
	cbz	w9, .L3318
	ubfiz	x13, x9, 1, 8
	cmp	w8, w9
	csel	w8, w8, w9, ge
	ldrh	w14, [x6, x13]
	add	w10, w14, 1
	strh	w10, [x6, x13]
.L3318:
	ldrb	w4, [x0, 2]
	cbz	w4, .L3320
	ubfiz	x18, x4, 1, 8
	cmp	w8, w4
	csel	w8, w8, w4, ge
	ldrh	w5, [x6, x18]
	add	w15, w5, 1
	strh	w15, [x6, x18]
.L3320:
	ldrb	w30, [x0, 3]
	cbz	w30, .L3322
	ubfiz	x17, x30, 1, 8
	cmp	w8, w30
	csel	w8, w8, w30, ge
	ldrh	w11, [x6, x17]
	add	w2, w11, 1
	strh	w2, [x6, x17]
.L3322:
	ldrb	w12, [x0, 4]
	cbz	w12, .L3324
	ubfiz	x3, x12, 1, 8
	cmp	w8, w12
	csel	w8, w8, w12, ge
	ldrh	w1, [x6, x3]
	add	w16, w1, 1
	strh	w16, [x6, x3]
.L3324:
	ldrb	w9, [x0, 5]
	cbz	w9, .L3326
	ubfiz	x13, x9, 1, 8
	cmp	w8, w9
	csel	w8, w8, w9, ge
	ldrh	w14, [x6, x13]
	add	w10, w14, 1
	strh	w10, [x6, x13]
.L3326:
	ldrb	w4, [x0, 6]
	cbz	w4, .L3328
	ubfiz	x18, x4, 1, 8
	cmp	w8, w4
	csel	w8, w8, w4, ge
	ldrh	w5, [x6, x18]
	add	w15, w5, 1
	strh	w15, [x6, x18]
.L3328:
	add	x0, x0, 7
	cmp	x0, x25
	bne	.L2920
	cbz	w8, .L2924
	ubfiz	x25, x8, 1, 32
	mov	x0, 0
	sub	x6, x25, #2
	mov	w15, 0
	lsr	x17, x6, 1
	add	x30, sp, 400
	add	x11, x17, 1
	ands	x2, x11, 7
	beq	.L2923
	cmp	x2, 1
	beq	.L3516
	cmp	x2, 2
	beq	.L3517
	cmp	x2, 3
	beq	.L3518
	cmp	x2, 4
	beq	.L3519
	cmp	x2, 5
	beq	.L3520
	cmp	x2, 6
	beq	.L3521
	ldrh	w12, [x30, 2]
	mov	x0, 2
	strh	wzr, [x24, 2]
	lsl	w15, w12, 1
.L3521:
	add	x3, x30, x0
	add	x16, x24, x0
	ldrh	w9, [x3, 2]
	add	x0, x0, 2
	strh	w15, [x16, 2]
	add	w1, w9, w15
	lsl	w15, w1, 1
.L3520:
	add	x13, x30, x0
	add	x14, x24, x0
	ldrh	w10, [x13, 2]
	add	x0, x0, 2
	strh	w15, [x14, 2]
	add	w4, w10, w15
	lsl	w15, w4, 1
.L3519:
	add	x18, x30, x0
	add	x8, x24, x0
	ldrh	w5, [x18, 2]
	add	x0, x0, 2
	strh	w15, [x8, 2]
	add	w15, w5, w15
	lsl	w15, w15, 1
.L3518:
	add	x6, x30, x0
	add	x17, x24, x0
	ldrh	w11, [x6, 2]
	add	x0, x0, 2
	strh	w15, [x17, 2]
	add	w2, w11, w15
	lsl	w15, w2, 1
.L3517:
	add	x12, x30, x0
	add	x3, x24, x0
	ldrh	w16, [x12, 2]
	add	x0, x0, 2
	strh	w15, [x3, 2]
	add	w9, w16, w15
	lsl	w15, w9, 1
.L3516:
	add	x13, x30, x0
	add	x14, x24, x0
	ldrh	w10, [x13, 2]
	add	x0, x0, 2
	cmp	x0, x25
	strh	w15, [x14, 2]
	add	w1, w10, w15
	lsl	w15, w1, 1
	beq	.L2924
.L2923:
	add	x4, x30, x0
	add	x5, x30, x0
	ldrh	w8, [x4, 2]
	add	x17, x24, x0
	add	x2, x30, x0
	add	x14, x30, x0
	add	x6, x24, x0
	ldrh	w12, [x5, 4]
	add	x16, x24, x0
	add	x5, x30, x0
	strh	w15, [x17, 2]
	add	x18, x24, x0
	add	x10, x24, x0
	ldrh	w9, [x2, 6]
	add	w13, w8, w15
	lsl	w15, w13, 1
	ldrh	w1, [x14, 8]
	add	w4, w12, w15
	add	x12, x24, x0
	lsl	w8, w4, 1
	ldrh	w17, [x5, 10]
	strh	w15, [x6, 4]
	add	w11, w9, w8
	add	x15, x24, x0
	strh	w8, [x16, 6]
	add	x16, x30, x0
	lsl	w2, w11, 1
	ldrh	w3, [x16, 12]
	add	w9, w1, w2
	add	x1, x30, x0
	lsl	w13, w9, 1
	strh	w2, [x18, 8]
	add	x11, x24, x0
	ldrh	w18, [x1, 14]
	add	w4, w17, w13
	add	x17, x30, x0
	lsl	w8, w4, 1
	strh	w13, [x12, 10]
	add	x0, x0, 16
	ldrh	w12, [x17, 16]
	cmp	x0, x25
	add	w6, w3, w8
	strh	w8, [x15, 12]
	lsl	w16, w6, 1
	add	w2, w18, w16
	lsl	w9, w2, 1
	strh	w16, [x10, 14]
	add	w3, w12, w9
	strh	w9, [x11, 16]
	lsl	w15, w3, 1
	bne	.L2923
.L2924:
	mov	x8, 1
	mov	x25, 4607
	mov	w9, 0
	add	x30, x26, x25
	mov	w13, w8
	mov	w14, -1
	b	.L2922
.L2927:
	add	x8, x8, 1
	add	w9, w9, 32
	cmp	x8, 41
	and	w9, w9, 65535
	beq	.L3834
.L2922:
	add	x0, x7, x8
	ldrb	w15, [x0, -1]
	cbz	w15, .L2927
	cmp	w15, 10
	bgt	.L2927
	ubfiz	x1, x15, 1, 8
	add	x18, x26, x8, lsl 1
	cmp	w15, 1
	ldrh	w10, [x24, x1]
	lsl	w4, w13, w15
	add	w5, w10, 1
	strh	w10, [x18, 4094]
	and	w0, w10, 1
	strb	w15, [x8, x30]
	lsr	w17, w10, 1
	strh	w5, [x24, x1]
	beq	.L2928
	bfi	w17, w0, 1, 31
	cmp	w15, 2
	lsr	w11, w10, 2
	mov	w0, w17
	beq	.L2928
	bfi	w11, w17, 1, 31
	cmp	w15, 3
	lsr	w6, w10, 3
	mov	w0, w11
	beq	.L2928
	bfi	w6, w11, 1, 31
	cmp	w15, 4
	lsr	w12, w10, 4
	mov	w0, w6
	beq	.L2928
	bfi	w12, w6, 1, 31
	cmp	w15, 5
	lsr	w16, w10, 5
	mov	w0, w12
	beq	.L2928
	bfi	w16, w12, 1, 31
	cmp	w15, 6
	lsr	w2, w10, 6
	mov	w0, w16
	beq	.L2928
	bfi	w2, w16, 1, 31
	cmp	w15, 7
	lsr	w3, w10, 7
	mov	w0, w2
	beq	.L2928
	bfi	w3, w2, 1, 31
	cmp	w15, 8
	lsr	w25, w10, 8
	mov	w0, w3
	beq	.L2928
	and	w1, w25, 1
	cmp	w15, 10
	orr	w0, w1, w3, lsl 1
	lsr	w18, w10, 9
	bne	.L2928
	and	w10, w18, 1
	orr	w0, w10, w0, lsl 1
.L2928:
	lsl	w5, w14, w15
	orr	w15, w15, w9
	bic	w17, w0, w5
.L2929:
	strh	w15, [x26, w17, uxtw 1]
	add	w17, w17, w4
	cmp	w17, 1023
	bls	.L2929
	b	.L2927
.L3834:
	mov	x30, 16496
	mov	w7, 10
	add	x13, sp, x30
	mov	x2, 4096
	mov	w1, 0
	mov	x0, x24
	str	w7, [x13, 9096]
	add	x25, x19, 256
	bl	memset
	mov	x14, 24824
	mov	x2, 512
	mov	w1, 0
	add	x0, sp, x14
	bl	memset
	movi	v7.4s, 0
	mov	x3, 25200
	mov	x4, 25336
	add	x1, sp, x3
	add	x11, sp, x4
	mov	x6, 0
	mov	x2, x19
	add	x12, sp, 336
	mov	w0, 0
	str	q7, [x1, 136]
	str	q7, [x11, 240]
	stp	q7, q7, [sp, 336]
	stp	q7, q7, [sp, 368]
	stp	q7, q7, [sp, 400]
	stp	q7, q7, [sp, 432]
	stp	q7, q7, [x11, 16]
	stp	q7, q7, [x11, 48]
	stp	q7, q7, [x11, 80]
	stp	q7, q7, [x11, 112]
	stp	q7, q7, [x11, 144]
	stp	q7, q7, [x11, 176]
	stp	q7, q7, [x11, 208]
	cbz	x6, .L3783
	ldrb	w16, [x19]
	cbz	w16, .L3260
	ubfiz	x2, x16, 1, 8
	mov	w0, w16
	ldrh	w18, [x12, x2]
	add	w10, w18, 1
	strh	w10, [x12, x2]
.L3260:
	ldrb	w15, [x19, 1]
	add	x5, x19, 1
	cbz	w15, .L3263
	ubfiz	x17, x15, 1, 8
	cmp	w0, w15
	csel	w0, w0, w15, ge
	ldrh	w8, [x12, x17]
	add	w9, w8, 1
	strh	w9, [x12, x17]
.L3263:
	ldrb	w30, [x5, 1]
	add	x7, x5, 1
	cbz	w30, .L3266
	ubfiz	x13, x30, 1, 8
	cmp	w0, w30
	csel	w0, w0, w30, ge
	ldrh	w14, [x12, x13]
	add	w4, w14, 1
	strh	w4, [x12, x13]
.L3266:
	ldrb	w6, [x7, 1]
	add	x11, x7, 1
	cbz	w6, .L3269
	ubfiz	x3, x6, 1, 8
	cmp	w0, w6
	csel	w0, w0, w6, ge
	ldrh	w1, [x12, x3]
	add	w16, w1, 1
	strh	w16, [x12, x3]
.L3269:
	ldrb	w18, [x11, 1]
	add	x2, x11, 1
	cbz	w18, .L3272
	ubfiz	x10, x18, 1, 8
	cmp	w0, w18
	csel	w0, w0, w18, ge
	ldrh	w5, [x12, x10]
	add	w15, w5, 1
	strh	w15, [x12, x10]
.L3272:
	ldrb	w8, [x2, 1]
	add	x17, x2, 1
	cbz	w8, .L3275
	ubfiz	x9, x8, 1, 8
	cmp	w0, w8
	csel	w0, w0, w8, ge
	ldrh	w7, [x12, x9]
	add	w30, w7, 1
	strh	w30, [x12, x9]
.L3275:
	ldrb	w14, [x17, 1]
	add	x13, x17, 1
	cbz	w14, .L3278
	ubfiz	x4, x14, 1, 8
	cmp	w0, w14
	csel	w0, w0, w14, ge
	ldrh	w11, [x12, x4]
	add	w6, w11, 1
	strh	w6, [x12, x4]
.L3278:
	add	x2, x13, 1
	cmp	x2, x25
	beq	.L3744
.L3783:
	mov	x1, x2
.L2931:
	ldrb	w16, [x1]
	cbz	w16, .L2930
	ubfiz	x3, x16, 1, 8
	cmp	w0, w16
	csel	w0, w0, w16, ge
	ldrh	w18, [x12, x3]
	add	w10, w18, 1
	strh	w10, [x12, x3]
.L2930:
	ldrb	w5, [x1, 1]
	add	x1, x1, 1
	cbz	w5, .L3281
	ubfiz	x15, x5, 1, 8
	cmp	w0, w5
	csel	w0, w0, w5, ge
	ldrh	w17, [x12, x15]
	add	w8, w17, 1
	strh	w8, [x12, x15]
.L3281:
	ldrb	w9, [x1, 1]
	cbz	w9, .L3283
	ubfiz	x7, x9, 1, 8
	cmp	w0, w9
	csel	w0, w0, w9, ge
	ldrh	w30, [x12, x7]
	add	w13, w30, 1
	strh	w13, [x12, x7]
.L3283:
	ldrb	w14, [x1, 2]
	cbz	w14, .L3285
	ubfiz	x4, x14, 1, 8
	cmp	w0, w14
	csel	w0, w0, w14, ge
	ldrh	w11, [x12, x4]
	add	w6, w11, 1
	strh	w6, [x12, x4]
.L3285:
	ldrb	w2, [x1, 3]
	cbz	w2, .L3287
	ubfiz	x16, x2, 1, 8
	cmp	w0, w2
	csel	w0, w0, w2, ge
	ldrh	w3, [x12, x16]
	add	w18, w3, 1
	strh	w18, [x12, x16]
.L3287:
	ldrb	w10, [x1, 4]
	cbz	w10, .L3289
	ubfiz	x5, x10, 1, 8
	cmp	w0, w10
	csel	w0, w0, w10, ge
	ldrh	w15, [x12, x5]
	add	w17, w15, 1
	strh	w17, [x12, x5]
.L3289:
	ldrb	w8, [x1, 5]
	cbz	w8, .L3291
	ubfiz	x9, x8, 1, 8
	cmp	w0, w8
	csel	w0, w0, w8, ge
	ldrh	w7, [x12, x9]
	add	w30, w7, 1
	strh	w30, [x12, x9]
.L3291:
	ldrb	w13, [x1, 6]
	cbz	w13, .L3293
	ubfiz	x14, x13, 1, 8
	cmp	w0, w13
	csel	w0, w0, w13, ge
	ldrh	w4, [x12, x14]
	add	w11, w4, 1
	strh	w11, [x12, x14]
.L3293:
	add	x1, x1, 7
	cmp	x1, x25
	bne	.L2931
.L3744:
	cbz	w0, .L2935
	ubfiz	x25, x0, 1, 32
	mov	x1, 0
	sub	x12, x25, #2
	mov	w13, 0
	lsr	x6, x12, 1
	add	x16, sp, 400
	add	x3, x6, 1
	add	x18, sp, 336
	ands	x10, x3, 7
	beq	.L2934
	cmp	x10, 1
	beq	.L3528
	cmp	x10, 2
	beq	.L3529
	cmp	x10, 3
	beq	.L3530
	cmp	x10, 4
	beq	.L3531
	cmp	x10, 5
	beq	.L3532
	cmp	x10, 6
	beq	.L3533
	ldrh	w2, [x18, 2]
	mov	x1, 2
	strh	wzr, [x16, 2]
	lsl	w13, w2, 1
.L3533:
	add	x5, x18, x1
	add	x15, x16, x1
	ldrh	w17, [x5, 2]
	add	x1, x1, 2
	strh	w13, [x15, 2]
	add	w8, w17, w13
	lsl	w13, w8, 1
.L3532:
	add	x9, x18, x1
	add	x30, x16, x1
	ldrh	w7, [x9, 2]
	add	x1, x1, 2
	strh	w13, [x30, 2]
	add	w13, w7, w13
	lsl	w13, w13, 1
.L3531:
	add	x14, x18, x1
	add	x0, x16, x1
	ldrh	w4, [x14, 2]
	add	x1, x1, 2
	strh	w13, [x0, 2]
	add	w11, w4, w13
	lsl	w13, w11, 1
.L3530:
	add	x12, x18, x1
	add	x6, x16, x1
	ldrh	w3, [x12, 2]
	add	x1, x1, 2
	strh	w13, [x6, 2]
	add	w10, w3, w13
	lsl	w13, w10, 1
.L3529:
	add	x5, x18, x1
	add	x15, x16, x1
	ldrh	w17, [x5, 2]
	add	x1, x1, 2
	strh	w13, [x15, 2]
	add	w2, w17, w13
	lsl	w13, w2, 1
.L3528:
	add	x8, x18, x1
	add	x9, x16, x1
	ldrh	w30, [x8, 2]
	add	x1, x1, 2
	cmp	x1, x25
	strh	w13, [x9, 2]
	add	w7, w30, w13
	lsl	w13, w7, 1
	beq	.L2935
.L2934:
	add	x14, x18, x1
	add	x4, x18, x1
	ldrh	w12, [x14, 2]
	add	x3, x18, x1
	add	x11, x16, x1
	add	x2, x18, x1
	add	x15, x16, x1
	ldrh	w17, [x4, 4]
	add	x8, x16, x1
	add	x6, x18, x1
	strh	w13, [x11, 2]
	add	x14, x16, x1
	add	x10, x16, x1
	ldrh	w9, [x3, 6]
	add	w5, w12, w13
	add	x12, x18, x1
	lsl	w30, w5, 1
	ldrh	w13, [x2, 8]
	add	x5, x18, x1
	add	w7, w17, w30
	ldrh	w11, [x12, 10]
	lsl	w4, w7, 1
	add	x7, x16, x1
	strh	w30, [x15, 4]
	add	w15, w9, w4
	add	x9, x16, x1
	lsl	w3, w15, 1
	ldrh	w30, [x6, 12]
	add	x15, x16, x1
	strh	w4, [x8, 6]
	add	w8, w13, w3
	lsl	w2, w8, 1
	strh	w3, [x14, 8]
	ldrh	w14, [x5, 14]
	add	w0, w11, w2
	add	x11, x18, x1
	lsl	w12, w0, 1
	strh	w2, [x9, 10]
	add	x1, x1, 16
	add	w17, w30, w12
	ldrh	w9, [x11, 16]
	cmp	x1, x25
	lsl	w6, w17, 1
	strh	w12, [x10, 12]
	add	w3, w14, w6
	strh	w6, [x7, 14]
	lsl	w8, w3, 1
	add	w30, w9, w8
	strh	w8, [x15, 16]
	lsl	w13, w30, 1
	bne	.L2934
.L2935:
	mov	x7, 1
	mov	x18, 25335
	mov	w8, 0
	add	x25, sp, 400
	mov	w16, w7
	add	x13, sp, x18
	mov	w10, -1
	b	.L2933
.L2938:
	add	x7, x7, 1
	add	w8, w8, 32
	cmp	x7, 257
	and	w8, w8, 65535
	beq	.L3835
.L2933:
	add	x1, x19, x7
	ldrb	w14, [x1, -1]
	cbz	w14, .L2938
	cmp	w14, 10
	bgt	.L2938
	ubfiz	x12, x14, 1, 8
	add	x0, x24, x7, lsl 1
	cmp	w14, 1
	ldrh	w2, [x25, x12]
	lsl	w4, w16, w14
	add	w5, w2, 1
	strh	w2, [x0, 4094]
	lsr	w11, w2, 1
	strb	w14, [x13, x7]
	and	w0, w2, 1
	strh	w5, [x25, x12]
	beq	.L2939
	bfi	w11, w0, 1, 31
	cmp	w14, 2
	lsr	w15, w2, 2
	mov	w0, w11
	beq	.L2939
	bfi	w15, w11, 1, 31
	cmp	w14, 3
	lsr	w17, w2, 3
	mov	w0, w15
	beq	.L2939
	bfi	w17, w15, 1, 31
	cmp	w14, 4
	lsr	w9, w2, 4
	mov	w0, w17
	beq	.L2939
	bfi	w9, w17, 1, 31
	cmp	w14, 5
	lsr	w6, w2, 5
	mov	w0, w9
	beq	.L2939
	bfi	w6, w9, 1, 31
	cmp	w14, 6
	lsr	w3, w2, 6
	mov	w0, w6
	beq	.L2939
	bfi	w3, w6, 1, 31
	cmp	w14, 7
	lsr	w30, w2, 7
	mov	w0, w3
	beq	.L2939
	bfi	w30, w3, 1, 31
	cmp	w14, 8
	lsr	w18, w2, 8
	mov	w0, w30
	beq	.L2939
	and	w1, w18, 1
	cmp	w14, 10
	orr	w0, w1, w30, lsl 1
	lsr	w12, w2, 9
	bne	.L2939
	and	w2, w12, 1
	orr	w0, w2, w0, lsl 1
.L2939:
	lsl	w5, w10, w14
	orr	w14, w14, w8
	bic	w11, w0, w5
.L2940:
	strh	w14, [x24, w11, uxtw 1]
	add	w11, w11, w4
	cmp	w11, 1023
	bls	.L2940
	b	.L2938
.L3835:
	ldr	x25, [sp, 104]
	sub	x28, x27, x28
	mov	x19, 4
	mov	x16, 16
	mov	x13, 64
	ldr	x4, [sp, 136]
	mov	x10, 256
	mov	x15, 1024
	mov	x27, 4096
	mov	x9, 1
	mov	x6, 16384
	movk	x19, 0x8, lsl 32
	ldr	x30, [sp, 112]
	movk	x16, 0x20, lsl 32
	movk	x13, 0x80, lsl 32
	movk	x10, 0x200, lsl 32
	movk	x15, 0x800, lsl 32
	movk	x27, 0x2000, lsl 32
	add	x17, x4, x25
	stp	x16, x13, [sp, 416]
	movk	x9, 0x2, lsl 32
	movk	x6, 0x8000, lsl 32
	add	x3, x4, x28
	str	x17, [sp, 344]
	stp	x9, x19, [sp, 400]
	stp	x10, x15, [sp, 432]
	stp	x27, x6, [sp, 448]
	cbz	x30, .L3018
	adrp	x1, .LANCHOR2
	add	x12, x1, :lo12:.LANCHOR2
	str	w21, [sp, 104]
	mov	x21, x20
	mov	w18, 0
	ldr	w20, [sp, 120]
	mov	x25, 0
	mov	w2, 0
	mov	x28, 0
	mov	x27, x3
	stp	x12, x26, [sp, 176]
	mov	w26, w18
	str	x24, [sp, 192]
	mov	x24, x17
	lsr	w5, w20, 1
	ubfx	x0, x20, 1, 2
	str	x0, [sp, 144]
	str	w5, [sp, 168]
.L3012:
	cmp	w26, 9
	ble	.L3019
.L2943:
	ldr	x13, [sp, 160]
	ubfiz	x16, x25, 1, 10
	ldrh	w10, [x13, x16]
	and	w15, w10, 31
	cmp	w10, 1567
	sub	w5, w26, w15
	lsr	x9, x25, x15
	lsr	w26, w10, 5
	bhi	.L3022
	add	x4, x23, :lo12:.LANCHOR1
	ldr	x3, [sp, 176]
	sxtw	x17, w26
	add	x6, x4, 16
	ldrb	w18, [x6, w26, sxtw]
	ldr	w25, [x3, x17, lsl 2]
	cmp	w18, w5
	bgt	.L3836
.L2947:
	ldr	x16, [sp, 112]
	mov	w14, -1
	sub	w0, w5, w18
	lsl	w11, w14, w18
	lsr	x7, x9, x18
	bic	w8, w9, w11
	add	w19, w8, w25
	add	w8, w8, w25
	sub	x13, x16, x28
	cmp	x19, x13
	bhi	.L3026
	ldr	w26, [sp, 200]
	mov	x10, 6112
	add	x15, sp, x10
	tst	w26, w2
	ldr	x2, [sp, 152]
	csel	x5, x15, x2, ne
	cbz	w8, .L2953
	ldr	w9, [x5, 4864]
	add	x6, x21, x28
	add	x20, x19, x6
	lsl	w4, w14, w9
	mvn	w12, w4
	b	.L2959
.L2954:
	and	w19, w12, w7
	ldrh	w16, [x5, x19, lsl 1]
	lsr	w13, w16, 5
	and	w10, w16, 31
	lsr	x7, x7, x10
	sub	w0, w0, w10
	strb	w13, [x6], 1
	cmp	x6, x20
	beq	.L3837
.L2959:
	cmp	w0, w9
	bge	.L2954
	cmp	w0, 31
	ble	.L2955
	b	.L2954
	.p2align 2,,3
.L3839:
	ldrh	w1, [x17], 2
	cmp	x24, x17
	bls	.L3028
	cmp	x24, x18
	bls	.L3838
	ldr	w1, [x3], 4
	mov	x27, x3
.L2957:
	lsl	x11, x1, x0
	add	w0, w0, w25
	cmp	w0, 31
	orr	x7, x7, x11
	bgt	.L2954
.L2955:
	cmp	x24, x27
	mov	x17, x27
	mov	x3, x27
	add	x30, x27, 1
	add	x18, x27, 3
	mov	w25, 32
	bls	.L2954
	cmp	x24, x30
	bhi	.L3839
	ldrb	w1, [x27]
	mov	w25, 8
	mov	x27, x30
	b	.L2957
.L3841:
	mov	x27, x14
	ldrh	w8, [x27], 2
	cmp	x24, x27
	bls	.L3021
	add	x27, x14, 3
	cmp	x24, x27
	bls	.L3840
	mov	x27, x14
	ldr	w8, [x27], 4
.L2945:
	lsl	x19, x8, x26
	add	w26, w26, w11
	cmp	w26, 31
	orr	x25, x25, x19
	bgt	.L2943
.L3019:
	cmp	x24, x27
	mov	x14, x27
	mov	w11, 32
	bls	.L2943
	add	x27, x27, 1
	cmp	x24, x27
	bhi	.L3841
	ldrb	w8, [x14]
	mov	w11, 8
	b	.L2945
.L3837:
	add	x28, x28, 1
	sub	w15, w8, #1
	add	x28, x15, x28
.L2953:
	ldr	x26, [sp, 112]
	cmp	x26, x28
	beq	.L2941
	cmp	w0, 9
	ble	.L3029
.L2961:
	ldr	x25, [sp, 184]
	ubfiz	x18, x7, 1, 10
	ldrh	w12, [x25, x18]
	and	w6, w12, 31
	cmp	w12, 1279
	lsr	x25, x7, x6
	sub	w26, w0, w6
	lsr	w20, w12, 5
	bhi	.L3032
	cbnz	w20, .L2965
	cbz	w8, .L3033
	mov	w2, 0
.L2966:
	ldr	x5, [sp, 112]
	cmp	x5, x28
	bhi	.L3012
.L2941:
	ldr	x0, [sp, 136]
	bl	free
	ldp	x25, x26, [sp, 64]
	.cfi_remember_state
	.cfi_restore 26
	.cfi_restore 25
	b	.L2846
	.p2align 2,,3
.L3843:
	.cfi_restore_state
	mov	x27, x2
	ldrh	w3, [x27], 2
	cmp	x24, x27
	bls	.L3031
	add	x27, x2, 3
	cmp	x24, x27
	bls	.L3842
	mov	x27, x2
	ldr	w3, [x27], 4
.L2963:
	lsl	x30, x3, x0
	add	w0, w0, w4
	cmp	w0, 31
	orr	x7, x7, x30
	bgt	.L2961
.L3029:
	cmp	x24, x27
	mov	x2, x27
	mov	w4, 32
	bls	.L2961
	add	x27, x27, 1
	cmp	x24, x27
	bhi	.L3843
	ldrb	w3, [x2]
	mov	w4, 8
	b	.L2963
.L3021:
	mov	w11, 16
	b	.L2945
.L3842:
	ldrb	w17, [x2, 2]
	mov	w4, 24
	orr	x3, x3, x17, lsl 16
	b	.L2963
.L3031:
	mov	w4, 16
	b	.L2963
.L3840:
	ldrb	w7, [x14, 2]
	mov	w11, 24
	orr	x8, x8, x7, lsl 16
	b	.L2945
.L3032:
	adrp	x23, .LC64
	add	x23, x23, :lo12:.LC64
	ldp	x25, x26, [sp, 64]
	.cfi_remember_state
	.cfi_restore 26
	.cfi_restore 25
	b	.L2862
	.p2align 2,,3
.L3033:
	.cfi_restore_state
	adrp	x25, .LC65
	add	x23, x25, :lo12:.LC65
	ldp	x25, x26, [sp, 64]
	.cfi_remember_state
	.cfi_restore 26
	.cfi_restore 25
	b	.L2862
.L2965:
	.cfi_restore_state
	add	x5, x23, :lo12:.LANCHOR1
	adrp	x9, .LANCHOR2
	add	x14, x9, :lo12:.LANCHOR2
	add	x1, x5, 80
	ldrb	w16, [x1, w20, sxtw]
	add	x11, x14, 208
	ldrh	w13, [x11, x20, lsl 1]
	cmp	w16, w26
	bgt	.L3844
.L2967:
	mov	w8, -1
	sub	w6, w26, w16
	lsl	w26, w8, w16
	lsr	x0, x25, x16
	bic	w17, w25, w26
	adds	w19, w17, w13
	beq	.L3038
	ldr	x30, [sp, 112]
	uxtw	x3, w19
	str	x3, [sp, 128]
	sub	x7, x30, x28
	cmp	x3, x7
	bhi	.L3038
	cmp	w6, 9
	ble	.L3039
.L2973:
	ldr	x1, [sp, 192]
	ubfiz	x9, x0, 1, 10
	ldr	w14, [sp, 104]
	ldrh	w11, [x1, x9]
	lsr	w1, w11, 5
	and	w16, w11, 31
	cmp	w14, w1
	lsr	x25, x0, x16
	sub	w26, w6, w16
	bgt	.L3845
	ldr	x13, [sp, 120]
	tbz	x13, 6, .L3042
	ldr	w10, [sp, 104]
	add	w15, w10, 3
	cmp	w15, w1
	bge	.L3846
	mov	w4, 4
.L2981:
	ldr	w8, [sp, 104]
	ldr	w2, [sp, 144]
	sub	w17, w1, w8
	add	w3, w4, w8
	sub	w20, w17, w4
	cmp	w2, 1
	beq	.L2990
	ldr	x7, [sp, 120]
	tbnz	x7, 2, .L2991
	cmp	w3, w1
	bgt	.L3847
.L2993:
	ldr	x5, [sp, 168]
	ubfx	x6, x5, 1, 1
	lsl	w0, w6, 7
.L2996:
	sub	w20, w20, w0
	cmp	w20, 31
	bhi	.L3047
	mov	w1, w20
	add	x0, sp, 336
	str	x27, [sp, 336]
	str	x25, [sp, 352]
	str	w26, [sp, 360]
	bl	br_get
	ldr	w11, [sp, 104]
	mov	w9, 1
	lsl	w14, w9, w20
	add	w1, w14, 1
	ldr	x27, [sp, 336]
	add	w20, w1, w0
	ldr	x25, [sp, 352]
	sub	w13, w11, #1
	cmp	w13, 0
	ldr	w26, [sp, 360]
	ble	.L2979
	sub	w16, w11, #2
	mov	x15, -4
	sxtw	x4, w16
	sub	w10, w13, #1
	add	x1, sp, 400
	add	w2, w4, 1
	mul	x8, x4, x15
	lsl	x2, x2, 2
	add	x17, x8, w13, uxtw 2
	add	x0, x1, x17
	add	x3, x8, x10, lsl 2
	add	x1, x1, x3
	bl	memmove
.L2979:
	str	w20, [sp, 400]
	cbz	w20, .L3003
.L2988:
	uxtw	x14, w20
	cmp	x14, x28
	bhi	.L3003
	sub	w0, w19, #1
	cmp	w0, 6
	bls	.L3049
	sub	x11, x14, #1
	cmp	x11, 14
	bls	.L3049
	cmp	w0, 14
	bls	.L3050
	and	x16, x19, 4294967280
	sub	x13, x28, x14
	sub	x15, x16, #16
	mov	x20, 0
	lsr	x4, x15, 4
	add	x10, x21, x13
	add	x8, x4, 1
	add	x1, x21, x28
	ands	x17, x8, 7
	beq	.L3006
	cmp	x17, 1
	beq	.L3534
	cmp	x17, 2
	beq	.L3535
	cmp	x17, 3
	beq	.L3536
	cmp	x17, 4
	beq	.L3537
	cmp	x17, 5
	beq	.L3538
	cmp	x17, 6
	beq	.L3539
	ldr	q16, [x10]
	mov	x20, 16
	str	q16, [x1]
.L3539:
	ldr	q17, [x10, x20]
	str	q17, [x1, x20]
	add	x20, x20, 16
.L3538:
	ldr	q18, [x10, x20]
	str	q18, [x1, x20]
	add	x20, x20, 16
.L3537:
	ldr	q19, [x10, x20]
	str	q19, [x1, x20]
	add	x20, x20, 16
.L3536:
	ldr	q20, [x10, x20]
	str	q20, [x1, x20]
	add	x20, x20, 16
.L3535:
	ldr	q21, [x10, x20]
	str	q21, [x1, x20]
	add	x20, x20, 16
.L3534:
	ldr	q22, [x10, x20]
	str	q22, [x1, x20]
	add	x20, x20, 16
	cmp	x20, x16
	beq	.L3743
.L3006:
	ldr	q23, [x10, x20]
	add	x3, x20, 16
	add	x30, x20, 32
	add	x2, x20, 48
	add	x7, x20, 64
	add	x18, x20, 80
	add	x12, x20, 96
	add	x5, x20, 112
	str	q23, [x1, x20]
	add	x20, x20, 128
	ldr	q24, [x10, x3]
	cmp	x20, x16
	str	q24, [x1, x3]
	ldr	q25, [x10, x30]
	str	q25, [x1, x30]
	ldr	q26, [x10, x2]
	str	q26, [x1, x2]
	ldr	q27, [x10, x7]
	str	q27, [x1, x7]
	ldr	q28, [x10, x18]
	str	q28, [x1, x18]
	ldr	q29, [x10, x12]
	str	q29, [x1, x12]
	ldr	q30, [x10, x5]
	str	q30, [x1, x5]
	bne	.L3006
.L3743:
	tst	x19, 15
	and	w0, w19, -16
	beq	.L3011
	sub	w9, w19, w0
	sub	w6, w9, #1
	cmp	w6, 6
	bhi	.L3005
	b	.L3008
.L3050:
	mov	w0, 0
	mov	w9, w19
	sub	x13, x28, x14
.L3005:
	add	x11, x21, w0, uxtw
	ldr	d31, [x11, x13]
	tst	x9, 7
	and	w9, w9, -8
	add	w0, w0, w9
	str	d31, [x11, x28]
	beq	.L3011
.L3008:
	add	x13, x28, w0, uxtw
	sub	x16, x13, x14
	add	w15, w0, 1
	ldrb	w10, [x21, x16]
	cmp	w15, w19
	strb	w10, [x21, x13]
	bcs	.L3011
	add	x4, x28, w15, uxtw
	sub	x1, x4, x14
	add	w17, w0, 2
	ldrb	w8, [x21, x1]
	cmp	w19, w17
	strb	w8, [x21, x4]
	bls	.L3011
	add	x20, x28, w17, uxtw
	sub	x3, x20, x14
	add	w2, w0, 3
	ldrb	w30, [x21, x3]
	cmp	w19, w2
	strb	w30, [x21, x20]
	bls	.L3011
	add	x7, x28, w2, uxtw
	sub	x18, x7, x14
	add	w12, w0, 4
	ldrb	w5, [x21, x18]
	cmp	w19, w12
	strb	w5, [x21, x7]
	bls	.L3011
	add	x6, x28, w12, uxtw
	sub	x11, x6, x14
	add	w9, w0, 5
	ldrb	w13, [x21, x11]
	cmp	w19, w9
	strb	w13, [x21, x6]
	bls	.L3011
	add	x16, x28, w9, uxtw
	sub	x15, x16, x14
	add	w0, w0, 6
	ldrb	w10, [x21, x15]
	cmp	w19, w0
	strb	w10, [x21, x16]
	bls	.L3011
	add	x19, x28, w0, uxtw
	sub	x14, x19, x14
	ldrb	w4, [x21, x14]
	strb	w4, [x21, x19]
.L3011:
	ldr	x20, [sp, 128]
	mov	w2, 1
	add	x28, x28, x20
	b	.L2966
.L3049:
	ldr	x1, [sp, 128]
	sub	x17, x28, x14
	mov	x11, 0
	add	x20, x21, x17
	add	x2, x21, x28
	ands	x8, x1, 7
	beq	.L3010
	cmp	x8, 1
	beq	.L3540
	cmp	x8, 2
	beq	.L3541
	cmp	x8, 3
	beq	.L3542
	cmp	x8, 4
	beq	.L3543
	cmp	x8, 5
	beq	.L3544
	cmp	x8, 6
	beq	.L3545
	ldrb	w3, [x21, x17]
	mov	x11, 1
	strb	w3, [x21, x28]
.L3545:
	ldrb	w30, [x20, x11]
	strb	w30, [x2, x11]
	add	x11, x11, 1
.L3544:
	ldrb	w7, [x20, x11]
	strb	w7, [x2, x11]
	add	x11, x11, 1
.L3543:
	ldrb	w18, [x20, x11]
	strb	w18, [x2, x11]
	add	x11, x11, 1
.L3542:
	ldrb	w12, [x20, x11]
	strb	w12, [x2, x11]
	add	x11, x11, 1
.L3541:
	ldrb	w5, [x20, x11]
	strb	w5, [x2, x11]
	add	x11, x11, 1
.L3540:
	ldrb	w6, [x20, x11]
	ldr	x9, [sp, 128]
	strb	w6, [x2, x11]
	add	x11, x11, 1
	cmp	x9, x11
	beq	.L3011
.L3010:
	ldrb	w13, [x20, x11]
	add	x16, x11, 1
	add	x0, x11, 2
	add	x15, x11, 3
	add	x10, x11, 4
	add	x14, x11, 5
	add	x4, x11, 6
	ldr	x12, [sp, 128]
	add	x1, x11, 7
	strb	w13, [x2, x11]
	add	x11, x11, 8
	ldrb	w19, [x20, x16]
	cmp	x12, x11
	strb	w19, [x2, x16]
	ldrb	w17, [x20, x0]
	strb	w17, [x2, x0]
	ldrb	w8, [x20, x15]
	strb	w8, [x2, x15]
	ldrb	w3, [x20, x10]
	strb	w3, [x2, x10]
	ldrb	w30, [x20, x14]
	strb	w30, [x2, x14]
	ldrb	w7, [x20, x4]
	strb	w7, [x2, x4]
	ldrb	w18, [x20, x1]
	strb	w18, [x2, x1]
	bne	.L3010
	b	.L3011
.L3003:
	adrp	x26, .LC60
	add	x23, x26, :lo12:.LC60
	ldp	x25, x26, [sp, 64]
	.cfi_remember_state
	.cfi_restore 26
	.cfi_restore 25
	b	.L2862
.L3047:
	.cfi_restore_state
	adrp	x21, .LC59
	add	x23, x21, :lo12:.LC59
	ldp	x25, x26, [sp, 64]
	.cfi_remember_state
	.cfi_restore 26
	.cfi_restore 25
	b	.L2862
.L3847:
	.cfi_restore_state
	mov	w1, 0
	add	x0, sp, 336
	str	x27, [sp, 336]
	str	x25, [sp, 352]
	str	w26, [sp, 360]
	bl	br_get
	ldr	x27, [sp, 336]
	mov	w18, 3
	ldr	x25, [sp, 352]
	ldr	w26, [sp, 360]
.L3014:
	lsl	w18, w20, w18
	add	w12, w0, 1
	add	w20, w18, w12
.L3015:
	ldr	w5, [sp, 104]
	sub	w6, w5, #1
	cmp	w6, 0
	ble	.L2979
	sub	w0, w5, #2
	mov	x14, -4
	sxtw	x11, w0
	sub	w9, w6, #1
	add	x15, sp, 400
	add	w13, w11, 1
	mul	x16, x11, x14
	lsl	x2, x13, 2
	add	x4, x16, w6, uxtw 2
	add	x0, x15, x4
	add	x10, x16, x9, lsl 2
	add	x1, x15, x10
	bl	memmove
	b	.L2979
.L2991:
	add	w12, w3, 128
	cmp	w12, w1
	ble	.L2993
	ldr	w30, [sp, 144]
	add	x0, sp, 336
	str	x27, [sp, 336]
	str	x25, [sp, 352]
	str	w26, [sp, 360]
	cmp	w30, 2
	cset	w7, ne
	add	w1, w7, 2
	str	w1, [sp, 204]
	bl	br_get
	ldr	x27, [sp, 336]
	ldr	x25, [sp, 352]
	ldr	w18, [sp, 204]
	ldr	w26, [sp, 360]
	b	.L3014
.L2990:
	add	w30, w3, 200
	cmp	w1, w30
	blt	.L2995
	mov	w0, 200
	b	.L2996
.L3846:
	cmp	w26, 4
	ble	.L3848
.L2983:
	ldr	w18, [sp, 104]
	add	x30, sp, 400
	and	w7, w25, 31
	sub	w26, w26, #5
	lsr	x25, x25, 5
	sub	w12, w1, w18
	sub	w6, w18, #1
	ldr	w5, [x30, w12, sxtw 2]
	add	w0, w7, w5
	sub	w14, w0, #16
	cmp	w14, 0
	csinc	w20, w14, wzr, gt
	cmp	w6, 0
	ble	.L2989
	ldr	w9, [sp, 104]
	mov	x11, -4
	sxtw	x15, w6
	sub	x10, x15, #1
	sub	w13, w9, #2
	sxtw	x16, w13
	add	w4, w16, 1
	mul	x8, x16, x11
	lsl	x2, x4, 2
	add	x1, x8, w10, uxtw 2
	add	x17, x8, w6, uxtw 2
	add	x1, x30, x1
	add	x0, x30, x17
	bl	memmove
.L2989:
	str	w20, [sp, 400]
	b	.L2988
.L3042:
	mov	w4, 0
	b	.L2981
.L2995:
	mov	w1, 0
	add	x0, sp, 336
	str	x27, [sp, 336]
	add	w20, w20, 1
	str	x25, [sp, 352]
	str	w26, [sp, 360]
	bl	br_get
	ldr	x27, [sp, 336]
	ldr	x25, [sp, 352]
	ldr	w26, [sp, 360]
	b	.L3015
.L3848:
	mov	x20, x27
	b	.L2982
.L3850:
	mov	x27, x20
	ldrh	w17, [x27], 2
	cmp	x24, x27
	bls	.L3046
	add	x27, x20, 3
	cmp	x24, x27
	bls	.L3849
	mov	x27, x20
	ldr	w17, [x27], 4
.L2985:
	lsl	x3, x17, x26
	add	w26, w26, w8, lsl 3
	mov	x20, x27
	orr	x25, x25, x3
	cmp	w26, 31
	bgt	.L2983
.L2982:
	cmp	x24, x27
	mov	w8, 4
	bls	.L2983
	add	x27, x27, 1
	cmp	x24, x27
	bhi	.L3850
	ldrb	w17, [x20]
	mov	w8, 1
	b	.L2985
.L3845:
	ubfiz	x20, x1, 2, 11
	add	x3, sp, 400
	ldr	w20, [x3, x20]
	cbz	w1, .L2979
	sub	w2, w1, #1
	mov	x30, -4
	sxtw	x7, w2
	ubfiz	x2, x1, 2, 11
	sub	x12, x1, #1
	mul	x18, x7, x30
	add	x5, x18, w12, uxtw 2
	add	x1, x3, x5
	add	x6, x2, x18
	add	x0, x3, x6
	bl	memmove
	b	.L2979
.L3038:
	adrp	x27, .LC61
	add	x23, x27, :lo12:.LC61
	ldp	x25, x26, [sp, 64]
	.cfi_remember_state
	.cfi_restore 26
	.cfi_restore 25
	b	.L2862
.L3844:
	.cfi_restore_state
	cmp	w26, 31
	mov	x2, x27
	ble	.L2968
	b	.L2967
	.p2align 2,,3
.L3852:
	mov	x27, x2
	ldrh	w15, [x27], 2
	cmp	x24, x27
	bls	.L3036
	add	x27, x2, 3
	cmp	x24, x27
	bls	.L3851
	mov	x27, x2
	ldr	w15, [x27], 4
.L2970:
	lsl	x4, x15, x26
	add	w26, w26, w19
	cmp	w26, 31
	mov	x2, x27
	orr	x25, x25, x4
	bgt	.L2967
.L2968:
	cmp	x24, x27
	mov	w19, 32
	bls	.L2967
	add	x27, x27, 1
	cmp	x24, x27
	bhi	.L3852
	ldrb	w15, [x2]
	mov	w19, 8
	b	.L2970
	.p2align 2,,3
.L3854:
	mov	x27, x18
	ldrh	w20, [x27], 2
	cmp	x24, x27
	bls	.L3041
	add	x27, x18, 3
	cmp	x24, x27
	bls	.L3853
	mov	x27, x18
	ldr	w20, [x27], 4
.L2975:
	lsl	x5, x20, x6
	add	w6, w6, w25
	cmp	w6, 31
	orr	x0, x0, x5
	bgt	.L2973
.L3039:
	cmp	x24, x27
	mov	x18, x27
	mov	w25, 32
	bls	.L2973
	add	x27, x27, 1
	cmp	x24, x27
	bhi	.L3854
	ldrb	w20, [x18]
	mov	w25, 8
	b	.L2975
.L3046:
	mov	w8, 2
	b	.L2985
.L3853:
	ldrb	w12, [x18, 2]
	mov	w25, 24
	orr	x20, x20, x12, lsl 16
	b	.L2975
.L3041:
	mov	w25, 16
	b	.L2975
.L3849:
	ldrb	w2, [x20, 2]
	mov	w8, 3
	orr	x17, x17, x2, lsl 16
	b	.L2985
.L3851:
	ldrb	w10, [x2, 2]
	mov	w19, 24
	orr	x15, x15, x10, lsl 16
	b	.L2970
.L3036:
	mov	w19, 16
	b	.L2970
.L3026:
	adrp	x21, .LC63
	add	x23, x21, :lo12:.LC63
	ldp	x25, x26, [sp, 64]
	.cfi_remember_state
	.cfi_restore 26
	.cfi_restore 25
	b	.L2862
	.p2align 2,,3
.L3836:
	.cfi_restore_state
	cmp	w5, 31
	mov	x0, x27
	ble	.L2948
	b	.L2947
	.p2align 2,,3
.L3856:
	mov	x27, x0
	ldrh	w1, [x27], 2
	cmp	x24, x27
	bls	.L3025
	add	x27, x0, 3
	cmp	x24, x27
	bls	.L3855
	mov	x27, x0
	ldr	w1, [x27], 4
.L2950:
	lsl	x20, x1, x5
	add	w5, w5, w30
	cmp	w5, 31
	mov	x0, x27
	orr	x9, x9, x20
	bgt	.L2947
.L2948:
	cmp	x24, x27
	mov	w30, 32
	bls	.L2947
	add	x27, x27, 1
	cmp	x24, x27
	bhi	.L3856
	ldrb	w1, [x0]
	mov	w30, 8
	b	.L2950
.L3018:
	mov	x28, 0
	b	.L2941
.L3855:
	ldrb	w12, [x0, 2]
	mov	w30, 24
	orr	x1, x1, x12, lsl 16
	b	.L2950
.L3025:
	mov	w30, 16
	b	.L2950
.L3022:
	adrp	x24, .LC62
	add	x23, x24, :lo12:.LC62
	ldp	x25, x26, [sp, 64]
	.cfi_remember_state
	.cfi_restore 26
	.cfi_restore 25
	b	.L2862
	.p2align 2,,3
.L3838:
	.cfi_restore_state
	ldrb	w14, [x27, 2]
	mov	w25, 24
	mov	x27, x18
	orr	x1, x1, x14, lsl 16
	b	.L2957
.L3028:
	mov	x27, x17
	mov	w25, 16
	b	.L2957
	.cfi_endproc
.LFE42:
	.size	FLZ_decompress, .-FLZ_decompress
	.section	.rodata.cst16,"aM",@progbits,16
	.align	4
.LC8:
	.word	1
	.word	2
	.word	3
	.word	4
	.align	4
.LC9:
	.word	5
	.word	6
	.word	7
	.word	8
	.align	4
.LC10:
	.word	9
	.word	10
	.word	11
	.word	12
	.align	4
.LC11:
	.word	13
	.word	14
	.word	15
	.word	16
	.align	4
.LC12:
	.word	18
	.word	20
	.word	22
	.word	24
	.align	4
.LC13:
	.word	28
	.word	32
	.word	40
	.word	48
	.align	4
.LC14:
	.word	64
	.word	96
	.word	128
	.word	192
	.align	4
.LC15:
	.word	256
	.word	384
	.word	512
	.word	768
	.align	4
.LC16:
	.word	1024
	.word	1536
	.word	2048
	.word	3072
	.align	4
.LC17:
	.word	4096
	.word	6144
	.word	8192
	.word	12288
	.align	4
.LC18:
	.word	16384
	.word	24576
	.word	32768
	.word	49152
	.align	4
.LC19:
	.word	65536
	.word	98304
	.word	131072
	.word	262144
	.align	4
.LC20:
	.word	8
	.word	9
	.word	10
	.word	12
	.align	4
.LC21:
	.word	4
	.word	5
	.word	6
	.word	7
	.align	4
.LC22:
	.word	14
	.word	16
	.word	20
	.word	24
	.align	4
.LC23:
	.word	32
	.word	40
	.word	48
	.word	64
	.align	4
.LC24:
	.word	96
	.word	128
	.word	192
	.word	256
	.align	4
.LC25:
	.word	384
	.word	512
	.word	768
	.word	1024
	.align	4
.LC26:
	.word	6144
	.word	8192
	.word	12288
	.word	16384
	.align	4
.LC27:
	.word	1536
	.word	2048
	.word	3072
	.word	4096
	.align	4
.LC28:
	.word	39
	.word	38
	.word	37
	.word	36
	.align	4
.LC29:
	.word	31
	.word	30
	.word	29
	.word	28
	.align	4
.LC30:
	.word	23
	.word	22
	.word	21
	.word	20
	.align	4
.LC31:
	.word	17
	.word	18
	.word	19
	.word	20
	.align	4
.LC32:
	.word	15
	.word	14
	.word	13
	.word	12
	.align	4
.LC33:
	.word	25
	.word	26
	.word	27
	.word	28
	.align	4
.LC34:
	.word	49
	.word	48
	.word	47
	.word	46
	.align	4
.LC35:
	.word	0
	.word	1
	.word	2
	.word	3
	.align	4
.LC36:
	.word	45
	.word	44
	.word	43
	.word	42
	.align	4
.LC37:
	.word	41
	.word	40
	.word	39
	.word	38
	.align	4
.LC38:
	.word	8
	.word	9
	.word	10
	.word	11
	.align	4
.LC39:
	.word	37
	.word	36
	.word	35
	.word	34
	.align	4
.LC40:
	.word	12
	.word	13
	.word	14
	.word	15
	.align	4
.LC41:
	.word	33
	.word	32
	.word	31
	.word	30
	.align	4
.LC42:
	.word	16
	.word	17
	.word	18
	.word	19
	.align	4
.LC43:
	.word	29
	.word	28
	.word	27
	.word	26
	.align	4
.LC44:
	.word	20
	.word	21
	.word	22
	.word	23
	.align	4
.LC45:
	.word	25
	.word	24
	.word	23
	.word	22
	.align	4
.LC46:
	.word	24
	.word	25
	.word	26
	.word	27
	.align	4
.LC47:
	.word	21
	.word	20
	.word	19
	.word	18
	.align	4
.LC48:
	.word	28
	.word	29
	.word	30
	.word	31
	.align	4
.LC49:
	.word	17
	.word	16
	.word	15
	.word	14
	.align	4
.LC50:
	.word	32
	.word	33
	.word	34
	.word	35
	.align	4
.LC51:
	.word	13
	.word	12
	.word	11
	.word	10
	.align	4
.LC52:
	.word	36
	.word	37
	.word	38
	.word	39
	.align	4
.LC53:
	.word	9
	.word	8
	.word	7
	.word	6
	.align	4
.LC54:
	.word	40
	.word	41
	.word	42
	.word	43
	.align	4
.LC55:
	.word	5
	.word	4
	.word	3
	.word	2
	.align	4
.LC56:
	.word	44
	.word	45
	.word	46
	.word	47
	.section	.rodata
	.align	4
	.set	.LANCHOR2,. + 0
	.type	LL_BASE, %object
	.size	LL_BASE, 200
LL_BASE:
	.word	0
	.word	1
	.word	2
	.word	3
	.word	4
	.word	5
	.word	6
	.word	7
	.word	8
	.word	9
	.word	10
	.word	11
	.word	12
	.word	13
	.word	14
	.word	15
	.word	16
	.word	18
	.word	20
	.word	22
	.word	24
	.word	28
	.word	32
	.word	40
	.word	48
	.word	64
	.word	96
	.word	128
	.word	192
	.word	256
	.word	384
	.word	512
	.word	768
	.word	1024
	.word	1536
	.word	2048
	.word	3072
	.word	4096
	.word	6144
	.word	8192
	.word	12288
	.word	16384
	.word	24576
	.word	32768
	.word	49152
	.word	65536
	.word	98304
	.word	131072
	.word	262144
	.word	524288
	.zero	8
	.type	ML_BASE, %object
	.size	ML_BASE, 82
ML_BASE:
	.hword	0
	.hword	3
	.hword	4
	.hword	5
	.hword	6
	.hword	7
	.hword	8
	.hword	9
	.hword	10
	.hword	12
	.hword	14
	.hword	16
	.hword	20
	.hword	24
	.hword	32
	.hword	40
	.hword	48
	.hword	64
	.hword	96
	.hword	128
	.hword	192
	.hword	256
	.hword	384
	.hword	512
	.hword	768
	.hword	1024
	.hword	1536
	.hword	2048
	.hword	3072
	.hword	4096
	.hword	6144
	.hword	8192
	.hword	12288
	.hword	16384
	.hword	24576
	.hword	-32768
	.hword	-16384
	.hword	-1
	.hword	-1
	.hword	-1
	.hword	-1
	.bss
	.align	4
	.set	.LANCHOR1,. + 0
	.type	done.0, %object
	.size	done.0, 4
done.0:
	.zero	4
	.zero	12
	.type	LL_BITS, %object
	.size	LL_BITS, 49
LL_BITS:
	.zero	49
	.zero	15
	.type	ML_BITS, %object
	.size	ML_BITS, 40
ML_BITS:
	.zero	40
	.section	.data.rel.local,"aw"
	.align	3
	.set	.LANCHOR0,. + 0
	.type	g_error, %object
	.size	g_error, 8
g_error:
	.xword	.LC0
	.ident	"GCC: (Debian 14.2.0-19) 14.2.0"
	.section	.note.GNU-stack,"",@progbits
