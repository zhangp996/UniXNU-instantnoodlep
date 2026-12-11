// SPDX-License-Identifier: BSD-2-Clause-Patent
// boot-ufs52r step 2: KonaLegacyBackend now really subclasses the 8796
// IOMobileFramebufferLegacy declared by OriginalLegacyFramebufferABI.h.  The
// base class/vtable is expected to come from the loaded
// com.apple.iokit.IOMobileGraphicsFamily kext; the base metaclass/VTable
// symbols stay undefined in this kext and are resolved at load time.  If that
// resolution fails, OSKext logs the reason and the boot continues.
#include "../../docs/native-legacy-display-8796/OriginalLegacyFramebufferABI.h"
#include <IOKit/IOLib.h>

extern "C" uintptr_t
kona_legacy_guard(unsigned slot, uintptr_t callee)
{
	static uint64_t seen[6];
	uint64_t bit = 1ull << (slot & 63);

	if (slot < 338 && !(seen[slot >> 6] & bit)) {
		seen[slot >> 6] |= bit;
		IOLog("kona backend: guard slot=%u callee=0x%lx\n", slot,
		    (unsigned long)callee);
	}
	return 0;
}

extern "C" uintptr_t
kona_legacy_abstract(unsigned slot)
{
	static uint32_t seen;

	if (!(seen & (1u << (slot % 32)))) {
		seen |= 1u << (slot % 32);
		IOLog("kona backend: abstract slot=%u called\n", slot);
	}
	return 0;
}

class KonaLegacyBackend : public IOMobileFramebufferLegacy {
	OSDeclareDefaultStructors(KonaLegacyBackend)
public:
	bool init(OSDictionary *properties) override;
	void free(void) override;
	bool start(IOService *provider) override;
	void stop(IOService *provider) override;
	IOReturn setProperties(OSObject *properties) override;
};

OSDefineMetaClassAndStructors(KonaLegacyBackend, IOMobileFramebufferLegacy)

bool
KonaLegacyBackend::init(OSDictionary *properties)
{
	IOLog("kona backend: init properties=%p\n", properties);
	return IOMobileFramebufferLegacy::init(properties);
}

void
KonaLegacyBackend::free(void)
{
	IOLog("kona backend: free\n");
	IOMobileFramebufferLegacy::free();
}

bool
KonaLegacyBackend::start(IOService *provider)
{
	IOLog("kona backend: start provider=%p class=%s\n", provider,
	    getMetaClass()->getClassName());
	return IOMobileFramebufferLegacy::start(provider);
}

void
KonaLegacyBackend::stop(IOService *provider)
{
	IOLog("kona backend: stop provider=%p\n", provider);
	IOMobileFramebufferLegacy::stop(provider);
}

IOReturn
KonaLegacyBackend::setProperties(OSObject *properties)
{
	IOLog("kona backend: setProperties %p\n", properties);
	return IOMobileFramebufferLegacy::setProperties(properties);
}
