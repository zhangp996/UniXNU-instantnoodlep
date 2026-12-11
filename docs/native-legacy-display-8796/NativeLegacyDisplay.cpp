// SPDX-License-Identifier: BSD-2-Clause-Patent
/*
 * boot-ufs52m: kernel-owned display class-name chain.
 *
 * ufs52l's raw clone (allocated 0x1660 + copied original vtable) crashed in a
 * later original method read, so this round registers real C++ classes with the
 * original names and publishes a real instance of our own IOMobileFramebufferLegacy:
 *
 *     IOMobileFramebuffer : IOService
 *     IOMobileFramebufferService : IOMobileFramebuffer
 *     IOMobileFramebufferLegacy : IOMobileFramebufferService   (0x1660, 338 slots)
 *
 * IOServiceMatching("IOMobileFramebuffer") enumerates instances of that
 * metaclass and its subclasses, so this instance becomes visible to FrontBoard
 * without loading the Apple IOMobileGraphicsFamily kext (its names stay free;
 * loading it would be a duplicate-class panic).  No original kext code runs.
 */
#include "OriginalLegacyFramebufferABI.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IORegistryEntry.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSObject.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/c++/OSString.h>
#include <pexpert/pexpert.h>

extern "C" int proc_selfpid(void);
extern "C" void proc_selfname(char *buf, int size);

/* The color-bar probe's single reader of the DarwinBoot scanout. */
extern "C" int kona_display_read_geometry(uintptr_t *base, unsigned *width,
    unsigned *height, unsigned *stride, unsigned *depth, unsigned *rotate,
    unsigned *display);

static constexpr uintptr_t kKonaUserClientClassRef = 0xfffffff00601fdc8;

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

/* The 9 pure vtable slots of the original class; never panic. */
extern "C" uintptr_t
kona_legacy_abstract(unsigned slot)
{
	static uint32_t seen;
	unsigned bit = slot % 32;

	if (!(seen & (1u << bit))) {
		seen |= 1u << bit;
		IOLog("kona legacy-display: abstract slot=%u called\n", slot);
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

OSDefineMetaClassAndStructors(IOMobileFramebuffer, IOService)
OSDefineMetaClassAndStructors(IOMobileFramebufferService, IOMobileFramebuffer)
OSDefineMetaClassAndStructors(IOMobileFramebufferLegacy, IOMobileFramebufferService)

bool
IOMobileFramebufferLegacy::init(OSDictionary *properties)
{
	return IOService::init(properties);
}

void
IOMobileFramebufferLegacy::free()
{
	IOService::free();
}

IOReturn
IOMobileFramebufferLegacy::setProperties(OSObject *properties)
{
	IOLog("kona legacy-display: setProperties(%p) type=%s\n", properties,
	    properties ? properties->getMetaClass()->getClassName() : "null");
	return IOService::setProperties(properties);
}

void
IOMobileFramebufferLegacy::systemWillShutdown(IOOptionBits options)
{
	IOLog("kona legacy-display: systemWillShutdown(0x%x)\n", options);
	IOService::systemWillShutdown(options);
}

IOService *
IOMobileFramebufferLegacy::probe(IOService *provider, SInt32 *score)
{
	return IOService::probe(provider, score);
}

bool
IOMobileFramebufferLegacy::start(IOService *provider)
{
	uintptr_t base = 0;
	unsigned width = 0, height = 0, stride = 0, depth = 0, rotate = 0, display = 0;
	int usable;

	if (provider && !IOService::start(provider)) {
		return false;
	}
	usable = kona_display_read_geometry(&base, &width, &height, &stride,
	    &depth, &rotate, &display);
	IOLog("kona legacy-display: geometry base=0x%lx width=%u height=%u stride=%u depth=%u rotate=%u display=%u usable=%d\n",
	    (unsigned long)base, width, height, stride, depth, rotate, display,
	    usable);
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
	IOLog("kona legacy-display: registered class=IOMobileFramebufferLegacy name=%s base=0x%lx %ux%u stride=%u depth=%u\n",
	    getName() ? getName() : "?", (unsigned long)base, width, height,
	    stride, depth);
	IOLog("kona legacy-display: instance class=%s meta=%p vptr=0x%lx super=%s\n",
	    getMetaClass()->getClassName(), (void *)getMetaClass(),
	    *(unsigned long *)(void *)this,
	    (getMetaClass()->getSuperClass() &&
	    getMetaClass()->getSuperClass()->getClassName()) ?
	    getMetaClass()->getSuperClass()->getClassName() : "?");
	return true;
}

void
IOMobileFramebufferLegacy::stop(IOService *provider)
{
	IOLog("kona legacy-display: stop(provider=%p)\n", provider);
	IOService::stop(provider);
}

IOWorkLoop *
IOMobileFramebufferLegacy::getWorkLoop() const
{
	return IOService::getWorkLoop();
}

IOReturn
IOMobileFramebufferLegacy::newUserClient(task_t task, void *security, UInt32 type, IOUserClient **client)
{
	IOReturn kr = kIOReturnUnsupported;
	unsigned enabled = 0;
	const OSMetaClass *userClientMeta;
	uintptr_t classRef;

	PE_parse_boot_argn("legacy-userclient", &enabled, sizeof(enabled));
	if (client) {
		*client = nullptr;
	}
	userClientMeta = kona_meta_class("IOMobileFramebufferUserClient");
	classRef = *(const uintptr_t *)kKonaUserClientClassRef;
	IOLog("kona legacy-display: newUserClient type=%u rv=0x%x client=%p enabled=%u user-client-meta=%p static-ref=0x%lx\n",
	    type, kr, client ? (void *)*client : nullptr, enabled,
	    (void *)userClientMeta, (unsigned long)classRef);
	if (enabled && userClientMeta &&
	    classRef > 0xfffffff000000000ULL && classRef < 0xfffffff008000000ULL) {
		/* Only reachable if the original family was started; it is not in
		 * this boot, so this documents the missing pieces instead of
		 * jumping into uninitialised original code. */
		IOLog("kona legacy-display: newUserClient original path present but not invoked (class-name chain build)\n");
	}
	return kr;
}

IOReturn
IOMobileFramebufferLegacy::setPowerState(unsigned long ordinal, IOService *device)
{
	IOLog("kona legacy-display: setPowerState(%lu, %p)\n", ordinal,
	    (void *)device);
	return kIOReturnSuccess;
}

static IOMobileFramebufferLegacy *gKonaLegacyDisplay;

extern "C" void native_legacy_display_probe(void);
extern "C" void native_legacy_display_late_probe(void);
extern "C" void native_legacy_display_publish(void);

static void
kona_legacy_create(void)
{
	IOMobileFramebufferLegacy *service;

	if (gKonaLegacyDisplay) {
		return;
	}
	service = new IOMobileFramebufferLegacy;
	if (!service) {
		IOLog("kona legacy-display: allocation failed\n");
		return;
	}
	if (!service->init(nullptr)) {
		IOLog("kona legacy-display: init failed\n");
		service->release();
		return;
	}
	service->setName("IOMobileFramebufferLegacy");
	if (!service->attach(IOService::getPlatform())) {
		IOLog("kona legacy-display: attach to platform failed\n");
		service->release();
		return;
	}
	gKonaLegacyDisplay = service;
	if (!service->start(nullptr)) {
		IOLog("kona legacy-display: start failed (color-bar fallback)\n");
	}
}

static int
kona_findable(IOService *service, const char *class_name, int *count)
{
	OSDictionary *dict;
	OSIterator *iter;
	OSObject *object;
	int found = 0;

	*count = 0;
	dict = IOService::serviceMatching(class_name, NULL);
	if (dict == NULL) {
		return 0;
	}
	iter = IOService::getMatchingServices(dict);
	if (iter != NULL) {
		while ((object = iter->getNextObject()) != NULL) {
			(*count)++;
			if (object == (OSObject *)service) {
				found = 1;
			}
		}
		iter->release();
	}
	dict->release();
	return found;
}

static void
kona_dump_entry(IORegistryEntry *entry, unsigned depth, unsigned *seen)
{
	OSIterator *iter;
	OSObject *object;

	if (!entry || depth > 12 || !seen || *seen >= 48) {
		return;
	}
	iter = entry->getChildIterator(gIOServicePlane);
	if (!iter) {
		return;
	}
	while ((object = iter->getNextObject()) != NULL && *seen < 48) {
		IORegistryEntry *child = OSDynamicCast(IORegistryEntry, object);
		const OSMetaClass *meta;

		if (!child) {
			continue;
		}
		meta = child->getMetaClass();
		IOLog("kona plane: depth=%u class=%s name=%s\n", depth + 1,
		    (meta && meta->getClassName()) ? meta->getClassName() : "?",
		    child->getName() ? child->getName() : "?");
		(*seen)++;
		kona_dump_entry(child, depth + 1, seen);
	}
	iter->release();
}

extern "C" void
native_legacy_display_publish(void)
{
	static int published;
	const char *names[3] = {
		"IOMobileFramebuffer", "IOMobileFramebufferService",
		"IOMobileFramebufferLegacy"
	};
	int i, count_parent = 0, count_legacy = 0;
	int found_parent = 0, found_legacy = 0;

	if (published) {
		return;
	}
	published = 1;

	for (i = 0; i < 3; i++) {
		const OSMetaClass *meta = kona_meta_class(names[i]);
		const OSMetaClass *super = meta ? meta->getSuperClass() : NULL;

		if (!meta) {
			IOLog("kona legacy-display: class name=%s meta=0x0\n",
			    names[i]);
		} else {
			IOLog("kona legacy-display: class name=%s meta=%p size=0x%x super=%s\n",
			    names[i], (void *)meta, meta->getClassSize(),
			    (super && super->getClassName()) ?
			    super->getClassName() : "none");
		}
	}

	if (!gKonaLegacyDisplay) {
		IOLog("kona legacy-display: classchain instance=0x0 (creation failed)\n");
		return;
	}
	{
		char path[160];
		int length = (int)sizeof(path);

		path[0] = '\0';
		(void)gKonaLegacyDisplay->getPath(path, &length, gIOServicePlane);
		IOLog("kona legacy-display: classchain instance=%p class=%s meta=%p vptr=0x%lx path=%s\n",
		    (void *)gKonaLegacyDisplay,
		    gKonaLegacyDisplay->getMetaClass()->getClassName(),
		    (void *)gKonaLegacyDisplay->getMetaClass(),
		    *(unsigned long *)(void *)gKonaLegacyDisplay,
		    path[0] ? path : "?");
	}
	found_parent = kona_findable(gKonaLegacyDisplay, "IOMobileFramebuffer",
	    &count_parent);
	found_legacy = kona_findable(gKonaLegacyDisplay,
	    "IOMobileFramebufferLegacy", &count_legacy);
	IOLog("kona legacy-display: classchain findable IOMobileFramebuffer=%d(%d) IOMobileFramebufferLegacy=%d(%d)\n",
	    found_parent, count_parent, found_legacy, count_legacy);
	if (!found_parent && !found_legacy) {
		unsigned seen = 0;

		IOLog("kona legacy-display: classchain not matchable; gIOServicePlane dump:\n");
		kona_dump_entry(IORegistryEntry::getRegistryRoot(), 0, &seen);
		IOLog("kona legacy-display: classchain plane entries=%u\n", seen);
	}
}

extern "C" void
native_legacy_display_probe(void)
{
	kona_legacy_create();
}

extern "C" void
native_legacy_display_late_probe(void)
{
	kona_legacy_create();
}
