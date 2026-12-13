// SPDX-License-Identifier: BSD-2-Clause-Patent
/*
 * IN2020 (OnePlus 8 Pro, SM8250/kona) touch bring-up diagnostic, stages 1-2.
 *
 * The board device tree describes a Samsung S6SY791 touch controller on the
 * GENI I2C bus at 0xa94000: i2c address 0x48, IRQ TLMM 39, reset TLMM 38,
 * 17x38 TX/RX, panel coordinates 0x59f x 0xc60 (1439x3168).
 *
 * UniXNU has no S6SY791 component (the catalog only carries the Novatek
 * NT36532 over GENI SPI), so the first step of docs/porting/input is the
 * resource check: prove that the board DTB the payload carries reaches the
 * kernel and still describes the touch path, then report the pad state.
 *
 * touch=0 (default)  nothing runs.
 * touch=1            log the touch node, the GENI I2C controller and the TLMM
 *                    node properties (device tree only, no MMIO).
 * touch=2            also map the kona TLMM pad block read-only and log the
 *                    control/IO words of GPIO 38 (reset) and GPIO 39 (IRQ).
 *
 * This file deliberately does not touch the I2C bus, the chip or an
 * interrupt: identification, firmware and frame decoding belong to the
 * S6SY791 driver that replaces this diagnostic. It never runs unless the
 * boot argument is present, so it is safe for a boot-logo image.
 *
 * Device-tree cells are big-endian; values are printed decoded.
 */
#include <stdint.h>

#include <pexpert/pexpert.h>
#include <pexpert/device_tree.h>
#include <machine/machine_routines.h>

#define IN2020_TOUCH_COMPAT "sec-s6sy791"
#define IN2020_I2C_COMPAT   "qcom,i2c-geni"
#define IN2020_TLMM_COMPAT  "qcom,kona-pinctrl"
#define IN2020_GPIO_RESET   38u
#define IN2020_GPIO_IRQ     39u
#define IN2020_TLMM_STRIDE  0x1000u

static uint32_t
in2020_be32(const void *bytes, unsigned int index)
{
	const uint8_t *p = (const uint8_t *)bytes;
	uint32_t value;

	value = ((uint32_t)p[index * 4u] << 24) |
	    ((uint32_t)p[index * 4u + 1u] << 16) |
	    ((uint32_t)p[index * 4u + 2u] << 8) |
	    (uint32_t)p[index * 4u + 3u];
	return value;
}

static void
in2020_prop(DTEntry entry, const char *name)
{
	const void *value = NULL;
	unsigned int size = 0;

	if (SecureDTGetProperty(entry, name, &value, &size) != 0) {
		kprintf("in2020-input: %s = absent\n", name);
		return;
	}
	if (value == NULL || size < 4u || (size & 3u) != 0u) {
		kprintf("in2020-input: %s = %u bytes\n", name, size);
		return;
	}
	switch (size) {
	case 4u:
		kprintf("in2020-input: %s = <0x%x>\n", name, in2020_be32(value, 0));
		break;
	case 8u:
		kprintf("in2020-input: %s = <0x%x 0x%x>\n", name,
		    in2020_be32(value, 0), in2020_be32(value, 1));
		break;
	case 12u:
		kprintf("in2020-input: %s = <0x%x 0x%x 0x%x>\n", name,
		    in2020_be32(value, 0), in2020_be32(value, 1),
		    in2020_be32(value, 2));
		break;
	case 16u:
		kprintf("in2020-input: %s = <0x%x 0x%x 0x%x 0x%x>\n", name,
		    in2020_be32(value, 0), in2020_be32(value, 1),
		    in2020_be32(value, 2), in2020_be32(value, 3));
		break;
	default:
		kprintf("in2020-input: %s = <0x%x 0x%x 0x%x ... %u bytes>\n", name,
		    in2020_be32(value, 0), in2020_be32(value, 1),
		    in2020_be32(value, 2), size);
		break;
	}
}

/*
 * Stage 2: read-only look at the two pads the board DT names. The kona TLMM
 * uses one 0x1000 page per pad and an always-on register block, so reading it
 * before any clock or power vote is safe. Nothing is written.
 */
static int
in2020_tlmm_check(void)
{
	DTEntry entry;
	const void *reg = NULL;
	unsigned int size = 0;
	uint64_t base;
	vm_offset_t map;
	unsigned int pin;

	if (SecureDTFindEntry("compatible", IN2020_TLMM_COMPAT, &entry) != 0) {
		return -1;
	}
	if (SecureDTGetProperty(entry, "reg", &reg, &size) != 0 || size < 8u) {
		return -2;
	}
	base = (uint64_t)in2020_be32(reg, 0);
	map = ml_io_map((vm_offset_t)(base + IN2020_GPIO_RESET * IN2020_TLMM_STRIDE),
	    2u * IN2020_TLMM_STRIDE);
	if (map == 0) {
		return -3;
	}
	for (pin = 0; pin < 2u; pin++) {
		volatile uint32_t *ctl = (volatile uint32_t *)(map + pin * IN2020_TLMM_STRIDE);
		uint32_t ctl_value = ctl[0];
		uint32_t io_value = ctl[1];
		unsigned int gpio = pin == 0u ? IN2020_GPIO_RESET : IN2020_GPIO_IRQ;

		kprintf("in2020-input: tlmm gpio%u ctl=0x%08x io=0x%08x\n",
		    gpio, ctl_value, io_value);
	}
	return 0;
}


/*
 * Stage 3: read-only GENI I2C register snapshot. A real transfer needs the SE
 * clock/power votes and the GENI firmware sequence; this diagnostic reports
 * whether the controller block is mapped/clocked and leaves the transfer to
 * the S6SY791 driver.
 */
static int
in2020_geni_check(void)
{
	DTEntry entry;
	const void *reg = NULL;
	unsigned int size = 0;
	uint64_t base;
	vm_offset_t map;

	if (SecureDTFindEntry("compatible", IN2020_I2C_COMPAT, &entry) != 0) {
		return -1;
	}
	if (SecureDTGetProperty(entry, "reg", &reg, &size) != 0 || size < 4u) {
		return -2;
	}
	base = (uint64_t)in2020_be32(reg, 0);
	map = ml_io_map((vm_offset_t)base, 0x1000u);
	if (map == 0) {
		return -3;
	}
	{
		volatile uint32_t *g = (volatile uint32_t *)map;

		kprintf("kona touch: i2c base=0x%llx cfg0=0x%08x cfg1=0x%08x "
		    "m_clk=0x%08x m_cfg=0x%08x s_status=0x%08x irq=0x%08x\n",
		    (unsigned long long)base, g[0x00 / 4], g[0x04 / 4],
		    g[0x20 / 4], g[0x24 / 4], g[0x400 / 4], g[0x610 / 4]);
	}
	return 0;
}

extern void in2020_input_layers_probe(void);

void
in2020_input_diag(void)
{
	DTEntry entry;
	unsigned int level = 0;

	if (!PE_parse_boot_argn("touch", &level, sizeof(level)) || level == 0u) {
		return;
	}
	kprintf("in2020-input: touch=%u, device-tree resource check (stage 1)\n", level);
	if (SecureDTFindEntry("compatible", IN2020_TOUCH_COMPAT, &entry) != 0) {
		kprintf("in2020-input: %s node NOT found in the board DT\n", IN2020_TOUCH_COMPAT);
		return;
	}
	kprintf("in2020-input: %s node found\n", IN2020_TOUCH_COMPAT);
	in2020_prop(entry, "reg");
	in2020_prop(entry, "interrupts");
	in2020_prop(entry, "irq-gpio");
	in2020_prop(entry, "reset-gpio");
	in2020_prop(entry, "chip-name");
	in2020_prop(entry, "touchpanel,tx-rx-num");
	in2020_prop(entry, "touchpanel,panel-coords");
	in2020_prop(entry, "touchpanel,display-coords");
	if (SecureDTFindEntry("compatible", IN2020_I2C_COMPAT, &entry) != 0) {
		kprintf("in2020-input: %s controller NOT found\n", IN2020_I2C_COMPAT);
	} else {
		kprintf("in2020-input: %s controller found\n", IN2020_I2C_COMPAT);
		in2020_prop(entry, "reg");
		in2020_prop(entry, "interrupts");
		in2020_prop(entry, "clocks");
		in2020_prop(entry, "iommus");
	}
	if (level >= 2u) {
		int status = in2020_tlmm_check();

		if (status != 0) {
			kprintf("in2020-input: tlmm check failed (%d)\n", status);
		}
	}
	if (level >= 3u) {
		int status = in2020_geni_check();

		kprintf("kona touch: i2c=%s reset=stage2-log fw=0 frame=0 "
		    "(transfer needs SE clock/power; not attempted)\n",
		    status == 0 ? "regs-read" : "unavailable");
	}
	if (level >= 4u) {
		in2020_input_layers_probe();
	}
}
