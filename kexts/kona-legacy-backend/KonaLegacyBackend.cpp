// SPDX-License-Identifier: BSD-2-Clause-Patent
// boot-ufs52r skeleton: independent display backend kext.
//
// This is the first step of the official GopFramebuffer architecture:
// a real kext that depends on com.apple.iokit.IOMobileGraphicsFamily, instead
// of the force-linked class-name chain in the kernel core.  It intentionally
// does not touch the display yet; it only proves the kext can be built,
// shipped, loaded and print its own class.
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>

class KonaLegacyBackend : public IOService {
	OSDeclareDefaultStructors(KonaLegacyBackend)
public:
	bool start(IOService *provider) override;
	void stop(IOService *provider) override;
};

OSDefineMetaClassAndStructors(KonaLegacyBackend, IOService)

bool
KonaLegacyBackend::start(IOService *provider)
{
	IOLog("kona kext: KonaLegacyBackend start provider=%p class=%s\n",
	    provider, getMetaClass()->getClassName());
	return true;
}

void
KonaLegacyBackend::stop(IOService *provider)
{
	IOLog("kona kext: KonaLegacyBackend stop provider=%p\n", provider);
	IOService::stop(provider);
}

/* The kext's __kmod_init_func runs after OSMetaClass preModLoad; this prints
 * once when the kext is loaded, before any instance exists. */
__attribute__((constructor)) static void
kona_kext_loaded(void)
{
	IOLog("kona kext: KonaLegacyBackend class registered (skeleton)\n");
}
