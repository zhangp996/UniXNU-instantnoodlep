// SPDX-License-Identifier: BSD-2-Clause-Patent
// GENI I2C transport skeleton for the IN2020 touch path (see GeniI2c.h).
#include "GeniI2c.h"

#include <pexpert/pexpert.h>

int
geni_i2c_prepare(struct geni_i2c *i2c, uint64_t base, uint32_t clock_hz,
    uint8_t slave)
{
	if (i2c == 0) {
		return -1;
	}
	i2c->base = base;
	i2c->clock_hz = clock_hz;
	i2c->slave = slave;
	i2c->state = 0;
	kprintf("geni-i2c: prepare base=0x%llx slave=0x%02x clock=%u Hz; "
	    "SE firmware hand-off and clock vote not implemented\n",
	    (unsigned long long)base, slave, clock_hz);
	return -1;
}

int
geni_i2c_start_write(struct geni_i2c *i2c, const uint8_t *bytes, uint32_t length)
{
	if (i2c == 0 || bytes == 0 || length == 0) {
		return -1;
	}
	i2c->state = 2;
	kprintf("geni-i2c: start_write slave=0x%02x len=%u; transport not "
	    "implemented (no SE_GENI_M_CMD0 write)\n", i2c->slave, length);
	i2c->state = 4;
	return -1;
}

int
geni_i2c_start_read(struct geni_i2c *i2c, uint8_t *bytes, uint32_t length)
{
	if (i2c == 0 || bytes == 0 || length == 0) {
		return -1;
	}
	i2c->state = 2;
	kprintf("geni-i2c: start_read slave=0x%02x len=%u; transport not "
	    "implemented (no SE_GENI_S_CMD0 write)\n", i2c->slave, length);
	i2c->state = 4;
	return -1;
}

void
geni_i2c_event(struct geni_i2c *i2c, uint32_t status)
{
	if (i2c == 0) {
		return;
	}
	i2c->state = (status == 0u) ? 3u : 4u;
	kprintf("geni-i2c: event status=0x%08x state=%u\n", status, i2c->state);
}

void
geni_i2c_timeout(struct geni_i2c *i2c)
{
	if (i2c == 0) {
		return;
	}
	i2c->state = 4;
	kprintf("geni-i2c: timeout slave=0x%02x state=4\n", i2c->slave);
}
