// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeHidInput direction stub for the IN2020 touch path.
//
// The official /zh/porting/input stack publishes IOHIDDevice/IOHIDEvent
// reports through a ShengHidInput-class driver.  This file fixes the direction
// and the log markers at the 8796 ABI boundary; the report descriptor, the
// IOHIDDevice subclass and the event queue are not implemented yet.
#include "GeniI2c.h"
#include "S6SY791.h"

#include <pexpert/pexpert.h>

#define IN2020_GENI_I2C_BASE 0xa94000ull
#define IN2020_GENI_I2C_HZ   19200000u

int
native_hid_input_publish(uint32_t contacts)
{
	kprintf("native-hid-input: publish contacts=%u direction=ShengHidInput "
	    "(8796 ABI) report-descriptor pending; no IOHIDDevice registered\n",
	    contacts);
	return -1;
}

void
in2020_input_layers_probe(void)
{
	struct geni_i2c i2c;
	struct s6sy791_report report;
	uint8_t frame[3] = {0x5a, 0x00, 0x5a};

	kprintf("in2020-input: layers=%s+%s+native-hid-input\n",
	    "geni-i2c", s6sy791_layer_name());
	(void)geni_i2c_prepare(&i2c, IN2020_GENI_I2C_BASE, IN2020_GENI_I2C_HZ,
	    S6SY791_I2C_ADDRESS);
	(void)s6sy791_decode_report(frame, sizeof(frame), &report);
	(void)native_hid_input_publish(report.count);
	kprintf("in2020-input: layer skeleton compiled; bus transfer, chip "
	    "init and HID reports are still pending\n");
}
