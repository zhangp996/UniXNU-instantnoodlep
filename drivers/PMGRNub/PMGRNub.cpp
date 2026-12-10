/*
 * Minimal sheng PMGR nub for AMFI (XNU_SHENG_PMGR).
 *
 * AMFI's ConfigurationSettings init (com.apple.driver.AppleMobileFileIntegrity)
 * waits for a registered IOService of class ApplePMGRNub.  It then sends the
 * provider stored at nub+0x88 a 32-bit AON read and an AON write.  The nub
 * published here is a genuine instance of the prelinked ApplePMGRNub class, so
 * OSMetaClassBase::safeMetaCast(service, ApplePMGRNub::gMetaClass) succeeds.
 * Its provider link is deliberately left NULL: ApplePMGRNub::readAon returns
 * 0xffffffff for a null provider and writeAon returns without an operation, so
 * AMFI only latches "PMGRAON" with 0xffffffff and never touches a power domain.
 *
 * The class is looked up by name at run time (OSMetaClass), and the instance is
 * created with the class's own alloc().  No kext address, vtable layout, object
 * size or hand-written ApplePMGR ABI is hard-coded here.
 */

#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOPlatformExpert.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/OSKextLib.h>
#include <pexpert/pexpert.h>

#define PMGR_KEXT_ID      "com.apple.driver.ApplePMGR"
#define PMGR_NUB_CLASS    "ApplePMGRNub"
/* ApplePMGRNub stores its provider here; the read/write helpers load this slot. */
#define PMGR_NUB_PROVIDER 0x88u
/* AMFI ConfigurationSettings.init is the consumer; pmgr=2 announces the nub route. */
#define PMGR_NUB_BOOT_ARG "pmgr"
#define PMGR_NUB_MODE     2

static const OSMetaClass *
pmgr_meta(const char *name)
{
	const OSSymbol *symbol = OSSymbol::withCString(name);
	const OSMetaClass *meta = nullptr;

	if (symbol) {
		meta = OSMetaClass::getMetaClassWithName(symbol);
		symbol->release();
	}
	return meta;
}

extern "C" void
sheng_pmgr_run(void)
{
	int mode = 0;
	const OSMetaClass *nubMeta;
	unsigned int classSize;
	OSObject *object;
	IOService *nub;
	IOService *platform;
	OSReturn result;

	if (!PE_parse_boot_argn(PMGR_NUB_BOOT_ARG, &mode, sizeof(mode))) {
		return;
	}
	if (mode != PMGR_NUB_MODE) {
		IOLog("sheng-pmgr: pmgr=%d, ApplePMGRNub needs pmgr=%d\n", mode, PMGR_NUB_MODE);
		return;
	}

	/* Prelinked ApplePMGR statics (ApplePMGRNub::gMetaClass etc.) are zero in
	 * the image until the kext is started; load it before looking the class up. */
	result = OSKextLoadKextWithIdentifier(PMGR_KEXT_ID);
	IOLog("sheng-pmgr: %s load -> %d\n", PMGR_KEXT_ID, (int)result);

	nubMeta = pmgr_meta(PMGR_NUB_CLASS);
	if (!nubMeta) {
		IOLog("sheng-pmgr: %s metaclass not registered\n", PMGR_NUB_CLASS);
		return;
	}
	classSize = nubMeta->getClassSize();
	IOLog("sheng-pmgr: %s meta %p classSize 0x%x\n", PMGR_NUB_CLASS, nubMeta, classSize);
	/* A zero/short size means the prelinked class static has not been
	 * constructed and alloc() would dereference zeroed dispatch data. */
	if (classSize < 0x100 || classSize > 0x4000) {
		IOLog("sheng-pmgr: %s class not initialized\n", PMGR_NUB_CLASS);
		return;
	}

	platform = IOService::getPlatform();
	if (!platform) {
		IOLog("sheng-pmgr: no IOService platform\n");
		return;
	}

	object = nubMeta->alloc();
	if (!object) {
		IOLog("sheng-pmgr: %s alloc failed\n", PMGR_NUB_CLASS);
		return;
	}
	nub = OSDynamicCast(IOService, object);
	if (!nub) {
		IOLog("sheng-pmgr: %s is not an IOService\n", PMGR_NUB_CLASS);
		object->release();
		return;
	}

	if (!nub->IOService::init(platform, gIOServicePlane)) {
		IOLog("sheng-pmgr: IOService::init failed\n");
		nub->release();
		return;
	}
	nub->setName("sheng-pmgr-nub");
	/* No AON provider: AMFI's read is 0xffffffff and its write is a no-op. */
	*(uintptr_t *)((char *)nub + PMGR_NUB_PROVIDER) = 0;

	if (!nub->IOService::attach(platform)) {
		IOLog("sheng-pmgr: attach to platform failed\n");
		nub->release();
		return;
	}
	nub->IOService::registerService(kIOServiceSynchronous);

	IOLog("sheng-pmgr: published %s nub %p (provider 0, read 0xffffffff)\n",
	    PMGR_NUB_CLASS, nub);
}
