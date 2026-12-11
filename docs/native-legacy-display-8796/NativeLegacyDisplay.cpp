// SPDX-License-Identifier: BSD-2-Clause-Patent
// 8796 NativeLegacyDisplay: 168 IOService slots + 170 opaque guards, object 0x1660.
#include "OriginalLegacyFramebufferABI.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOPlatformExpert.h>
#include <pexpert/pexpert.h>

/*
 * boot-ufs52g: the color-bar probe (osfmk/kern/kona_display.c) reads the
 * DarwinBoot handover from boot_args->Video, and that read succeeded on the
 * IN2020 (base=0x9c000000 1080x2376 stride=4320 depth=32 display=1).  The
 * provider used to re-derive the same values through PE_current_console(),
 * whose return value is 0 on success (it unconditionally copies
 * PE_state.video), so "!PE_current_console(&video)" was always true and the
 * provider reported "no 32-bit GOP scanout" even though the geometry was
 * valid.  Ask the color-bar reader for the geometry instead: one source, one
 * set of field masks, and the two paths can never disagree again.
 *
 * The second half of the same misjudgement: a late-created service is detached,
 * so registerService() used to log "not registry member" and publish nothing.
 * The creator now attaches the service to the platform expert first (the same
 * pattern the other late services use), so registration and the registry
 * snapshot actually happen.
 */
extern "C" int kona_display_read_geometry(uintptr_t *base, unsigned *width,
    unsigned *height, unsigned *stride, unsigned *depth, unsigned *rotate,
    unsigned *display);

extern "C" uintptr_t
kona_legacy_guard(unsigned slot)
{
	static uint64_t seen[6] = {};
	uint64_t bit = 1ull << (slot & 63);

	if (slot < 338 && !(seen[slot >> 6] & bit)) {
		seen[slot >> 6] |= bit;
		IOLog("kona legacy-display: unclassified slot=%u called\n", slot);
	}
	return 0;
}

OSDefineMetaClassAndStructors(NativeLegacyDisplay, IOService)

bool
NativeLegacyDisplay::init(OSDictionary *properties)
{
	return IOService::init(properties);
}

void
NativeLegacyDisplay::free()
{
	IOService::free();
}

IOReturn
NativeLegacyDisplay::setProperties(OSObject *properties)
{
	return IOService::setProperties(properties);
}

void
NativeLegacyDisplay::systemWillShutdown(IOOptionBits options)
{
	IOService::systemWillShutdown(options);
}

IOService *
NativeLegacyDisplay::probe(IOService *provider, SInt32 *score)
{
	return IOService::probe(provider, score);
}

bool
NativeLegacyDisplay::start(IOService *provider)
{
	PE_Video video = {};
	uintptr_t base = 0;
	unsigned width = 0, height = 0, stride = 0, depth = 0, rotate = 0, display = 0;
	int console_ret;
	int usable;

	if (provider && !IOService::start(provider)) {
		return false;
	}
	/* PE_current_console() copies PE_state.video and returns 0 on success; the
	 * copy is kept for the parsed v_offset/v_length evidence only, never as the
	 * success test. */
	console_ret = PE_current_console(&video);
	usable = kona_display_read_geometry(&base, &width, &height, &stride,
	    &depth, &rotate, &display);
	/* Print every precondition's actual value before deciding: a silent
	 * refusal is what made the ufs52f misjudgement invisible. */
	IOLog("kona legacy-display: geometry console_ret=%d base=0x%lx width=%u height=%u stride=%u depth=%u rotate=%u display=%u offset=%lu length=%lu\n",
	    console_ret, (unsigned long)base, width, height, stride, depth,
	    rotate, display, (unsigned long)video.v_offset,
	    (unsigned long)video.v_length);
	IOLog("kona legacy-display: condition base!=0=%d w!=0=%d h!=0=%d stride!=0=%d depth==32=%d rotate==0=%d stride>=w*4=%d display!=0=%d\n",
	    base != 0, width != 0, height != 0, stride != 0, depth == 32,
	    rotate == 0, (uint64_t)stride >= (uint64_t)width * 4u, display != 0);
	if (!usable) {
		IOLog("kona legacy-display: no 32-bit GOP scanout (base=0x%lx %ux%u stride=%u depth=%u rotate=%u display=%u)\n",
		    (unsigned long)base, width, height, stride, depth, rotate,
		    display);
		return false;
	}
	setProperty("IOFramebuffer", true);
	setProperty("IOFBSize", (unsigned long long)width * height * 4, 64);
	setProperty("IOFBWidth", (unsigned long long)width, 32);
	setProperty("IOFBHeight", (unsigned long long)height, 32);
	setProperty("IOFBRowBytes", (unsigned long long)stride, 32);
	registerService();
	IOLog("kona legacy-display: registered class=NativeLegacyDisplay name=%s base=0x%lx %ux%u stride=%u depth=%u\n",
	    getName() ? getName() : "?", (unsigned long)base, width, height,
	    stride, depth);
	return true;
}

void
NativeLegacyDisplay::stop(IOService *provider)
{
	IOService::stop(provider);
}

IOWorkLoop *
NativeLegacyDisplay::getWorkLoop() const
{
	return IOService::getWorkLoop();
}

IOReturn
NativeLegacyDisplay::newUserClient(task_t task, void *security, UInt32 type, IOUserClient **client)
{
	return kIOReturnUnsupported;
}

IOReturn
NativeLegacyDisplay::setPowerState(unsigned long ordinal, IOService *device)
{
	return kIOReturnSuccess;
}

static NativeLegacyDisplay *gKonaLegacyDisplay;

extern "C" void native_legacy_display_probe(void);
extern "C" void native_legacy_display_late_probe(void);

static void
kona_legacy_display_create(void)
{
	if (gKonaLegacyDisplay) {
		return;
	}
	gKonaLegacyDisplay = new NativeLegacyDisplay;
	if (!gKonaLegacyDisplay) {
		IOLog("kona legacy-display: allocation failed\n");
		return;
	}
	if (!gKonaLegacyDisplay->init(nullptr)) {
		IOLog("kona legacy-display: init failed\n");
		gKonaLegacyDisplay->release();
		gKonaLegacyDisplay = nullptr;
		return;
	}
	/* A late-created service is not a registry member yet and
	 * registerService() refuses detached nodes ("not registry member at
	 * registerService()").  Attach to the platform expert first, the way the
	 * other late services in this port do. */
	gKonaLegacyDisplay->setName("NativeLegacyDisplay");
	if (!gKonaLegacyDisplay->attach(IOService::getPlatform())) {
		IOLog("kona legacy-display: attach to platform failed\n");
		gKonaLegacyDisplay->release();
		gKonaLegacyDisplay = nullptr;
		return;
	}
	if (!gKonaLegacyDisplay->start(nullptr)) {
		IOLog("kona legacy-display: start failed (color-bar fallback)\n");
	}
}

extern "C" void
native_legacy_display_probe(void)
{
	kona_legacy_display_create();
}

extern "C" void
native_legacy_display_late_probe(void)
{
	kona_legacy_display_create();
}
