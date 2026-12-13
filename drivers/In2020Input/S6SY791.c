// SPDX-License-Identifier: BSD-2-Clause-Patent
// S6SY791 touch protocol skeleton (see S6SY791.h).
#include "S6SY791.h"

#include <pexpert/pexpert.h>

const char *
s6sy791_layer_name(void)
{
	return "s6sy791";
}

int
s6sy791_decode_report(const uint8_t *frame, uint32_t length,
    struct s6sy791_report *out)
{
	uint8_t checksum = 0;
	uint32_t index;

	if (frame == 0 || out == 0 || length < 3u) {
		kprintf("s6sy791: no frame (len=%u); bus layer has not delivered "
		    "one yet\n", length);
		return -1;
	}
	for (index = 0; index + 1u < length; index++) {
		checksum = (uint8_t)(checksum + frame[index]);
	}
	out->checksum_ok = (checksum == frame[length - 1u]) ? 1u : 0u;
	out->count = (length >= 2u) ? (uint32_t)(frame[1] & 0x0fu) : 0u;
	if (out->count > S6SY791_MAX_CONTACTS) {
		out->count = S6SY791_MAX_CONTACTS;
	}
	for (index = 0; index < out->count; index++) {
		out->contacts[index].id = (uint8_t)index;
		out->contacts[index].x = 0;
		out->contacts[index].y = 0;
		out->contacts[index].pressure = 0;
	}
	kprintf("s6sy791: report frame len=%u contacts=%u checksum=%s; "
	    "coordinate/ID decoding and firmware upload pending\n",
	    length, out->count, out->checksum_ok ? "ok" : "bad");
	return out->checksum_ok ? 0 : -1;
}
