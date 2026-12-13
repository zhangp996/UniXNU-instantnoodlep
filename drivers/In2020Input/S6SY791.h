// SPDX-License-Identifier: BSD-2-Clause-Patent
// S6SY791 touch protocol skeleton.
//
// The OnePlus 8 Pro (IN2020) uses a Samsung S6SY791 controller on GENI I2C
// (address 0x48, IRQ TLMM 39, reset TLMM 38, 17x38 TX/RX).  The protocol is
// not the Novatek NT36532 protocol carried by the official ShengNovatekTouch
// component, so this file only fixes the report layout and the log markers the
// full driver will publish; identification and firmware upload are pending.
#pragma once

#include <stdint.h>

#define S6SY791_I2C_ADDRESS 0x48u
#define S6SY791_MAX_CONTACTS 10u

struct s6sy791_contact {
	uint16_t x;
	uint16_t y;
	uint8_t  id;
	uint8_t  pressure;
};

struct s6sy791_report {
	uint32_t count;
	struct s6sy791_contact contacts[S6SY791_MAX_CONTACTS];
	uint8_t  checksum_ok;
};

// Decode one raw report frame (header 0x5a + contact records + checksum).
// Returns 0 and fills out on a structurally valid frame, -1 when the transport
// has not delivered a frame yet or the frame is malformed.  The skeleton
// validates the length and the trailing checksum only.
int s6sy791_decode_report(const uint8_t *frame, uint32_t length,
    struct s6sy791_report *out);

const char *s6sy791_layer_name(void);
