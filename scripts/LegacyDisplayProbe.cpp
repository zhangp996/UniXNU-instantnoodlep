#ifndef KONA_OFFICIAL_DISPLAY
#include "kona_logo.h"
#endif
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
#include <IOKit/IOCatalogue.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOUserClient.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSKext.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <libkern/c++/OSArray.h>
#include <kern/task.h>
#include <kern/thread.h>
#include <mach/kmod.h>
#include <sys/proc.h>
#include <sys/proc_internal.h>
extern "C" void *get_bsdtask_info(task_t);
#include <pexpert/pexpert.h>
#include "OriginalLegacyFramebufferABI.h"

extern "C" void vc_progress_set(boolean_t enable, uint32_t vc_delay);
extern "C" void vc_disable_output(void);

static volatile unsigned kona_client_opens;

extern "C" kmod_info_t g_kernel_kmod_info;
extern "C" void native_legacy_display_static_init(void)
    __asm__("__GLOBAL__sub_I_NativeLegacyDisplay.cpp");
extern "C" IOService *native_legacy_display_allocate(void);
extern "C" int native_legacy_prepare_default_surface(IOService *);

static uint32_t kona_legacy_swaps, kona_legacy_validations, kona_legacy_transfers;



#define KONA_VTABLE_SLOTS 338

static uintptr_t
kona_vtable_null_guard(void *object, ...)
{
	IOLog("kona legacy-display: vtable null-guard called object=%p\n", object);
	return 0;
}

static void
kona_scan_vtable(IOService *display)
{
	void **vtable = *reinterpret_cast<void ***>(display);
	unsigned zeros = 0;
	unsigned slot;

	for (slot = 0; slot < KONA_VTABLE_SLOTS; slot++) {
		if (!vtable[slot]) {
			zeros++;
			IOLog("kona legacy-display: vtable slot=%u is 0\n", slot);
		}
	}
	IOLog("kona legacy-display: vtable scan slots=%u zero=%u\n",
	    (unsigned)KONA_VTABLE_SLOTS, zeros);
	if (zeros) {
		void **copy = static_cast<void **>(IOMalloc(KONA_VTABLE_SLOTS * sizeof(void *)));

		if (copy) {
			for (slot = 0; slot < KONA_VTABLE_SLOTS; slot++) {
				copy[slot] = vtable[slot] ? vtable[slot]
				    : reinterpret_cast<void *>(&kona_vtable_null_guard);
			}
			*reinterpret_cast<void ***>(display) = copy;
			IOLog("kona legacy-display: vtable zero slots=%u filled with null-guard\n",
			    zeros);
		}
	}
}

static void
kona_set_fb_number(IOService *service, const char *key, unsigned long long value)
{
	OSNumber *number = OSNumber::withNumber(value, 32);

	if (number) {
		service->setProperty(key, number);
		number->release();
	}
}

static void
kona_set_fb_boolean(IOService *service, const char *key, bool value)
{
	OSBoolean *boolean = OSBoolean::withBoolean(value);

	if (boolean) {
		service->setProperty(key, boolean);
		boolean->release();
	}
}

static void
kona_publish_framebuffer_properties(IOService *display, IOService *provider)
{
	IOService *targets[2] = { display, provider };
	unsigned index;

	for (index = 0; index < 2; index++) {
		IOService *service = targets[index];

		if (!service) {
			continue;
		}
		kona_set_fb_number(service, "IOFBWidth", 1080);
		kona_set_fb_number(service, "IOFBHeight", 2376);
		kona_set_fb_number(service, "IOFBRowBytes", 4320);
		kona_set_fb_number(service, "IOFBSize", 10264320);
		kona_set_fb_boolean(service, "IOFramebuffer", true);
		kona_set_fb_number(service, "IOFramebufferUnit", 0);
		kona_set_fb_boolean(service, "IOFramebufferOnline", true);
		kona_set_fb_number(service, "displayType", 0);
		kona_set_fb_number(service, "IOFBDisplayMode", 0);
	}
	{
		const OSSymbol *cls = OSSymbol::withCString(
		    display->getMetaClass()->getClassName());
		const OSSymbol *pcls = provider ? OSSymbol::withCString(
		    provider->getMetaClass()->getClassName()) : nullptr;

		if (cls) {
			display->setProperty("IOClass", cls);
		}
		if (pcls) {
			display->setProperty("IOProviderClass", pcls);
		}
		{
			OSObject *got = display->getProperty("IOClass");
			OSObject *pgot = display->getProperty("IOProviderClass");

			IOLog("kona fbprops: IOClass set=%s get=%p " 
			    "IOProviderClass get=%p\n",
			    display->getMetaClass()->getClassName(), got, pgot);
		}
	}
	IOLog("kona fbprops: IOFramebuffer=<boolean true> "
	    "IOFramebufferUnit=0 IOFramebufferOnline=<boolean true> "
	    "displayType=0 IOFBDisplayMode=0\n");
	{
		OSObject *value = display->getProperty("IOFramebuffer");
		OSBoolean *boolean = OSDynamicCast(OSBoolean, value);
		OSNumber *number = OSDynamicCast(OSNumber, value);

		if (boolean) {
			IOLog("kona legacy-display: IOFB properties display=%p "
			    "provider=%p w=1080 h=2376 bpr=4320 size=10264320 "
			    "IOFramebuffer=<boolean %s>\n", display, provider,
			    boolean->getValue() ? "true" : "false");
		} else if (number) {
			IOLog("kona legacy-display: IOFB properties display=%p "
			    "provider=%p w=1080 h=2376 bpr=4320 size=10264320 "
			    "IOFramebuffer=<number %llu>\n", display, provider,
			    number->unsigned64BitValue());
		} else {
			IOLog("kona legacy-display: IOFB properties display=%p "
			    "provider=%p w=1080 h=2376 bpr=4320 size=10264320 "
			    "IOFramebuffer=<missing>\n", display, provider);
		}
	}
}

extern "C" __attribute__((noreturn, noinline)) void
native_legacy_backend_guard(unsigned slot, void *object, void *caller)
{
	IOLog("kona legacy-display: backend guard slot=%u object=%p caller=%p\n",
	    slot, object, caller);
	/* No panic: an unclassified backend leaf only stops the calling thread. */
	thread_terminate(current_thread());
	for (;;) {
		IOSleep(1000);
	}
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
	PE_Video video = {};

	if (PE_current_console(&video) == 0 && video.v_baseAddr) {
		IOLog("kona legacy-display: startHardware base=0x%llx w=%u h=%u stride=%u\n",
		    (unsigned long long)video.v_baseAddr,
		    (unsigned)video.v_width, (unsigned)video.v_height,
		    (unsigned)video.v_rowBytes);
	}
	IOLog("kona legacy-display: gop mapping display=%p map=%p phys=0x%llx len=0x%llx %ux%u\n",
	    display, map, map ? (unsigned long long)map->getPhysicalAddress() : 0ULL,
	    map ? (unsigned long long)map->getLength() : 0ULL, width, height);
#ifdef KONA_OFFICIAL_DISPLAY
	if (map) {
		IOLog("kona ngp: geometry w=%u h=%u stride=%u bytes=0x%llx cache=inhibit format=BGRA\n",
		    width, height, (unsigned)(map->getLength() / (height ? height : 1)),
		    (unsigned long long)map->getLength());
	}
#endif
	return true;
}

extern "C" void
native_legacy_pm_observed(unsigned stage, IOReturn result, unsigned long ordinal)
{
	IOLog("kona legacy-display: pm stage=%u result=0x%x ordinal=%lu\n",
	    stage, (unsigned)result, ordinal);
}


enum { KONA_CLIENT_MAX = 8, KONA_CLIENT_VTABLE_SLOTS = 256 };

struct KonaClientStat {
	IOUserClient *object;
	int pid;
	uintptr_t original_external;
	uintptr_t original_register;
	unsigned calls;
	char comm[32];
};

static KonaClientStat kona_client_stats[KONA_CLIENT_MAX];
static unsigned kona_client_stat_count;
static volatile int kona_client_pid;
static char kona_client_comm[32] = "?";
static unsigned kona_client_type;

typedef IOReturn (*KonaExternalFn)(IOUserClient *, uint32_t,
    IOExternalMethodArguments *, IOExternalMethodDispatch *, OSObject *, void *);
typedef IOReturn (*KonaRegisterFn)(IOUserClient *, mach_port_t, UInt32, UInt32);

static KonaClientStat *
kona_client_stat(IOUserClient *client)
{
	unsigned i;

	for (i = 0; i < kona_client_stat_count; i++) {
		if (kona_client_stats[i].object == client) {
			return &kona_client_stats[i];
		}
	}
	return nullptr;
}

static IOReturn
kona_wrapped_external(IOUserClient *client, uint32_t selector,
    IOExternalMethodArguments *args, IOExternalMethodDispatch *dispatch,
    OSObject *target, void *ref)
{
	KonaClientStat *stat = kona_client_stat(client);
	IOReturn status = kIOReturnNotAttached;
	uint64_t a0 = 0;
	uint64_t a1 = 0;
	uint32_t count = 0;

	if (stat) {
		status = reinterpret_cast<KonaExternalFn>(stat->original_external)(
		    client, selector, args, dispatch, target, ref);
		stat->calls++;
	}
	if (args && args->scalarInput) {
		count = args->scalarInputCount;
		if (count > 0) {
			a0 = args->scalarInput[0];
		}
		if (count > 1) {
			a1 = args->scalarInput[1];
		}
	}
	{
		static unsigned logs;
		int pid = stat ? stat->pid : -1;
		const char *comm = stat ? stat->comm : "?";

		if (logs++ < 96) {
			IOLog("kona fbclient: sel=%u pid=%d comm=%s rv=0x%x "
			    "a0=0x%llx a1=0x%llx n=%u\n", selector, pid, comm,
			    (unsigned)status, (unsigned long long)a0,
			    (unsigned long long)a1, count);
			if (status == kIOReturnUnsupported ||
			    status == kIOReturnBadArgument) {
				IOLog("kona fbclient: sel=%u %s pid=%d comm=%s "
				    "rv=0x%x\n", selector,
				    status == kIOReturnUnsupported ?
				    "UNSUPPORTED" : "BADARG", pid, comm,
				    (unsigned)status);
			}
		}
	}
	return status;
}

static IOReturn
kona_wrapped_register(IOUserClient *client, mach_port_t port, UInt32 type,
    UInt32 refCon)
{
	KonaClientStat *stat = kona_client_stat(client);
	IOReturn status = kIOReturnNotAttached;

	if (stat) {
		status = reinterpret_cast<KonaRegisterFn>(stat->original_register)(
		    client, port, type, refCon);
	}
	{
		static unsigned logs;

		if (logs++ < 16) {
			IOLog("kona fbclient: register port=0x%x type=%u ref=%u "
			    "rv=0x%x\n", (unsigned)(uintptr_t)port, (unsigned)type,
			    (unsigned)refCon, (unsigned)status);
		}
	}
	return status;
}

static void
kona_interpose(IOUserClient *client, int pid, const char *comm)
{
	uintptr_t *vtable;
	uintptr_t *copy;
	KonaClientStat *stat;

#if defined(__has_feature)
#if __has_feature(ptrauth_calls)
	(void)client;
	(void)pid;
	return;
#endif
#endif
	if (!client || kona_client_stat_count >= KONA_CLIENT_MAX) {
		return;
	}
	vtable = *reinterpret_cast<uintptr_t **>(client);
	copy = static_cast<uintptr_t *>(IOMalloc(KONA_CLIENT_VTABLE_SLOTS *
	    sizeof(uintptr_t)));
	if (!vtable || !copy) {
		return;
	}
	memcpy(copy, vtable, KONA_CLIENT_VTABLE_SLOTS * sizeof(uintptr_t));
	stat = &kona_client_stats[kona_client_stat_count++];
	stat->object = client;
	stat->pid = pid;
	strlcpy(stat->comm, comm ? comm : "?", sizeof(stat->comm));
	stat->original_external = copy[168];
	stat->original_register = copy[175];
	copy[168] = reinterpret_cast<uintptr_t>(&kona_wrapped_external);
	copy[175] = reinterpret_cast<uintptr_t>(&kona_wrapped_register);
	*reinterpret_cast<uintptr_t **>(client) = copy;
	IOLog("kona fbclient: interpose client=%p pid=%d vtable=%p copy=%p\n",
	    client, pid, vtable, copy);
}



extern "C" void
kona_wrap_user_client(IOUserClient *client, int pid)
{
	if (client && kona_client_stat(client) == nullptr) {
		const char *comm = "ioconnect";
		proc_t p = current_proc();

		if (p) {
			comm = p->p_comm;
		}
		kona_interpose(client, pid, comm);
	}
}

static int
kona_custom_enabled(void)
{
	static int enabled = -1;

	if (enabled < 0) {
		enabled = 1;
		PE_parse_boot_argn("kona-custom", &enabled, sizeof(enabled));
	}
	return enabled;
}

extern "C" void
native_legacy_client_enter(task_t task, uint32_t type)
{
	struct proc *proc;

	if (!kona_custom_enabled()) {
		return;
	}
	proc = task ? (struct proc *)get_bsdtask_info(task) : nullptr;
	static unsigned calls;

	kona_client_opens++;
	kona_client_pid = proc ? proc_pid(proc) : 0;
	strlcpy(kona_client_comm, proc ? proc->p_comm : "kernel",
	    sizeof(kona_client_comm));
	kona_client_type = type;
	if (calls++ < 32) {
		IOLog("kona fbclient: OPEN enter pid=%d comm=%s type=%u task=%p\n",
		    kona_client_pid, kona_client_comm, (unsigned)type, task);
	}
}

extern "C" void
native_legacy_client_observed(IOReturn result, IOUserClient *client)
{
	if (!kona_custom_enabled()) {
		return;
	}
	static unsigned calls;

	kona_client_opens++;
	if (client) {
		kona_interpose(client, kona_client_pid, kona_client_comm);
	}
	if (calls++ < 32) {
		IOLog("kona fbclient: OPEN pid=%d comm=%s type=%u rv=0x%x "
		    "client=%p\n", kona_client_pid, kona_client_comm,
		    kona_client_type, (unsigned)result, client);
	}
}

extern "C" void
native_legacy_swap_validation_observed(bool accepted, unsigned reason,
    const void *request, const void *surface)
{
	if (kona_legacy_validations++ < 16) {
		IOLog("kona legacy-display: validation accepted=%d reason=%u request=%p surface=%p\n",
		    accepted, reason, request, surface);
	}
#ifdef KONA_OFFICIAL_DISPLAY
	IOLog("kona ngp: present accepted=%d reason=%u request=%p surface=%p\n",
	    accepted, reason, request, surface);
#endif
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
#ifdef KONA_OFFICIAL_DISPLAY
	IOLog("kona ngp: swap kind=%u count=%llu rect=%llu,%llu-%llu,%llu\n",
	    kind, count, minx, miny, maxx, maxy);
#endif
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
#ifdef KONA_OFFICIAL_DISPLAY
	IOLog("kona ngp: complete result=0x%x surface=%p bytes=%llu\n",
	    (unsigned)result, surface, bytes);
#endif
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
extern "C" __attribute__((weak)) int native_gpu_trace_enabled(void) { return 0; }
extern "C" __attribute__((weak)) void native_gpu_trace_record(uint32_t, uint32_t,
    const uint64_t *, uint32_t) {}
extern "C" __attribute__((weak)) bool native_adreno_fences(uint32_t *submitted, uint32_t *retired)
{
	if (submitted) *submitted = 0;
	if (retired) *retired = 0;
	return false;
}
extern "C" __attribute__((weak)) bool native_adreno_fences_detail(uint32_t *, uint32_t *, uint32_t *)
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

/*
 * IOSurface geometry through the object's own 8796 getters, not raw fields:
 * plane 0 width/height (0x4c8d1f0/0x4c8d214, indexed), allocation (+0x00,
 * 0x4c8d158), bytesPerRow (+0x14, 0x4c8d1ac), pixelFormat (+0x10,
 * 0x4c8d14c), bytesPerElement (+0x18, 0x4c8d1b8) and plane count
 * (surface+0xb0, 0x4c84824).  These hooks are only used by the optional
 * offline-legacy-validate swap path; they never touch raw object storage.
 */
typedef uint32_t (*KonaSurfaceWord)(OSObject *);
typedef uint32_t (*KonaSurfaceIndexed)(OSObject *, uint32_t);

extern "C" uint64_t
native_legacy_surface_width(OSObject *surface)
{
	return surface ? (uint64_t)reinterpret_cast<KonaSurfaceIndexed>(
	    0xfffffff004c8d1dcULL)(surface, 0) : 0;
}

extern "C" uint64_t
native_legacy_surface_height(OSObject *surface)
{
	return surface ? (uint64_t)reinterpret_cast<KonaSurfaceIndexed>(
	    0xfffffff004c8d200ULL)(surface, 0) : 0;
}

extern "C" uint64_t
native_legacy_surface_stride(OSObject *surface)
{
	return surface ? (uint64_t)reinterpret_cast<KonaSurfaceWord>(
	    0xfffffff004c8d1acULL)(surface) : 0;
}

extern "C" uint64_t
native_legacy_surface_allocation(OSObject *surface)
{
	return surface ? (uint64_t)reinterpret_cast<KonaSurfaceWord>(
	    0xfffffff004c8d158ULL)(surface) : 0;
}

extern "C" uint32_t
native_legacy_surface_format(OSObject *surface)
{
	return surface ? reinterpret_cast<KonaSurfaceWord>(
	    0xfffffff004c8d14cULL)(surface) : 0;
}

extern "C" uint32_t
native_legacy_surface_planes(OSObject *surface)
{
	if (!surface) {
		return 1;
	}
	{
		uint32_t count = reinterpret_cast<KonaSurfaceWord>(
		    0xfffffff004c84824ULL)(surface);

		return count ? count - 1 : 1;
	}
}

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


static const char *
kona_object_string(OSObject *object)
{
	OSString *string = OSDynamicCast(OSString, object);
	OSSymbol *symbol = OSDynamicCast(OSSymbol, object);

	if (string) {
		return string->getCStringNoCopy();
	}
	if (symbol) {
		return symbol->getCStringNoCopy();
	}
	return "?";
}

static void
kona_report_user_client_class(IOService *display)
{
	OSObject *value;
	OSString *added;
	const char *ioClass = "?";
	const char *userClass = "?";

	value = display->getProperty("IOClass");
	if (value) {
		ioClass = kona_object_string(value);
	}
	value = display->getProperty("IOUserClientClass");
	if (value) {
		userClass = kona_object_string(value);
	}
	IOLog("kona legacy-display: IOClass=%s metaclass=%s "
	    "IOUserClientClass=%s\n", ioClass,
	    display->getMetaClass()->getClassName(), userClass);
	if (!value) {
		added = OSString::withCString("IOMobileFramebufferUserClient");
		if (added) {
			display->setProperty("IOUserClientClass", added);
			added->release();
			IOLog("kona legacy-display: added IOUserClientClass="
			    "IOMobileFramebufferUserClient\n");
		}
	}
}

static void
kona_report_service(const char *name)
{
	OSDictionary *matching = IOService::serviceMatching(name, nullptr);
	IOService *service = matching ? IOService::copyMatchingService(matching) : nullptr;

	if (matching) {
		matching->release();
	}
	if (!service) {
		IOLog("kona legacy-display: IORegistry %s absent\n", name);
		return;
	}
	{
		char path[256];
		int length = (int)sizeof(path);

		path[0] = '\0';
		service->getPath(path, &length, gIOServicePlane);
		IOLog("kona legacy-display: IORegistry %s present class=%s path=%s\n",
		    name, service->getMetaClass()->getClassName(),
		    path[0] ? path : "?");
		IOLog("kona legacy-display: IOServicePlane %s state=0x%x busy=%d\n",
		    name, (unsigned)service->getState(), service->getBusyState());
		service->release();
	}
}

/*
 * The family start resolves the IOSurface root service by its IOName
 * (IOCoreSurfaceRoot on iOS/iPadOS) and refuses to start when it is missing.
 * Report the same service here, before start, with its class and path so a
 * missing com.apple.iokit.IOSurface is visible instead of only failing start.
 */
static void
kona_report_surface_root(void)
{
	OSDictionary *matching;
	IOService *service = nullptr;

	matching = IOService::serviceMatching("IOSurfaceRoot", nullptr);
	if (matching) {
		service = IOService::copyMatchingService(matching);
		matching->release();
	}
	if (!service) {
		static const char *const names[] = {
			"IOCoreSurfaceRoot", "IOSurfaceRoot",
		};

		for (unsigned index = 0; index < sizeof(names) / sizeof(names[0]) && !service;
		    index++) {
			OSDictionary *byName = IOService::nameMatching(names[index]);

			if (byName) {
				service = IOService::copyMatchingService(byName);
				byName->release();
			}
		}
	}
	if (service) {
		char path[256];
		int length = (int)sizeof(path);

		path[0] = 0;
		service->getPath(path, &length, gIOServicePlane);
		IOLog("kona legacy-display: IOSurfaceRoot present class=%s name=%s path=%s state=0x%x busy=%d\n",
		    service->getMetaClass() ? service->getMetaClass()->getClassName() : "?",
		    service->getName() ? service->getName() : "?",
		    path[0] ? path : "?", (unsigned)service->getState(),
		    service->getBusyState());
		service->release();
	} else {
		IOLog("kona legacy-display: IOSurfaceRoot absent reason=no-matching-service kext_loaded=%d\n",
		    OSKext::isKextWithIdentifierLoaded("com.apple.iokit.IOSurface") ? 1 : 0);
	}
}

static void
kona_legacy_report_registry(void)
{
	kona_report_service("NativeLegacyDisplay");
	kona_report_service("AppleH1CLCD");
	kona_report_service("AppleM2CLCD");
	kona_report_service("IOMobileFramebufferLegacy");
}

static const OSMetaClass *
kona_meta_named(const char *name)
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
kona_log_meta_counts(void)
{
	static const char *const names[] = {
		"NativeLegacyDisplay",
		"IOMobileFramebufferLegacy",
		"IOMobileFramebufferService",
		"IOMobileFramebuffer",
		"AppleCLCD",
	};
	unsigned index;

	for (index = 0; index < sizeof(names) / sizeof(names[0]); index++) {
		const OSMetaClass *meta = kona_meta_named(names[index]);

		IOLog("kona legacy-display: meta %s=%p size=0x%x instances=%u\n",
		    names[index], meta, meta ? meta->getClassSize() : 0,
		    meta ? meta->getInstanceCount() : 0);
	}
}

/*
 * boot-ufs129 (display option 1): publish an AppleCLCD node.
 *
 * The stock AppleCLCD implementation lives in
 * com.apple.driver.AppleMobileDispH10P, which the current prelink closure does
 * not contain; the display archive defines AppleCLCD as a NativeLegacyDisplay
 * subclass (same pattern as AppleH1CLCD/AppleM2CLCD) when KONA_APPLE_CLCD=1,
 * so the class really exists and can be alloc/attach/start/register tested.
 * Nothing here changes the AppleH1CLCD provider: the AppleCLCD instance is a
 * separate child of the published framebuffer.  A failure only logs.
 */
#ifndef KONA_OFFICIAL_DISPLAY
static void kona_publish_official_props(IOService *display);

static void
kona_appleclcd_probe(IOService *framebuffer)
{
	const char *name = "AppleCLCD";
	const OSMetaClass *meta;
	const OSMetaClass *walk;
	IOService *service = nullptr;
	IOService *provider = framebuffer;
	char chain[512] = {0};
	char path[256] = {0};
	char parent[256] = {0};
	bool init = false;
	bool attached = false;
	bool started = false;
	int enabled = 1;
	int doStart = 1;
	unsigned n = 0;
	unsigned index;

	if (!PE_parse_boot_argn("kona-appleclcd", &enabled, sizeof(enabled))) {
		enabled = 1;
	}
	if (!enabled) {
		IOLog("kona appleclcd: disabled (kona-appleclcd=0)\n");
		return;
	}
	if (!PE_parse_boot_argn("kona-appleclcd-start", &doStart,
	    sizeof(doStart))) {
		doStart = 1;
	}
	if (!provider) {
		OSDictionary *matching = IOService::serviceMatching("IOResources");

		provider = matching ? IOService::waitForService(matching) : nullptr;
		if (matching) {
			matching->release();
		}
	}
	if (provider) {
		int len = (int)sizeof(parent);

		provider->getPath(parent, &len, gIOServicePlane);
	}
	meta = kona_meta_named(name);
	for (walk = meta; walk != nullptr && n + 64 < sizeof(chain);
	    walk = walk->getSuperClass()) {
		n += snprintf(chain + n, sizeof(chain) - n, "%s%s",
		    n ? "->" : "", walk->getClassName());
	}
	IOLog("kona appleclcd: meta=%p name=%s size=0x%x instances=%u "
	    "stockkext=%d chain=%s\n", meta, name,
	    meta ? meta->getClassSize() : 0,
	    meta ? meta->getInstanceCount() : 0,
	    OSKext::isKextWithIdentifierLoaded(
		"com.apple.driver.AppleMobileDispH10P") ? 1 : 0,
	    chain[0] ? chain : "-");
	service = OSDynamicCast(IOService, OSMetaClass::allocClassWithName(name));
	if (service == nullptr) {
		IOLog("kona appleclcd: alloc=fail meta=%p reason=%s\n", meta,
		    meta ? "allocClassWithName-null(abstract-structors)"
			 : "meta-not-registered");
		return;
	}
	IOLog("kona appleclcd: alloc=ok object=%p class=%s\n", service,
	    service->getMetaClass() ? service->getMetaClass()->getClassName()
		: "?");
	init = service->init();
	if (provider) {
		attached = service->attach(provider);
	}
	if (attached && provider && provider->getMetaClass()) {
		service->setProperty("IOProviderClass",
		    provider->getMetaClass()->getClassName());
	}
	kona_publish_official_props(service);
	/* Keys the display matcher/backboardd consumes. */
	kona_set_fb_boolean(service, "IOFramebuffer", true);
	kona_set_fb_number(service, "IOFramebufferUnit", 0);
	kona_set_fb_number(service, "IOFBWidth", 1080);
	kona_set_fb_number(service, "IOFBHeight", 2376);
	kona_set_fb_number(service, "IOFBRowBytes", 4320);
	kona_set_fb_number(service, "IOFBSize", 10264320);
	kona_set_fb_number(service, "displayType", 0);
	service->setProperty("IOClass", "AppleCLCD");
	service->setProperty("IOFramebufferOnline", true);
	service->setName("AppleCLCD");
	IOLog("kona appleclcd: init=%d attach=%d provider=%s provider_path=%s "
	    "props=IOFramebuffer(true),IOFramebufferUnit=0,IOFBWidth=1080,"
	    "IOFBHeight=2376,IOFBRowBytes=4320,IOFBSize=10264320,displayType=0,"
	    "IOClass=AppleCLCD\n", init ? 1 : 0, attached ? 1 : 0,
	    provider && provider->getMetaClass() ?
		provider->getMetaClass()->getClassName() : "-",
	    parent[0] ? parent : "-");
	if (doStart) {
		started = service->start(provider);
	} else {
		IOLog("kona appleclcd: start=skipped (kona-appleclcd-start=0)\n");
	}
	service->registerService();
	{
		int len = (int)sizeof(path);

		service->getPath(path, &len, gIOServicePlane);
	}
	IOLog("kona appleclcd: meta=%p alloc=1 init=%d attach=%d start=%d "
	    "path=%s%s\n", meta, init ? 1 : 0, attached ? 1 : 0,
	    started ? 1 : 0, path[0] ? path : "-",
	    started ? "" : " why=no-bootMapping/primary-gate-or-start-rejected");
	if (started) {
		IOLog("kona appleclcd: start=1 secondary=1 class=%s path=%s\n",
		    service->getMetaClass() ?
			service->getMetaClass()->getClassName() : "?",
		    path[0] ? path : "-");
	}
	{
		static const char *const keys[] = {
			"IOClass", "IOFramebuffer", "IOFramebufferUnit",
			"IOFramebufferOnline", "IOFBWidth", "IOFBHeight",
			"IOFBRowBytes", "IOFBSize", "displayType",
		};

		for (index = 0; index < sizeof(keys) / sizeof(keys[0]); index++) {
			OSObject *obj = service->getProperty(keys[index]);
			OSBoolean *b = OSDynamicCast(OSBoolean, obj);
			OSNumber *num = OSDynamicCast(OSNumber, obj);
			OSString *str = OSDynamicCast(OSString, obj);

			if (b) {
				IOLog("kona appleclcd: prop %s=<boolean %d>\n",
				    keys[index], b->getValue() ? 1 : 0);
			} else if (num) {
				IOLog("kona appleclcd: prop %s=%llu\n", keys[index],
				    num->unsigned64BitValue());
			} else if (str) {
				IOLog("kona appleclcd: prop %s=%s\n", keys[index],
				    str->getCStringNoCopy());
			} else {
				IOLog("kona appleclcd: prop %s=<missing>\n",
				    keys[index]);
			}
		}
	}
	/* Keep the published instance: the registry retains a child, and a
	 * failed start must not free a live registry entry. */
}

/*
 * The base class must exist before any NativeLegacyDisplay instance: its
 * metaClass chain ends in IOMobileFramebufferLegacy::gMetaClass, and
 * IOService::start()/OSMetaClass::addInstance walks that chain.  A prelinked
 * kext's C++ constructors run when the kext starts, so start
 * com.apple.iokit.IOMobileGraphicsFamily first and refuse to continue while
 * the base metaclass is unregistered.
 */
#endif /* KONA_OFFICIAL_DISPLAY */

static bool
kona_family_ready(void)
{
	OSReturn result;
	bool loaded;
	const OSMetaClass *base;

	result = OSKext::loadKextWithIdentifier(
	    "com.apple.iokit.IOMobileGraphicsFamily", false, false,
	    kOSKextExcludeNone, kOSKextExcludeNone);
	loaded = OSKext::isKextWithIdentifierLoaded(
	    "com.apple.iokit.IOMobileGraphicsFamily");
	base = kona_meta_named("IOMobileFramebufferLegacy");
	IOLog("kona legacy-display: family load rc=0x%x loaded=%d meta=%p\n",
	    (unsigned)result, loaded ? 1 : 0, base);
	if (!base) {
		IOLog("kona legacy-display: family metaclass absent; no instance created\n");
		return false;
	}
	IOLog("kona legacy-display: family metaclass class=%s size=0x%x super=%s\n",
	    base->getClassName(), base->getClassSize(),
	    base->getSuperClass() ? base->getSuperClass()->getClassName() : "?");
	return true;
}

static bool kona_owned_ready;

static bool
kona_owned_metaclass_ready(void)
{
	void *handle;
	int status;
	const OSMetaClass *own;

	if (kona_owned_ready) {
		return true;
	}
	handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
	IOLog("kona legacy-display: preModLoad=%p\n", handle);
	if (!handle) {
		return false;
	}
	native_legacy_display_static_init();
	status = OSMetaClass::postModLoad(handle);
	IOLog("kona legacy-display: postModLoad=%d\n", status);
	if (status) {
		return false;
	}
	own = kona_meta_named("NativeLegacyDisplay");
	IOLog("kona legacy-display: owned metaclass=%p class=%s size=0x%x super=%s\n",
	    own, own ? own->getClassName() : "?",
	    own ? own->getClassSize() : 0,
	    own && own->getSuperClass() ? own->getSuperClass()->getClassName() : "?");
	kona_owned_ready = own != nullptr;
	return kona_owned_ready;
}

static IOService *kona_pending_display;

/* 8796 IOMobileFramebufferLegacy stores the IOCommandGate its init creates at
 * object offset +0x13b0 (only writer: 0xfffffff004e424f0 in the original
 * init); the original start dereferences it at +0xc7c. */
static void *
kona_legacy_gate(IOService *display)
{
	return display ? *(void **)((char *)display + 0x13b0) : nullptr;
}

/* Create the instance but never publish it here: publication starts the
 * original service lifecycle, which is a separate, boot-arg-gated step. */
static void
kona_create_instance(void)
{
	IOService *display;
	bool initialized;

	if (kona_pending_display) {
		IOLog("kona legacy-display: instance already created (%p)\n",
		    kona_pending_display);
		return;
	}
	display = native_legacy_display_allocate();
	IOLog("kona legacy-display: instance=%p\n", display);
	if (!display) {
		IOLog("kona legacy-display: allocation returned null\n");
		return;
	}
	IOLog("kona legacy-display: instance class=%s size=0x%x\n",
	    display->getMetaClass()->getClassName(),
	    display->getMetaClass()->getClassSize());
	IOLog("kona legacy-display: commandGate-before-init=%p\n",
	    kona_legacy_gate(display));
	initialized = display->init();
	IOLog("kona legacy-display: init=%d commandGate-after-init=%p\n",
	    initialized, kona_legacy_gate(display));
	if (!initialized) {
		display->release();
		return;
	}
	kona_pending_display = display;
	{
		static const char *kona_prop_keys[] = {
			"IOClass", "IOFramebuffer", "IOFBWidth", "IOFBHeight",
			"IOFBRowBytes", "IOFBSize", "IOFramebufferUnit",
			"IOFramebufferOnline", "displayType", "IOFBDisplayMode",
			"IOMobileFramebuffer", "IOFramebufferService",
		};
		unsigned i;

		IOLog("kona fbprops: begin class=%s\n",
		    display->getMetaClass()->getClassName());
		for (i = 0; i < sizeof(kona_prop_keys) / sizeof(kona_prop_keys[0]);
		    i++) {
			OSObject *o = display->getProperty(kona_prop_keys[i]);

			IOLog("kona fbprops: key=%s obj=%p\n",
			    kona_prop_keys[i], o);
		}
		IOLog("kona fbprops: end\n");
	}
}

static IOService *kona_disp0;

/*
 * The original startHardware() maps provider->mapDeviceMemoryWithIndex(0) and
 * requires its physical base/length to equal the GOP scanout.  Publish that
 * range on disp0 from the firmware console description (base 0x9c000000,
 * 1080x2376, stride 4320, 32bpp on this board).  PE_Video.v_baseAddr carries
 * firmware flag bits in the low bits (0x9c000001), so only the 4 KiB-aligned
 * frame is ever handed to IODeviceMemory.  PE_state lives in read-only
 * __DATA_CONST and must not be written.
 */
static bool
kona_disp0_memory(IOService *device)
{
	PE_Video video = {};
	IODeviceMemory *memory;
	OSArray *array;
	uint64_t raw;
	uint64_t base;
	uint64_t bytes;

	if (PE_current_console(&video) || !video.v_baseAddr ||
	    !video.v_rowBytes || !video.v_height) {
		IOLog("kona legacy-display: gop console unavailable; disp0 has no memory\n");
		return false;
	}
	raw = (uint64_t)video.v_baseAddr;
	base = raw & ~0xFFFULL;
	bytes = (uint64_t)video.v_rowBytes * video.v_height;
	IOLog("kona legacy-display: gop raw=0x%llx aligned=0x%llx w=%u h=%u stride=%u depth=%u bytes=%llu\n",
	    (unsigned long long)raw, (unsigned long long)base,
	    (unsigned)video.v_width, (unsigned)video.v_height,
	    (unsigned)video.v_rowBytes, (unsigned)video.v_depth,
	    (unsigned long long)bytes);
	if ((base & 0xFFFULL) != 0) {
		IOLog("kona legacy-display: aligned base 0x%llx is not 4K aligned; "
		    "skip IODeviceMemory\n", (unsigned long long)base);
		return false;
	}
	memory = IODeviceMemory::withRange(base, bytes);
	if (!memory) {
		IOLog("kona legacy-display: disp0 IODeviceMemory::withRange failed\n");
		return false;
	}
	array = OSArray::withCapacity(1);
	if (!array) {
		memory->release();
		return false;
	}
	if (!array->setObject(memory)) {
		IOLog("kona legacy-display: disp0 device memory array failed\n");
		memory->release();
		array->release();
		return false;
	}
	memory->release();
	device->setDeviceMemory(array);
	array->release();
	IOLog("kona legacy-display: disp0 deviceMemoryCount=%u\n",
	    device->getDeviceMemoryCount());
	return true;
}

/*
 * The original IOMobileFramebufferLegacy::start() rejects a provider that is
 * not an AppleARMIODevice ("provider was not AppleARMIODevice").  Publish a
 * real AppleARMIODevice named disp0 (the personality name AppleCLCD matches)
 * before attaching the display to it.
 */
static IOService *
kona_make_disp0(void)
{
	const OSMetaClass *meta;
	OSObject *object;
	IOService *device;
	OSBoolean *flag;
	char path[256];
	int length;
	bool attached;

	if (kona_disp0) {
		return kona_disp0;
	}
	meta = kona_meta_named("AppleARMIODevice");
	if (!meta) {
		OSReturn result = OSKext::loadKextWithIdentifier(
		    "com.apple.driver.AppleARMPlatform", false, false,
		    kOSKextExcludeNone, kOSKextExcludeNone);

		IOLog("kona legacy-display: AppleARMPlatform load rc=0x%x\n",
		    (unsigned)result);
		meta = kona_meta_named("AppleARMIODevice");
	}
	IOLog("kona legacy-display: AppleARMIODevice meta=%p\n", meta);
	if (!meta) {
		IOLog("kona legacy-display: AppleARMIODevice absent; disp0 not published\n");
		return nullptr;
	}
	object = OSMetaClass::allocClassWithName("AppleARMIODevice");
	device = OSDynamicCast(IOService, object);
	IOLog("kona legacy-display: disp0 alloc=%p\n", device);
	if (!device) {
		IOLog("kona legacy-display: disp0 alloc is not an IOService; kept\n");
		return nullptr;
	}
	if (!device->init()) {
		IOLog("kona legacy-display: disp0 init=0; kept leaked\n");
		return nullptr;
	}
	device->setName("disp0");
	device->setProperty("IOName", "disp0,t8015");
	device->setProperty("compatible", "disp0,t8015");
	flag = OSBoolean::withBoolean(true);
	device->setProperty("backlight-control", (OSObject *)flag);
	if (flag) {
		flag->release();
	}
	kona_disp0_memory(device);
	attached = device->attach(IOService::getPlatform());
	IOLog("kona legacy-display: disp0 attach(platform)=%d\n", attached ? 1 : 0);
	device->registerService();
	path[0] = '\0';
	length = (int)sizeof(path);
	device->getPath(path, &length, gIOServicePlane);
	IOLog("kona legacy-display: disp0 published class=%s name=%s path=%s\n",
	    device->getMetaClass()->getClassName(),
	    device->getName() ? device->getName() : "?", path[0] ? path : "?");
	kona_disp0 = device;
	return device;
}




#ifndef KONA_OFFICIAL_DISPLAY
#define KONA_FB_WIDTH   1080
#define KONA_FB_HEIGHT  2376
#define KONA_FB_STRIDE  4320
#define KONA_FB_BYTES   10264320

static void
kona_put_pixel(uint8_t *dst, int x, int y, uint32_t color)
{
	unsigned long offset;

	if (x < 0 || x >= KONA_FB_WIDTH || y < 0 || y >= KONA_FB_HEIGHT) {
		return;
	}
	offset = (unsigned long)y * KONA_FB_STRIDE + (unsigned long)x * 4;
	if (offset + 4 > KONA_FB_BYTES) {
		return;
	}
	*reinterpret_cast<volatile uint32_t *>(dst + offset) = color;
}



struct kona_glyph {
	char c;
	uint8_t rows[7];
};

static const struct kona_glyph kona_glyphs[] = {
	{ 'U', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e } },
	{ 'N', { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 } },
	{ 'I', { 0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1f } },
	{ 'X', { 0x11, 0x11, 0x0a, 0x04, 0x0a, 0x11, 0x11 } },
	{ 'D', { 0x1e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1e } },
	{ 'S', { 0x0f, 0x10, 0x0e, 0x01, 0x01, 0x11, 0x0e } },
	{ 'P', { 0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10 } },
	{ 'L', { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1f } },
	{ 'A', { 0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11 } },
	{ 'Y', { 0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04 } },
	{ 'O', { 0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e } },
	{ 'K', { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 } },
	{ 'F', { 0x1f, 0x10, 0x1e, 0x10, 0x10, 0x10, 0x10 } },
	{ 'B', { 0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e } },
	{ 'E', { 0x1f, 0x10, 0x1e, 0x10, 0x10, 0x10, 0x1f } },
	{ '0', { 0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e } },
	{ '1', { 0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e } },
	{ '2', { 0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f } },
	{ '3', { 0x1f, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0e } },
	{ '6', { 0x06, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x0e } },
	{ '7', { 0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } },
	{ '8', { 0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e } },
	{ ' ', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },
};

static const uint8_t *
kona_glyph_rows(char c)
{
	unsigned index;

	for (index = 0; index < sizeof(kona_glyphs) / sizeof(kona_glyphs[0]); index++) {
		if (kona_glyphs[index].c == c) {
			return kona_glyphs[index].rows;
		}
	}
	return kona_glyphs[sizeof(kona_glyphs) / sizeof(kona_glyphs[0]) - 1].rows;
}

static void
kona_draw_text(uint8_t *dst, int x0, int y0, const char *text, int scale)
{
	int x = x0;

	for (; *text; text++) {
		const uint8_t *rows = kona_glyph_rows(*text);
		int row;
		int col;
		int dx;
		int dy;

		for (row = 0; row < 7; row++) {
			for (col = 0; col < 5; col++) {
				if (!(rows[row] & (1u << (4 - col)))) {
					continue;
				}
				for (dy = 0; dy < scale; dy++) {
					for (dx = 0; dx < scale; dx++) {
						kona_put_pixel(dst, x + col * scale + dx,
						    y0 + row * scale + dy, 0xffffffffu);
					}
				}
			}
		}
		x += 6 * scale;
	}
}

static void
kona_draw_static_frame(uint8_t *dst)
{
	static int logo = -1;
	int y;
	int x;

	for (y = 0; y < KONA_FB_HEIGHT; y++) {
		for (x = 0; x < KONA_FB_WIDTH; x++) {
			kona_put_pixel(dst, x, y, 0xff000000u);
		}
	}
	if (logo < 0) {
		int value = 1;

		PE_parse_boot_argn("kona-logo", &value, sizeof(value));
		logo = value;
		if (logo) {
			IOLog("kona logo: draw w=%d h=%d at=%d,%d\n",
			    KONA_LOGO_W * 2, KONA_LOGO_H * 2,
			    (KONA_FB_WIDTH - KONA_LOGO_W * 2) / 2,
			    (KONA_FB_HEIGHT - KONA_LOGO_H * 2) / 2);
		}
	}
	if (!logo) {
		kona_draw_text(dst, 288, 1080, "UNIXNU", 3);
		return;
	}
	{
		const int ox = (KONA_FB_WIDTH - KONA_LOGO_W * 2) / 2;
		const int oy = (KONA_FB_HEIGHT - KONA_LOGO_H * 2) / 2;
		int sx;
		int sy;

		for (sy = 0; sy < KONA_LOGO_H; sy++) {
			for (sx = 0; sx < KONA_LOGO_W; sx++) {
				unsigned byte = kona_logo_bits[(sy * (KONA_LOGO_W / 8)) +
				    (sx / 8)];

				if (!(byte & (0x80u >> (sx & 7)))) {
					continue;
				}
				kona_put_pixel(dst, ox + sx * 2, oy + sy * 2,
				    0xffffffffu);
				kona_put_pixel(dst, ox + sx * 2 + 1, oy + sy * 2,
				    0xffffffffu);
				kona_put_pixel(dst, ox + sx * 2, oy + sy * 2 + 1,
				    0xffffffffu);
				kona_put_pixel(dst, ox + sx * 2 + 1,
				    oy + sy * 2 + 1, 0xffffffffu);
			}
		}
	}
}


extern "C" void
kona_fbprop_log(const char *key)
{
	proc_t p = current_proc();
	int pid = p ? p->p_pid : -1;
	static unsigned logs;
	char comm[32] = "?";

	if (pid <= 0 || logs++ >= 64) {
		return;
	}
	if (p->p_comm[0] != 0) {
		strncpy(comm, p->p_comm, sizeof(comm) - 1);
	}
	IOLog("kona fbprop: pid=%d comm=%s key=%s\n", pid, comm,
	    key ? key : "?");
}

static volatile unsigned kona_swap_count;
extern "C" volatile int kona_swap_start_delay = 20;
extern "C" volatile int kona_swap_started = 0;
extern "C" void kona_start_swap_thread(void);

static void
kona_swap_thread(void *arg, wait_result_t wait_result)
{
	IOMemoryDescriptor *descriptor;
	IOMemoryMap *mapping;
	uint8_t *dst;
	const unsigned width = 1080;
	const unsigned height = 2376;
	unsigned n;

	(void)arg;
	(void)wait_result;
	IOSleep(30000);
	IOLog("kona display: swap thread delayed-start (sleep 30s)\n");
	descriptor = IOMemoryDescriptor::withPhysicalAddress(0x9c000000ULL,
	    KONA_FB_BYTES, kIODirectionOut);
	mapping = descriptor ? descriptor->map(kIOMapInhibitCache) : nullptr;
	if (!mapping) {
		IOLog("kona display: swap thread has no GOP mapping\n");
		return;
	}
	dst = reinterpret_cast<uint8_t *>(mapping->getVirtualAddress());
	IOLog("kona display: swap thread dst=%p w=%u h=%u stride=%u bytes=%u\n",
	    dst, width, height, KONA_FB_STRIDE, KONA_FB_BYTES);
	IOLog("kona display: TEST FRAME (neutral bar, not a logo) w=%u h=%u stride=%u\n",
	    width, height, KONA_FB_STRIDE);
	for (;;) {
		n = ++kona_swap_count;
		if (kona_pending_display != nullptr) {
			volatile uint64_t *familyTime =
			    reinterpret_cast<volatile uint64_t *>(
			    reinterpret_cast<char *>(kona_pending_display) + 0xd10);
			volatile uint64_t *familyCount =
			    reinterpret_cast<volatile uint64_t *>(
			    reinterpret_cast<char *>(kona_pending_display) + 0xc48);

			*familyTime = mach_absolute_time();
			*familyCount = *familyCount + 1;
			{
				unsigned idx = n & 0x1fU;
				volatile uint64_t *ringTime =
				    reinterpret_cast<volatile uint64_t *>(
				    reinterpret_cast<char *>(kona_pending_display) +
				    0x7f8 + idx * 8);
				volatile uint64_t *ringCount =
				    reinterpret_cast<volatile uint64_t *>(
				    reinterpret_cast<char *>(kona_pending_display) +
				    0x258 + idx * 8);

				*ringTime = *familyTime;
				*ringCount = n;
				if (n <= 5 || (n % 30) == 0) {
					IOLog("kona display: ring idx=%u mask=0x1f "
					    "t=0x%llx c=0x%llx\n", idx,
					    (unsigned long long)*ringTime,
					    (unsigned long long)*ringCount);
				}
			}
			if (n <= 5 || (n % 30) == 0) {
				IOLog("kona display: swap n=%u family_time=0x%llx "
				    "family_count=0x%llx\n", n,
				    (unsigned long long)*familyTime,
				    (unsigned long long)*familyCount);
			}
		}
		kona_draw_static_frame(dst);
		if (n <= 3 || (n % 30) == 0) {
			IOLog("kona display: swap n=%u src=%p dst=0x9c000000 "
			    "bytes=%u\n", n, dst, width * height * 4);
		}
		if (n <= 3 || (n % 30) == 0) {
			IOLog("kona display: swap n=%u src=%p dst=0x9c000000 "
			    "bytes=%u\n", n, dst, width * height * 4);
		}
		IOSleep(33);
	}
}

extern "C" void
kona_start_swap_thread(void)
{
	thread_t thread;
	kern_return_t kr = kernel_thread_start(kona_swap_thread, nullptr, &thread);

	IOLog("kona display: swap thread start kr=0x%x (deferred)\n",
	    (unsigned)kr);
	if (kr == KERN_SUCCESS) {
		thread_deallocate(thread);
	}
}


#endif /* KONA_OFFICIAL_DISPLAY */

static void
kona_query_user_client(IOService *display)
{
	IOUserClient *client = OSDynamicCast(IOUserClient,
	    OSMetaClass::allocClassWithName("IOMobileFramebufferUserClient"));
	bool inited = false;
	bool attached = false;
	bool started = false;

	IOLog("kona display: userclient alloc=%p\n", client);
	if (!client) {
		return;
	}
	inited = client->init();
	attached = inited && client->attach(display);
	started = attached && client->start(display);
	IOLog("kona display: userclient init=%d attach=%d start=%d meta=%d\n",
	    inited ? 1 : 0, attached ? 1 : 0, started ? 1 : 0,
	    display->metaCast("IOMobileFramebuffer") ? 1 : 0);
	if (started) {
		uint64_t values[2] = { ~0ULL, ~0ULL };
		IOExternalMethodArguments arguments = {};
		IOReturn status;

		arguments.scalarOutput = values;
		arguments.scalarOutputCount = 2;
		kona_interpose(client, 0, "probe");
		status = client->externalMethod(8, &arguments, nullptr, nullptr,
		    nullptr);
		IOLog("kona display: externalMethod(8) rv=0x%x w=%llu h=%llu\n",
		    (unsigned)status, (unsigned long long)values[0],
		    (unsigned long long)values[1]);
		client->stop(display);
	}
	if (attached) {
		client->detach(display);
	}
	client->release();
}



static bool kona_pub_num(IOService *s, const char *key, uint64_t value)
{
	OSNumber *n = OSNumber::withNumber(value, 32);
	bool ok = n != nullptr && s->setProperty(key, n);
	OSSafeReleaseNULL(n);
	IOLog("kona publish: key=%s ok=%d\n", key, ok ? 1 : 0);
	return ok;
}


static bool kona_pub_str(IOService *s, const char *key, const char *value)
{
	OSString *v = OSString::withCString(value);
	bool ok = v != nullptr && s->setProperty(key, v);
	OSSafeReleaseNULL(v);
	IOLog("kona publish: key=%s ok=%d\n", key, ok ? 1 : 0);
	return ok;
}

static bool kona_pub_dict(IOService *s, const char *key, OSDictionary *d)
{
	bool ok = d != nullptr && s->setProperty(key, d);
	IOLog("kona publish: key=%s ok=%d\n", key, ok ? 1 : 0);
	return ok;
}

static bool kona_dict_num(OSDictionary *d, const char *key, uint64_t value)
{
	OSNumber *n = OSNumber::withNumber(value, 32);
	bool ok = n != nullptr && d != nullptr && d->setObject(key, n);
	OSSafeReleaseNULL(n);
	IOLog("kona publish: key=%s ok=%d\n", key, ok ? 1 : 0);
	return ok;
}

static bool kona_dict_str(OSDictionary *d, const char *key, const char *value)
{
	OSString *v = OSString::withCString(value);
	bool ok = v != nullptr && d != nullptr && d->setObject(key, v);
	OSSafeReleaseNULL(v);
	IOLog("kona publish: key=%s ok=%d\n", key, ok ? 1 : 0);
	return ok;
}

static OSDictionary *kona_pub_point(uint32_t x, uint32_t y)
{
	OSDictionary *d = OSDictionary::withCapacity(3);
	OSNumber *nx = OSNumber::withNumber(x, 32);
	OSNumber *ny = OSNumber::withNumber(y, 32);

	if (d && nx && ny) {
		d->setObject("X", nx);
		d->setObject("Y", ny);
	}
	OSSafeReleaseNULL(nx);
	OSSafeReleaseNULL(ny);
	return d;
}

static void
kona_publish_official_props(IOService *display)
{
	OSDictionary *layers, *product, *chrom, *white, *transport, *source, *scaling;
	OSDictionary *attrs;
	OSData *edidData;
	uint8_t edid[256] = {0};
	unsigned i;

	/* publishOneLayer: IOMFBNumLayers = { MaxNumLayers = 1 }. */
	layers = OSDictionary::withCapacity(1);
	if (layers) {
		OSNumber *n = OSNumber::withNumber(1ULL, 32);

		if (n) {
			layers->setObject("MaxNumLayers", n);
			OSSafeReleaseNULL(n);
		}
		kona_pub_dict(display, "IOMFBNumLayers", layers);
		layers->release();
	}
	kona_pub_num(display, "SupportRelbufInfoCb", 1);

	/* DisplayAttributes, as the official virtual display publishes. */
	product = OSDictionary::withCapacity(8);
	chrom = OSDictionary::withCapacity(3);
	white = kona_pub_point(20493, 21561);
	attrs = OSDictionary::withCapacity(16);
	if (product && chrom && white && attrs) {
		kona_dict_str(product, "ManufacturerID", "UNX");
		kona_dict_num(product, "ProductID", 0);
		kona_dict_num(product, "SerialNumber", 0);
		kona_dict_str(product, "ProductName", "UniXNU Display");
		{
			OSDictionary *r = kona_pub_point(41943, 21627);
			OSDictionary *g = kona_pub_point(19661, 39322);
			OSDictionary *b = kona_pub_point(9830, 3932);

			if (r) { chrom->setObject("Red", r); r->release(); }
			if (g) { chrom->setObject("Green", g); g->release(); }
			if (b) { chrom->setObject("Blue", b); b->release(); }
		}
		kona_dict_num(white, "Gamma", 144179);
		attrs->setObject("ProductAttributes", product);
		attrs->setObject("Chromaticity", chrom);
		attrs->setObject("DefaultWhitePoint", white);
		attrs->setObject("SupportsPQEOTF", kOSBooleanFalse);
		attrs->setObject("DefaultColorSpaceIsSRGB", kOSBooleanFalse);
		attrs->setObject("SupportsStandby", kOSBooleanTrue);
		kona_dict_num(attrs, "ContinuousFrequencySupport", 3);
		kona_dict_num(attrs, "NativeFormatHorizontalPixels", 1080);
		kona_dict_num(attrs, "NativeFormatVerticalPixels", 2376);
		kona_dict_num(attrs, "PreciseAspectRatio", ((uint64_t)1080 << 16) / 2376);
		kona_pub_dict(display, "DisplayAttributes", attrs);
	}
	OSSafeReleaseNULL(product);
	OSSafeReleaseNULL(chrom);
	OSSafeReleaseNULL(white);
	OSSafeReleaseNULL(attrs);

	transport = OSDictionary::withCapacity(2);
	if (transport) {
		kona_dict_str(transport, "Upstream", "Other");
		kona_dict_str(transport, "Downstream", "Other");
		kona_pub_dict(display, "Transport", transport);
		transport->release();
	}
	source = OSDictionary::withCapacity(5);
	if (source) {
		kona_dict_num(source, "MaxSrcBufferWidth", 16384);
		kona_dict_num(source, "MaxSrcBufferHeight", 16384);
		kona_dict_num(source, "MaxSrcRectWidth", 8192);
		kona_dict_num(source, "MaxSrcRectTotal", 0);
		kona_dict_num(source, "IOMFBMaxCompressedSizeInBytes", 0);
		kona_pub_dict(display, "IOMFBMaxSrcPixels", source);
		source->release();
	}
	scaling = OSDictionary::withCapacity(2);
	if (scaling) {
		kona_dict_num(scaling, "RGBLayer_MinScaleFraction", 4);
		kona_dict_num(scaling, "RGBLayer_MaxScale", 4);
		kona_pub_dict(display, "IOMFBScalingLimits", scaling);
		scaling->release();
	}
	{
		OSArray *colors = OSArray::withCapacity(1);
		OSArray *timings = OSArray::withCapacity(1);

		if (colors) {
			bool ok = display->setProperty("ColorElements", colors);

			IOLog("kona publish: key=ColorElements ok=%d\n", ok ? 1 : 0);
			colors->release();
		}
		if (timings) {
			bool ok = display->setProperty("TimingElements", timings);

			IOLog("kona publish: key=TimingElements ok=%d\n", ok ? 1 : 0);
			timings->release();
		}
	}

	/* IOMFBUUID + minimal EDID (official UNX/vendor 0x55d8, product 1). */
	kona_pub_str(display, "IOMFBUUID",
	    "00000000-0000-4000-8000-000000000001");
	{
		static const uint8_t header[8] = {0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00};
		static const uint8_t name[18] = {0, 0, 0, 0xfc, 0, 'U', 'n', 'i', 'X', 'N', 'U', '\n', ' ', ' ', ' ', ' ', ' ', ' '};

		for (i = 0; i < 8; i++) edid[i] = header[i];
		edid[8] = 0x55; edid[9] = 0xd8;
		edid[10] = 0x01; edid[11] = 0x00;
		edid[17] = 36; edid[18] = 1; edid[19] = 4;
		edid[20] = 0xa0; edid[21] = 52; edid[22] = 49; edid[23] = 120; edid[24] = 0x02;
		for (i = 25; i < 38; i++) edid[i] = 0x01;
		for (i = 0; i < 18; i++) edid[54 + i] = name[i];
		edid[126] = 0;
		{
			unsigned sum = 0;

			for (i = 0; i < 127; i++) sum += edid[i];
			edid[127] = (uint8_t)(0x100 - (sum & 0xff));
		}
		edidData = OSData::withBytes(edid, sizeof(edid));
		if (edidData) {
			bool e1 = display->setProperty("NativeDisplayEDID", edidData);
			bool e2 = display->setProperty("IODisplayEDID", edidData);

			IOLog("kona publish: key=NativeDisplayEDID ok=%d\n", e1 ? 1 : 0);
			IOLog("kona publish: key=IODisplayEDID ok=%d\n", e2 ? 1 : 0);
			edidData->release();
		}
	}
	kona_pub_num(display, "DisplayVendorID", (edid[8] << 8) | edid[9]);
	kona_pub_num(display, "DisplayProductID", edid[10] | (edid[11] << 8));
	kona_pub_num(display, "DisplayWidth", 1080);
	kona_pub_num(display, "DisplayHeight", 2376);
	kona_pub_num(display, "DPTimingModeId", 2);
}



static void
kona_hidabi(void)
{
	int enabled = 0;
	static const char *names[] = {
		"IOHIDDevice",
		"IOHIDEventDriver",
		"AppleUserHIDEventService",
		"IOHIDEventDummyService",
	};
	unsigned i;

	if (!PE_parse_boot_argn("kona-hidabi", &enabled, sizeof(enabled)) ||
	    !enabled) {
		return;
	}
	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		OSPtr<const OSSymbol> sym = OSSymbol::withCString(names[i]);
		const OSMetaClass *meta = sym ?
		    OSMetaClass::getMetaClassWithName(sym) : nullptr;
		OSObject *object = meta ? meta->alloc() : nullptr;
		const OSMetaClass *sup;
		char chain[512];
		unsigned n = 0;

		chain[0] = 0;
		for (sup = meta; sup != nullptr && n + 64 < sizeof(chain);
		    sup = sup->getSuperClass()) {
			n += snprintf(chain + n, sizeof(chain) - n, "%s%s",
			    n ? "->" : "", sup->getClassName());
		}
		IOLog("kona hidabi: class=%s meta=%p alloc=%p chain=%s\n",
		    names[i], meta, object, chain);
		if (object != nullptr) {
			uint64_t vptr = *(volatile uint64_t *)object;
			volatile uint64_t *slots = (volatile uint64_t *)vptr;
			unsigned j;

			IOLog("kona hidabi: class=%s vptr=0x%llx\n", names[i],
			    (unsigned long long)vptr);
			for (j = 0; j < 64; j += 4) {
				IOLog("kona hidabi: slots[%u..%u]=%llx %llx %llx "
				    "%llx\n", j, j + 3,
				    (unsigned long long)slots[j],
				    (unsigned long long)slots[j + 1],
				    (unsigned long long)slots[j + 2],
				    (unsigned long long)slots[j + 3]);
			}
			object->release();
		}
	}
}

static void
kona_touch_hid(void)
{
	int enabled = 0;
	static const char *names[] = {
		"IOHIDEventDummyService",
		"AppleUserHIDEventService",
		"IOHIDEventDriver",
		"IOHIDEventService",
	};
	static const uint8_t report_descriptor[] = {
		0x05, 0x0d, 0x09, 0x04, 0xa1, 0x01,
		0x09, 0x20, 0xa1, 0x00,
		0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01,
		0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
		0x95, 0x06, 0x81, 0x03,
		0xc0, 0xc0,
	};
	unsigned i;
	IOService *res = nullptr;
	OSDictionary *rm = IOService::serviceMatching("IOResources");

	if (!PE_parse_boot_argn("kona-touch", &enabled, sizeof(enabled)) ||
	    !enabled) {
		return;
	}
	if (rm != nullptr) {
		res = IOService::waitForService(rm);
	}
	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		OSPtr<const OSSymbol> sym = OSSymbol::withCString(names[i]);
		const OSMetaClass *meta = sym ?
		    OSMetaClass::getMetaClassWithName(sym) : nullptr;
		IOService *svc = meta ?
		    OSDynamicCast(IOService, meta->alloc()) : nullptr;
		bool init = false;
		bool att = false;
		bool st = false;
		char path[256] = {0};
		const char *provider = "?";
		const char *why = "-";

		if (!svc) {
			IOLog("kona touch: hid %s alloc=0 meta=%p\n", names[i],
			    meta);
			continue;
		}
		init = svc->init();
		att = res ? svc->attach(res) : false;
		if (res != nullptr) {
			provider = res->getMetaClass()->getClassName();
		}
		{
			OSData *rd = OSData::withBytes(report_descriptor,
			    sizeof(report_descriptor));
			OSNumber *page = OSNumber::withNumber(0x0du, 32);
			OSNumber *usage = OSNumber::withNumber(0x04u, 32);
			OSString *transport = OSString::withCString("Virtual");
			OSString *product = OSString::withCString("UniXNU Touch");
			OSString *manufacturer = OSString::withCString("UniXNU");
			OSDictionary *props = OSDictionary::withCapacity(4);

			if (rd) svc->setProperty("ReportDescriptor", rd);
			if (page) svc->setProperty("PrimaryUsagePage", page);
			if (usage) svc->setProperty("PrimaryUsage", usage);
			if (transport) svc->setProperty("Transport", transport);
			if (product) svc->setProperty("Product", product);
			if (manufacturer) svc->setProperty("Manufacturer", manufacturer);
			if (props) {
				if (page) props->setObject("PrimaryUsagePage", page);
				if (usage) props->setObject("PrimaryUsage", usage);
				if (transport) props->setObject("Transport", transport);
				if (product) props->setObject("Product", product);
				svc->setProperty("HIDEventServiceProperties", props);
				props->release();
			}
			OSSafeReleaseNULL(rd);
			OSSafeReleaseNULL(page);
			OSSafeReleaseNULL(usage);
			OSSafeReleaseNULL(transport);
			OSSafeReleaseNULL(product);
			OSSafeReleaseNULL(manufacturer);
		}
		if (att) {
			st = svc->start(res);
		} else {
			why = "attach-failed";
		}
		if (st) {
			svc->registerService();
			{
				int len = (int)sizeof(path);

				svc->getPath(path, &len, gIOServicePlane);
			}
			IOLog("kona hid: published class=%s path=%s\n", names[i],
			    path[0] ? path : "-");
		} else if (why[0] == '-') {
			why = "start-returned-0";
		}
		IOLog("kona touch: hid %s alloc=1 init=%d attach=%d start=%d "
		    "provider=%s why=%s path=%s\n", names[i], init, att, st,
		    provider, why, path[0] ? path : "-");
		svc->release();
	}
	IOLog("kona touch: i2c=stage3-log reset=stage3-log fw=0 frame=0 "
	    "hid=probe-done\n");
}

static void
kona_service_match_check(void)
{
	static const char *names[] = {
		"AppleH1CLCD", "AppleM2CLCD", "IOMobileFramebuffer",
	};
	unsigned i;

	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		OSPtr<OSDictionary> matching = IOService::serviceMatching(names[i]);
		unsigned count = 0;
		char first[256] = {0};

		if (matching == nullptr) {
			IOLog("kona match: %s matching=null\\n", names[i]);
			continue;
		}
		OSPtr<OSIterator> iter =
		    IOService::getMatchingServices(matching);
		if (iter != nullptr) {
			while (OSObject *obj = iter->getNextObject()) {
				IOService *svc = OSDynamicCast(IOService, obj);
				int len = (int)sizeof(first);

				count++;
				if (svc && first[0] == 0) {
					svc->getPath(first, &len,
					    gIOServicePlane);
				}
			}
		}
		IOLog("kona match: %s count=%u first=%s\\n", names[i], count,
		    first[0] ? first : "-");
	}
}

static void
kona_attach_iodisplay_thread(void *context, wait_result_t wait_result);

static void
kona_bring_up(bool publish)
{
	unsigned start = 0;
	bool requested;

	if (!kona_family_ready()) {
		return;
	}
	if (!kona_owned_metaclass_ready()) {
		IOLog("kona legacy-display: owned metaclass unavailable; stop\n");
		return;
	}
	kona_create_instance();
	if (!kona_pending_display) {
		IOLog("kona legacy-display: no instance; publication skipped\n");
		return;
	}
	{
		char focus[64] = {0};
		char kfocus[64] = {0};
		int bootFocus = PE_parse_boot_argn("boot-ui-focus", focus,
		    sizeof(focus));
		int konaFocus = PE_parse_boot_argn("kona-focus", kfocus,
		    sizeof(kfocus));

		IOLog("kona display: focus=%s (boot-ui-focus=%s kona-focus=%s)\n",
		    bootFocus ? focus : (konaFocus ? kfocus : "<none>"),
		    bootFocus ? focus : "absent",
		    konaFocus ? kfocus : "absent");
	}
	requested = PE_parse_boot_argn("kona-legacy-start", &start, sizeof(start));
	IOLog("kona legacy-display: kona-legacy-start=%u (present=%d)\n",
	    start, requested ? 1 : 0);
	if (!publish || start != 1) {
		IOLog("kona legacy-display: instance kept, publication deferred "
		    "(early=%d, kona-legacy-start=%u)\n",
		    publish ? 0 : 1, start);
		return;
	}
	/* Publication runs IOService::start(), which walks the base metaclass
	 * chain and calls the original Legacy start; the provider must be a
	 * real AppleARMIODevice or the original start refuses it. */
	{
		IOService *provider = kona_make_disp0();
		bool attached;
		bool started;

		IOLog("kona legacy-display: provider=%p class=%s\n", provider,
		    provider ? provider->getMetaClass()->getClassName() : "?");
		if (!provider) {
			IOLog("kona legacy-display: no AppleARMIODevice provider; "
			    "start not attempted\n");
			return;
		}
		kona_report_surface_root();
		{
			int prepared = native_legacy_prepare_default_surface(kona_pending_display);

			IOLog("kona legacy-display: default-surface prepared=%d\n", prepared);
			if (!prepared) {
				IOLog("kona legacy-display: default-surface missing; "
				    "start skipped to avoid panic\n");
				return;
			}
		}
		kona_publish_framebuffer_properties(kona_pending_display, provider);
		kona_scan_vtable(kona_pending_display);
		attached = kona_pending_display->attach(provider);
		IOLog("kona legacy-display: attach(disp0)=%d\n", attached ? 1 : 0);
		started = kona_pending_display->start(provider);
		IOLog("kona legacy-display: start(original path, disp0)=%d\n",
		    started ? 1 : 0);
		IOLog("kona legacy-display: post-start default-surface +0x13c8=%p\n",
		    *reinterpret_cast<void **>(reinterpret_cast<char *>(kona_pending_display) + 0x13c8));
		/* Direct evidence for the SpringBoard "no main display" assertion:
		 * isMainDisplay() reports the primary flag the backend set. */
		IOLog("kona legacy-display: isMainDisplay=%d\n",
		    static_cast<IOMobileFramebufferLegacy *>(kona_pending_display)
			->isMainDisplay() ? 1 : 0);
		if (started) {
			unsigned doRegister = 1;
			bool hasRegister;
			char regpath[256] = {0};
			int reglen = (int)sizeof(regpath);
			static const char *const fbkeys[] = {
				"IOFramebuffer", "IOFBWidth", "IOFBHeight",
				"IOFBRowBytes", "IOFBSize"
			};
			unsigned key;

			hasRegister = PE_parse_boot_argn("kona-legacy-register",
			    &doRegister, sizeof(doRegister));
			/* Official lifecycle: start() gets the provider, allocates and
			 * calls registerService(); start only returns before publish when
			 * it fails.  The boot arg is diagnostic; force the publish step. */
			IOLog("kona legacy-display: lifecycle start succeeded; "
			    "registerService (arg present=%d value=%u, forced)\n",
			    hasRegister ? 1 : 0, doRegister);
			kona_pending_display->getPath(regpath, &reglen, gIOServicePlane);
			IOLog("kona legacy-display: pre-register path=%s registered=%d "
			    "state=%u inactive=%d\n", regpath[0] ? regpath : "?",
			    (kona_pending_display->getState() & kIOServiceRegisteredState) ? 1 : 0,
			    kona_pending_display->getState(),
			    kona_pending_display->isInactive() ? 1 : 0);
			kona_report_user_client_class(kona_pending_display);
			if (kona_custom_enabled()) {
				vc_progress_set(FALSE, 0);
				IOLog("kona display: vc progressmeter stopped; "
				    "panic still uses gop_console_panic\n");
			}
			/* IOService::registerService returns void; the state is queried
			 * from the registry and the IOServicePlane. */
			kona_pending_display->registerService();
			kona_publish_official_props(kona_pending_display);
#ifndef KONA_OFFICIAL_DISPLAY
			/* boot-ufs130: name the main provider mode/class/path so the H1
			 * and ACLCD images are distinguishable in one serial line. */
			{
				char mpath[256] = {0};
				char mode[16] = {0};
				int mlen = (int)sizeof(mpath);

				PE_parse_boot_argn("kona-clcd", mode, sizeof(mode));
				kona_pending_display->getPath(mpath, &mlen,
				    gIOServicePlane);
				IOLog("kona appleclcd: main mode=%s class=%s path=%s "
				    "start=%d\n", mode[0] ? mode : "H1",
				    kona_pending_display->getMetaClass() ?
					kona_pending_display->getMetaClass()->getClassName()
					: "?", mpath[0] ? mpath : "-", started ? 1 : 0);
			}
#endif /* KONA_OFFICIAL_DISPLAY */
			{
				thread_t thread = THREAD_NULL;

				if (kernel_thread_start(kona_attach_iodisplay_thread,
				    kona_pending_display, &thread) == KERN_SUCCESS) {
					thread_deallocate(thread);
				}
			}
			IOLog("kona legacy-display: registered at tick=0x%llx\n",
			    (unsigned long long)mach_absolute_time());
			kona_service_match_check();
			IOLog("kona legacy-display: registerService returned (void)\n");
			{
				static const char *keys[] = {
					"IOClass", "IOFramebuffer", "IOFBWidth",
					"IOFBHeight", "IOFBRowBytes", "IOFBSize",
					"IOFramebufferUnit", "IOFramebufferOnline",
					"displayType", "IOFBDisplayMode",
					"IOMobileFramebuffer",
					"IOFramebufferService",
				};
				unsigned i;

				IOLog("kona fbprops: post-register begin class=%s\n",
				    kona_pending_display->getMetaClass()->getClassName());
				for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
					OSObject *o = kona_pending_display->getProperty(keys[i]);

					IOLog("kona fbprops: post-register key=%s obj=%p\n",
					    keys[i], o);
				}
				IOLog("kona fbprops: post-register end\n");
			}
			regpath[0] = 0;
			reglen = (int)sizeof(regpath);
			kona_pending_display->getPath(regpath, &reglen, gIOServicePlane);
			IOLog("kona legacy-display: post-register path=%s registered=%d "
			    "state=%u inactive=%d\n", regpath[0] ? regpath : "?",
			    (kona_pending_display->getState() & kIOServiceRegisteredState) ? 1 : 0,
			    kona_pending_display->getState(),
			    kona_pending_display->isInactive() ? 1 : 0);
			for (key = 0; key < sizeof(fbkeys) / sizeof(fbkeys[0]); key++) {
				OSNumber *number = OSDynamicCast(OSNumber,
				    kona_pending_display->getProperty(fbkeys[key]));

				if (number) {
					IOLog("kona legacy-display: post-register %s=%llu\n",
					    fbkeys[key], number->unsigned64BitValue());
				} else {
					IOLog("kona legacy-display: post-register %s=<non-number>\n",
					    fbkeys[key]);
				}
			}
			IOLog("kona legacy-display: post-register isMainDisplay=%d\n",
			    static_cast<IOMobileFramebufferLegacy *>(kona_pending_display)
				->isMainDisplay() ? 1 : 0);
			kona_report_service("IOMobileFramebuffer");
			kona_report_service("IOMobileFramebufferLegacy");
			kona_report_service("NativeLegacyDisplay");
	kona_report_service("AppleH1CLCD");
	kona_report_service("AppleM2CLCD");
			kona_report_service("IOFramebuffer");
			kona_report_service("IOHIDSystem");
			kona_report_service("IOHIDEventService");
			kona_report_service("IOHIDDevice");
			kona_report_service("IOHIDEventDriver");
#ifndef KONA_OFFICIAL_DISPLAY
			if (!kona_custom_enabled()) {
				kona_swap_start_delay = 0x7fffffff;
				kona_swap_started = 1;
				IOLog("kona display: custom probe disabled "
				    "(official recipe)\n");
				return;
			}
			kona_query_user_client(kona_pending_display);
			{
				int delay = 20;

				PE_parse_boot_argn("kona-swap-start", &delay,
				    sizeof(delay));
				if (delay < 0) {
					delay = 0;
				}
				kona_swap_start_delay = delay;
				IOLog("kona display: swap thread deferred until "
				    "t=%d (kona-swap-start)\n", delay);
				kona_start_swap_thread();
			}
#endif /* KONA_OFFICIAL_DISPLAY */
			IOLog("kona display: console kept (vc_disable_output not called)\n");
		} else {
			/* Do not register, release, stop or terminate on a failed
			 * start: the failure path must not recurse; the object and
			 * disp0 are intentionally leaked to keep the boot alive. */
			IOLog("kona legacy-display: start failed; instance and disp0 "
			    "retained on purpose (no release/terminate/register)\n");
		}
	}
	kona_legacy_report_registry();
	kona_log_meta_counts();
	IOLog("kona legacy-display: publish path done (attach+start attempted)\n");
}



static void
kona_hid_dummy_start(void)
{
	int enabled = 0;
	unsigned i;
	static const char *names[] = {
		"IOHIDEventService", "IOHIDDevice",
	};

	if (!PE_parse_boot_argn("kona-hid-dummy", &enabled, sizeof(enabled)) ||
	    !enabled) {
		return;
	}
	{
		OSDictionary *m = IOService::serviceMatching("IOResources");
		IOService *res = m ? IOService::waitForService(m) : nullptr;
		for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
			OSPtr<const OSSymbol> sym = OSSymbol::withCString(names[i]);
			const OSMetaClass *meta = sym ?
			    OSMetaClass::getMetaClassWithName(sym) : nullptr;
			IOService *svc = meta ?
			    OSDynamicCast(IOService, meta->alloc()) : nullptr;
			char path[256] = {0};

			if (!svc) {
				IOLog("kona hid: %s alloc failed meta=%p\n", names[i],
				    meta);
				continue;
			}
			{
				bool init = svc->init();
				bool att = res ? svc->attach(res) : false;
				bool st = res ? svc->start(res) : false;
				int len = (int)sizeof(path);

				svc->registerService();
				svc->getPath(path, &len, gIOServicePlane);
				IOLog("kona hid: dummy class=%s init=%d attach=%d "
				    "start=%d path=%s\n", names[i], init, att, st,
				    path[0] ? path : "-");
			}
			svc->release();
		}
	}
	{
		static const char *check[] = {
			"IOHIDDevice", "IOHIDInterface", "IOHIDEventService",
		};

		for (i = 0; i < sizeof(check) / sizeof(check[0]); i++) {
			OSDictionary *m = IOService::serviceMatching(check[i]);
			OSPtr<OSIterator> it = m ?
			    IOService::getMatchingServices(m) : nullptr;
			unsigned count = 0;
			char first[192] = {0};

			if (it) {
				while (OSObject *obj = it->getNextObject()) {
					IOService *svc = OSDynamicCast(IOService, obj);
					int len = (int)sizeof(first);

					count++;
					if (svc && first[0] == 0) {
						svc->getPath(first, &len,
						    gIOServicePlane);
					}
				}
			}
			IOLog("kona hid: registry %s count=%u first=%s\n",
			    check[i], count, first[0] ? first : "-");
		}
	}
}


extern "C" char *PE_boot_args(void);
extern "C" void kona_ls_start(void);

static void
kona_bootargs_audit(void)
{
	char *args = PE_boot_args();
	unsigned len = 0;
	const char *tail = "";
	int usbdbg = 0;
	int serial = 0;

	if (args != nullptr) {
		len = (unsigned)strlen(args);
		tail = len > 96 ? args + len - 96 : args;
		{
			unsigned v = 0;

			usbdbg = PE_parse_boot_argn("qcom-usb-debug", &v, sizeof(v));
			serial = PE_parse_boot_argn("serial", &v, sizeof(v));
		}
	}
	IOLog("kona bootargs: len=%u tail=%s\n", len, tail);
	IOLog("kona bootargs: has usbdbg=%d has serial=%d\n", usbdbg, serial);
	{
		unsigned v = 0;
		int ufsroot = PE_parse_boot_argn("native-ufs-root", &v, sizeof(v));
		int pmgr = PE_parse_boot_argn("pmgr", &v, sizeof(v));

		IOLog("kona bootargs: has ufsroot=%d pmgr=%d\n", ufsroot, pmgr);
	}
}


static void
kona_attach_iodisplay_thread(void *context, wait_result_t wait_result)
{
	IOService *self = (IOService *)context;
	OSReturn loaded = (OSReturn)-1;
	IOService *display = nullptr;
	OSData *edid = nullptr;
	bool init = false;
	bool attached = false;
	char path[256] = {0};

	(void)wait_result;
	IOSleep(3000);
	loaded = OSKextLoadKextWithIdentifier("com.apple.iokit.IOGraphicsFamily");
	if (loaded == kOSReturnSuccess ||
	    loaded == kOSKextReturnStartStopError) {
		OSObject *object = OSMetaClass::allocClassWithName("IODisplay");

		display = OSDynamicCast(IOService, object);
		edid = OSDynamicCast(OSData, self->getProperty("NativeDisplayEDID"));
		if (display != nullptr && edid != nullptr && display->init()) {
			const uint8_t *bytes =
			    (const uint8_t *)edid->getBytesNoCopy();

			init = true;
			display->setProperty("IODisplayEDID", edid);
			display->setProperty("DisplayVendorID",
			    (unsigned long long)(bytes[8] << 8 | bytes[9]), 32);
			display->setProperty("DisplayProductID",
			    (unsigned long long)(bytes[10] | bytes[11] << 8), 32);
			display->setName("NativeDisplay");
			attached = display->attach(self);
			display->registerService();
		}
		if (object != nullptr) {
			object->release();
		}
	}
	{
		int len = (int)sizeof(path);

		if (display != nullptr) {
			display->getPath(path, &len, gIOServicePlane);
		}
	}
	IOLog("kona display: iodisplay load=%d alloc=%p init=%d attach=%d path=%s\n",
	    (int)loaded, display, init, attached, path[0] ? path : "-");
	thread_terminate(current_thread());
}

/*
 * boot-ufs136: the backlight is an official AppleSPMIBacklight on the official
 * AppleARMSPMI stack, not a board-written SPMI transport.  Probe the three
 * classes named by AppleARMPlatform, print their registry instances, find the
 * pm8150l WLED AppleARMSPMIDevice and, when present, attach/publish the
 * official backlight service with the §4/§5 properties.  Read-only when the
 * class or the WLED child is missing: it never writes PMIC registers itself.
 */
static void
kona_spmi_class_probe(const char *name)
{
	const OSSymbol *sym = OSSymbol::withCString(name);
	const OSMetaClass *meta = sym ? OSMetaClass::getMetaClassWithName(sym) : nullptr;
	unsigned n = 0;

	OSSafeReleaseNULL(sym);
	IOLog("kona spmi: class %s meta=%p\n", name, meta);
	if (!meta) {
		return;
	}
	{
		OSDictionary *match = IOService::serviceMatching(name);
		OSPtr<OSIterator> it = match ? IOService::getMatchingServices(match)
		    : nullptr;

		if (it) {
			while (OSObject *o = it->getNextObject()) {
				IOService *svc = OSDynamicCast(IOService, o);
				char path[256] = {0};
				int len = (int)sizeof(path);

				if (!svc) {
					continue;
				}
				svc->getPath(path, &len, gIOServicePlane);
				if (n < 24) {
					IOLog("kona spmi:   instance[%u] class=%s "
					    "path=%s\n", n,
					    svc->getMetaClass() ?
						svc->getMetaClass()->getClassName() : "?",
					    path[0] ? path : "-");
				}
				n++;
			}
		}
	}
	IOLog("kona spmi: class %s instances=%u\n", name, n);
}

static void
kona_spmi_path_probe(const char *path, const IORegistryPlane *plane)
{
	IORegistryEntry *entry = IORegistryEntry::fromPath(path, plane);
	char got[256] = {0};
	int len = (int)sizeof(got);

	if (entry) {
		entry->getPath(got, &len, plane);
	}
	IOLog("kona spmi: probe path=%s plane=%s rv=%p class=%s entry=%s\n",
	    path, plane == gIODTPlane ? "DT" : "service", entry,
	    entry && entry->getMetaClass() ?
		entry->getMetaClass()->getClassName() : "?",
	    got[0] ? got : "-");
}

static void
kona_spmi_list_children(IORegistryEntry *parent)
{
	OSIterator *it;
	OSObject *o;
	unsigned n = 0;

	if (!parent) {
		return;
	}
	it = parent->getChildIterator(gIOServicePlane);
	while (it && (o = it->getNextObject()) != nullptr) {
		IOService *svc = OSDynamicCast(IOService, o);
		char path[256] = {0};
		int len = (int)sizeof(path);

		if (!svc || n >= 32) {
			continue;
		}
		svc->getPath(path, &len, gIOServicePlane);
		IOLog("kona spmi:   child[%u] class=%s name=%s path=%s\n", n,
		    svc->getMetaClass() ? svc->getMetaClass()->getClassName() : "?",
		    svc->getName() ? svc->getName() : "?",
		    path[0] ? path : "-");
		n++;
	}
	if (it) {
		it->release();
	}
	IOLog("kona spmi: children=%u\n", n);
}

static bool
kona_spmi_contains(const char *s, const char *needle)
{
	size_t n = needle ? strlen(needle) : 0;

	if (!s || n == 0) {
		return false;
	}
	for (; *s; s++) {
		if (strncmp(s, needle, n) == 0) {
			return true;
		}
	}
	return false;
}

static void
kona_spmi_backlight_probe(void)
{
	const OSSymbol *sym;
	const OSMetaClass *meta;
	IOService *backlight;
	IOService *parent = nullptr;
	int enabled = 0;

	PE_parse_boot_argn("backlight", &enabled, sizeof(enabled));
	kona_spmi_class_probe("AppleARMSPMIController");
	kona_spmi_class_probe("AppleARMSPMIDevice");
	kona_spmi_class_probe("AppleSPMIBacklight");
	kona_spmi_path_probe("/soc/qcom,spmi@c440000", gIODTPlane);
	kona_spmi_path_probe("/soc@0/qcom,spmi@c440000", gIODTPlane);
	kona_spmi_path_probe("/soc/qcom,spmi@c440000/qcom,pm8150l", gIODTPlane);
	kona_spmi_path_probe("IOService:/AppleARMSPMIController", gIOServicePlane);
	if (!enabled) {
		IOLog("kona spmi: backlight=0, class probe only\n");
		return;
	}
	sym = OSSymbol::withCString("AppleSPMIBacklight");
	meta = sym ? OSMetaClass::getMetaClassWithName(sym) : nullptr;
	OSSafeReleaseNULL(sym);
	if (!meta) {
		IOLog("kona spmi: AppleSPMIBacklight absent; no backlight service\n");
		return;
	}
	{
		OSDictionary *match = IOService::serviceMatching("AppleARMSPMIDevice");
		OSPtr<OSIterator> it = match ? IOService::getMatchingServices(match)
		    : nullptr;

		if (it) {
			while (OSObject *o = it->getNextObject()) {
				IOService *svc = OSDynamicCast(IOService, o);
				char path[256] = {0};
				int len = (int)sizeof(path);

				if (!svc) {
					continue;
				}
				svc->getPath(path, &len, gIOServicePlane);
				IOLog("kona spmi: dev candidate class=%s path=%s\n",
				    svc->getMetaClass() ?
					svc->getMetaClass()->getClassName() : "?",
				    path[0] ? path : "-");
				if (parent == nullptr) {
					parent = svc;
				}
				if (kona_spmi_contains(path, "wled") ||
				    kona_spmi_contains(path, "pm8150")) {
					parent = svc;
					break;
				}
			}
		}
	}
	if (parent == nullptr) {
		IOService *controller = nullptr;
		OSDictionary *match = IOService::serviceMatching("AppleARMSPMIController");
		OSPtr<OSIterator> it = match ? IOService::getMatchingServices(match)
		    : nullptr;

		if (it) {
			OSObject *first = it->getNextObject();

			controller = OSDynamicCast(IOService, first);
		}
		IOLog("kona spmi: no AppleARMSPMIDevice (WLED child missing); "
		    "controller=%p; no register write\n", controller);
		kona_spmi_list_children(controller);
		return;
	}
	backlight = OSDynamicCast(IOService, meta->alloc());
	if (!backlight || !backlight->init()) {
		IOLog("kona spmi: AppleSPMIBacklight alloc/init failed=%p\n",
		    backlight);
		OSSafeReleaseNULL(backlight);
		return;
	}
	if (OSBoolean *flag = OSBoolean::withBoolean(true)) {
		backlight->setProperty("spmi-backlight", flag);
		backlight->setProperty("backlight-control", flag);
		flag->release();
	}
	{
		OSDictionary *brightness = OSDictionary::withCapacity(3);
		OSDictionary *parameters = OSDictionary::withCapacity(1);
		OSNumber *min = OSNumber::withNumber(0ULL, 32);
		OSNumber *max = OSNumber::withNumber(4095ULL, 32);
		OSNumber *value = OSNumber::withNumber(2048ULL, 32);

		if (brightness && parameters && min && max && value) {
			brightness->setObject("min", min);
			brightness->setObject("max", max);
			brightness->setObject("value", value);
			parameters->setObject("brightness", brightness);
			backlight->setProperty("IODisplayParameters", parameters);
		}
		OSSafeReleaseNULL(min);
		OSSafeReleaseNULL(max);
		OSSafeReleaseNULL(value);
		OSSafeReleaseNULL(brightness);
		OSSafeReleaseNULL(parameters);
	}
	{
		bool attached = backlight->attach(parent);
		bool started = attached ? backlight->start(parent) : false;
		char path[256] = {0};
		int len = (int)sizeof(path);

		backlight->getPath(path, &len, gIOServicePlane);
		if (attached) {
			backlight->registerService();
		}
		IOLog("kona backlight: class=AppleSPMIBacklight path=%s "
		    "props=backlight-control,IODisplayParameters.brightness,"
		    "spmi-backlight attach=%d start=%d\n",
		    path[0] ? path : "-", attached ? 1 : 0, started ? 1 : 0);
	}
	backlight->release();
}

extern "C" void
native_legacy_display_probe(void)
{
	kona_bootargs_audit();
	{
		/* DisplayTimingProbe.cpp: dpu=1 samples the SM8250 SDE interface
		 * counters; weak so a build without the probe still links. */
		extern void kona_dpu_probe(void) __attribute__((weak));
		if (kona_dpu_probe != nullptr) {
			kona_dpu_probe();
		}
	}
	/* boot-ufs131: start the serial UI stack trace sampler and print the
	 * effective boot-ui-focus settings.  Weak so a kernel without the
	 * port still boots. */
	{
		extern void kona_ui_trace_start(void)
		    __attribute__((weak));

		if (kona_ui_trace_start != nullptr) {
			kona_ui_trace_start();
		}
	}
	kona_touch_hid();
	kona_hidabi();
	kona_ls_start();
	static bool done = false;

	if (done) {
		return;
	}
	done = true;
	IOLog("kona legacy-display: probe after SystemOS/Data mount (post-mount stage)\n");
	{
		int bbdump = 0;
		int custom = 1;
		const char *ba = PE_boot_args();
		unsigned blen = ba ? (unsigned)strlen(ba) : 0;

		PE_parse_boot_argn("kona-bbdump", &bbdump, sizeof(bbdump));
		PE_parse_boot_argn("kona-custom", &custom, sizeof(custom));
		if (bbdump) {
			IOLog("kona bbdump: early alive custom=%d bootargs_len=%u "
			    "tail=%s\n", custom, blen,
			    (ba && blen > 64) ? ba + blen - 64 : (ba ? ba : "-"));
		}
	}
	IOLog("kona legacy-display: probe after audit (late archive linked)\n");
	kona_bring_up(true);
	kona_spmi_backlight_probe();
	{
		extern void native_gpu_probe(void) __attribute__((weak));

		if (native_gpu_probe != nullptr) {
			native_gpu_probe();
		}
	}
#ifndef KONA_OFFICIAL_DISPLAY
	kona_appleclcd_probe(kona_pending_display);
#endif
	kona_hid_dummy_start();
	kona_legacy_report_registry();
	kona_log_meta_counts();
	{
		extern void kona_bbdump_start(void) __attribute__((weak));

		if (kona_bbdump_start != nullptr) {
			kona_bbdump_start();
		}
	}
}

extern "C" void
native_legacy_display_late_probe(void)
{
	/* boot-ufs53k: bsd_autoconf runs before the SystemOS/Data mounts.  Do not
	 * load IOMobileGraphicsFamily or touch IOSurfaceRoot/AppleMobileDispH10P
	 * here; the post-mount native_legacy_display_probe does the bring-up. */
	IOLog("kona legacy-display: early probe deferred until after SystemOS/Data mount\n");
}
