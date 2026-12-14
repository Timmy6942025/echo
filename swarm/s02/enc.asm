0000000000000000 <fb_encode>:
       0:	stp	x29, x30, [sp, #-144]!
       4:	mov	x29, sp
       8:	stp	x19, x20, [sp, #16]
       c:	mov	x19, x1
      10:	stp	x2, x3, [sp, #128]
      14:	cbz	x1, 858 <fb_encode+0x858>
      18:	adrp	x5, 0 <fb_encode>
      1c:	stp	x21, x22, [sp, #32]
      20:	stp	x23, x24, [sp, #48]
      24:	mov	x24, x0
      28:	ldr	w0, [x5]
      2c:	stp	x25, x26, [sp, #64]
      30:	stp	x27, x28, [sp, #80]
      34:	cbz	w0, 7f4 <fb_encode+0x7f4>
      38:	mov	x2, #0x4000                	// #16384
      3c:	mov	w1, #0xff                  	// #255
      40:	adrp	x0, 0 <fb_encode>
      44:	add	x0, x0, #0x0
      48:	bl	0 <memset>
      4c:	mov	x0, x24
      50:	mov	w5, #0xffffffff            	// #-1
      54:	str	wzr, [sp, #112]
      58:	adrp	x8, 0 <fb_encode>
      5c:	mov	w2, #0x0                   	// #0
      60:	str	x0, [sp, #104]
      64:	add	x0, x0, x19
      68:	mov	x28, #0x0                   	// #0
      6c:	mov	w1, #0x0                   	// #0
      70:	mov	w24, w5
      74:	str	x0, [sp, #120]
      78:	add	x22, x8, #0x0
      7c:	mov	w27, #0x1                   	// #1
      80:	ldr	x0, [sp, #128]
      84:	add	x3, x0, #0x1
      88:	ldr	w4, [sp, #112]
      8c:	mov	w0, #0xeb2f                	// #60207
      90:	movk	w0, #0x27d4, lsl #16
      94:	ldr	x6, [sp, #104]
      98:	mul	w0, w4, w0
      9c:	orr	w10, w4, w1, lsl #16
      a0:	mov	w4, #0x79b1                	// #31153
      a4:	movk	w4, #0x9e37, lsl #16
      a8:	ldrb	w23, [x6]
      ac:	madd	w1, w1, w4, w0
      b0:	cmp	w10, w5
      b4:	lsr	w26, w1, #20
      b8:	lsr	w5, w1, #20
      bc:	add	x19, x22, x26, lsl #9
      c0:	b.eq	4f0 <fb_encode+0x4f0>  // b.none
      c4:	movi	v31.8h, #0x1
      c8:	add	x11, x26, #0x88, lsl #12
      cc:	mov	x1, x19
      d0:	add	x11, x11, #0x800
      d4:	add	x0, x19, #0x200
      d8:	str	w10, [x22, x11, lsl #2]
      dc:	nop
      e0:	str	q31, [x1], #16
      e4:	cmp	x1, x0
      e8:	b.ne	e0 <fb_encode+0xe0>  // b.any
      ec:	movi	v30.8h, #0x10
      f0:	add	x0, x26, #0x10, lsl #12
      f4:	add	x12, x26, #0x110, lsl #12
      f8:	lsl	x0, x0, #5
      fc:	mov	w14, #0x100                 	// #256
     100:	add	x15, x0, x22
     104:	add	x11, x26, #0x113, lsl #12
     108:	mov	w13, #0xffffffff            	// #-1
     10c:	add	x10, x26, #0x114, lsl #12
     110:	add	x1, x26, #0x115, lsl #12
     114:	lsr	w20, w23, #4
     118:	str	q30, [x22, x0]
     11c:	and	w0, w23, #0xf
     120:	str	q30, [x15, #16]
     124:	strh	w14, [x22, x12, lsl #1]
     128:	strh	w13, [x22, x11, lsl #1]
     12c:	strh	wzr, [x22, x10, lsl #1]
     130:	str	h31, [x22, x1, lsl #1]
     134:	str	w0, [sp, #100]
     138:	mov	w21, #0x0                   	// #0
     13c:	cbz	w20, 23c <fb_encode+0x23c>
     140:	sub	w1, w20, #0x1
     144:	add	x0, x26, #0x10, lsl #12
     148:	lsl	x0, x0, #5
     14c:	cmp	w1, #0x7
     150:	add	x1, x0, x22
     154:	b.ls	830 <fb_encode+0x830>  // b.plast
     158:	ldr	q31, [x22, x0]
     15c:	mov	w0, #0x8                   	// #8
     160:	addv	h31, v31.8h
     164:	fmov	w4, s31
     168:	mov	w11, w0
     16c:	ldrh	w11, [x1, x11, lsl #1]
     170:	add	w10, w0, #0x1
     174:	cmp	w10, w20
     178:	add	w21, w4, w11
     17c:	and	w21, w21, #0xffff
     180:	b.cs	23c <fb_encode+0x23c>  // b.hs, b.nlast
     184:	ubfiz	x10, x10, #1, #5
     188:	add	w11, w0, #0x2
     18c:	ldrh	w10, [x1, x10]
     190:	cmp	w11, w20
     194:	add	w10, w21, w10
     198:	and	w21, w10, #0xffff
     19c:	b.cs	23c <fb_encode+0x23c>  // b.hs, b.nlast
     1a0:	ldrh	w11, [x1, x11, lsl #1]
     1a4:	add	w10, w0, #0x3
     1a8:	cmp	w10, w20
     1ac:	add	w11, w21, w11
     1b0:	and	w21, w11, #0xffff
     1b4:	b.cs	23c <fb_encode+0x23c>  // b.hs, b.nlast
     1b8:	ubfiz	x11, x10, #1, #5
     1bc:	add	w10, w0, #0x4
     1c0:	ldrh	w11, [x1, x11]
     1c4:	cmp	w10, w20
     1c8:	add	w11, w21, w11
     1cc:	and	w21, w11, #0xffff
     1d0:	b.cs	23c <fb_encode+0x23c>  // b.hs, b.nlast
     1d4:	mov	w11, w10
     1d8:	add	w10, w0, #0x5
     1dc:	ldrh	w11, [x1, x11, lsl #1]
     1e0:	cmp	w10, w20
     1e4:	add	w11, w21, w11
     1e8:	and	w21, w11, #0xffff
     1ec:	b.cs	23c <fb_encode+0x23c>  // b.hs, b.nlast
     1f0:	ubfiz	x11, x10, #1, #5
     1f4:	add	w10, w0, #0x6
     1f8:	ldrh	w11, [x1, x11]
     1fc:	cmp	w10, w20
     200:	add	w11, w21, w11
     204:	and	w21, w11, #0xffff
     208:	b.cs	23c <fb_encode+0x23c>  // b.hs, b.nlast
     20c:	cmp	w0, #0x0
     210:	ldrh	w0, [x1, x10, lsl #1]
     214:	mov	w4, #0x7                   	// #7
     218:	mov	w10, #0xf                   	// #15
     21c:	csel	w10, w4, w10, eq	// eq = none
     220:	cmp	w10, w20
     224:	add	w0, w21, w0
     228:	and	w21, w0, #0xffff
     22c:	b.cs	23c <fb_encode+0x23c>  // b.hs, b.nlast
     230:	ldrh	w0, [x1, #14]
     234:	add	w0, w21, w0
     238:	and	w21, w0, #0xffff
     23c:	lsl	w0, w20, #4
     240:	str	w0, [sp, #116]
     244:	ldr	w0, [sp, #100]
     248:	cbz	w0, 364 <fb_encode+0x364>
     24c:	sub	w0, w0, #0x1
     250:	cmp	w0, #0x7
     254:	b.ls	828 <fb_encode+0x828>  // b.plast
     258:	mov	w0, w20
     25c:	add	x0, x0, w5, uxtw #4
     260:	lsl	x0, x0, #5
     264:	mov	w1, #0x8                   	// #8
     268:	ldr	q31, [x22, x0]
     26c:	addv	h31, v31.8h
     270:	fmov	w0, s31
     274:	add	w0, w21, w0
     278:	and	w21, w0, #0xffff
     27c:	ldr	w4, [sp, #116]
     280:	add	w5, w1, #0x1
     284:	ldr	w6, [sp, #100]
     288:	add	w0, w1, w4
     28c:	ldrh	w0, [x19, x0, lsl #1]
     290:	cmp	w5, w6
     294:	add	w0, w21, w0
     298:	and	w21, w0, #0xffff
     29c:	b.cs	364 <fb_encode+0x364>  // b.hs, b.nlast
     2a0:	add	w5, w5, w4
     2a4:	add	w0, w1, #0x2
     2a8:	ldrh	w5, [x19, x5, lsl #1]
     2ac:	cmp	w0, w6
     2b0:	add	w5, w21, w5
     2b4:	and	w21, w5, #0xffff
     2b8:	b.cs	364 <fb_encode+0x364>  // b.hs, b.nlast
     2bc:	add	w0, w0, w4
     2c0:	add	w5, w1, #0x3
     2c4:	ldrh	w0, [x19, x0, lsl #1]
     2c8:	cmp	w5, w6
     2cc:	add	w0, w21, w0
     2d0:	and	w21, w0, #0xffff
     2d4:	b.cs	364 <fb_encode+0x364>  // b.hs, b.nlast
     2d8:	add	w5, w5, w4
     2dc:	add	w0, w1, #0x4
     2e0:	ldrh	w5, [x19, x5, lsl #1]
     2e4:	cmp	w0, w6
     2e8:	add	w5, w21, w5
     2ec:	and	w21, w5, #0xffff
     2f0:	b.cs	364 <fb_encode+0x364>  // b.hs, b.nlast
     2f4:	add	w0, w0, w4
     2f8:	add	w5, w1, #0x5
     2fc:	ldrh	w0, [x19, x0, lsl #1]
     300:	cmp	w6, w5
     304:	add	w0, w21, w0
     308:	and	w21, w0, #0xffff
     30c:	b.ls	364 <fb_encode+0x364>  // b.plast
     310:	add	w5, w5, w4
     314:	add	w0, w1, #0x6
     318:	ldrh	w5, [x19, x5, lsl #1]
     31c:	cmp	w0, w6
     320:	add	w5, w21, w5
     324:	and	w21, w5, #0xffff
     328:	b.cs	364 <fb_encode+0x364>  // b.hs, b.nlast
     32c:	add	w0, w0, w4
     330:	cmp	w1, #0x0
     334:	ldrh	w0, [x19, x0, lsl #1]
     338:	mov	w1, #0xf                   	// #15
     33c:	mov	w5, #0x7                   	// #7
     340:	csel	w1, w5, w1, eq	// eq = none
     344:	cmp	w1, w6
     348:	add	w0, w21, w0
     34c:	and	w21, w0, #0xffff
     350:	b.cs	364 <fb_encode+0x364>  // b.hs, b.nlast
     354:	add	w0, w4, w5
     358:	ldrh	w0, [x19, x0, lsl #1]
     35c:	add	w0, w21, w0
     360:	and	w21, w0, #0xffff
     364:	ldr	w0, [sp, #100]
     368:	ldr	w1, [sp, #116]
     36c:	add	w0, w0, w1
     370:	ldrh	w5, [x19, x0, lsl #1]
     374:	add	x1, x26, #0x110, lsl #12
     378:	adrp	x0, 0 <fb_encode>
     37c:	add	x0, x0, #0x0
     380:	ldrh	w10, [x22, x1, lsl #1]
     384:	mov	w1, #0xffffff              	// #16777215
     388:	ldr	w0, [x0, x10, lsl #2]
     38c:	umull	x0, w0, w24
     390:	lsr	x0, x0, #32
     394:	mul	w24, w5, w0
     398:	umaddl	x28, w21, w0, x28
     39c:	cmp	w24, w1
     3a0:	b.hi	430 <fb_encode+0x430>  // b.pmore
     3a4:	lsr	x0, x28, #32
     3a8:	mov	w25, w28
     3ac:	cbz	x0, 404 <fb_encode+0x404>
     3b0:	add	w2, w2, w0, uxtb
     3b4:	strb	w2, [x3], #1
     3b8:	and	w0, w0, #0xff
     3bc:	cbz	w27, 3e0 <fb_encode+0x3e0>
     3c0:	sub	w0, w0, #0x1
     3c4:	mov	w2, w27
     3c8:	and	w1, w0, #0xff
     3cc:	mov	x0, x3
     3d0:	bl	0 <memset>
     3d4:	sub	w4, w27, #0x1
     3d8:	add	x3, x0, x4
     3dc:	add	x3, x3, #0x1
     3e0:	mov	w0, #0xffffff              	// #16777215
     3e4:	lsl	w24, w24, #8
     3e8:	cmp	w24, w0
     3ec:	lsr	w2, w28, #24
     3f0:	mov	w27, #0x0                   	// #0
     3f4:	lsl	w0, w25, #8
     3f8:	lsl	w28, w25, #8
     3fc:	b.hi	430 <fb_encode+0x430>  // b.pmore
     400:	mov	w25, w0
     404:	mov	w1, #0xfeffffff            	// #-16777217
     408:	mov	x0, #0x0                   	// #0
     40c:	cmp	w25, w1
     410:	b.ls	3b0 <fb_encode+0x3b0>  // b.plast
     414:	mov	w0, #0xffffff              	// #16777215
     418:	lsl	w24, w24, #8
     41c:	cmp	w24, w0
     420:	add	w27, w27, #0x1
     424:	lsl	w0, w25, #8
     428:	lsl	w28, w25, #8
     42c:	b.ls	400 <fb_encode+0x400>  // b.plast
     430:	ldr	w0, [sp, #116]
     434:	add	x11, x26, #0x110, lsl #12
     438:	mov	w12, #0x1fff                	// #8191
     43c:	ldr	w1, [sp, #100]
     440:	add	w1, w0, w1
     444:	sxtw	x0, w20
     448:	lsl	x1, x1, #1
     44c:	add	x0, x0, x26, lsl #4
     450:	ldrh	w5, [x19, x1]
     454:	add	x0, x0, #0x100, lsl #12
     458:	add	w5, w5, #0x1
     45c:	strh	w5, [x19, x1]
     460:	ldrh	w5, [x22, x11, lsl #1]
     464:	ldrh	w10, [x22, x0, lsl #1]
     468:	add	w5, w5, #0x1
     46c:	and	w5, w5, #0xffff
     470:	add	w10, w10, #0x1
     474:	cmp	w5, w12
     478:	strh	w5, [x22, x11, lsl #1]
     47c:	strh	w10, [x22, x0, lsl #1]
     480:	b.hi	528 <fb_encode+0x528>  // b.pmore
     484:	add	x0, x26, #0x114, lsl #12
     488:	add	x5, x26, #0x113, lsl #12
     48c:	add	x9, x26, #0x115, lsl #12
     490:	strh	w23, [x22, x5, lsl #1]
     494:	strh	w21, [x22, x0, lsl #1]
     498:	ldrh	w0, [x19, x1]
     49c:	ldr	x1, [sp, #120]
     4a0:	strh	w0, [x22, x9, lsl #1]
     4a4:	ldr	x0, [sp, #104]
     4a8:	add	x0, x0, #0x1
     4ac:	cmp	x1, x0
     4b0:	str	x0, [sp, #104]
     4b4:	b.eq	744 <fb_encode+0x744>  // b.none
     4b8:	ldr	w4, [sp, #112]
     4bc:	mov	w0, #0xeb2f                	// #60207
     4c0:	movk	w0, #0x27d4, lsl #16
     4c4:	mov	w5, #0x79b1                	// #31153
     4c8:	movk	w5, #0x9e37, lsl #16
     4cc:	str	w23, [sp, #112]
     4d0:	mul	w0, w23, w0
     4d4:	madd	w0, w4, w5, w0
     4d8:	mov	w1, w4
     4dc:	lsr	w0, w0, #20
     4e0:	add	x0, x0, #0x88, lsl #12
     4e4:	add	x0, x0, #0x800
     4e8:	ldr	w5, [x22, x0, lsl #2]
     4ec:	b	88 <fb_encode+0x88>
     4f0:	add	x0, x26, #0x113, lsl #12
     4f4:	and	w1, w23, #0xf
     4f8:	ldrh	w0, [x22, x0, lsl #1]
     4fc:	lsr	w20, w23, #4
     500:	str	w1, [sp, #100]
     504:	cmp	w0, w23
     508:	b.ne	138 <fb_encode+0x138>  // b.any
     50c:	add	x1, x26, #0x114, lsl #12
     510:	add	x0, x26, #0x115, lsl #12
     514:	ldrh	w21, [x22, x1, lsl #1]
     518:	lsl	w1, w20, #4
     51c:	ldrh	w5, [x22, x0, lsl #1]
     520:	str	w1, [sp, #116]
     524:	b	374 <fb_encode+0x374>
     528:	movi	v31.8h, #0x1
     52c:	add	x0, x19, #0x200
     530:	mov	x1, x19
     534:	nop
     538:	ldr	q30, [x1]
     53c:	uhadd	v30.8h, v30.8h, v31.8h
     540:	str	q30, [x1], #16
     544:	cmp	x0, x1
     548:	b.ne	538 <fb_encode+0x538>  // b.any
     54c:	add	x1, x26, #0x10, lsl #12
     550:	movi	v29.4s, #0x0
     554:	mov	x0, #0x0                   	// #0
     558:	add	x1, x22, x1, lsl #5
     55c:	ldp	q30, q27, [x19]
     560:	ldp	q26, q25, [x19, #32]
     564:	ldp	q24, q23, [x19, #64]
     568:	ldp	q22, q31, [x19, #96]
     56c:	ldp	q20, q19, [x19, #128]
     570:	uzp1	v4.8h, v30.8h, v27.8h
     574:	ldp	q18, q17, [x19, #160]
     578:	uzp2	v27.8h, v30.8h, v27.8h
     57c:	ldp	q16, q7, [x19, #192]
     580:	uzp1	v2.8h, v24.8h, v23.8h
     584:	ldp	q0, q5, [x19, #224]
     588:	add	x19, x19, #0x100
     58c:	uzp1	v3.8h, v26.8h, v25.8h
     590:	uzp2	v23.8h, v24.8h, v23.8h
     594:	uzp1	v28.8h, v20.8h, v19.8h
     598:	uzp1	v1.8h, v22.8h, v31.8h
     59c:	uzp2	v19.8h, v20.8h, v19.8h
     5a0:	uzp1	v30.8h, v18.8h, v17.8h
     5a4:	uzp1	v24.8h, v16.8h, v7.8h
     5a8:	uzp2	v25.8h, v26.8h, v25.8h
     5ac:	uzp2	v7.8h, v16.8h, v7.8h
     5b0:	uzp2	v31.8h, v22.8h, v31.8h
     5b4:	uzp2	v17.8h, v18.8h, v17.8h
     5b8:	uzp1	v22.8h, v0.8h, v5.8h
     5bc:	uzp2	v5.8h, v0.8h, v5.8h
     5c0:	uzp1	v20.8h, v4.8h, v3.8h
     5c4:	uzp1	v16.8h, v28.8h, v30.8h
     5c8:	uzp1	v0.8h, v27.8h, v25.8h
     5cc:	uzp2	v3.8h, v4.8h, v3.8h
     5d0:	uzp1	v18.8h, v2.8h, v1.8h
     5d4:	uzp2	v30.8h, v28.8h, v30.8h
     5d8:	uzp2	v25.8h, v27.8h, v25.8h
     5dc:	uzp1	v6.8h, v24.8h, v22.8h
     5e0:	uzp1	v27.8h, v23.8h, v31.8h
     5e4:	uzp2	v1.8h, v2.8h, v1.8h
     5e8:	uzp2	v22.8h, v24.8h, v22.8h
     5ec:	uzp1	v2.8h, v19.8h, v17.8h
     5f0:	uzp2	v31.8h, v23.8h, v31.8h
     5f4:	uzp2	v17.8h, v19.8h, v17.8h
     5f8:	uzp1	v23.8h, v7.8h, v5.8h
     5fc:	uzp2	v5.8h, v7.8h, v5.8h
     600:	uzp1	v28.8h, v20.8h, v18.8h
     604:	uzp1	v24.8h, v0.8h, v27.8h
     608:	uzp1	v19.8h, v16.8h, v6.8h
     60c:	uzp1	v7.8h, v2.8h, v23.8h
     610:	uzp2	v18.8h, v20.8h, v18.8h
     614:	uzp2	v6.8h, v16.8h, v6.8h
     618:	uzp1	v20.8h, v3.8h, v1.8h
     61c:	uzp1	v16.8h, v25.8h, v31.8h
     620:	uzp2	v1.8h, v3.8h, v1.8h
     624:	uzp1	v26.8h, v17.8h, v5.8h
     628:	uzp1	v3.8h, v30.8h, v22.8h
     62c:	uzp1	v4.8h, v28.8h, v19.8h
     630:	uzp2	v27.8h, v0.8h, v27.8h
     634:	uzp2	v22.8h, v30.8h, v22.8h
     638:	uzp1	v0.8h, v20.8h, v3.8h
     63c:	uzp1	v30.8h, v24.8h, v7.8h
     640:	uzp2	v5.8h, v17.8h, v5.8h
     644:	uzp1	v17.8h, v16.8h, v26.8h
     648:	uzp2	v31.8h, v25.8h, v31.8h
     64c:	uaddl	v21.4s, v0.4h, v30.4h
     650:	uaddl2	v0.4s, v0.8h, v30.8h
     654:	uzp2	v19.8h, v28.8h, v19.8h
     658:	uaddl	v25.4s, v17.4h, v4.4h
     65c:	uaddl2	v17.4s, v17.8h, v4.8h
     660:	uzp2	v23.8h, v2.8h, v23.8h
     664:	uzp1	v28.8h, v18.8h, v6.8h
     668:	uzp2	v7.8h, v24.8h, v7.8h
     66c:	add	v25.4s, v25.4s, v21.4s
     670:	add	v17.4s, v17.4s, v0.4s
     674:	uzp1	v24.8h, v27.8h, v23.8h
     678:	uzp2	v3.8h, v20.8h, v3.8h
     67c:	uzp1	v20.8h, v1.8h, v22.8h
     680:	uaddw	v25.4s, v25.4s, v28.4h
     684:	uaddw2	v17.4s, v17.4s, v28.8h
     688:	uzp2	v26.8h, v16.8h, v26.8h
     68c:	uzp1	v16.8h, v31.8h, v5.8h
     690:	uzp2	v6.8h, v18.8h, v6.8h
     694:	uaddw	v25.4s, v25.4s, v24.4h
     698:	uaddw2	v17.4s, v17.4s, v24.8h
     69c:	uzp2	v23.8h, v27.8h, v23.8h
     6a0:	uzp2	v22.8h, v1.8h, v22.8h
     6a4:	uzp2	v5.8h, v31.8h, v5.8h
     6a8:	uaddw	v25.4s, v25.4s, v20.4h
     6ac:	uaddw2	v17.4s, v17.4s, v20.8h
     6b0:	uaddw	v25.4s, v25.4s, v16.4h
     6b4:	uaddw2	v17.4s, v17.4s, v16.8h
     6b8:	uaddw	v25.4s, v25.4s, v19.4h
     6bc:	uaddw2	v17.4s, v17.4s, v19.8h
     6c0:	uaddw	v25.4s, v25.4s, v7.4h
     6c4:	uaddw2	v17.4s, v17.4s, v7.8h
     6c8:	uaddw	v25.4s, v25.4s, v3.4h
     6cc:	uaddw2	v17.4s, v17.4s, v3.8h
     6d0:	uaddw	v25.4s, v25.4s, v26.4h
     6d4:	uaddw2	v17.4s, v17.4s, v26.8h
     6d8:	uaddw	v25.4s, v25.4s, v6.4h
     6dc:	uaddw2	v17.4s, v17.4s, v6.8h
     6e0:	uaddw	v25.4s, v25.4s, v23.4h
     6e4:	uaddw2	v17.4s, v17.4s, v23.8h
     6e8:	uaddw	v25.4s, v25.4s, v22.4h
     6ec:	uaddw2	v17.4s, v17.4s, v22.8h
     6f0:	uaddw	v25.4s, v25.4s, v5.4h
     6f4:	uaddw2	v17.4s, v17.4s, v5.8h
     6f8:	uzp1	v2.8h, v25.8h, v17.8h
     6fc:	add	v17.4s, v17.4s, v25.4s
     700:	str	q2, [x1, x0]
     704:	add	x0, x0, #0x10
     708:	cmp	x0, #0x20
     70c:	add	v29.4s, v29.4s, v17.4s
     710:	b.ne	55c <fb_encode+0x55c>  // b.any
     714:	addv	s29, v29.4s
     718:	add	x0, x26, #0x110, lsl #12
     71c:	mov	w1, #0xffffffff            	// #-1
     720:	add	x9, x26, #0x113, lsl #12
     724:	strh	w1, [x22, x9, lsl #1]
     728:	str	h29, [x22, x0, lsl #1]
     72c:	ldr	x0, [sp, #104]
     730:	ldr	x1, [sp, #120]
     734:	add	x0, x0, #0x1
     738:	cmp	x1, x0
     73c:	str	x0, [sp, #104]
     740:	b.ne	4b8 <fb_encode+0x4b8>  // b.any
     744:	lsr	x0, x28, #32
     748:	mov	w20, w28
     74c:	mov	w19, #0x5                   	// #5
     750:	cbz	x0, 83c <fb_encode+0x83c>
     754:	add	w2, w2, w0, uxtb
     758:	strb	w2, [x3], #1
     75c:	and	w0, w0, #0xff
     760:	cbz	w27, 784 <fb_encode+0x784>
     764:	sub	w1, w0, #0x1
     768:	mov	w2, w27
     76c:	mov	x0, x3
     770:	and	w1, w1, #0xff
     774:	bl	0 <memset>
     778:	sub	w4, w27, #0x1
     77c:	add	x3, x0, x4
     780:	add	x3, x3, #0x1
     784:	subs	w19, w19, #0x1
     788:	lsr	w2, w28, #24
     78c:	mov	w27, #0x0                   	// #0
     790:	lsl	w28, w20, #8
     794:	b.eq	7bc <fb_encode+0x7bc>  // b.none
     798:	mov	w1, #0xfeffffff            	// #-16777217
     79c:	mov	w20, w28
     7a0:	cmp	x28, x1
     7a4:	mov	x0, #0x0                   	// #0
     7a8:	b.ls	754 <fb_encode+0x754>  // b.plast
     7ac:	subs	w19, w19, #0x1
     7b0:	add	w27, w27, #0x1
     7b4:	lsl	w28, w20, #8
     7b8:	b.ne	798 <fb_encode+0x798>  // b.any
     7bc:	ldr	x2, [sp, #128]
     7c0:	mov	w1, #0x2c                  	// #44
     7c4:	mov	w0, #0x0                   	// #0
     7c8:	strb	w1, [x2]
     7cc:	sub	x19, x3, x2
     7d0:	ldp	x21, x22, [sp, #32]
     7d4:	ldp	x23, x24, [sp, #48]
     7d8:	ldp	x25, x26, [sp, #64]
     7dc:	ldp	x27, x28, [sp, #80]
     7e0:	ldr	x1, [sp, #136]
     7e4:	str	x19, [x1]
     7e8:	ldp	x19, x20, [sp, #16]
     7ec:	ldp	x29, x30, [sp], #144
     7f0:	ret
     7f4:	adrp	x1, 0 <fb_encode>
     7f8:	add	x4, x1, #0x0
     7fc:	mov	x0, #0x1                   	// #1
     800:	mov	x3, #0x100000000           	// #4294967296
     804:	mov	x2, #0x2001                	// #8193
     808:	udiv	x1, x3, x0
     80c:	str	w1, [x4, x0, lsl #2]
     810:	add	x0, x0, #0x1
     814:	cmp	x0, x2
     818:	b.ne	808 <fb_encode+0x808>  // b.any
     81c:	mov	w0, #0x1                   	// #1
     820:	str	w0, [x5]
     824:	b	38 <fb_encode+0x38>
     828:	mov	w1, #0x0                   	// #0
     82c:	b	27c <fb_encode+0x27c>
     830:	movi	v31.2d, #0x0
     834:	mov	w0, #0x0                   	// #0
     838:	b	164 <fb_encode+0x164>
     83c:	mov	w1, #0xfeffffff            	// #-16777217
     840:	cmp	w28, w1
     844:	b.ls	754 <fb_encode+0x754>  // b.plast
     848:	add	w27, w27, #0x1
     84c:	lsl	w28, w28, #8
     850:	mov	w19, #0x4                   	// #4
     854:	b	798 <fb_encode+0x798>
     858:	mov	w0, #0xffffffff            	// #-1
     85c:	b	7e0 <fb_encode+0x7e0>

