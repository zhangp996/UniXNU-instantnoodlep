// SPDX-License-Identifier: BSD-2-Clause-Patent
// boot-ufs52x: load AppleMobileDispH10P FIRST, then publish the real
// AppleARMIODevice disp0, so the personality is already in IOCatalogue when
// the provider registers.  Then print children (AppleCLCD), both registry
// planes and whether the ADT already has a disp0 node.
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IORegistryEntry.h>
#include <libkern/c++/OSKext.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSObject.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSCollectionIterator.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSString.h>

extern const IORegistryPlane * gIODTPlane;

static IOService *gKonaDisp0;

static const OSMetaClass *
kona_meta(const char *name)
{
	const OSSymbol *sym = OSSymbol::withCString(name);
	const OSMetaClass *meta = nullptr;

	if (sym) {
		meta = OSMetaClass::getMetaClassWithName(sym);
		sym->release();
	}
	return meta;
}

static void
kona_log_instances(const char *name)
{
	const OSMetaClass *meta = kona_meta(name);

	if (!meta) {
		IOLog("kona disp0: class %s meta=0x0\n", name);
		return;
	}
	IOLog("kona disp0: class %s meta=%p size=0x%x instances=%u\n", name,
	    (void *)meta, meta->getClassSize(), meta->getInstanceCount());
}

static void
kona_log_service(const char *name)
{
	OSDictionary *dict = IOService::serviceMatching(name, nullptr);
	IOService *service = nullptr;
	char path[160];
	int len = (int)sizeof(path);

	if (!dict) {
		return;
	}
	service = IOService::copyMatchingService(dict);
	dict->release();
	if (!service) {
		IOLog("kona disp0: matching %s none\n", name);
		return;
	}
	path[0] = '\0';
	(void)service->getPath(path, &len, gIOServicePlane);
	IOLog("kona disp0: matching %s instance=%p class=%s name=%s path=%s\n",
	    name, (void *)service, service->getMetaClass()->getClassName(),
	    service->getName() ? service->getName() : "?", path[0] ? path : "?");
	service->release();
}

static void
kona_log_children(IOService *parent)
{
	OSIterator *iter;
	OSObject *object;
	unsigned n = 0;

	if (!parent) {
		return;
	}
	iter = parent->getChildIterator(gIOServicePlane);
	if (!iter) {
		IOLog("kona disp0: children none (no iterator)\n");
		return;
	}
	while ((object = iter->getNextObject()) != nullptr) {
		IORegistryEntry *child = OSDynamicCast(IORegistryEntry, object);
		char path[160];
		int len = (int)sizeof(path);

		if (!child) {
			continue;
		}
		path[0] = '\0';
		(void)child->getPath(path, &len, gIOServicePlane);
		IOLog("kona disp0: child[%u] class=%s name=%s path=%s\n", n++,
		    child->getMetaClass()->getClassName(),
		    child->getName() ? child->getName() : "?",
		    path[0] ? path : "?");
	}
	iter->release();
	IOLog("kona disp0: children total=%u\n", n);
}

static void
kona_dump_props_plane(IORegistryEntry *entry, const char *tag,
    const IORegistryPlane *plane)
{
	OSDictionary *dict;
	OSCollectionIterator *iter;
	OSObject *key;
	unsigned n = 0;

	if (!entry) {
		return;
	}
	dict = entry->dictionaryWithProperties();
	if (!dict) {
		IOLog("kona disp0: props %s none\n", tag);
		return;
	}
	iter = OSCollectionIterator::withCollection(dict);
	if (!iter) {
		dict->release();
		return;
	}
	while ((key = iter->getNextObject()) != nullptr) {
		OSObject *value = dict->getObject((const OSSymbol *)key);
		char buf[96];
		const char *s = "?";

		buf[0] = '\0';
		if (value) {
			OSString *str = OSDynamicCast(OSString, value);
			OSNumber *num = OSDynamicCast(OSNumber, value);
			OSBoolean *boolean = OSDynamicCast(OSBoolean, value);

			if (str) {
				s = str->getCStringNoCopy();
			} else if (num) {
				snprintf(buf, sizeof(buf), "%llu",
				    (unsigned long long)num->unsigned64BitValue());
				s = buf;
			} else if (boolean) {
				s = boolean->isTrue() ? "true" : "false";
			} else {
				s = value->getMetaClass()->getClassName();
			}
		}
		IOLog("kona disp0: prop[%s] %s = %s\n", tag,
		    ((const OSSymbol *)key)->getCStringNoCopy(), s);
		n++;
	}
	iter->release();
	dict->release();
	IOLog("kona disp0: props[%s] total=%u plane=%s\n", tag, n,
	    plane == gIODTPlane ? "IODeviceTree" : "IOService");
}

static void
kona_check_adt(void)
{
	IORegistryEntry *adt;

	adt = IORegistryEntry::fromPath("/disp0", gIODTPlane);
	if (!adt) {
		IOLog("kona disp0: ADT /disp0 absent\n");
		return;
	}
	{
		char path[160];
		int len = (int)sizeof(path);

		path[0] = '\0';
		(void)adt->getPath(path, &len, gIODTPlane);
		IOLog("kona disp0: ADT /disp0 present class=%s name=%s path=%s\n",
		    adt->getMetaClass()->getClassName(),
		    adt->getName() ? adt->getName() : "?",
		    path[0] ? path : "?");
	}
	adt->release();
}

static void
kona_load_driver_only(void)
{
	OSReturn result;

	IOLog("kona disp0: loading com.apple.driver.AppleMobileDispH10P (before disp0)\n");
	result = OSKext::loadKextWithIdentifier(
	    "com.apple.driver.AppleMobileDispH10P", false, false,
	    kOSKextExcludeNone, kOSKextExcludeNone);
	IOLog("kona disp0: AppleMobileDispH10P rc=0x%x loaded=%d\n",
	    (unsigned)result,
	    OSKext::isKextWithIdentifierLoaded(
	    "com.apple.driver.AppleMobileDispH10P") ? 1 : 0);
	kona_log_instances("AppleCLCD");
}

static void
kona_publish_disp0(void)
{
	const OSMetaClass *meta;
	OSObject *object;
	IOService *nub;
	IOPlatformExpert *platform;
	const OSSymbol *value;
	char path[160];
	int len = (int)sizeof(path);

	meta = kona_meta("AppleARMIODevice");
	IOLog("kona disp0: AppleARMIODevice meta=%p\n", (void *)meta);
	if (!meta) {
		IOLog("kona disp0: AppleARMIODevice name not registered (meta=0x0)\n");
		return;
	}
	object = OSMetaClass::allocClassWithName("AppleARMIODevice");
	IOLog("kona disp0: allocClassWithName AppleARMIODevice=%p\n", (void *)object);
	if (!object) {
		IOLog("kona disp0: allocClassWithName returned null (abstract structors)\n");
		return;
	}
	nub = OSDynamicCast(IOService, object);
	if (!nub) {
		IOLog("kona disp0: not IOService (leaked)\n");
		return;
	}
	if (!nub->init(nullptr)) {
		IOLog("kona disp0: init failed\n");
		return;
	}
	nub->setName("disp0");
	value = OSSymbol::withCString("disp0,t8015");
	if (value) {
		nub->setProperty("IOName", (OSObject *)value);
		nub->setProperty("compatible", (OSObject *)value);
		value->release();
	}
	value = OSSymbol::withCString("disp0");
	if (value) {
		nub->setProperty("name", (OSObject *)value);
		value->release();
	}
	nub->setProperty("backlight-control", true);
	platform = IOService::getPlatform();
	if (!platform || !nub->attach(platform)) {
		IOLog("kona disp0: attach platform=%p failed\n", (void *)platform);
		return;
	}
	nub->registerService();
	{
		const OSSymbol *ioClass = OSSymbol::withCString("AppleARMIODevice");

		if (ioClass) {
			nub->setProperty("IOClass", (OSObject *)ioClass);
			ioClass->release();
		}
	}
	gKonaDisp0 = nub;
	path[0] = '\0';
	(void)nub->getPath(path, &len, gIOServicePlane);
	IOLog("kona disp0: published name=disp0 compatible=disp0,t8015 class=%s path=%s allocated=%p\n",
	    nub->getMetaClass()->getClassName(), path[0] ? path : "?",
	    (void *)nub);
}

static void
kona_match_and_report(void)
{
	int i;

	for (i = 0; i < 3; i++) {
		if (gKonaDisp0) {
			gKonaDisp0->startMatching();
		}
		IOSleep(200);
		kona_log_instances("AppleCLCD");
	}
	kona_log_instances("IOMobileFramebufferLegacy");
	kona_log_instances("IOMobileFramebuffer");
	kona_log_service("AppleCLCD");
	kona_log_service("IOMobileFramebufferLegacy");
	kona_log_children(gKonaDisp0);
	kona_dump_props_plane(gKonaDisp0, "svc", gIOServicePlane);
	kona_dump_props_plane(gKonaDisp0, "dt", gIODTPlane);
	kona_check_adt();
}

static int kona_backend_done;

extern "C" void
native_legacy_display_probe(void)
{
	if (kona_backend_done) {
		return;
	}
	kona_backend_done = 1;
	IOLog("kona disp0: probe begin (load-first order)\n");
	kona_load_driver_only();
	kona_publish_disp0();
	kona_match_and_report();
}

extern "C" void
native_legacy_display_late_probe(void)
{
	native_legacy_display_probe();
}

extern "C" void
native_legacy_display_publish(void)
{
	IOLog("kona disp0: publish (load-first experiment)\n");
}
