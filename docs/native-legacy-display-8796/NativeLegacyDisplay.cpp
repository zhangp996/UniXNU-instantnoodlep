// SPDX-License-Identifier: BSD-2-Clause-Patent
// 8796 NativeLegacyDisplay: 168 IOService slots + 170 opaque guards, object 0x1660.
#include "OriginalLegacyFramebufferABI.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOPlatformExpert.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSObject.h>
#include <libkern/c++/OSSymbol.h>
#include <pexpert/pexpert.h>

extern "C" int proc_selfpid(void);
extern "C" void proc_selfname(char *buf, int size);

/*
 * boot-ufs52h: the provider is registered (ufs52g) but SpringBoard still has no
 * display.  This round makes slot 141 (the original newUserClient, confirmed in
 * the prelinked 8796 vtable) run the original implementation, so the userspace
 * open reaches the original IOMobileFramebufferUserClient; every legacy slot the
 * user client then calls is reported by the guard with the caller address and
 * the calling process.  That is the evidence table for the real present path.
 *
 * The original vtable is part of this prelinked kernel image at a fixed link
 * address (the port has no runtime slide), so slot 141 is read from
 * kOriginalVtable.  The recorded address from the ABI audit is kept as a
 * cross-check/fallback.
 */
static constexpr unsigned kKonaNewUserClientSlot = 141;
static constexpr uintptr_t kKonaRecordedNewUserClient = 0xfffffff004e44840;
/* Original newUserClient's static user client class: [0xfffffff00601f000+0xdc8]. */
static constexpr uintptr_t kKonaUserClientClassRef = 0xfffffff00601fdc8;

/* The color-bar probe's single reader of the DarwinBoot scanout (ufs52g). */
extern "C" int kona_display_read_geometry(uintptr_t *base, unsigned *width,
    unsigned *height, unsigned *stride, unsigned *depth, unsigned *rotate,
    unsigned *display);

extern "C" uintptr_t
kona_legacy_guard(unsigned slot, uintptr_t callee)
{
	static uint64_t seen[6] = {};
	uint64_t bit = 1ull << (slot & 63);

	if (slot < 338 && !(seen[slot >> 6] & bit)) {
		char comm[32] = {};

		seen[slot >> 6] |= bit;
		proc_selfname(comm, sizeof(comm));
		IOLog("kona legacy-display: unclassified slot=%u callee=0x%lx pid=%d comm=%s\n",
		    slot, (unsigned long)callee, proc_selfpid(),
		    comm[0] ? comm : "?");
	}
	return 0;
}

static const OSMetaClass *
kona_meta_class(const char *name)
{
	const OSSymbol *symbol = OSSymbol::withCString(name);
	const OSMetaClass *meta;

	if (!symbol) {
		return nullptr;
	}
	meta = OSMetaClass::getMetaClassWithName(symbol);
	symbol->release();
	return meta;
}

/* The original IOMobileFramebufferLegacy vtable is in the prelinked image at a
 * fixed address.  Only return a value that looks like kernel text; a zero or a
 * data address must never be called. */
static uintptr_t
kona_original_slot(unsigned slot)
{
	uintptr_t vtable = NativeLegacyDisplay::kOriginalVtable;
	uintptr_t fn;

	if (slot >= NativeLegacyDisplay::kVirtualEntries) {
		return 0;
	}
	fn = ((const uintptr_t *)vtable)[slot];
	if (fn <= 0xfffffff000000000ULL || fn >= 0xfffffff008000000ULL) {
		return 0;
	}
	return fn;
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
	IOLog("kona legacy-display: setProperties(%p) type=%s\n", properties,
	    properties ? properties->getMetaClass()->getClassName() : "null");
	return IOService::setProperties(properties);
}

void
NativeLegacyDisplay::systemWillShutdown(IOOptionBits options)
{
	IOLog("kona legacy-display: systemWillShutdown(0x%x)\n", options);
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
	IOLog("kona legacy-display: stop(provider=%p)\n", provider);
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
	const OSMetaClass *userClientMeta;
	OSObject *classProp;
	uintptr_t original;
	uintptr_t classRef;
	IOReturn kr;
	/* Safe default: the guard behaviour.  The ufs52h payload passes
	 * legacy-userclient=1 to run the original slot 141; dropping that payload
	 * argument restores the guards without touching the archive. */
	unsigned enabled = 0;
	char comm[32] = {};

	proc_selfname(comm, sizeof(comm));
	PE_parse_boot_argn("legacy-userclient", &enabled, sizeof(enabled));
	original = kona_original_slot(kKonaNewUserClientSlot);
	if (!original) {
		original = kKonaRecordedNewUserClient;
	}
	IOLog("kona legacy-display: newUserClient enter task=%p type=%u handler=%p pid=%d comm=%s original=0x%lx recorded=0x%lx enabled=%u\n",
	    (void *)task, type, (void *)client, proc_selfpid(),
	    comm[0] ? comm : "?", (unsigned long)original,
	    (unsigned long)kKonaRecordedNewUserClient, enabled);
	if (client) {
		*client = nullptr;
	}
	if (!enabled) {
		IOLog("kona legacy-display: newUserClient disabled (legacy-userclient=0)\n");
		return kIOReturnUnsupported;
	}
	if (!original) {
		IOLog("kona legacy-display: newUserClient no original implementation\n");
		return kIOReturnUnsupported;
	}
	/* Name the missing pieces before the call, so a failure is attributable. */
	userClientMeta = kona_meta_class("IOMobileFramebufferUserClient");
	classProp = getProperty("IOUserClientClass");
	classRef = *(const uintptr_t *)kKonaUserClientClassRef;
	IOLog("kona legacy-display: newUserClient user-client-class meta=%p size=0x%x name=%s\n",
	    (void *)userClientMeta,
	    userClientMeta ? userClientMeta->getClassSize() : 0,
	    (userClientMeta && userClientMeta->getClassName()) ?
	    userClientMeta->getClassName() : "none");
	IOLog("kona legacy-display: newUserClient static-class-ref=0x%lx IOUserClientClass=%s\n",
	    (unsigned long)classRef,
	    classProp ? classProp->getMetaClass()->getClassName() : "none");
	/* The original function dereferences the static class object without a null
	 * check.  If IOMobileGraphicsFamily was not started, its metaclass object is
	 * still zero and the call would fault; refuse instead and name the missing
	 * class. */
	if (!userClientMeta) {
		IOLog("kona legacy-display: newUserClient IOMobileFramebufferUserClient meta missing (IOMobileGraphicsFamily not started); refusing original call\n");
		return kIOReturnUnsupported;
	}
	if (classRef <= 0xfffffff000000000ULL || classRef >= 0xfffffff008000000ULL) {
		IOLog("kona legacy-display: newUserClient static class ref=0x%lx not a kernel object; refusing original call\n",
		    (unsigned long)classRef);
		return kIOReturnUnsupported;
	}
	{
		typedef IOReturn (*KonaOriginalNewUserClient)(IOService *, task_t,
		    void *, UInt32, IOUserClient **);

		kr = ((KonaOriginalNewUserClient)original)(this, task, security,
		    type, client);
	}
	if (kr == kIOReturnSuccess && client && *client) {
		IOLog("kona legacy-display: newUserClient created class=%s object=%p vptr=0x%lx\n",
		    (*client)->getMetaClass()->getClassName(), (void *)*client,
		    *(unsigned long *)(void *)*client);
	} else {
		IOLog("kona legacy-display: newUserClient original returned 0x%x client=%p (0xe00002c9 = class alloc/initWithTask/attach/start refused)\n",
		    kr, client ? (void *)*client : nullptr);
	}
	return kr;
}

IOReturn
NativeLegacyDisplay::setPowerState(unsigned long ordinal, IOService *device)
{
	IOLog("kona legacy-display: setPowerState(%lu, %p)\n", ordinal,
	    (void *)device);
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
