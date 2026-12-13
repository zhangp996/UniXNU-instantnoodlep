// SPDX-License-Identifier: BSD-2-Clause-Patent
// GENI I2C transport skeleton for the IN2020 touch path.
//
// Official /zh/porting/input requires three layers: a bus transport, the
// S6SY791 sensor protocol and a HID report path.  This file is the bus layer
// skeleton; it defines the state machine entry points the Novatek-style GENI
// driver uses (geni_i2c_prepare -> geni_i2c_start_write/read -> event/timeout)
// but does not program the controller yet: the engine firmware hand-off,
// clock vote and TLMM routing still have to be mapped from the device.
#pragma once

#include <stdint.h>

struct geni_i2c {
	uint64_t base;          // GENI I2C controller MMIO base (0xa94000 on kona)
	uint32_t clock_hz;      // bus clock requested from the GCC/QUP vote
	uint8_t  slave;         // 7-bit slave address (0x48 for the S6SY791)
	uint8_t  state;         // idle=0, armed=1, busy=2, done=3, error=4
};

// Prepare the engine: clock vote, SE_GENI state and the packed I2C config.
// Returns 0 when the skeleton accepted the request, -1 when the transport is
// not implemented yet (the current bring-up answer).
int geni_i2c_prepare(struct geni_i2c *i2c, uint64_t base, uint32_t clock_hz,
    uint8_t slave);

// Start one transfer.  The real implementation writes SE_GENI_M_CMD0 and waits
// for the M_COMMAND_DONE interrupt; the skeleton only records and logs it.
int geni_i2c_start_write(struct geni_i2c *i2c, const uint8_t *bytes,
    uint32_t length);
int geni_i2c_start_read(struct geni_i2c *i2c, uint8_t *bytes, uint32_t length);

// Interrupt and timeout completion hooks (the geni_i2c_event/timeout names
// used by AppleARMBacklight/GeniI2c.h in the reference package).
void geni_i2c_event(struct geni_i2c *i2c, uint32_t status);
void geni_i2c_timeout(struct geni_i2c *i2c);
