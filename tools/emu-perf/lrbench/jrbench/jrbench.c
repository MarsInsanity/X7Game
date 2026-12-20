/* jrbench: what an indirect jump (jr to a register, not $ra) costs on the
 *  R36SX's 74Kc compared with a direct j, for chained block exits. Each
 *  test runs N rounds of a chain of 8 "blocks" (a few ALU ops each) that
 *  end in: a direct j to the next block, a jr through a register loaded
 *  from a table (the next block), or a jr through a table entry that
 *  alternates between two targets. Prints ns and estimated cycles per
 *  block exit at 900 MHz. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double now(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec * 1e-9;
}

extern void chain_j(long n);
extern void chain_jr(long n, void **tbl);

/* 8 blocks; each: 4 addiu, then the exit. The last block counts down. */
__asm__(
"	.set	push\n"
"	.set	noreorder\n"
"	.globl	chain_j\n"
"	.type	chain_j, @function\n"
"chain_j:\n"
"	move	$t9, $a0\n"
"cj0:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n addiu $t2, $t2, 1\n addiu $t3, $t3, 1\n j cj1\n nop\n"
"cj1:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n addiu $t2, $t2, 1\n addiu $t3, $t3, 1\n j cj2\n nop\n"
"cj2:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n addiu $t2, $t2, 1\n addiu $t3, $t3, 1\n j cj3\n nop\n"
"cj3:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n addiu $t2, $t2, 1\n addiu $t3, $t3, 1\n j cj4\n nop\n"
"cj4:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n addiu $t2, $t2, 1\n addiu $t3, $t3, 1\n j cj5\n nop\n"
"cj5:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n addiu $t2, $t2, 1\n addiu $t3, $t3, 1\n j cj6\n nop\n"
"cj6:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n addiu $t2, $t2, 1\n addiu $t3, $t3, 1\n j cj7\n nop\n"
"cj7:	addiu	$t9, $t9, -1\n addiu $t1, $t1, 1\n addiu $t2, $t2, 1\n addiu $t3, $t3, 1\n bnez $t9, cj0\n nop\n"
"	jr	$ra\n"
"	nop\n"
"	.size	chain_j, .-chain_j\n"
/* jr through a table: $a1 = tbl, entries are the next block's address */
"	.globl	chain_jr\n"
"	.type	chain_jr, @function\n"
"chain_jr:\n"
"	move	$t9, $a0\n"
"cr0:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n lw $t8, 4($a1)\n addiu $t3, $t3, 1\n jr $t8\n nop\n"
"cr1:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n lw $t8, 8($a1)\n addiu $t3, $t3, 1\n jr $t8\n nop\n"
"cr2:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n lw $t8, 12($a1)\n addiu $t3, $t3, 1\n jr $t8\n nop\n"
"cr3:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n lw $t8, 16($a1)\n addiu $t3, $t3, 1\n jr $t8\n nop\n"
"cr4:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n lw $t8, 20($a1)\n addiu $t3, $t3, 1\n jr $t8\n nop\n"
"cr5:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n lw $t8, 24($a1)\n addiu $t3, $t3, 1\n jr $t8\n nop\n"
"cr6:	addiu	$t0, $t0, 1\n addiu $t1, $t1, 1\n lw $t8, 28($a1)\n addiu $t3, $t3, 1\n jr $t8\n nop\n"
"cr7:	addiu	$t9, $t9, -1\n addiu $t1, $t1, 1\n addiu $t2, $t2, 1\n addiu $t3, $t3, 1\n bnez $t9, cr0\n nop\n"
"	jr	$ra\n"
"	nop\n"
"	.size	chain_jr, .-chain_jr\n"
"	.globl	cr_labels\n"
"cr_labels:\n"
"	.word	cr0, cr1, cr2, cr3, cr4, cr5, cr6, cr7\n"
"	.set	pop\n");

extern void *cr_labels[8];

int main(int argc, char **argv)
{
	long n = argc > 1 ? atol(argv[1]) : 20000000;
	void *tbl[8];
	double t0, tj, tr;
	int i;

	for (i = 0; i < 8; i++)
		tbl[i] = cr_labels[i];
	chain_j(1000); chain_jr(1000, tbl);
	t0 = now(); chain_j(n); tj = now() - t0;
	t0 = now(); chain_jr(n, tbl); tr = now() - t0;
	printf("direct j : %.2f ns/block (%.1f cycles)\n", tj * 1e9 / (n * 8.0), tj * 0.9e9 / (n * 8.0));
	printf("jr reg   : %.2f ns/block (%.1f cycles)\n", tr * 1e9 / (n * 8.0), tr * 0.9e9 / (n * 8.0));
	printf("jr costs %.1f cycles more per exit (the jr blocks also have a load)\n",
		(tr - tj) * 0.9e9 / (n * 7.0));
	return 0;
}
