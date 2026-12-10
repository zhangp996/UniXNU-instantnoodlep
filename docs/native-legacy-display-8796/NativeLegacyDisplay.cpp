// SPDX-License-Identifier: BSD-2-Clause-Patent
// 8796 NativeLegacyDisplay: 168 IOService slots + 170 opaque guards, object 0x1660.
#include "OriginalLegacyFramebufferABI.h"
#include <IOKit/IOLib.h>
#include <pexpert/pexpert.h>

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

	if (provider && !IOService::start(provider)) {
		return false;
	}
	if (!PE_current_console(&video) || !video.v_baseAddr || !video.v_width ||
	    !video.v_height || video.v_depth != 32) {
		IOLog("kona legacy-display: no 32-bit GOP scanout\n");
		return false;
	}
	setProperty("IOFramebuffer", true);
	setProperty("IOFBSize", (unsigned long long)video.v_width * video.v_height * 4, 64);
	setProperty("IOFBWidth", (unsigned long long)video.v_width, 32);
	setProperty("IOFBHeight", (unsigned long long)video.v_height, 32);
	setProperty("IOFBRowBytes", (unsigned long long)video.v_rowBytes, 32);
	registerService();
	IOLog("kona legacy-display: registered class=NativeLegacyDisplay name=%s base=0x%lx %lux%lu stride=%lu\n",
	    getName() ? getName() : "?", (unsigned long)video.v_baseAddr,
	    (unsigned long)video.v_width, (unsigned long)video.v_height,
	    (unsigned long)video.v_rowBytes);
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

extern "C" void native_legacy_display_late_probe(void);

extern "C" void
native_legacy_display_late_probe(void)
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
	if (!gKonaLegacyDisplay->start(nullptr)) {
		IOLog("kona legacy-display: start failed (color-bar fallback)\n");
	}
}
