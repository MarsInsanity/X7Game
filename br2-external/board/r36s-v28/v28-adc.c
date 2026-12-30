// SPDX-License-Identifier: GPL-2.0
/* The factory AVP owns the SAR ADC. Observe its two free-running channels
 * without touching setup, PWM, charger control or the power button. */
#include <linux/init.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>

static void __iomem *gate, *adc;

static int v28_adc_show(struct seq_file *m, void *unused)
{
	u32 enabled;

	if (readl(gate) & BIT(12))
		return -EAGAIN;
	enabled = readl(adc + 0x8c);
	if (!(enabled & BIT(15)))
		return -EAGAIN;
	/* E3103: fixed 240/240 adjustment, no channel 0 reference. Inputs
	 * 4 and 5 follow a two-byte hole in the result registers. */
	seq_printf(m, "%d %d\n",
		   enabled & BIT(17) ? readb(adc + 0xd1) : -1,
		   enabled & BIT(21) ? readb(adc + 0xd7) : -1);
	return 0;
}

static int __init v28_adc_init(void)
{
	if (!of_machine_is_compatible("x7game,r36s-v28"))
		return -ENODEV;
	gate = ioremap(0x18800060, 4);
	adc = ioremap(0x18818400, 0xd8);
	if (gate && adc && proc_create_single("v28_adc", 0444, NULL, v28_adc_show))
		return 0;
	if (adc)
		iounmap(adc);
	if (gate)
		iounmap(gate);
	return -ENOMEM;
}
device_initcall(v28_adc_init);
