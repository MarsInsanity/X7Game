/* The recompiler's four dispatch loops as they are (inline MIPS asm taken out
 * of the patched recompiler.c, run-tests.sh makes rec_loops.h), run under
 * qemu-mipsel user mode on blocks written here: at the deferred Reset's exit
 * psxRegs.pc must be the next block's, the one in $v0, and the game must go
 * on from it. No recompiler, no PS1: the blocks only return as generated
 * ones do ($v0 the new pc, $v1 the cycles). */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#define ASM_EXECUTE_LOOP
#define USE_DIRECT_FASTPATH_BLOCK_RETURN_JUMPS
#define HAVE_MIPS32R2_EXT_INS
#define REC_RAM_VADDR	0x20000000u

typedef struct {
	uint32_t pc, cycle, io_cycle_counter;
} psxRegisters;

#define off(f)	offsetof(psxRegisters, f)

psxRegisters psxRegs;
unsigned int x7_reset_pending;
uintptr_t psxRecLUT[0x10000];
uintptr_t block_ret_addr, block_fast_ret_addr;

static void recRecompile(void)
{
}

static uint32_t pc_at_test;
static int tests;

/* the command's side of it: RESET comes in while the events run, and the
 * scheduler then sets its own next event */
static void psxBranchTest(void)
{
	if (!tests++)
		pc_at_test = psxRegs.pc;
	x7_reset_pending = 1;
	psxRegs.io_cycle_counter = psxRegs.cycle + 15;
}

#include "rec_loops.h"

/* BLOCK(n): 10 cycles, on to the block 4 bytes further */
#define BLOCK(n, next) \
	__asm__( \
	".pushsection .text\n" \
	".set push\n" \
	".set noreorder\n" \
	".globl block" #n "\n" \
	"block" #n ":\n" \
	"	lui	$t0, %hi(block_ret_addr)\n" \
	"	lw	$t0, %lo(block_ret_addr)($t0)\n" \
	"	lui	$v0, 0x8000\n" \
	"	ori	$v0, $v0, " #next "\n" \
	"	beqz	$t0, 1f\n" \
	"	li	$v1, 10\n" \
	"	jr	$t0\n" \
	"	nop\n" \
	"1:	jr	$ra\n" \
	"	nop\n" \
	".set pop\n" \
	".popsection\n"); \
	void block##n(void)

BLOCK(0, 4);
BLOCK(1, 8);
BLOCK(2, 12);
BLOCK(3, 16);
BLOCK(4, 20);

/* a block that jumps to its own start: it returns to the fast path and sets
 * no $v0 (what is in it is not the pc) */
__asm__(
".pushsection .text\n"
".set push\n"
".set noreorder\n"
".globl block_self\n"
"block_self:\n"
"	lui	$t0, %hi(block_fast_ret_addr)\n"
"	lw	$t0, %lo(block_fast_ret_addr)($t0)\n"
"	lui	$v0, 0xdead\n"
"	jr	$t0\n"
"	li	$v1, 10\n"
".set pop\n"
".popsection\n");
void block_self(void);

static int fails;

static void check(const char *loop, const char *what, uint32_t got,
		  uint32_t want)
{
	if (got != want) {
		printf("FAIL: %s: %s is %08x, not %08x\n", loop, what,
		       (unsigned)got, (unsigned)want);
		fails++;
	}
}

static uint32_t *table;		/* the block pointers of the loop under test */

static void start(void (*blk0)(void), uint32_t limit, int pending)
{
	table[0] = (uint32_t)(uintptr_t)blk0;
	table[1] = (uint32_t)(uintptr_t)block1;
	table[2] = (uint32_t)(uintptr_t)block2;
	table[3] = (uint32_t)(uintptr_t)block3;
	table[4] = (uint32_t)(uintptr_t)block4;
	psxRegs.pc = 0x80000000u;
	psxRegs.cycle = 0;
	psxRegs.io_cycle_counter = limit;
	x7_reset_pending = pending;
	tests = 0;
}

static void run(const char *name, void (*loop)(void), int fast)
{
	int before = fails;

	/* two blocks run, the third is due when the Reset is seen */
	start(block0, 15, 1);
	loop();
	check(name, "pc at the Reset's exit", psxRegs.pc, 0x80000008u);
	check(name, "cycle", psxRegs.cycle, 20);

	/* a cancelled Reset: the game goes on from that block, not from the
	 * one before it. Then the same exit after a psxBranchTest() */
	x7_reset_pending = 0;
	psxRegs.io_cycle_counter = 25;
	loop();
	check(name, "pc psxBranchTest() saw", pc_at_test, 0x8000000cu);
	check(name, "pc going on to the exit", psxRegs.pc, 0x80000014u);
	check(name, "cycle going on", psxRegs.cycle, 50);

	/* the fast path's exit: $v0 is not the pc there, the pc stays */
	if (fast) {
		start(block_self, 25, 1);
		loop();
		check(name, "pc at the fast path's exit", psxRegs.pc,
		      0x80000000u);
		check(name, "cycle at the fast path's exit", psxRegs.cycle, 30);
	}
	if (fails == before)
		printf("ok: %s keeps the pc at the deferred Reset's exit\n",
		       name);
}

int main(void)
{
	static uint32_t lut_table[8];
	void *ram;

	setvbuf(stdout, NULL, _IONBF, 0);
	table = lut_table;
	psxRecLUT[0x8000] = (uintptr_t)lut_table;
	run("recExecute_indirect_return_lut", recExecute_indirect_return_lut, 0);
	run("recExecute_direct_return_lut", recExecute_direct_return_lut, 1);

	ram = mmap((void *)REC_RAM_VADDR, 4096, PROT_READ | PROT_WRITE,
		   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
	if (ram != (void *)REC_RAM_VADDR) {
		printf("FAIL: no mapping at %08x\n", REC_RAM_VADDR);
		return 1;
	}
	table = ram;
	run("recExecute_indirect_return_mmap", recExecute_indirect_return_mmap,
	    0);
	run("recExecute_direct_return_mmap", recExecute_direct_return_mmap, 1);

	printf("test_dispatch: %s\n", fails ? "FAIL" : "PASS");
	return fails != 0;
}
