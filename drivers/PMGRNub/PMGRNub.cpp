/*
 * Minimal sheng PMGR nub for AMFI (XNU_SHENG_PMGR) -- boot-pmgr2.
 *
 * AMFI's ConfigurationSettings init waits for an IOService of class
 * ApplePMGRNub, then sends the provider at nub+0x88 a 32-bit AON read and a
 * write.  The nub must be a genuine instance of the prelinked ApplePMGRNub
 * class AND must have been initialized by the class's own init() (our first
 * image called IOService::init() and skipped ApplePMGRNub::init(); the
 * uninitialized object reached OSMetaClass::serialize() and panicked).
 *
 * This version:
 *   - looks the prelinked classes up by name (OSMetaClass registry);
 *   - allocates the real ApplePMGRNub through OSMetaClass;
 *   - calls the original ApplePMGRNub::init(nub, description, provider) so
 *     every private field is set by the kext itself;
 *   - supplies a tiny provider whose getMetaClass() returns the real
 *     ApplePMGR metaclass, so the kext's safeMetaCast(provider, ApplePMGR)
 *     succeeds; the provider's +0xe4 flag is set so the kext init stores a
 *     NULL provider at nub+0x88.  AMFI then reads 0xffffffff and writes
 *     nothing -- no power domain is touched;
 *   - never calls IOService::init() on the nub, and logs every step with a
 *     "pmgr2:" prefix plus a global observation array.
 *
 * The prelinked ApplePMGR kext's factory/init addresses are fixed by the
 * prelink slide (-0xdcc000).  They are checked against their first
 * instructions at run time; on mismatch the code logs and falls back.
 */

#include <IOKit/IOService.h>
#include <IOKit/IORegistryEntry.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOPlatformExpert.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/OSKextLib.h>
#include <pexpert/pexpert.h>

#define PMGR_KEXT_ID        "com.apple.driver.ApplePMGR"
#define PMGR_NUB_CLASS      "ApplePMGRNub"
#define PMGR_NUB_PROVIDER   0x88u
#define PMGR_BOOT_ARG       "pmgr"
#define PMGR_NUB_MODE       2

/* Original ApplePMGRNub::init(IORegistryEntry *, ApplePMGR *) and the kext's
 * withProvider factory (both in the prelinked ApplePMGR __TEXT_EXEC). */
#define PMGR_NUB_INIT_ADDR  0xfffffff0048bf468ULL
#define PMGR_NUB_INIT_WORD  0xd10243ffU
#define PMGR_NUB_CREATE_ADDR 0xfffffff0048bf3dcULL
#define PMGR_NUB_CREATE_WORD 0xa9bd57f6U

extern "C" volatile uint64_t sheng_pmgr_observation[16];
volatile uint64_t sheng_pmgr_observation[16];

static const OSMetaClass *sheng_apple_pmgr_meta;

extern "C" void *
sheng_fake_get_meta(void *self)
{
	(void)self;
	return (void *)sheng_apple_pmgr_meta;
}

extern "C" uint64_t
sheng_fake_stub(void *self)
{
	(void)self;
	return 0;
}

static void *sheng_fake_vtable[16];

static void
sheng_observe(unsigned slot, uint64_t value)
{
	if (slot < 16) {
		sheng_pmgr_observation[slot] = value;
	}
}

static const OSMetaClass *
sheng_meta(const char *name)
{
	const OSSymbol *symbol = OSSymbol::withCString(name);
	const OSMetaClass *meta = nullptr;

	if (symbol) {
		meta = OSMetaClass::getMetaClassWithName(symbol);
		symbol->release();
	}
	return meta;
}

static void
sheng_log(const char *text)
{
	IOLog("pmgr2: %s\n", text);
}

extern "C" void
sheng_pmgr_run(void)
{
	int mode = 0;
	OSReturn result;
	const OSMetaClass *nubMeta;
	const OSMetaClass *pmgrMeta;
	unsigned int nubSize, pmgrSize;
	OSObject *object;
	IOService *nub;
	IOService *platform;
	IORegistryEntry *description;
	void *provider;
	uintptr_t providerAddr;
	bool (*nubInit)(IOService *, IORegistryEntry *, void *);

	sheng_log("enter");
	if (!PE_parse_boot_argn(PMGR_BOOT_ARG, &mode, sizeof(mode))) {
		sheng_log("no pmgr boot arg");
		return;
	}
	if (mode != PMGR_NUB_MODE) {
		IOLog("pmgr2: pmgr=%d, need %d\n", mode, PMGR_NUB_MODE);
		return;
	}
	sheng_observe(0, 1);

	nubMeta = sheng_meta(PMGR_NUB_CLASS);
	pmgrMeta = sheng_meta("ApplePMGR");
	if (!nubMeta || !pmgrMeta) {
		sheng_log("class missing before load; calling OSKextLoadKextWithIdentifier");
		result = OSKextLoadKextWithIdentifier(PMGR_KEXT_ID);
		IOLog("pmgr2: load result %d\n", (int)result);
		nubMeta = sheng_meta(PMGR_NUB_CLASS);
		pmgrMeta = sheng_meta("ApplePMGR");
	}
	if (!nubMeta) {
		sheng_log("ApplePMGRNub metaclass missing after load");
		return;
	}
	nubSize = nubMeta->getClassSize();
	IOLog("pmgr2: nub meta %p size 0x%x\n", nubMeta, nubSize);
	if (nubSize < 0x100 || nubSize > 0x4000) {
		sheng_log("ApplePMGRNub class not initialized");
		return;
	}
	if (!pmgrMeta) {
		sheng_log("ApplePMGR metaclass missing after load");
		return;
	}
	pmgrSize = pmgrMeta->getClassSize();
	IOLog("pmgr2: pmgr meta %p size 0x%x\n", pmgrMeta, pmgrSize);
	if (pmgrSize < 0x100 || pmgrSize > 0x100000) {
		sheng_log("ApplePMGR class not initialized");
		return;
	}
	sheng_observe(1, 1);
	sheng_apple_pmgr_meta = pmgrMeta;

	platform = IOService::getPlatform();
	if (!platform) {
		sheng_log("no IOService platform");
		return;
	}

	object = OSMetaClass::allocClassWithName("ApplePMGRNub");
	if (!object) {
		sheng_log("allocClassWithName(ApplePMGRNub) failed");
		return;
	}
	nub = OSDynamicCast(IOService, object);
	if (!nub) {
		sheng_log("allocated object is not an IOService");
		object->release();
		return;
	}
	IOLog("pmgr2: nub %p allocated\n", nub);
	sheng_observe(2, (uintptr_t)nub);

	/* Provider whose getMetaClass() returns the real ApplePMGR meta.  Nothing
	 * else is ever called: ApplePMGRNub::init only safeMetaCasts it, stores it
	 * at nub+0x88, then reads provider+0xe4 and clears the slot when nonzero. */
	provider = IOMallocZero(0x1000);
	description = new IORegistryEntry;
	if (!provider || !description || !description->init()) {
		sheng_log("provider/description allocation failed");
		if (provider) {
			IOFree(provider, 0x1000);
		}
		if (description) {
			description->release();
		}
		nub->release();
		return;
	}
	description->setName("sheng-pmgr-nub");
	for (unsigned i = 0; i < 16; i++) {
		sheng_fake_vtable[i] = (void *)&sheng_fake_stub;
	}
	sheng_fake_vtable[7] = (void *)&sheng_fake_get_meta; /* getMetaClass @ vptr+0x38 */
	providerAddr = (uintptr_t)provider;
	*(void **)provider = sheng_fake_vtable;
	*((volatile unsigned char *)provider + 0xe4) = 1; /* reject provider in nub init */
	IOLog("pmgr2: fake provider %p\n", provider);

	if (*(volatile uint32_t *)(uintptr_t)PMGR_NUB_INIT_ADDR == PMGR_NUB_INIT_WORD) {
		nubInit = (bool (*)(IOService *, IORegistryEntry *, void *))(uintptr_t)PMGR_NUB_INIT_ADDR;
		sheng_log("calling original ApplePMGRNub::init");
		if (!nubInit(nub, description, (void *)providerAddr)) {
			sheng_log("original ApplePMGRNub::init returned false");
			IOFree(provider, 0x1000);
			description->release();
			nub->release();
			return;
		}
		sheng_log("original ApplePMGRNub::init ok");
	} else {
		/* Address drifted: fall back to the base init, with a clear log. */
		sheng_log("ApplePMGRNub::init address mismatch; using IOService::init fallback");
		if (!nub->IOService::init(platform, gIOServicePlane)) {
			sheng_log("fallback IOService::init failed");
			IOFree(provider, 0x1000);
			description->release();
			nub->release();
			return;
		}
		*(uintptr_t *)((char *)nub + PMGR_NUB_PROVIDER) = 0;
	}
	sheng_observe(3, 1);

	if (!nub->IOService::attach(platform)) {
		sheng_log("attach to platform failed");
		IOFree(provider, 0x1000);
		description->release();
		nub->release();
		return;
	}
	sheng_log("attached to platform");
	nub->IOService::registerService(kIOServiceSynchronous);
	IOLog("pmgr2: published nub %p (provider 0, read 0xffffffff)\n", nub);
	sheng_observe(4, 1);
}
