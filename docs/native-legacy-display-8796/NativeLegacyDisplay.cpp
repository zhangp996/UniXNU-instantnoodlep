// SPDX-License-Identifier: BSD-2-Clause-Patent
// boot-ufs52t: let Apple's own display stack bind instead of faking it.
//
// The kernel core no longer registers the IOMobileFramebuffer/Service/Legacy
// class chain, so loading com.apple.iokit.IOMobileGraphicsFamily is safe.
// bsd_init loads that family (offline-mobile-graphics-load=1) and then calls
// this probe (offline-legacy-register=1).  The probe:
//   1) publishes a disp0 nub whose real metaclass is AppleARMIODevice
//      (OSMetaClass::allocClassWithName, no raw clone, no fake vtable),
//      compatible="disp0,t8015", attached to the platform expert;
//   2) loads com.apple.driver.AppleMobileDispH10P whose AppleCLCD personality
//      matches IOProviderClass=AppleARMIODevice + IONameMatch=disp0,t8015;
//   3) prints the resulting AppleCLCD / IOMobileFramebufferLegacy instances.
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOPlatformExpert.h>
#include <libkern/c++/OSKext.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSObject.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/c++/OSDictionary.h>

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
		IOLog("kona disp0: AppleARMIODevice object is not IOService (leaked)\n");
		return;
	}
	if (!nub->init(nullptr)) {
		IOLog("kona disp0: init failed class=%s\n",
		    nub->getMetaClass()->getClassName());
		return;
	}
	nub->setName("disp0");
	value = OSSymbol::withCString("disp0,t8015");
	if (value) {
		nub->setProperty("compatible", value);
		value->release();
	}
	platform = IOService::getPlatform();
	if (!platform || !nub->attach(platform)) {
		IOLog("kona disp0: attach platform=%p failed\n", (void *)platform);
		return;
	}
	nub->registerService();
	{
		const OSSymbol *ioClass = OSSymbol::withCString("AppleARMIODevice");

		if (ioClass) {
			nub->setProperty("IOClass", ioClass);
			ioClass->release();
		}
	}
	path[0] = '\0';
	(void)nub->getPath(path, &len, gIOServicePlane);
	IOLog("kona disp0: published name=disp0 compatible=disp0,t8015 class=%s path=%s allocated=%p\n",
	    nub->getMetaClass()->getClassName(), path[0] ? path : "?",
	    (void *)nub);
}

static void
kona_load_apple_driver(void)
{
	OSReturn result;

	IOLog("kona disp0: loading com.apple.driver.AppleMobileDispH10P\n");
	result = OSKext::loadKextWithIdentifier(
	    "com.apple.driver.AppleMobileDispH10P", false, false,
	    kOSKextExcludeNone, kOSKextExcludeNone);
	IOLog("kona disp0: AppleMobileDispH10P rc=0x%x loaded=%d\n",
	    (unsigned)result,
	    OSKext::isKextWithIdentifierLoaded(
	    "com.apple.driver.AppleMobileDispH10P") ? 1 : 0);
	kona_log_instances("AppleCLCD");
	kona_log_instances("IOMobileFramebufferLegacy");
	kona_log_instances("IOMobileFramebuffer");
	kona_log_service("AppleCLCD");
	kona_log_service("IOMobileFramebufferLegacy");
}

static int kona_backend_done;

extern "C" void
native_legacy_display_probe(void)
{
	if (kona_backend_done) {
		return;
	}
	kona_backend_done = 1;
	IOLog("kona disp0: probe begin (Apple stack bind experiment)\n");
	kona_publish_disp0();
	kona_load_apple_driver();
}

extern "C" void
native_legacy_display_late_probe(void)
{
	native_legacy_display_probe();
}

extern "C" void
native_legacy_display_publish(void)
{
	IOLog("kona disp0: publish (Apple stack bind experiment)\n");
}
