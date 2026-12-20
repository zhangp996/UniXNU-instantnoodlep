// SPDX-License-Identifier: BSD-2-Clause-Patent
// Minimal IN2020 board wiring for the iOS 16 Legacy framebuffer backend.
#include <IOKit/IOLib.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSSymbol.h>
#include <pexpert/pexpert.h>
#include <pexpert/arm64/boot.h>
#include <mach/kmod.h>
#include <mach/mach_types.h>
#include <machine/machine_routines.h>
#include <sys/proc.h>
#include "Sm8250GpuReadOnly.h"
#include "Sm8250GpuCx.h"
#include "Sm8250AliothGmu.h"

extern "C" {
extern kmod_info_t g_kernel_kmod_info;
void sm_gop_static_init(void) __asm__("__GLOBAL__sub_I_NativeLegacyDisplay.cpp");
IOService *native_legacy_display_allocate(void);
int OSKextLoadKextWithIdentifier(const char *);
void in2020_backlight_start(void);
void in2020_backlight_static_init(void) __asm__("__GLOBAL__sub_I_In2020BacklightBoard.cpp");
int boot_progress_prepare_scanout(void) __attribute__((weak_import));
void boot_progress_cancel_scanout(void) __attribute__((weak_import));
void native_keystore_probe(void);
extern volatile uint32_t native_keyevents_stage, native_keyevents_refused_opens;
extern volatile int native_keyevents_status;
extern volatile uint64_t native_keyevents_service;
}

extern "C" {
IOService *native_gop_presenter_create(void);
void native_gop_presenter_set_source(IOService *, IOService *);
bool native_gop_gpu_offer(IOService *, void *, IOMemoryDescriptor *, uint64_t, uint32_t, uint32_t, uint32_t);
static IOService *gGopPresenter;
bool native_legacy_gop_mapping_observed(IOService *, IOMemoryMap *m, uint32_t w, uint32_t h)
{
    PE_Video v = {};
    if (PE_current_console(&v)) return false;
    bool ok = v.v_baseAddr == m->getPhysicalAddress() && v.v_width == w && v.v_height == h &&
        v.v_depth == 32 && !v.v_rotate && v.v_rowBytes >= (uint64_t)w * 4 &&
        v.v_rowBytes <= UINT64_MAX / h && m->getLength() == v.v_rowBytes * h;
    printf("SMGOP20 map ok%u pa%llx bytes%llu %ux%u stride%llu\n", ok ? 1U : 0U,
        (unsigned long long)m->getPhysicalAddress(), (unsigned long long)m->getLength(), w, h,
        (unsigned long long)v.v_rowBytes);
    return ok;
}

void native_legacy_registration_observed(IOService *s)
{
    if (s && s->getMetaClass()) printf("SMGOP20 registered %s\n", s->getMetaClass()->getClassName());
}

void native_legacy_swap_stage(unsigned stage) { printf("SMGOP20 stage %u\n", stage); }
void native_legacy_client_enter(task_t, uint32_t type)
{
    static unsigned count;
    if (count++ < 16) {
        char process[17] = {};
        proc_selfname(process, sizeof(process));
        printf("SMGOP20 client_enter pid%d %s type%u\n", proc_selfpid(), process, type);
    }
}
void native_legacy_client_observed(IOReturn status, IOUserClient *client)
{
    printf("SMGOP20 client %x ptr%p\n", status, client);
}
void native_legacy_pm_observed(unsigned event, IOReturn status, unsigned long state)
{
    printf("SMGOP20 pm %u %x %lu\n", event, status, state);
}

IOMemoryDescriptor *native_legacy_surface_descriptor(OSObject *surface)
{
    IOMemoryDescriptor *memory = nullptr;
    if (surface) memcpy(&memory, reinterpret_cast<const unsigned char *>(surface) + 56, sizeof(memory));
    return memory;
}
uint32_t native_legacy_surface_format(OSObject *surface)
{
    uint32_t format = 0;
    if (surface) memcpy(&format, reinterpret_cast<const unsigned char *>(surface) + 164, sizeof(format));
    return format;
}
uint32_t native_legacy_surface_planes(OSObject *surface) { (void)surface; return 0; }

void native_legacy_frame_observed(unsigned kind, uint64_t count, uint64_t minx, uint64_t miny,
    uint64_t maxx, uint64_t maxy)
{
    static unsigned seen;
    if (seen++ < 16) {
        printf("SMGOP20 frame %u kind=%u nonblack=%llu bbox=%llu,%llu-%llu,%llu\n",
            seen, kind, (unsigned long long)count, (unsigned long long)minx,
            (unsigned long long)miny, (unsigned long long)maxx, (unsigned long long)maxy);
    }
}
void native_legacy_frame_colors_observed(const uint32_t *colors, const uint64_t *counts, uint64_t other)
{
    static unsigned seen;
    if (seen++ < 16) {
        printf("SMGOP20 colors %u %08x:%llu %08x:%llu %08x:%llu %08x:%llu other=%llu\n",
            seen, colors[0], (unsigned long long)counts[0], colors[1], (unsigned long long)counts[1],
            colors[2], (unsigned long long)counts[2], colors[3], (unsigned long long)counts[3],
            (unsigned long long)other);
    }
}
void native_legacy_surface_rejected(uint64_t w, uint64_t h, uint32_t f, uint32_t p,
    uint64_t s, uint64_t a, uint64_t n)
{
    static unsigned count;
    if (count++ < 8) {
        printf("SMGOP20 reject %llu/%llu fmt%x planes%u stride%llu alloc%llu mem%llu\n",
            w, h, f, p, s, a, n);
    }
}
extern "C" uint64_t native_legacy_surface_width(OSObject *), native_legacy_surface_height(OSObject *);
extern "C" uint64_t native_legacy_surface_stride(OSObject *);
void native_legacy_swap_validation_observed(bool ok, unsigned why, const void *, const void *surfacePtr)
{
    static unsigned count;
    if (count++ >= 48) return;
    OSObject *surface = reinterpret_cast<OSObject *>(const_cast<void *>(surfacePtr));
    if (ok && surface) {
        printf("SMGOP20 validate 1 why%u surf=%llux%llu fmt=%08x planes=%u stride=%llu\n",
            why, (unsigned long long)native_legacy_surface_width(surface),
            (unsigned long long)native_legacy_surface_height(surface),
            native_legacy_surface_format(surface), native_legacy_surface_planes(surface),
            (unsigned long long)native_legacy_surface_stride(surface));
    } else {
        printf("SMGOP20 validate %u why%u\n", ok ? 1U : 0U, why);
    }
}
bool native_legacy_prepare_scanout(void)
{
    static bool owned;
    if (!owned) { PE_initialize_console(nullptr, kPEDisableScreen); owned = true; }
    if (!boot_progress_prepare_scanout) return true;
    if (ml_at_interrupt_context() || !ml_get_interrupts_enabled()) return false;
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        if (boot_progress_prepare_scanout()) return true;
        IOSleep(1);
    }
    if (boot_progress_cancel_scanout) boot_progress_cancel_scanout();
    return false;
}
void native_legacy_transfer_observed(IOReturn status, const void *, uint64_t bytes)
{
    static unsigned count;
    if (count++ < 16) printf("SMGOP20 copy %u status%x bytes%llu\n", count, status, bytes);
}
void native_legacy_copy_timing_observed(uint64_t, uint64_t) {}
void native_legacy_retirement_observed(IOService *)
{
    static unsigned count;
    printf("SMGOP20 retire %u\n", ++count);
}

// The iOS 16 legacy path only carries plain 8-bit BGRA frames (NGP_BGRX8888 = 1).
bool native_legacy_gpu_offer(void *display, IOMemoryDescriptor *memory, uint64_t stride, uint32_t width, uint32_t height)
{
    if (!gGopPresenter) return false;
    return native_gop_gpu_offer(gGopPresenter, display, memory, stride, width, height, 1u);
}
void native_legacy_gpu_fallback_observed(int) {}

bool native_legacy_set_refresh_properties(void *) { return false; }
void native_legacy_vsync_observed(unsigned event, unsigned count)
{
    static unsigned seen;
    if (seen++ < 8) printf("SMGOP20 vsync %u %u\n", event, count);
}

__attribute__((noreturn)) void native_legacy_backend_guard(unsigned slot, void *, void *caller)
{
    panic("SMGOP20 unsupported slot%u caller%p", slot, caller);
}

void native_legacy_display_probe(void) {}

void native_legacy_display_late_probe(void)
{
    static unsigned started;
    if (started++) return;
    native_keystore_probe();
    printf("AKS keyevents stage%u status%d service%llx refused%u\n",
        native_keyevents_stage, native_keyevents_status,
        (unsigned long long)native_keyevents_service, native_keyevents_refused_opens);
    unsigned enable = 0;
    PE_parse_boot_argn("smgop", &enable, sizeof(enable));
    if (enable != 1) return;
    gpuProbeReadOnly();
    gpuProbeCx();
    gpuProbeAliothGmu();

    int family = OSKextLoadKextWithIdentifier("com.apple.iokit.IOMobileGraphicsFamily");
    int surface = OSKextLoadKextWithIdentifier("com.apple.iokit.IOSurface");
    const OSSymbol *name = OSSymbol::withCStringNoCopy("IOMobileFramebufferLegacy");
    const OSMetaClass *base = name ? OSMetaClass::getMetaClassWithName(name) : nullptr;
    OSSafeReleaseNULL(name);
    printf("SMGOP20 load family%d surface%d base%p\n", family, surface, base);
    if (family || surface || !base || base->getClassSize() != 0x1660) return;

    OSDictionary *match = IOService::nameMatching("IOCoreSurfaceRoot");
    IOService *root = match ? IOService::waitForMatchingService(match, 5000000000ULL) : nullptr;
    OSSafeReleaseNULL(match);
    bool haveSurface = root != nullptr;
    OSSafeReleaseNULL(root);
    if (!haveSurface) return;

    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) return;
    sm_gop_static_init();
    in2020_backlight_static_init();
    if (OSMetaClass::postModLoad(handle)) return;

    PE_Video v = {};
    if (PE_current_console(&v) || !v.v_baseAddr || !v.v_width || !v.v_height || v.v_depth != 32 ||
        v.v_rotate || v.v_width > 16384 || v.v_height > 16384 ||
        v.v_rowBytes < (uint64_t)v.v_width * 4 || v.v_rowBytes > UINT64_MAX / v.v_height) return;
    printf("SMGOP20 video pa%llx %lux%lu stride%lu depth%lu display%lu\n",
        (unsigned long long)v.v_baseAddr, (unsigned long)v.v_width, (unsigned long)v.v_height,
        (unsigned long)v.v_rowBytes, (unsigned long)v.v_depth, (unsigned long)v.v_display);

    IOService *display = native_legacy_display_allocate();
    IOPlatformDevice *nub = new IOPlatformDevice;
    IOService *parent = IOService::getResourceService();
    IORegistryEntry *tree = IORegistryEntry::fromPath("/arm-io", gIODTPlane);
    IODeviceMemory *memory = IODeviceMemory::withRange(v.v_baseAddr, v.v_rowBytes * v.v_height);
    OSArray *ranges = OSArray::withCapacity(1);
    OSData *type = OSData::withBytes("display-subsystem", sizeof("display-subsystem"));
    bool na = false, ns = false, dt = false, da = false, ds = false;
    if (display && nub && parent && tree && memory && ranges && type &&
        display->init() && nub->init()) {
        ranges->setObject(memory);
        nub->setDeviceMemory(ranges);
        nub->setName("NativeGOPFramebuffer");
        na = nub->attach(parent);
        if (na) ns = nub->start(parent);
        if (ns && nub->setProperty("device_type", type)) {
            nub->setName("gop-display", gIODTPlane);
            dt = nub->attachToParent(tree, gIODTPlane);
        }
        SInt32 score = 0;
        if (dt && display->probe(nub, &score) == display) da = display->attach(nub);
        if (da) ds = display->start(nub);
    }
    printf("SMGOP20 start nub%u dt%u attach%u start%u\n", ns ? 1U : 0U, dt ? 1U : 0U, da ? 1U : 0U, ds ? 1U : 0U);
    if (ds) {
        IOService *presenter = native_gop_presenter_create();
        bool pi = false, ppa = false, pps = false;
        if (presenter) {
            pi = presenter->init();
            if (pi) native_gop_presenter_set_source(presenter, nub);
            ppa = pi && presenter->attach(parent);
            pps = ppa && presenter->start(parent);
            if (pps) gGopPresenter = presenter;
            else presenter->release();
        }
        printf("SMGOP20 presenter init%u attach%u start%u\n", pi ? 1U : 0U, ppa ? 1U : 0U, pps ? 1U : 0U);
    }
    unsigned backlight = 0;
    if (ds && PE_parse_boot_argn("backlight", &backlight, sizeof(backlight)) && backlight == 1) {
        in2020_backlight_start();
    }
    if (!ds) {
        if (da) display->detach(nub);
        if (dt) nub->detachFromParent(tree, gIODTPlane);
        if (ns) nub->stop(parent);
        if (na) nub->detach(parent);
        OSSafeReleaseNULL(display);
        OSSafeReleaseNULL(nub);
    }
    OSSafeReleaseNULL(tree);
    OSSafeReleaseNULL(type);
    OSSafeReleaseNULL(memory);
    OSSafeReleaseNULL(ranges);
}
}
