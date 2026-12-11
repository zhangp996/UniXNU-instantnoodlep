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

/*
 * boot-ufs52o: minimal display user client.  The Apple kext is not loaded, so
 * IOMobileFramebufferUserClient does not exist; backboardd used to get
 * kIOReturnUnsupported from newUserClient and concluded there is no display.
 * This client records the selector sequence backboardd uses.
 */
class KonaFramebufferUserClient : public IOUserClient {
	OSDeclareDefaultStructors(KonaFramebufferUserClient)
public:
	IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *arguments,
	    IOExternalMethodDispatch *dispatch = NULL, OSObject *target = NULL,
	    void *reference = NULL) override;
	IOReturn clientClose(void) override;
	IOReturn clientDied(void) override;
	bool terminate(IOOptionBits options = 0) override;
	void free(void) override;
};

OSDefineMetaClassAndStructors(KonaFramebufferUserClient, IOUserClient)

static uint32_t kona_fbclient_lines;

IOReturn
KonaFramebufferUserClient::externalMethod(uint32_t selector,
    IOExternalMethodArguments *arguments, IOExternalMethodDispatch *dispatch,
    OSObject *target, void *reference)
{
	uint64_t in0 = 0, in1 = 0, in2 = 0, in3 = 0;
	uint32_t scalar_in = 0, struct_in = 0, scalar_out = 0, struct_out = 0;

	(void)dispatch;
	(void)target;
	(void)reference;
	if (arguments) {
		scalar_in = arguments->scalarInputCount;
		struct_in = arguments->structureInputSize;
		scalar_out = arguments->scalarOutputCount;
		struct_out = arguments->structureOutputSize;
		if (arguments->scalarInput) {
			if (scalar_in > 0) {
				in0 = arguments->scalarInput[0];
			}
			if (scalar_in > 1) {
				in1 = arguments->scalarInput[1];
			}
			if (scalar_in > 2) {
				in2 = arguments->scalarInput[2];
			}
			if (scalar_in > 3) {
				in3 = arguments->scalarInput[3];
			}
		}
	}
	if (kona_fbclient_lines < 60) {
		char comm[32] = {};

		proc_selfname(comm, sizeof(comm));
		kona_fbclient_lines++;
		IOLog("kona fbclient: externalMethod pid=%d comm=%s selector=%u in0=0x%llx in1=0x%llx in2=0x%llx in3=0x%llx scalar_in=%u struct_in=%u scalar_out=%u struct_out=%u\n",
		    proc_selfpid(), comm[0] ? comm : "?", selector,
		    (unsigned long long)in0, (unsigned long long)in1,
		    (unsigned long long)in2, (unsigned long long)in3,
		    scalar_in, struct_in, scalar_out, struct_out);
	}
	return kIOReturnUnsupported;
}

IOReturn
KonaFramebufferUserClient::clientClose(void)
{
	IOLog("kona fbclient: close pid=%d client=%p lines=%u\n",
	    proc_selfpid(), (void *)this, kona_fbclient_lines);
	return kIOReturnSuccess;
}

IOReturn
KonaFramebufferUserClient::clientDied(void)
{
	IOLog("kona fbclient: died pid=%d client=%p lines=%u\n",
	    proc_selfpid(), (void *)this, kona_fbclient_lines);
	return kIOReturnSuccess;
}

bool
KonaFramebufferUserClient::terminate(IOOptionBits options)
{
	IOLog("kona fbclient: terminate pid=%d client=%p options=0x%x lines=%u\n",
	    proc_selfpid(), (void *)this, (unsigned)options, kona_fbclient_lines);
	return IOUserClient::terminate(options);
}

void
KonaFramebufferUserClient::free(void)
{
	IOLog("kona fbclient: free client=%p lines=%u\n", (void *)this,
	    kona_fbclient_lines);
	IOUserClient::free();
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

/*
 * boot-ufs52s: publish a disp0 display-subsystem child nub under the provider.
 * mondrian/d1x notes say the graphics stack looks for the disp0 node
 * (AppleCLCD matches IONameMatch=disp0,t8015 as a child of the display
 * subsystem), which we never published.
 */
class KonaDisp0 : public IOService {
	OSDeclareDefaultStructors(KonaDisp0)
};

OSDefineMetaClassAndStructors(KonaDisp0, IOService)

static void
kona_publish_disp0(IOService *parent)
{
	KonaDisp0 *nub;
	const OSSymbol *value;
	char path[160];
	int len = (int)sizeof(path);

	nub = new KonaDisp0;
	if (!nub) {
		IOLog("kona disp0: allocation failed\n");
		return;
	}
	if (!nub->init(nullptr)) {
		IOLog("kona disp0: init failed\n");
		nub->release();
		return;
	}
	nub->setName("disp0");
	value = OSSymbol::withCString("AppleARMIODevice");
	if (value) {
		nub->setProperty("IOClass", value);
		value->release();
	}
	value = OSSymbol::withCString("disp0,t8015");
	if (value) {
		nub->setProperty("compatible", value);
		value->release();
	}
	value = OSSymbol::withCString(parent->getMetaClass()->getClassName());
	if (value) {
		nub->setProperty("IOProviderClass", value);
		value->release();
	}
	if (!nub->attach(parent)) {
		IOLog("kona disp0: attach failed parent=%p\n", parent);
		nub->release();
		return;
	}
	nub->registerService();
	/* registerEntry rewrites IOClass from the metaclass name; keep the
	 * requested AppleARMIODevice property queryable as well. */
	value = OSSymbol::withCString("AppleARMIODevice");
	if (value) {
		nub->setProperty("IOClass", value);
		value->release();
	}
	path[0] = '\0';
	(void)nub->getPath(path, &len, gIOServicePlane);
	IOLog("kona disp0: published name=%s compatible=disp0,t8015 parent=%s registry=%s class=%s\n",
	    nub->getName() ? nub->getName() : "?",
	    parent->getName() ? parent->getName() : "?",
	    path[0] ? path : "?",
	    nub->getMetaClass()->getClassName());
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
	kona_publish_disp0(this);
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
	KonaFramebufferUserClient *userClient;
	unsigned enabled = 0;
	const OSMetaClass *userClientMeta;
	uintptr_t classRef;
	char comm[32] = {};

	PE_parse_boot_argn("legacy-userclient", &enabled, sizeof(enabled));
	if (client) {
		*client = nullptr;
	}
	userClientMeta = kona_meta_class("IOMobileFramebufferUserClient");
	classRef = *(const uintptr_t *)kKonaUserClientClassRef;
	proc_selfname(comm, sizeof(comm));
	if (type != 0) {
		IOLog("kona fbclient: reject type=%u pid=%d comm=%s enabled=%u user-client-meta=%p static-ref=0x%lx\n",
		    type, proc_selfpid(), comm[0] ? comm : "?", enabled,
		    (void *)userClientMeta, (unsigned long)classRef);
		return kIOReturnUnsupported;
	}
	userClient = new KonaFramebufferUserClient;
	if (!userClient) {
		IOLog("kona fbclient: alloc failed pid=%d comm=%s\n",
		    proc_selfpid(), comm[0] ? comm : "?");
		return kIOReturnNoMemory;
	}
	if (!userClient->initWithTask(task, security, type, NULL)) {
		IOLog("kona fbclient: initWithTask failed pid=%d comm=%s\n",
		    proc_selfpid(), comm[0] ? comm : "?");
		userClient->release();
		return kIOReturnUnsupported;
	}
	userClient->setName("KonaFramebufferUserClient");
	if (!userClient->attach(this)) {
		IOLog("kona fbclient: attach failed pid=%d comm=%s\n",
		    proc_selfpid(), comm[0] ? comm : "?");
		userClient->release();
		return kIOReturnUnsupported;
	}
	if (!userClient->start(this)) {
		IOLog("kona fbclient: start failed pid=%d comm=%s\n",
		    proc_selfpid(), comm[0] ? comm : "?");
		userClient->detach(this);
		userClient->release();
		return kIOReturnUnsupported;
	}
	*client = userClient;
	IOLog("kona fbclient: open pid=%d comm=%s type=%u client=%p enabled=%u user-client-meta=%p static-ref=0x%lx\n",
	    proc_selfpid(), comm[0] ? comm : "?", type, (void *)userClient,
	    enabled, (void *)userClientMeta, (unsigned long)classRef);
	return kIOReturnSuccess;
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
