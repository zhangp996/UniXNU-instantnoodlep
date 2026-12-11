// SPDX-License-Identifier: BSD-2-Clause-Patent
// IN2020 board integration for the official GopFramebuffer legacy backend.
//
// The display provider itself is the unchanged drivers/GopFramebuffer/
// NativeLegacyDisplay.cpp; this file only supplies the board-side entry point
// and the observation hooks that file expects from its board package.  Every
// hook stays read-only unless a real transport exists on this port, and the
// probe publishes the provider so the IORegistry shows it.
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOUserClient.h>
#include <libkern/c++/OSMetaClass.h>
#include <kern/task.h>
#include <kern/thread.h>
#include <mach/kmod.h>
#include <pexpert/pexpert.h>

extern "C" kmod_info_t g_kernel_kmod_info;
extern "C" void native_legacy_display_static_init(void)
    __asm__("__GLOBAL__sub_I_NativeLegacyDisplay.cpp");
extern "C" IOService *native_legacy_display_allocate(void);

static uint32_t kona_legacy_swaps, kona_legacy_validations, kona_legacy_transfers;

extern "C" __attribute__((noreturn, noinline)) void
native_legacy_backend_guard(unsigned slot, void *object, void *caller)
{
	IOLog("kona legacy-display: backend guard slot=%u object=%p caller=%p\n",
	    slot, object, caller);
	panic("kona legacy-display: unclassified backend leaf %u", slot);
}

extern "C" void
native_legacy_swap_stage(unsigned stage)
{
	IOLog("kona legacy-display: swap stage=%u\n", stage);
}

extern "C" void
native_legacy_registration_observed(IOService *display)
{
	IOLog("kona legacy-display: registration observed class=%s\n",
	    display && display->getMetaClass() ? display->getMetaClass()->getClassName() : "?");
}

extern "C" bool
native_legacy_gop_mapping_observed(IOService *display, IOMemoryMap *map,
    uint32_t width, uint32_t height)
{
	IOLog("kona legacy-display: gop mapping display=%p map=%p %ux%u\n",
	    display, map, width, height);
	return true;
}

extern "C" void
native_legacy_pm_observed(unsigned stage, IOReturn result, unsigned long ordinal)
{
	IOLog("kona legacy-display: pm stage=%u result=0x%x ordinal=%lu\n",
	    stage, (unsigned)result, ordinal);
}

extern "C" void
native_legacy_client_enter(task_t task, uint32_t type)
{
	IOLog("kona legacy-display: user client enter task=%p type=%u\n", task, type);
}

extern "C" void
native_legacy_client_observed(IOReturn result, IOUserClient *client)
{
	IOLog("kona legacy-display: user client result=0x%x client=%p\n",
	    (unsigned)result, client);
}

extern "C" void
native_legacy_swap_validation_observed(bool accepted, unsigned reason,
    const void *request, const void *surface)
{
	if (kona_legacy_validations++ < 16) {
		IOLog("kona legacy-display: validation accepted=%d reason=%u request=%p surface=%p\n",
		    accepted, reason, request, surface);
	}
}

extern "C" void
native_legacy_surface_rejected(uint64_t width, uint64_t height, uint32_t format,
    uint32_t planes, uint64_t stride, uint64_t allocation, uint64_t length)
{
	IOLog("kona legacy-display: surface rejected %llux%llu fmt=%u planes=%u "
	    "stride=%llu allocation=%llu length=%llu\n",
	    width, height, format, planes, stride, allocation, length);
}

extern "C" void
native_legacy_frame_observed(unsigned kind, uint64_t count, uint64_t minx,
    uint64_t miny, uint64_t maxx, uint64_t maxy)
{
	if (kona_legacy_swaps++ < 8) {
		IOLog("kona legacy-display: frame kind=%u count=%llu rect=%llu,%llu-%llu,%llu\n",
		    kind, count, minx, miny, maxx, maxy);
	}
}

extern "C" void
native_legacy_frame_colors_observed(const uint32_t *colors, const uint64_t *counts,
    uint64_t other)
{
	IOLog("kona legacy-display: frame colors other=%llu\n", other);
}

extern "C" void
native_legacy_transfer_observed(IOReturn result, const void *surface, uint64_t bytes)
{
	if (kona_legacy_transfers++ < 8) {
		IOLog("kona legacy-display: transfer result=0x%x surface=%p bytes=%llu\n",
		    (unsigned)result, surface, bytes);
	}
}

extern "C" void
native_legacy_copy_timing_observed(uint64_t ticks, uint64_t bytes)
{
	IOLog("kona legacy-display: copy ticks=%llu bytes=%llu\n", ticks, bytes);
}

extern "C" void
native_legacy_retirement_observed(IOService *display)
{
	IOLog("kona legacy-display: retirement display=%p\n", display);
}

extern "C" void
native_legacy_gpu_fallback_observed(int status)
{
	IOLog("kona legacy-display: gpu fallback status=%d\n", status);
}

// GPU fence/watch hooks of the sheng GPU stack.  This port selects no
// Adreno740 component, so they answer "no GPU progress" instead of leaving
// weak imports this toolchain still refuses to resolve.
extern "C" int native_gpu_trace_enabled(void) { return 0; }
extern "C" void native_gpu_trace_record(uint32_t, uint32_t, const uint64_t *,
    uint32_t) {}
extern "C" bool native_adreno_fences(uint32_t *submitted, uint32_t *retired)
{
	if (submitted) *submitted = 0;
	if (retired) *retired = 0;
	return false;
}
extern "C" bool native_adreno_fences_detail(uint32_t *, uint32_t *, uint32_t *)
{
	return false;
}
extern "C" bool native_adreno_surface_fence(uint64_t, uint64_t, uint64_t, void *)
{
	return false;
}
extern "C" void native_adreno_register_display_wake(void (*)(void *), void *) {}
extern "C" void native_adreno_arm_display_watch(uint32_t, uint32_t, uint32_t, bool) {}
extern "C" void native_adreno_disarm_display_watch(void) {}

// No GPU hand-off or media transport is selected on this port yet.
extern "C" bool
native_legacy_gpu_offer(void *, IOMemoryDescriptor *, uint64_t, uint32_t, uint32_t,
    uint32_t)
{
	return false;
}

extern "C" bool
native_legacy_prepare_scanout(void)
{
	return true;
}

extern "C" IOMemoryDescriptor *
native_legacy_surface_descriptor(OSObject *)
{
	return nullptr;
}

extern "C" uint64_t native_legacy_surface_width(OSObject *) { return 0; }
extern "C" uint64_t native_legacy_surface_height(OSObject *) { return 0; }
extern "C" uint64_t native_legacy_surface_stride(OSObject *) { return 0; }
extern "C" uint64_t native_legacy_surface_allocation(OSObject *) { return 0; }
extern "C" uint32_t native_legacy_surface_format(OSObject *) { return 0; }
extern "C" uint32_t native_legacy_surface_planes(OSObject *) { return 0; }

// The platform subclass that normally sends the vblank message is not part of
// this port, so the refresh words are not published yet.
extern "C" void
native_legacy_vsync_notify(void *display, uint64_t timestamp, uint64_t continuous,
    uint64_t interval)
{
}

extern "C" bool
native_legacy_set_refresh_properties(void *display)
{
	return false;
}

extern "C" void
native_legacy_vsync_observed(unsigned event, unsigned hz)
{
	IOLog("kona legacy-display: vsync event=%u hz=%u\n", event, hz);
}

static void
kona_legacy_report_registry(void)
{
	OSDictionary *matching = IOService::serviceMatching("NativeLegacyDisplay", nullptr);
	IOService *service = matching ? IOService::copyMatchingService(matching) : nullptr;

	if (matching) {
		matching->release();
	}
	if (!service) {
		IOLog("kona legacy-display: IORegistry NativeLegacyDisplay absent\n");
	} else {
		char path[192];
		int length = (int)sizeof(path);
		path[0] = '\0';
		service->getPath(path, &length, gIOServicePlane);
		IOLog("kona legacy-display: IORegistry NativeLegacyDisplay present class=%s path=%s\n",
		    service->getMetaClass()->getClassName(), path[0] ? path : "?");
		service->release();
	}
	matching = IOService::serviceMatching("IOMobileFramebufferLegacy", nullptr);
	service = matching ? IOService::copyMatchingService(matching) : nullptr;
	if (matching) {
		matching->release();
	}
	IOLog("kona legacy-display: IORegistry IOMobileFramebufferLegacy %s\n",
	    service ? "present" : "absent");
	if (service) {
		service->release();
	}
}

extern "C" void
native_legacy_display_probe(void)
{
	static bool done = false;
	void *handle;
	int meta;

	if (done) {
		return;
	}
	done = true;
	IOLog("kona legacy-display: late archive linked (8796 official recipe)\n");
	handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
	IOLog("kona legacy-display: preModLoad=%p\n", handle);
	if (!handle) {
		return;
	}
	native_legacy_display_static_init();
	meta = OSMetaClass::postModLoad(handle);
	IOLog("kona legacy-display: postModLoad=%d\n", meta);
	if (meta) {
		return;
	}
	{
		IOService *display = native_legacy_display_allocate();
		bool init = false;

		IOLog("kona legacy-display: allocate=%p\n", display);
		if (!display) {
			return;
		}
		IOLog("kona legacy-display: class=%s size=0x%x\n",
		    display->getMetaClass()->getClassName(),
		    display->getMetaClass()->getClassSize());
		init = display->init();
		IOLog("kona legacy-display: init=%d\n", init);
		if (!init) {
			display->release();
			return;
		}
		display->attach(IOService::getPlatform());
		display->registerService();
		IOLog("kona legacy-display: registered (NativeLegacyDisplay)\n");
	}
	kona_legacy_report_registry();
}

// The board's post-IOKit autoconf hook calls the late entry; keep it the same
// one-shot probe so the metaclasses are registered exactly once.
extern "C" void
native_legacy_display_probe(void);

extern "C" void
native_legacy_display_late_probe(void)
{
	native_legacy_display_probe();
}
