	.syntax unified
	.arm
	.text
	.global _start
	.type _start, %function
	.extern entry
	.extern _exit
_start:
	ldr r0, [sp]
	add r1, sp, #4
	bl entry
	bl _exit
1:
	b 1b
	.size _start, .-_start
