// SPDX-License-Identifier: BSD-2-Clause-Patent
// 8796 NativeLegacyDisplay: 168 IOService slots + 170 opaque guards, object 0x1660.
#include "OriginalLegacyFramebufferABI.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOPlatformExpert.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSObject.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/c++/OSString.h>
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
	{
		const OSSymbol *ioClass = OSSymbol::withCString("IOMobileFramebufferLegacy");

		if (ioClass) {
			setProperty("IOClass", ioClass);
			ioClass->release();
		}
	}
	registerService();
	{
		const OSSymbol *ioClass = OSSymbol::withCString("IOMobileFramebufferLegacy");

		if (ioClass) {
			setProperty("IOClass", ioClass);
			ioClass->release();
		}
	}
	IOLog("kona legacy-display: registered class=NativeLegacyDisplay name=%s base=0x%lx %ux%u stride=%u depth=%u\n",
	    getName() ? getName() : "?", (unsigned long)base, width, height,
	    stride, depth);
	IOLog("kona legacy-display: published as class=IOMobileFramebufferLegacy real=NativeLegacyDisplay name=%s\n",
	    getName() ? getName() : "?");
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
	IOLog("kona legacy-display: newUserClient type=%u rv=0x%x client=%p\n",
	    type, kr, client ? (void *)*client : nullptr);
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


/*
 * boot-ufs52k: FrontBoard/WindowServer find the display service by class name
 * ("IOMobileFramebuffer" / "IOMobileFramebufferLegacy").  IOServiceMatching()
 * enumerates instances of that metaclass and its subclasses, so a lookalike
 * with a different meta class (NativeLegacyDisplay) is invisible no matter what
 * IOClass property it carries.  Publish a genuine IOMobileFramebufferLegacy
 * instance instead: the metaclass only exists after the audit starts
 * IOMobileGraphicsFamily, so kona_display.c calls this after kona_display_audit.
 * Its vtable is the original one, so newUserClient (slot 141) is the real
 * implementation.
 */
extern "C" void
native_legacy_display_publish(void)
{
	static int published;
	const OSMetaClass *meta;
	OSObject *object;
	IOService *service;
	uintptr_t base = 0;
	unsigned width = 0, height = 0, stride = 0, depth = 0, rotate = 0, display = 0;
	int usable;

	if (published) {
		return;
	}
	published = 1;
	meta = kona_meta_class("IOMobileFramebufferLegacy");
	IOLog("kona legacy-display: publish original class=IOMobileFramebufferLegacy meta=%p\n",
	    (void *)meta);
	if (!meta) {
		IOLog("kona legacy-display: publish missing class=IOMobileFramebufferLegacy (meta=0x0); fallback stays\n");
		return;
	}
	object = meta->alloc();
	IOLog("kona legacy-display: publish alloc=%p\n", (void *)object);
	if (!object) {
		IOLog("kona legacy-display: publish alloc=null class=IOMobileFramebufferLegacy (abstract structors); fallback stays\n");
		return;
	}
	service = OSDynamicCast(IOService, object);
	if (!service) {
		IOLog("kona legacy-display: publish object=%p is not an IOService (leaked)\n",
		    (void *)object);
		return;
	}
	IOLog("kona legacy-display: publish instance class=%s object=%p vptr=0x%lx\n",
	    service->getMetaClass()->getClassName(), (void *)service,
	    *(unsigned long *)(void *)service);
	if (!service->init(nullptr)) {
		IOLog("kona legacy-display: publish init failed class=%s (object leaked)\n",
		    service->getMetaClass()->getClassName());
		return;
	}
	usable = kona_display_read_geometry(&base, &width, &height, &stride,
	    &depth, &rotate, &display);
	service->setName("IOMobileFramebufferLegacy");
	{
		const OSSymbol *ioClass = OSSymbol::withCString("IOMobileFramebufferLegacy");

		if (ioClass) {
			service->setProperty("IOClass", ioClass);
			ioClass->release();
		}
	}
	service->setProperty("IOFramebuffer", true);
	if (usable) {
		service->setProperty("IOFBSize",
		    (unsigned long long)width * height * 4, 64);
		service->setProperty("IOFBWidth", (unsigned long long)width, 32);
		service->setProperty("IOFBHeight", (unsigned long long)height, 32);
		service->setProperty("IOFBRowBytes", (unsigned long long)stride, 32);
	}
	if (!service->attach(IOService::getPlatform())) {
		IOLog("kona legacy-display: publish attach failed class=%s (object leaked)\n",
		    service->getMetaClass()->getClassName());
		return;
	}
	/* Deliberately no original start(): it refuses without the real display
	 * node/IOSurface; registerService() only needs the attached node. */
	service->IOService::start(IOService::getPlatform());
	service->registerService();
	{
		OSObject *prop = service->getProperty("IOClass");
		const char *cls = "?";
		OSString *str = OSDynamicCast(OSString, prop);
		OSSymbol *sym = OSDynamicCast(OSSymbol, prop);

		if (str) {
			cls = str->getCStringNoCopy();
		} else if (sym) {
			cls = sym->getCStringNoCopy();
		}
		IOLog("kona legacy-display: published as class=%s real=%s object=%p name=%s\n",
		    cls, service->getMetaClass()->getClassName(), (void *)service,
		    service->getName() ? service->getName() : "?");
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
