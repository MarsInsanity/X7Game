/*
 * A self-contained PS1 CPU test for checking dynarecs against the
 * interpreter: every result goes into RAM from 0x801E0000 on, and a run
 * with each CPU core is compared (tools/lrbench/cpucheck.py). It needs no
 * BIOS beyond FlushCache and the critical-section syscalls.
 *
 *   RES[0] = 'DONE' when finished, RES[1] = number of results,
 *   RES[2 + i] = result i. Each section starts with a marker 0x5EC70000|n.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef unsigned char u8;

#define RES ((volatile u32 *)0x801E0000)
static u32 n_res;

static void put(u32 v)
{
	RES[2 + n_res++] = v;
}

static void section(u32 n)
{
	put(0x5EC70000 | n);
}

static volatile u32 V[16] = {
	0, 1, 2, 0xffffffff, 0x7fffffff, 0x80000000, 0x80000001, 0x12345678,
	0xdeadbeef, 0x0000ffff, 0xffff0000, 0x00008000, 0xffff8000, 31, 32, 0x55aa33cc,
};

/* ----------------------------------------------------------------- ALU */

#define OP3(name, insn) \
	static u32 name(u32 a, u32 b) { u32 r; \
	__asm__ volatile (insn " %0, %1, %2" : "=r"(r) : "r"(a), "r"(b)); return r; }
OP3(op_addu, "addu")
OP3(op_subu, "subu")
OP3(op_and, "and")
OP3(op_or, "or")
OP3(op_xor, "xor")
OP3(op_nor, "nor")
OP3(op_slt, "slt")
OP3(op_sltu, "sltu")

static u32 op_sllv(u32 a, u32 b) { u32 r; __asm__ volatile ("sllv %0, %1, %2" : "=r"(r) : "r"(a), "r"(b)); return r; }
static u32 op_srlv(u32 a, u32 b) { u32 r; __asm__ volatile ("srlv %0, %1, %2" : "=r"(r) : "r"(a), "r"(b)); return r; }
static u32 op_srav(u32 a, u32 b) { u32 r; __asm__ volatile ("srav %0, %1, %2" : "=r"(r) : "r"(a), "r"(b)); return r; }

static void test_alu(void)
{
	static u32 (*const ops[])(u32, u32) = {
		op_addu, op_subu, op_and, op_or, op_xor, op_nor, op_slt, op_sltu,
		op_sllv, op_srlv, op_srav,
	};
	u32 i, j, k, h;

	section(1);
	for (k = 0; k < sizeof(ops) / sizeof(ops[0]); k++) {
		h = 0;
		for (i = 0; i < 16; i++)
			for (j = 0; j < 16; j++) {
				u32 r = ops[k](V[i], V[j]);

				put(r);
				h = h * 31 + r;
			}
		put(h);
	}
	/* immediates: sign extension, zero extension, shift amounts */
	section(2);
	for (i = 0; i < 16; i++) {
		u32 a = V[i], r;

		__asm__ volatile ("addiu %0, %1, -1" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("addiu %0, %1, 0x7fff" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("addiu %0, %1, -0x8000" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("slti %0, %1, -1" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("slti %0, %1, 0x7fff" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("sltiu %0, %1, -1" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("sltiu %0, %1, 0x8000" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("andi %0, %1, 0x8001" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("ori %0, %1, 0x8001" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("xori %0, %1, 0xffff" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("sll %0, %1, 0" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("sll %0, %1, 31" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("srl %0, %1, 1" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("srl %0, %1, 31" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("sra %0, %1, 1" : "=r"(r) : "r"(a)); put(r);
		__asm__ volatile ("sra %0, %1, 31" : "=r"(r) : "r"(a)); put(r);
	}
	/* writes to $zero are lost */
	{
		u32 r;

		__asm__ volatile (".set noreorder\n\taddiu $0, $0, 5\n\tmove %0, $0\n\t.set reorder" : "=r"(r));
		put(r);
	}
}

/* ------------------------------------------------------- multiply/divide */

static void test_muldiv(void)
{
	u32 i, j, hi, lo;

	section(3);
	for (i = 0; i < 16; i++)
		for (j = 0; j < 16; j++) {
			u32 a = V[i], b = V[j];

			__asm__ volatile ("mult %2, %3\n\tmflo %0\n\tmfhi %1\n\tnop\n\tnop"
					  : "=r"(lo), "=r"(hi) : "r"(a), "r"(b));
			put(lo); put(hi);
			__asm__ volatile ("multu %2, %3\n\tmflo %0\n\tmfhi %1\n\tnop\n\tnop"
					  : "=r"(lo), "=r"(hi) : "r"(a), "r"(b));
			put(lo); put(hi);
			/* divisor 0 and 0x80000000 / -1 included: the PS1's results */
			__asm__ volatile ("div $zero, %2, %3\n\tmflo %0\n\tmfhi %1\n\tnop\n\tnop"
					  : "=r"(lo), "=r"(hi) : "r"(a), "r"(b));
			put(lo); put(hi);
			__asm__ volatile ("divu $zero, %2, %3\n\tmflo %0\n\tmfhi %1\n\tnop\n\tnop"
					  : "=r"(lo), "=r"(hi) : "r"(a), "r"(b));
			put(lo); put(hi);
		}
	/* mthi/mtlo */
	__asm__ volatile ("mthi %2\n\tmtlo %3\n\tmflo %0\n\tmfhi %1\n\tnop\n\tnop"
			  : "=r"(lo), "=r"(hi) : "r"(V[7]), "r"(V[8]));
	put(lo); put(hi);
}

/* --------------------------------------------------------------- memory */

static u8 buf[64] __attribute__((aligned(8)));

static void fill(void)
{
	u32 i;

	for (i = 0; i < sizeof(buf); i++)
		buf[i] = (u8)(0x81 + i * 7);
}

static void test_memory(void)
{
	volatile u8 *b = buf;
	u32 i, r;

	section(4);
	fill();
	for (i = 0; i < 8; i++) {
		put(((volatile signed char *)b)[i]);
		put(b[i]);
	}
	for (i = 0; i < 8; i += 2) {
		put(*(volatile short *)(b + i));
		put(*(volatile u16 *)(b + i));
	}
	for (i = 0; i < 16; i += 4)
		put(*(volatile u32 *)(b + i));
	/* unaligned loads: lwl/lwr into a known register */
	for (i = 0; i < 8; i++) {
		r = 0x11223344;
		__asm__ volatile ("lwl %0, 3(%1)" : "+r"(r) : "r"(b + i) : "memory");
		put(r);
		r = 0x11223344;
		__asm__ volatile ("lwr %0, 0(%1)" : "+r"(r) : "r"(b + i) : "memory");
		put(r);
		r = 0x11223344;
		__asm__ volatile ("lwl %0, 3(%1)\n\tlwr %0, 0(%1)" : "+r"(r) : "r"(b + i) : "memory");
		put(r);
	}
	/* stores */
	section(5);
	for (i = 0; i < 8; i++) {
		fill();
		__asm__ volatile ("swl %0, 3(%1)" : : "r"(V[7]), "r"(b + i) : "memory");
		put(*(volatile u32 *)(b + (i & ~3)));
		put(*(volatile u32 *)(b + (i & ~3) + 4));
		fill();
		__asm__ volatile ("swr %0, 0(%1)" : : "r"(V[8]), "r"(b + i) : "memory");
		put(*(volatile u32 *)(b + (i & ~3)));
		put(*(volatile u32 *)(b + (i & ~3) + 4));
	}
	fill();
	for (i = 0; i < 8; i++)
		b[i] = (u8)V[8 + i];
	for (i = 8; i < 16; i += 2)
		*(volatile u16 *)(b + i) = (u16)V[i];
	put(*(volatile u32 *)(b + 0)); put(*(volatile u32 *)(b + 4));
	put(*(volatile u32 *)(b + 8)); put(*(volatile u32 *)(b + 12));

	/* RAM mirrors and segments: write through KSEG0, read everywhere */
	section(6);
	*(volatile u32 *)0x80180000 = 0xc0ffee11;
	*(volatile u32 *)0x80180004 = 0;
	put(*(volatile u32 *)0x00180000);
	put(*(volatile u32 *)0xa0180000);
	put(*(volatile u32 *)0x80380000);	/* the 2 MB mirrors */
	put(*(volatile u32 *)0x80580000);
	put(*(volatile u32 *)0x00780000);
	*(volatile u32 *)0xa0180004 = 0x5a5a1234;	/* KSEG1 write */
	put(*(volatile u32 *)0x80180004);
	*(volatile u32 *)0x00380008 = 0x77665544;	/* mirror write */
	put(*(volatile u32 *)0x80180008);

	/* scratchpad */
	section(7);
	for (i = 0; i < 256; i++)
		((volatile u32 *)0x1f800000)[i] = V[i & 15] ^ (i * 0x01010101);
	r = 0;
	for (i = 0; i < 256; i++)
		r = r * 33 + ((volatile u32 *)0x9f800000)[i];
	put(r);
	((volatile u8 *)0x1f800003)[0] = 0xab;
	((volatile u16 *)0x1f800006)[0] = 0xcdef;
	put(((volatile u32 *)0x1f800000)[0]);
	put(((volatile u32 *)0x1f800004)[0]);
}

/* ------------------------------------------------------------- branches */

static u32 fib(u32 n)
{
	return n < 2 ? n : fib(n - 1) + fib(n - 2);
}

static u32 f_a(u32 x) { return x * 3 + 1; }
static u32 f_b(u32 x) { return x >> 1; }
static u32 f_c(u32 x) { return x ^ 0x5555; }
static u32 (*volatile fptr[3])(u32) = { f_a, f_b, f_c };

static u32 sw(u32 x)
{
	switch (x & 7) {	/* a jump table: jr */
	case 0: return x + 11;
	case 1: return x * 5;
	case 2: return x - 99;
	case 3: return x ^ 0xff;
	case 4: return x << 3;
	case 5: return x >> 2;
	case 6: return ~x;
	default: return x | 0x100;
	}
}

static void test_branches(void)
{
	u32 i, x, steps, r, la;

	section(8);
	put(fib(18));
	for (i = 1; i < 40; i++) {
		x = i * 7919;
		steps = 0;
		while (x != 1 && steps < 500) {
			x = (x & 1) ? fptr[0](x) : fptr[1](x);
			steps++;
		}
		put(steps);
	}
	r = 0;
	for (i = 0; i < 200; i++)
		r = sw(r + i) + fptr[2](i);
	put(r);
	/* signed compares against zero, both ways */
	for (i = 0; i < 16; i++) {
		s32 v = (s32)V[i];

		put((v < 0) | (v <= 0) << 1 | (v > 0) << 2 | (v >= 0) << 3);
	}
	/* bltzal/bgezal write $ra whether taken or not */
	for (i = 0; i < 16; i++) {
		__asm__ volatile (".set noreorder\n\t"
				  "move $t8, $ra\n\t"
				  "bltzal %2, 1f\n\t"
				  "nop\n"
				  "1:\tla %1, 1b\n\t"
				  "move %0, $ra\n\t"
				  "move $ra, $t8\n\t"
				  ".set reorder"
				  : "=r"(r), "=r"(la) : "r"(V[i]) : "$t8");
		put(r - la);
		__asm__ volatile (".set noreorder\n\t"
				  "move $t8, $ra\n\t"
				  "bgezal %2, 1f\n\t"
				  "nop\n"
				  "1:\tla %1, 1b\n\t"
				  "move %0, $ra\n\t"
				  "move $ra, $t8\n\t"
				  ".set reorder"
				  : "=r"(r), "=r"(la) : "r"(V[i]) : "$t8");
		put(r - la);
	}
	/* a branch in the delay slot of a jump is undefined: not tested;
	 * the delay slot of a taken branch runs */
	__asm__ volatile (".set noreorder\n\t"
			  "li %0, 0\n\t"
			  "b 1f\n\t"
			  "addiu %0, %0, 1\n\t"
			  "addiu %0, %0, 2\n"
			  "1:\t.set reorder" : "=&r"(r));
	put(r);
}

/* ------------------------------------------------------------------ GTE */

#define GTE_CMD(w) __asm__ volatile (".word " #w "\n\tnop\n\tnop")

static void gte_dump(void)
{
	u32 v;

#define MF(n) __asm__ volatile ("mfc2 %0, $" #n "\n\tnop" : "=r"(v)); put(v);
	MF(0) MF(1) MF(2) MF(3) MF(4) MF(5) MF(6) MF(7)
	MF(8) MF(9) MF(10) MF(11) MF(12) MF(13) MF(14) MF(15)
	MF(16) MF(17) MF(18) MF(19) MF(20) MF(21) MF(22) MF(23)
	MF(24) MF(25) MF(26) MF(27) MF(28) MF(29) MF(30) MF(31)
#undef MF
	__asm__ volatile ("cfc2 %0, $31\n\tnop" : "=r"(v));
	put(v);
}

static void test_gte(void)
{
	u32 sr;
	static u32 vec[4] __attribute__((aligned(4))) = { 0x00400020, 0x00000100, 0x0123ffc0, 0 };

	section(9);
	__asm__ volatile ("mfc0 %0, $12\n\tnop" : "=r"(sr));
	sr |= 0x40000000;	/* CU2 */
	__asm__ volatile ("mtc0 %0, $12\n\tnop\n\tnop" : : "r"(sr));

	/* rotation 1.0 diagonal with a twist, translation, screen offsets */
#define CT(n, v) __asm__ volatile ("ctc2 %0, $" #n "\n\tnop" : : "r"(v));
	CT(0, 0x00001000) CT(1, 0x00000200) CT(2, 0xff001000) CT(3, 0x00000000)
	CT(4, 0x00001000)
	CT(5, 0x00000100) CT(6, 0xffffff00) CT(7, 0x00000800)
	CT(8, 0x00000ff0) CT(9, 0x00000010) CT(10, 0xfffff000) CT(11, 0x00100100)
	CT(12, 0x00000c00)
	CT(13, 0x00000800) CT(14, 0x00000400) CT(15, 0x00000200)
	CT(16, 0x08000400) CT(17, 0x0200f800) CT(18, 0x10000000) CT(19, 0x00000c00)
	CT(20, 0x00000ff0)
	CT(21, 0x00000080) CT(22, 0x00000040) CT(23, 0x00000020)
	CT(24, 0x00a00000) CT(25, 0x00780000) CT(26, 0x00000140)
	CT(27, 0xfffffe00) CT(28, 0x01400000) CT(29, 0x00000555) CT(30, 0x00000400)
#undef CT
#define MT(n, v) __asm__ volatile ("mtc2 %0, $" #n "\n\tnop" : : "r"(v));
	MT(0, 0x00400020) MT(1, 0x00000100) MT(2, 0xff80ffc0) MT(3, 0x00000080)
	MT(4, 0x00c00010) MT(5, 0x00000180) MT(6, 0x00808080)
	MT(8, 0x00000800) MT(9, 0x00000100) MT(10, 0xffffff00) MT(11, 0x00000c00)
#undef MT
	GTE_CMD(0x4A180001);	/* RTPS */
	gte_dump();
	GTE_CMD(0x4A280030);	/* RTPT */
	gte_dump();
	GTE_CMD(0x4B400006);	/* NCLIP */
	gte_dump();
	GTE_CMD(0x4B58002D);	/* AVSZ3 */
	gte_dump();
	GTE_CMD(0x4A486012);	/* MVMVA */
	gte_dump();
	GTE_CMD(0x4AA80428);	/* SQR sf=1 */
	gte_dump();
	GTE_CMD(0x4B78000C);	/* OP sf=1 */
	gte_dump();
	GTE_CMD(0x4AE80413);	/* NCDS */
	gte_dump();
	/* lwc2/swc2 */
	__asm__ volatile ("lwc2 $0, 0(%0)\n\tlwc2 $1, 4(%0)\n\tlwc2 $9, 8(%0)\n\tnop" : : "r"(vec) : "memory");
	__asm__ volatile ("swc2 $1, 12(%0)\n\tnop" : : "r"(vec) : "memory");
	put(vec[3]);
	GTE_CMD(0x4A180001);
	gte_dump();
}

/* ------------------------------------------------ self-modifying code */

static u32 code[8] __attribute__((aligned(16)));

static void flush_cache(void)
{
	/* BIOS A0h function 44h */
	__asm__ volatile ("li $t1, 0x44\n\tli $t0, 0xa0\n\tjalr $t0\n\tnop"
			  : : : "$t0", "$t1", "$t2", "$t3", "$t4", "$t5", "$t6", "$t7",
			    "$t8", "$t9", "$v0", "$v1", "$a0", "$a1", "$a2", "$a3",
			    "$ra", "memory");
}

static u32 call_code(void)
{
	return ((u32 (*)(void))(void *)code)();
}

static void test_smc(void)
{
	u32 i;

	section(10);
	for (i = 0; i < 4; i++) {
		code[0] = 0x24020000 | (0x100 + i * 3);	/* addiu v0, zero, K */
		code[1] = 0x03e00008;			/* jr ra */
		code[2] = 0;				/* nop */
		flush_cache();
		put(call_code());
		/* run it again unchanged: the translated block is reused */
		put(call_code());
	}
	/* a longer change: two instructions, a loop */
	code[0] = 0x24020000;		/* addiu v0, zero, 0 */
	code[1] = 0x24420007;		/* 1: addiu v0, v0, 7 */
	code[2] = 0x2c430064;		/* sltiu v1, v0, 100 */
	code[3] = 0x1460fffd;		/* bnez v1, 1b */
	code[4] = 0;			/* nop */
	code[5] = 0x03e00008;		/* jr ra */
	code[6] = 0;
	flush_cache();
	put(call_code());
	code[1] = 0x24420009;		/* step 9 instead */
	flush_cache();
	put(call_code());
}

/* --------------------------------------------------------- BIOS syscalls */

static void test_syscall(void)
{
	u32 r;

	section(11);
	__asm__ volatile ("li $a0, 1\n\tsyscall\n\tmove %0, $v0" : "=r"(r) : : "$a0", "$v0", "memory");
	put(r);		/* EnterCriticalSection */
	__asm__ volatile ("li $a0, 1\n\tsyscall\n\tmove %0, $v0" : "=r"(r) : : "$a0", "$v0", "memory");
	put(r);		/* again: already in it */
	__asm__ volatile ("li $a0, 2\n\tsyscall" : : : "$a0", "$v0", "memory");
	put(0x900d);
}

/* ----------------------------- a jr with a load in its delay slot */

/* Each returns with 'jr $ra' and a load into $t0 in the delay slot. The
 * load's value is due one instruction late, so an instruction at the
 * return address that reads $t0 still sees the old value. */
__asm__(".set push\n\t.set noreorder\n"
	".globl jrds_lw\njrds_lw:\n\tjr $ra\n\tlw $t0, 0($a0)\n"
	".globl jrds_lb\njrds_lb:\n\tjr $ra\n\tlb $t0, 3($a0)\n"
	".globl jrds_lbu\njrds_lbu:\n\tjr $ra\n\tlbu $t0, 3($a0)\n"
	".globl jrds_lh\njrds_lh:\n\tjr $ra\n\tlh $t0, 2($a0)\n"
	".globl jrds_lhu\njrds_lhu:\n\tjr $ra\n\tlhu $t0, 2($a0)\n"
	".set pop\n");
void jrds_lw(void), jrds_lb(void), jrds_lbu(void), jrds_lh(void), jrds_lhu(void);
static void (*const jrds_fn[5])(void) = { jrds_lw, jrds_lb, jrds_lbu, jrds_lh, jrds_lhu };

static void test_jr_delay_load(void)
{
	u32 i, f, a, b;

	section(12);
	for (f = 0; f < 5; f++) {
		for (i = 0; i < 16; i++) {
			const volatile u32 *p = &V[i];

			/* the return address doesn't use $t0 */
			__asm__ volatile (".set noreorder\n\t"
					  "li $t0, 0x1111\n\t"
					  "move $a0, %1\n\t"
					  "jalr %2\n\t"
					  "nop\n\t"
					  "nop\n\t"
					  "move %0, $t0\n\t"
					  ".set reorder"
					  : "=&r"(a) : "r"(p), "r"(jrds_fn[f])
					  : "$t0", "$a0", "$ra", "memory");
			put(a);
			/* it reads $t0: the old value, then the new one */
			__asm__ volatile (".set noreorder\n\t"
					  "li $t0, 0x1111\n\t"
					  "move $a0, %2\n\t"
					  "jalr %3\n\t"
					  "nop\n\t"
					  "move %0, $t0\n\t"
					  "move %1, $t0\n\t"
					  ".set reorder"
					  : "=&r"(a), "=&r"(b) : "r"(p), "r"(jrds_fn[f])
					  : "$t0", "$a0", "$ra", "memory");
			put(a);
			put(b);
			/* it writes $t0 */
			__asm__ volatile (".set noreorder\n\t"
					  "li $t0, 0x1111\n\t"
					  "move $a0, %1\n\t"
					  "jalr %2\n\t"
					  "nop\n\t"
					  "li $t0, 0x2222\n\t"
					  "move %0, $t0\n\t"
					  ".set reorder"
					  : "=&r"(a) : "r"(p), "r"(jrds_fn[f])
					  : "$t0", "$a0", "$ra", "memory");
			put(a);
		}
	}
	/* the delay slot loads the jump's own register: the jump uses the
	 * old value */
	for (i = 0; i < 4; i++) {
		__asm__ volatile (".set noreorder\n\t"
				  "la $t1, 1f\n\t"
				  "jr $t1\n\t"
				  "lw $t1, 0(%1)\n\t"
				  "li $t1, 0x3333\n"
				  "1:\tnop\n\t"
				  "move %0, $t1\n\t"
				  ".set reorder"
				  : "=&r"(a) : "r"(&V[i + 7]) : "$t1", "memory");
		put(a);
	}
	/* from the scratchpad */
	*(volatile u32 *)0x1f800010 = 0xcafef00d;
	__asm__ volatile (".set noreorder\n\t"
			  "li $t0, 0x1111\n\t"
			  "move $a0, %1\n\t"
			  "jalr %2\n\t"
			  "nop\n\t"
			  "nop\n\t"
			  "move %0, $t0\n\t"
			  ".set reorder"
			  : "=&r"(a) : "r"(0x1f800010), "r"(jrds_lw)
			  : "$t0", "$a0", "$ra", "memory");
	put(a);
}

/* ------------------------------- a HW register through a LUI'd base */

/* "lui $v1, 0x1f80; lhu $v1, 0x1128($v1)" at the start of a block, with
 * the base register's previous value pointing at RAM: a recompiler that
 * takes the base from a host register rather than the known constant
 * reads RAM instead of the timer 2 target. */
static void test_hw_lui_base(void)
{
	u32 i, a;
	static const u32 junk[4] = { 0x801f0000, 0x80180000, 0x00000000, 0x1f800010 };

	section(13);
	for (i = 0; i < 4; i++)
		*(volatile u16 *)(junk[i] + 0x1128) = 0x5a50 + i;
	*(volatile u16 *)0x1f801128 = 0x0123;
	for (i = 0; i < 4; i++) {
		__asm__ volatile (".set noreorder\n\t"
				  "addu $v1, %1, $zero\n\t"
				  "j 1f\n\t"
				  "addiu $v1, $v1, 0\n"
				  "1:\tlui $v1, 0x1f80\n\t"
				  "lhu $v1, 0x1128($v1)\n\t"
				  "nop\n\t"
				  "move %0, $v1\n\t"
				  ".set reorder"
				  : "=&r"(a) : "r"(junk[i]) : "$v1", "memory");
		put(a);
		/* the same with a word load and another register */
		__asm__ volatile (".set noreorder\n\t"
				  "addu $a2, %1, $zero\n\t"
				  "j 1f\n\t"
				  "addiu $a2, $a2, 0\n"
				  "1:\tlui $a2, 0x1f80\n\t"
				  "lw $a2, 0x1128($a2)\n\t"
				  "nop\n\t"
				  "move %0, $a2\n\t"
				  ".set reorder"
				  : "=&r"(a) : "r"(junk[i]) : "$a2", "memory");
		put(a & 0xffff);
	}
}

/* ------------------------- GPU status through a LUI'd base */

/* The same LUI fused into a word load of GPU status (0x1f801814): the
 * read must reach the GPU, whatever the register held before the LUI.
 * GP1(08h) = 1 sets a known display mode; bits 16-22 of the status show
 * it. A stale base 0x1f800010 reads MDEC status (0x1824) instead, 0x2000
 * a plain word of the I/O page. */
static void test_hw_lui_gpustat(void)
{
	u32 i, a;
	static const u32 junk[4] = { 0x801f0000, 0x1f800010, 0x00000000, 0x00002000 };

	section(15);
	*(volatile u32 *)0x1f801814 = 0x08000001;
	put(*(volatile u32 *)0x1f801814 & 0x007f0000);
	for (i = 0; i < 4; i++) {
		__asm__ volatile (".set noreorder\n\t"
				  "addu $v0, %1, $zero\n\t"
				  "j 1f\n\t"
				  "addiu $v0, $v0, 0\n"
				  "1:\tlui $v0, 0x1f80\n\t"
				  "lw $v0, 0x1814($v0)\n\t"
				  "nop\n\t"
				  "move %0, $v0\n\t"
				  ".set reorder"
				  : "=&r"(a) : "r"(junk[i]) : "$v0", "memory");
		put(a & 0x007f0000);
	}
}

/* ------------------------- plain HW registers at constant addresses */

/* DPCR (0x1f8010f0) is a register whose reads return what was written:
 * read it at every width, through a LUI fused into the load and through
 * a base register, in KUSEG, KSEG0 and KSEG1. */
static void test_hw_plain(void)
{
	volatile u32 *dpcr = (volatile u32 *)0x1f8010f0;
	u32 save = *dpcr, a, b, c, d;

	section(14);
	*dpcr = 0x7765c321;
	__asm__ volatile (".set noreorder\n\t"
			  "lui %0, 0x1f80\n\t"
			  "lw %0, 0x10f0(%0)\n\t"
			  "lui %1, 0x1f80\n\t"
			  "lhu %1, 0x10f2(%1)\n\t"
			  "lui %2, 0x1f80\n\t"
			  "lb %2, 0x10f1(%2)\n\t"
			  "lui %3, 0x1f80\n\t"
			  "lh %3, 0x10f0(%3)\n\t"
			  "nop\n\t"
			  ".set reorder"
			  : "=&r"(a), "=&r"(b), "=&r"(c), "=&r"(d) :: "memory");
	put(a); put(b); put(c); put(d);
	__asm__ volatile (".set noreorder\n\t"
			  "lui $t1, 0x9f80\n\t"
			  "lw %0, 0x10f0($t1)\n\t"
			  "lbu %1, 0x10f1($t1)\n\t"
			  "lh %2, 0x10f0($t1)\n\t"
			  "lui $t1, 0xbf80\n\t"
			  "lw %3, 0x10f0($t1)\n\t"
			  "nop\n\t"
			  ".set reorder"
			  : "=&r"(a), "=&r"(b), "=&r"(c), "=&r"(d) :: "$t1", "memory");
	put(a); put(b); put(c); put(d);
	/* a store, then a load in the same block */
	__asm__ volatile (".set noreorder\n\t"
			  "lui $t1, 0x1f80\n\t"
			  "sw %1, 0x10f0($t1)\n\t"
			  "lhu %0, 0x10f2($t1)\n\t"
			  "nop\n\t"
			  ".set reorder"
			  : "=&r"(a) : "r"(0x01234567) : "$t1", "memory");
	put(a);
	*dpcr = save;
}

/* ------------------------ 8/16-bit stores to HW through a runtime base */

/* A store whose address isn't known when the block is compiled goes
 * through a C function taking a uint8_t/uint16_t value. The MIPS ABI has
 * the caller zero-extend such arguments, and the callee relies on it: if
 * the dynarec passes the whole register, the upper bits reach code that
 * assumes they are zero. Here: SH of values whose low half is 0 to the
 * SPU's key-on register, which must key on nothing, then every channel's
 * envelope (1 = keyed on and not started yet). */
static volatile u32 spu_kon_addr = 0x1f801d88;
static volatile u32 kon_vals[3] = { 0x00010000, 0xffff0000, 0x12340000 };

static void test_hw_narrow_store(void)
{
	u32 i, ch, base;

	section(16);
	for (ch = 0; ch < 16; ch++)
		*(volatile u16 *)(0x1f801c06 + ch * 16) = 0x0200;	/* start address */
	for (i = 0; i < 3; i++) {
		base = spu_kon_addr;
		__asm__ volatile ("sh %1, 0(%0)" :: "r"(base), "r"(kon_vals[i]) : "memory");
		for (ch = 0; ch < 16; ch++)
			put(*(volatile u16 *)(0x1f801c0c + ch * 16));
	}
}

/* ------------------------------------------- GPUSTAT reads, full value */

/* Every bit of GPUSTAT read at a constant address (the dynarec emits these
 * inline), in three display modes (interlaced 480 lines sets both
 * interlace bits, which turns the odd/even line bit off), at varying
 * cycle counts, and right after the first word of a 4-word GP0 command
 * (the read flushes it). Bit 31 depends on the cycle count, so compare
 * two dynarec runs with each other, not with the interpreter. */
static u32 gpustat(void)
{
	u32 v;

	/* LUI and LW together, so the dynarec knows the address */
	__asm__ volatile (".set noreorder\n\t"
			  "lui %0, 0x1f80\n\t"
			  "lw %0, 0x1814(%0)\n\t"
			  "nop\n\t"
			  ".set reorder"
			  : "=&r"(v) :: "memory");
	return v;
}

/* the same through a base register loaded at run time (the dynarec only
 * knows the address when the load runs) */
static volatile u32 gpustat_addr = 0x1f801814;

static u32 gpustat_rt(void)
{
	u32 v, base = gpustat_addr;

	__asm__ volatile ("lw %0, 0(%1)" : "=r"(v) : "r"(base) : "memory");
	return v;
}

static void test_gpustat(void)
{
	static const u32 modes[3] = { 0x08000001, 0x08000024, 0x08000004 };
	volatile u32 *gp0 = (volatile u32 *)0x1f801810;
	volatile u32 x = 0;
	u32 m, i, k;

	section(17);
	for (m = 0; m < 3; m++) {
		*(volatile u32 *)0x1f801814 = modes[m];
		for (i = 0; i < 8; i++) {
			put(gpustat());
			for (k = 0; k < i * 97; k++)
				x += k;
			put(gpustat_rt());
		}
	}
	*gp0 = 0x20ff0000;		/* flat triangle: 1 of 4 words */
	put(gpustat());
	*gp0 = 0x00000000;
	*gp0 = 0x00100000;
	*gp0 = 0x00000010;
	put(gpustat());
	*gp0 = 0x20ff0000;		/* again, read at a run-time address */
	put(gpustat_rt());
	*gp0 = 0x00000000;
	*gp0 = 0x00100000;
	*gp0 = 0x00000010;
	put(gpustat_rt());
	*(volatile u32 *)0x1f801814 = 0x08000001;
}

/* ------------------------------------------------- a timed busy loop */

/* not a result: keeps the CPU busy so a run has work after the tests */
static void spin(void)
{
	volatile u32 x = 0;

	for (;;)
		x = x * 1664525 + 1013904223;
}

int main(void)
{
	RES[0] = 0;
	test_alu();
	test_muldiv();
	test_memory();
	test_branches();
	test_gte();
	test_smc();
	test_syscall();
	test_jr_delay_load();
	test_hw_lui_base();
	test_hw_plain();
	test_hw_lui_gpustat();
	test_hw_narrow_store();
	test_gpustat();
	section(0xff);
	RES[1] = n_res;
	RES[0] = 0x454e4f44;	/* "DONE" */
	spin();
	return 0;
}
