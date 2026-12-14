// SPDX-License-Identifier: GPL-3.0-or-later
// avptest - patch 0006's one AVP area table (avp_areas[]) and the check that
// release refuses to run unless the rows cover the AVP-free region exactly,
// with no hole and no overlap. The region is 0x030bf000..0x08000000: the
// unused framebuffer tail, then sysmem, the kshm rings and the mmz0 pool.
// Before the table, avp_check hashed only the three areas HiChip names and
// release handed the whole region to Linux, so 13.5 MiB (the gap between the
// boot-fb logo and sysmem) was never checked (review L3).
// The rows, the helper and the function are not copied here: the suite
// extracts them from the patch and compiles them, so this test dies when the
// patch moves, and it checks the table the firmware will actually use.
#include <stdio.h>

#include "avp.c"

static int fails;

static void must(int cond, const char *what)
{
	if (!cond) {
		printf("FAIL: %s\n", what);
		fails++;
	}
}

int main(void)
{
	unsigned int i;

	/* the whole region is covered, so release can free all of it */
	must(avp_areas_tile(REGION_START, REGION_END),
	     "avp_areas[] does not tile REGION_START..REGION_END: release would free memory no check hashed");

	/* and the first row is the gap the review found: 0x030bf000 up to
	 * the AVP's sysmem, 13.5 MiB that used to be unchecked */
	must(avp_areas[0].start == REGION_START,
	     "the first row does not start at REGION_START");
	must(avp_areas[0].len == (size_t)(AVP_SYSMEM - REGION_START),
	     "the first row is not the gap up to AVP_SYSMEM");
	must(AVP_SYSMEM > REGION_START,
	     "AVP_SYSMEM is not above REGION_START");

	/* every row is inside the region, in order, non-empty, no overlap,
	 * and the last one ends exactly at REGION_END */
	for (i = 0; i < sizeof(avp_areas) / sizeof(avp_areas[0]); i++) {
		phys_addr_t start = avp_areas[i].start, len = avp_areas[i].len;

		if (i > 0) {
			phys_addr_t prev = avp_areas[i - 1].start;

			must(start > prev, "rows are not in ascending order");
			must(prev + avp_areas[i - 1].len == start,
			     "rows are not contiguous (a hole or an overlap)");
		}
		must(len > 0, "a row is empty");
		must(start >= (phys_addr_t)REGION_START &&
			     start < (phys_addr_t)REGION_END,
		     "a row starts outside the region");
		must(start + len > start, "a row's end wraps");
		must(start + len <= (phys_addr_t)REGION_END,
		     "a row ends past REGION_END");
	}
	must(avp_areas[sizeof(avp_areas) / sizeof(avp_areas[0]) - 1].start +
		     avp_areas[sizeof(avp_areas) / sizeof(avp_areas[0]) - 1].len ==
	     (phys_addr_t)REGION_END, "the last row does not end at REGION_END");

	/* anything that is not the region exactly is refused, so a table
	 * with a hole or an overlap can never reach free_reserved_area() */
	must(!avp_areas_tile(REGION_START + 4, REGION_END),
	     "a hole at the start of the region was accepted");
	must(!avp_areas_tile(REGION_START, REGION_END - 4),
	     "a hole at the end of the region was accepted");
	must(!avp_areas_tile(REGION_START, REGION_END + 4),
	     "a region longer than the table was accepted");
	must(!avp_areas_tile(0, REGION_END),
	     "a region starting below the table was accepted");
	must(!avp_areas_tile(REGION_END, REGION_START),
	     "an inverted region was accepted");
	must(!avp_areas_tile(REGION_START, REGION_START),
	     "an empty region was accepted");
	/* the old table started at AVP_SYSMEM: the gap is exactly what makes
	 * that first row differ */
	must(!avp_areas_tile(AVP_SYSMEM, REGION_END),
	     "the table without the gap row would still tile (the test cannot tell them apart)");

	if (fails) {
		printf("SOME AVP TABLE CHECKS FAILED\n");
		return 1;
	}
	printf("ALL AVP TABLE CHECKS PASSED\n");
	return 0;
}
