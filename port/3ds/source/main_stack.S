#include <3ds/asminc.h>

BEGIN_ASM_FUNC initSystem
	ldr	r2, =saved_stack
	str	sp, [r2]
	str	lr, [r2,#4]

	bl	__libctru_init

	ldr	r2, =fake_heap_start
	ldr	r0, [r2]

	ldr	r3, =__stacksize__
	ldr	r3, [r3]
	add	sp, r0, r3
	add	sp, sp, #7
	bics	sp, sp, #7
	str	sp, [r2]

	ldr	r2, =portMainStackBottom
	str	r0, [r2]
	ldr	r2, =portMainStackTop
	str	sp, [r2]

	ldr	r3, =0xa5a5a5a5
1:
	cmp	r0, sp
	strlo	r3, [r0], #4
	blo	1b

	bl	__appInit
	bl	__libc_init_array

	ldr	r2, =saved_stack
	ldr	lr, [r2,#4]
	bx	lr
END_ASM_FUNC

BEGIN_ASM_FUNC __ctru_exit
	bl	__appExit

	ldr	r2, =saved_stack
	ldr	sp, [r2]
	b	__libctru_exit
END_ASM_FUNC

	.section .bss.saved_stack.42, "aw", %nobits
	.align 2
saved_stack:
	.space 8

	.section .bss.portMainStackBounds, "aw", %nobits
	.align 2
	.global portMainStackBottom
	.global portMainStackTop
	.type portMainStackBottom, %object
	.type portMainStackTop, %object
	.size portMainStackBottom, 4
	.size portMainStackTop, 4
portMainStackBottom:
	.space 4
portMainStackTop:
	.space 4
