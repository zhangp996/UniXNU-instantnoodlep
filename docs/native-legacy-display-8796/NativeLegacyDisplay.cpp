// SPDX-License-Identifier: BSD-2-Clause-Patent
/*
 * boot-ufs52r step 2: the kernel-core class-name chain is retired.  The
 * official architecture loads IOMobileGraphicsFamily and then the
 * KonaLegacyBackend kext; this probe runs from bsd_init's
 * offline-legacy-register path after the family load and attempts that load.
 * If the kext is not installed yet, OSKext logs the exact reason and this
 * probe reports the return code; it never panics.
 */
#include <IOKit/IOLib.h>
#include <libkern/c++/OSKext.h>

static int kona_backend_tried;

static void
kona_backend_load(void)
{
	OSReturn result;

	if (kona_backend_tried) {
		return;
	}
	kona_backend_tried = 1;
	IOLog("kona backend: kernel-core class chain disabled; loading com.unixnu.kona-legacy-backend\n");
	result = OSKext::loadKextWithIdentifier("com.unixnu.kona-legacy-backend",
	    false, false, kOSKextExcludeNone, kOSKextExcludeNone);
	IOLog("kona backend: loadKextWithIdentifier rc=0x%x loaded=%d\n",
	    (unsigned)result,
	    OSKext::isKextWithIdentifierLoaded("com.unixnu.kona-legacy-backend") ? 1 : 0);
}

extern "C" void
native_legacy_display_probe(void)
{
	kona_backend_load();
}

extern "C" void
native_legacy_display_late_probe(void)
{
	kona_backend_load();
}

extern "C" void
native_legacy_display_publish(void)
{
	IOLog("kona backend: publish (kext path; no kernel-core class chain)\n");
}
