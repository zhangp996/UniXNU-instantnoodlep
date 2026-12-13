// SPDX-License-Identifier: MIT
//
// NativeAdrenoMetal: the userspace Metal plugin for the self-built iOS 16.5 GPU stack.
//
// Metal's discovery reaches this bundle through drivers/Adreno650/NativeAdrenoAccelerator.cpp:
//   IOServiceMatching("IOAcceleratorES") -> accelerator property MetalPluginName
//   -> /System/Library/Extensions/NativeAdrenoMetal.bundle
//   -> Info.plist MetalPluginClassName -> [[cls alloc] initWithAcceleratorPort:port].
//
// This build replaces the empty skeleton with the real device probe:
//   1. open the self-built IOAcceleratorES service (the port Metal passes, or the
//      service whose MetalPluginName is NativeAdrenoMetal),
//   2. selector 0 reads the ABI version, selector 1 reads the capability bits
//      (NativeAdrenoMetalABI.h, shared with the kernel worker's ufs186),
//   3. hand out a NativeAdrenoMetalDevice, whose MTLDevice surface is still a
//      skeleton: name/family/limits answer sane values, objects return nil.
//
// Every failure logs its reason on the process log and stderr and returns nil, so a
// boot without the kernel service keeps the original software renderer instead of
// crashing. IOServiceOpen caps at two user clients per process; the device closes its
// connection when it dies.

#import <Foundation/Foundation.h>
#include <CoreFoundation/CoreFoundation.h>

#include <dlfcn.h>
#include <mach/mach.h>
#include <os/log.h>
#include <objc/runtime.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "NativeAdrenoMetalABI.h"

static void nam_logf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// ---- metal2vulkan bridge (optional static archive) --------------------------------
//
// The official bridge (drivers/AdrenoMetal/bridge/NativeMetalBridge.h) exposes one C
// entry point, a self-test that runs the metal2vulkan runtime over Turnip: device,
// fixture library, compute, render, import and QuartzCore. It is declared weak so this
// source compiles in both the plain CI bundle and the bundle linked with
// libadreno_metal_bridge.a; when the archive is present the symbol resolves and the
// device runs the self-test, otherwise the plugin logs that the bridge is not linked.
struct NamNmbSelftest {
    uint32_t stage;
    uint32_t compute_bad;
    uint32_t render_bad;
    uint32_t import_bad;
    uint32_t qc_functions;
    uint32_t qc_kernels_ok;
    uint32_t qc_kernels_failed;
    uint32_t qc_pairs_ok;
    uint32_t qc_pairs_failed;
    uint32_t reserved;
    char message[96];
};

#if defined(NAM_M2V_STATIC)
// The archive is linked into this bundle: a strong reference pulls the bridge member in.
extern "C" uint32_t nmb_selftest(const char *loader, const char *cache_dir,
                                 const uint8_t *quartzcore, size_t quartzcore_bytes,
                                 void (*mark)(uint32_t), struct NamNmbSelftest *out);
#else
// No archive: weak_import leaves the symbol null instead of failing the link.
extern "C" uint32_t nmb_selftest(const char *loader, const char *cache_dir,
                                 const uint8_t *quartzcore, size_t quartzcore_bytes,
                                 void (*mark)(uint32_t), struct NamNmbSelftest *out)
    __attribute__((weak_import));
#endif

static bool gTurnipLoaded;
static bool gBridgeLinked;

// The dylib sits next to the bundle executable; dladdr gives us the executable path.
static bool nam_bundle_dylib(const char *name, char *out, size_t size) {
    Dl_info info = {};
    if (!dladdr(reinterpret_cast<const void *>(&nam_bundle_dylib), &info) || !info.dli_fname) return false;
    snprintf(out, size, "%s", info.dli_fname);
    char *slash = strrchr(out, '/');
    if (!slash) return false;
    snprintf(slash + 1, size - size_t(slash + 1 - out), "%s", name);
    return true;
}

static void *nam_open_bundle_dylib(const char *name, const char *what) {
    char path[1024] = {};
    if (!nam_bundle_dylib(name, path, sizeof path)) {
        nam_logf("%s: cannot resolve the bundle path", what);
        return nullptr;
    }
    void *handle = dlopen(path, RTLD_LAZY | RTLD_LOCAL);
    nam_logf("%s: %s (%s)%s", what, handle ? "loaded" : "not loaded", path,
             handle ? "" : " -- dlopen failed, using the skeleton path");
    return handle;
}

// ---- IOKit, resolved at runtime ---------------------------------------------------
//
// IOKit is a private framework on iOS: the iPhoneOS SDK ships neither its headers nor
// a stub library, so the probe declares the public IOKit signatures itself and resolves
// the entry points from /System/Library/Frameworks/IOKit.framework at load time. The
// signatures are the ones in IOKitLib.h.
typedef mach_port_t io_object_t;
typedef io_object_t io_service_t;
typedef io_object_t io_connect_t;
typedef io_object_t io_iterator_t;

typedef kern_return_t (*NamServiceOpen)(io_service_t, mach_port_t, uint32_t, io_connect_t *);
typedef kern_return_t (*NamServiceClose)(io_connect_t);
typedef kern_return_t (*NamCallStruct)(io_connect_t, uint32_t, const void *, size_t, void *, size_t *);
typedef kern_return_t (*NamCallScalar)(io_connect_t, uint32_t, const uint64_t *, uint32_t, uint64_t *, uint32_t *);
typedef CFMutableDictionaryRef (*NamServiceMatching)(const char *);
typedef kern_return_t (*NamGetMatchingServices)(mach_port_t, CFDictionaryRef, io_iterator_t *);
typedef io_object_t (*NamIteratorNext)(io_iterator_t);
typedef CFTypeRef (*NamEntryProperty)(io_object_t, CFStringRef, CFAllocatorRef, uint32_t);
typedef kern_return_t (*NamObjectRelease)(io_object_t);

struct NamIokit {
    void *handle = nullptr;
    NamServiceOpen serviceOpen = nullptr;
    NamServiceClose serviceClose = nullptr;
    NamCallStruct callStruct = nullptr;
    NamCallScalar callScalar = nullptr;
    NamServiceMatching serviceMatching = nullptr;
    NamGetMatchingServices getMatchingServices = nullptr;
    NamIteratorNext iteratorNext = nullptr;
    NamEntryProperty entryProperty = nullptr;
    NamObjectRelease objectRelease = nullptr;
};

static NamIokit &nam_iokit() {
    static NamIokit kit = [] {
        NamIokit k;
        k.handle = dlopen("/System/Library/Frameworks/IOKit.framework/IOKit",
                          RTLD_LAZY | RTLD_LOCAL);
        if (!k.handle) return k;
        k.serviceOpen = reinterpret_cast<NamServiceOpen>(dlsym(k.handle, "IOServiceOpen"));
        k.serviceClose = reinterpret_cast<NamServiceClose>(dlsym(k.handle, "IOServiceClose"));
        k.callStruct = reinterpret_cast<NamCallStruct>(dlsym(k.handle, "IOConnectCallStructMethod"));
        k.callScalar = reinterpret_cast<NamCallScalar>(dlsym(k.handle, "IOConnectCallScalarMethod"));
        k.serviceMatching = reinterpret_cast<NamServiceMatching>(dlsym(k.handle, "IOServiceMatching"));
        k.getMatchingServices = reinterpret_cast<NamGetMatchingServices>(
            dlsym(k.handle, "IOServiceGetMatchingServices"));
        k.iteratorNext = reinterpret_cast<NamIteratorNext>(dlsym(k.handle, "IOIteratorNext"));
        k.entryProperty = reinterpret_cast<NamEntryProperty>(
            dlsym(k.handle, "IORegistryEntryCreateCFProperty"));
        k.objectRelease = reinterpret_cast<NamObjectRelease>(dlsym(k.handle, "IOObjectRelease"));
        return k;
    }();
    return kit;
}

static bool nam_iokit_ready(const NamIokit &kit) {
    return kit.handle && kit.serviceOpen && kit.callStruct && kit.serviceMatching &&
           kit.getMatchingServices && kit.iteratorNext && kit.entryProperty && kit.objectRelease;
}

// ---- logging ----------------------------------------------------------------------
//
// stderr is what the serial/bring-up log collects from the render server; os_log_error
// puts the same line in the process's own log. Keep it single-line and public so a
// `log show` on the device shows the reason the plugin refused.
static void nam_logf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void nam_logf(const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    fprintf(stderr, "[NativeAdrenoMetal] %s\n", line);
    os_log_error(OS_LOG_DEFAULT, "[NativeAdrenoMetal] %{public}s", line);
}

// ---- probe state ------------------------------------------------------------------
struct NamProbe {
    io_connect_t connection = 0;
    uint32_t abi_version = 0;
    uint64_t capabilities = 0;
    char why[256] = {};  // reason the plugin refused, for the caller's log line
};

static bool nam_service_named(io_object_t service) {
    NamIokit &kit = nam_iokit();
    CFTypeRef value = kit.entryProperty(service, CFSTR("MetalPluginName"), kCFAllocatorDefault, 0);
    const bool named = value != nullptr && CFEqual(value, CFSTR("NativeAdrenoMetal"));
    if (value) CFRelease(value);
    return named;
}

// IOServiceOpen on one registry entry, type 0 first (owner connection), then the
// plugin type. Returns the connection or 0 and leaves the last error in why.
static io_connect_t nam_open_entry(io_object_t service, char *why, size_t cap) {
    NamIokit &kit = nam_iokit();
    static const uint32_t types[] = {0u, NAM_OPEN_TYPE_PLUGIN};
    for (uint32_t type : types) {
        io_connect_t connection = 0;
        const kern_return_t kr = kit.serviceOpen(service, mach_task_self(), type, &connection);
        if (kr == KERN_SUCCESS && connection) return connection;
        snprintf(why, cap, "IOServiceOpen(type 0x%x) kr=0x%x", (unsigned)type, (unsigned)kr);
    }
    return 0;
}

// Opens the self-built accelerator. The port Metal's discovery passes is preferred;
// when it is 0 or refuses to open, the service is looked up by class and property so a
// process the discovery reached without a usable port still finds the GPU.
static io_connect_t nam_open_service(uint32_t service_port, char *why, size_t cap) {
    why[0] = 0;
    NamIokit &kit = nam_iokit();
    if (!nam_iokit_ready(kit)) {
        snprintf(why, cap, "IOKit.framework unavailable (%s)",
                 kit.handle ? "entry points missing" : "dlopen failed");
        return 0;
    }

    if (service_port) {
        const io_connect_t connection = nam_open_entry(service_port, why, cap);
        if (connection) return connection;
        nam_logf("accelerator port %u did not open (%s); matching the service instead",
                 service_port, why);
    }

    // The property filter is checked in userspace below; the matching dictionary from
    // IOServiceMatching is not mutated, because a build that hands back an immutable
    // dictionary would abort there.
    CFMutableDictionaryRef matching = kit.serviceMatching("IOAcceleratorES");
    if (!matching) {
        snprintf(why, cap, "IOServiceMatching(IOAcceleratorES) returned null");
        return 0;
    }
    // IOServiceGetMatchingServices consumes the matching dictionary
    // (CF_RELEASES_ARGUMENT): releasing it here would be a double free.
    io_iterator_t iterator = 0;
    const kern_return_t kr = kit.getMatchingServices(0, matching, &iterator);
    if (kr != KERN_SUCCESS) {
        snprintf(why, cap, "IOServiceGetMatchingServices kr=0x%x", (unsigned)kr);
        return 0;
    }
    nam_logf("probe: IOAcceleratorES enumeration ok (iterator=%u)", (unsigned)iterator);

    io_connect_t connection = 0;
    io_object_t unnamed = 0;  // the one IOAcceleratorES without the property, if unique
    unsigned unnamed_count = 0;
    io_object_t service;
    while ((service = kit.iteratorNext(iterator))) {
        if (nam_service_named(service)) {
            connection = nam_open_entry(service, why, cap);
            kit.objectRelease(service);
            if (connection) break;
            continue;
        }
        ++unnamed_count;
        if (unnamed) kit.objectRelease(unnamed);
        unnamed = service;
    }
    kit.objectRelease(iterator);  // also releases the iterator's remaining entries
    nam_logf("probe: %u IOAcceleratorES candidate(s) without the property", unnamed_count);

    // A kernel that already sets MetalPluginName matched above. If exactly one
    // IOAcceleratorES exists without the property (early kernel build), the plugin
    // still tries it, loudly: no Apple accelerator is present in this image.
    if (!connection && unnamed_count == 1 && unnamed) {
        nam_logf("IOAcceleratorES has no MetalPluginName property; trying the only one");
        connection = nam_open_entry(unnamed, why, cap);
    }
    if (unnamed) kit.objectRelease(unnamed);

    if (!connection) {
        // Keep the last IOServiceOpen error and say the enumeration found nothing, so a
        // refused port and an absent service both appear in the one line the caller logs.
        char last[256] = {};
        snprintf(last, sizeof last, "%s", why);
        if (last[0]) {
            snprintf(why, cap, "%s; no matching IOAcceleratorES service", last);
        } else {
            snprintf(why, cap, "no matching IOAcceleratorES service");
        }
    }
    return connection;
}

// One selector, tolerant of the dispatch shapes ufs186 may declare: preferred 32-byte
// structure reply with no input, then smaller structure outputs, then scalar output.
static bool nam_call_reply(NamIokit &kit, io_connect_t connection, uint32_t selector,
                           bool need_capabilities, nam_abi_reply *reply, size_t *reply_size,
                           char *why, size_t cap) {
    struct Shape {
        size_t in;
        size_t out;
    };
    static const Shape shapes[] = {{0, NAM_ABI_REPLY_SIZE}, {0, 8}, {0, 4},
                                   {8, NAM_ABI_REPLY_SIZE}, {8, 8}, {8, 4}};
    for (const Shape &shape : shapes) {
        nam_abi_reply input = {};
        input.abi_version = NAM_ABI_VERSION;
        input.struct_size = static_cast<uint32_t>(shape.in);
        nam_abi_reply out = {};
        size_t out_size = shape.out;
        const kern_return_t kr = kit.callStruct(connection, selector,
                                                shape.in ? &input : nullptr, shape.in,
                                                &out, &out_size);
        if (kr != KERN_SUCCESS) {
            snprintf(why, cap, "selector %u struct in=%zu out=%zu kr=0x%x",
                     (unsigned)selector, shape.in, shape.out, (unsigned)kr);
            continue;
        }
        const size_t usable = need_capabilities ? 16 : 8;
        if (out_size < usable) {
            snprintf(why, cap, "selector %u reply %zu B < %zu B",
                     (unsigned)selector, out_size, usable);
            continue;
        }
        if (!need_capabilities && out.abi_version == 0) {
            snprintf(why, cap, "selector %u reply abi_version=0", (unsigned)selector);
            continue;
        }
        *reply = out;
        *reply_size = out_size;
        return true;
    }

    // Scalar fallback: a kernel dispatch that reports one 64-bit word (version or caps).
    if (kit.callScalar) {
        uint64_t value = 0;
        uint32_t count = 1;
        const kern_return_t kr = kit.callScalar(connection, selector, nullptr, 0, &value, &count);
        if (kr == KERN_SUCCESS && count >= 1 && value != 0) {
            nam_abi_reply out = {};
            if (need_capabilities) {
                out.capabilities = value;
            } else {
                out.abi_version = static_cast<uint32_t>(value);
            }
            *reply = out;
            *reply_size = 8;
            return true;
        }
        snprintf(why, cap, "selector %u scalar kr=0x%x count=%u value=0x%llx",
                 (unsigned)selector, (unsigned)kr, count, (unsigned long long)value);
    }
    return false;
}

static bool nam_probe(uint32_t service_port, NamProbe *probe) {
    memset(probe, 0, sizeof *probe);
    NamIokit &kit = nam_iokit();
    probe->connection = nam_open_service(service_port, probe->why, sizeof probe->why);
    if (!probe->connection) return false;
    nam_logf("opened IOAcceleratorES (port %u): %s", service_port,
             probe->why[0] ? probe->why : "service connection");

    nam_abi_reply reply = {};
    size_t reply_size = 0;
    if (!nam_call_reply(kit, probe->connection, NAM_SELECTOR_VERSION, false, &reply,
                        &reply_size, probe->why, sizeof probe->why)) {
        char last[sizeof probe->why];
        memcpy(last, probe->why, sizeof last);
        snprintf(probe->why, sizeof probe->why, "selector 0 (version): %s", last);
        return false;
    }
    probe->abi_version = reply.abi_version;
    nam_logf("selector 0: abi=%u struct_size=%u reply=%zu B%s", probe->abi_version,
             reply.struct_size, reply_size,
             probe->abi_version > NAM_ABI_VERSION ? " (newer than this plugin)" : "");
    if (reply.struct_size != 0 && reply.struct_size != NAM_ABI_REPLY_SIZE)
        nam_logf("selector 0 reports a %u-byte reply; plugin asked for %u",
                 reply.struct_size, NAM_ABI_REPLY_SIZE);

    if (!nam_call_reply(kit, probe->connection, NAM_SELECTOR_CAPABILITIES, true, &reply,
                        &reply_size, probe->why, sizeof probe->why)) {
        char last[sizeof probe->why];
        memcpy(last, probe->why, sizeof last);
        snprintf(probe->why, sizeof probe->why, "selector 1 (capabilities): %s", last);
        return false;
    }
    probe->capabilities = reply.capabilities;
    nam_logf("selector 1: capabilities=0x%llx device=%u bo_alloc=%u bo_map=%u submit=%u "
             "fence=%u queue=%u",
             (unsigned long long)probe->capabilities,
             (probe->capabilities & NAM_CAP_DEVICE) ? 1u : 0u,
             (probe->capabilities & NAM_CAP_BO_ALLOC) ? 1u : 0u,
             (probe->capabilities & NAM_CAP_BO_MAP) ? 1u : 0u,
             (probe->capabilities & NAM_CAP_SUBMIT) ? 1u : 0u,
             (probe->capabilities & NAM_CAP_FENCE) ? 1u : 0u,
             (probe->capabilities & NAM_CAP_QUEUE) ? 1u : 0u);
    if (!(probe->capabilities & NAM_CAP_DEVICE))
        nam_logf("kernel capabilities do not advertise NAM_CAP_DEVICE; the device is "
                 "still returned so bring-up can watch the next call");
    return true;
}

// ---- the device -------------------------------------------------------------------

#if defined(NAM_HOST_TEST)
// The macOS runner has no Metal private class; the host test builds the same source with
// NSObject as the base so the probe/nil path runs for real on the runner.
#define NAM_DEVICE_BASE NSObject
#else
// _MTLDevice is Metal's private device base class. Declaring the name inherits Metal's
// real ivars at runtime without a private SDK header at build time; the public Metal
// headers declare the MTLDevice protocol, not this class.
@interface _MTLDevice : NSObject
@end
#define NAM_DEVICE_BASE _MTLDevice
#endif

// Minimal command queue / command buffer: enough for "create a device and commit one
// empty command buffer". The commit is the hook where the metal2vulkan runtime would
// receive work; today it records which backend is present and returns.
@interface NativeAdrenoMetalCommandBuffer : NSObject
- (void)commit;
- (void)waitUntilCompleted;
@end

@implementation NativeAdrenoMetalCommandBuffer
- (void)commit {
    nam_logf("empty command buffer committed (turnip=%s bridge=%s)",
             gTurnipLoaded ? "loaded" : "missing", gBridgeLinked ? "linked" : "missing");
}
- (void)waitUntilCompleted {
}
@end

@interface NativeAdrenoMetalCommandQueue : NSObject
- (id)commandBuffer;
@end

@implementation NativeAdrenoMetalCommandQueue
- (id)commandBuffer {
    return [[NativeAdrenoMetalCommandBuffer alloc] init];
}
@end

@interface NativeAdrenoMetalDevice : NAM_DEVICE_BASE {
    io_connect_t _connection;   // accelerator user client, closed in -dealloc
    uint32_t _abiVersion;       // selector 0
    uint64_t _capabilities;     // selector 1
}
- (instancetype)initWithAcceleratorPort:(unsigned int)port;
- (uint32_t)abiVersion;
- (uint64_t)capabilities;
@end

@implementation NativeAdrenoMetalDevice

+ (void)load {
    void *metal = dlopen("/System/Library/Frameworks/Metal.framework/Metal",
                         RTLD_LAZY | RTLD_LOCAL);
    const bool hasCreate = metal && dlsym(metal, "MTLCreateSystemDefaultDevice") != nullptr;
    nam_logf("load: Metal.framework=%s MTLCreateSystemDefaultDevice=%s IOKit=%s",
             metal ? "yes" : "no", hasCreate ? "yes" : "no",
             nam_iokit_ready(nam_iokit()) ? "yes" : "no");
    // The framework stays loaded: the device it backs is created from this image, and
    // unloading a framework with registered Objective-C classes is not worth the risk.
}

- (instancetype)initWithAcceleratorPort:(unsigned int)port {
    NamProbe probe;
    if (!nam_probe(port, &probe)) {
        nam_logf("initWithAcceleratorPort:%u refused: %s -> nil", port, probe.why);
        return nil;
    }
    self = [super init];
    if (self == nil) {
        NamIokit &kit = nam_iokit();
        if (kit.serviceClose) kit.serviceClose(probe.connection);
        nam_logf("initWithAcceleratorPort:%u refused: device allocation failed -> nil", port);
        return nil;
    }
    _connection = probe.connection;
    _abiVersion = probe.abi_version;
    _capabilities = probe.capabilities;
    nam_logf("initWithAcceleratorPort:%u device up: abi=%u caps=0x%llx", port, _abiVersion,
             (unsigned long long)_capabilities);

    // Load the Vulkan backend that travels inside this bundle and, if the bridge archive
    // was linked in, run its self-test. Every failure is logged, never fatal.
    void *turnip = nam_open_bundle_dylib("libvulkan_freedreno.dylib", "turnip");
    gTurnipLoaded = turnip != nullptr;
    void *bridge = nam_open_bundle_dylib("libadreno_metal_bridge.dylib", "metal2vulkan bridge");
    gBridgeLinked = nmb_selftest != nullptr || bridge != nullptr;
    if (nmb_selftest != nullptr) {
        struct NamNmbSelftest selftest = {};
        char loader[1024] = {};
        if (!nam_bundle_dylib("libvulkan_freedreno.dylib", loader, sizeof loader)) loader[0] = 0;
        const uint32_t result = nmb_selftest(loader[0] ? loader : nullptr,
                                             "/tmp/in2020-m2v-cache", nullptr, 0, nullptr,
                                             &selftest);
        nam_logf("metal2vulkan selftest: ret=%u stage=0x%x compute_bad=%u render_bad=%u "
                 "import_bad=%u qc=%u/%u message=%s",
                 result, selftest.stage, selftest.compute_bad, selftest.render_bad,
                 selftest.import_bad, selftest.qc_kernels_ok, selftest.qc_kernels_failed,
                 selftest.message[0] ? selftest.message : "(none)");
    } else {
        nam_logf("metal2vulkan selftest: not linked (libadreno_metal_bridge.a is shipped "
                 "in addons/ for the next increment)");
    }
    return self;
}

- (void)dealloc {
    if (_connection) {
        NamIokit &kit = nam_iokit();
        if (kit.serviceClose) kit.serviceClose(_connection);
        _connection = 0;
    }
}

- (uint32_t)abiVersion {
    return _abiVersion;
}

- (uint64_t)capabilities {
    return _capabilities;
}

// ---- MTLDevice skeleton -----------------------------------------------------------
// The identity and the family answers are real enough for a first client; everything
// that would allocate or submit returns nil/error until metal2vulkan/Turnip replaces it.
- (NSString *)name {
    return @"IN2020 A650";
}

- (uint64_t)registryID {
    return 0x1A6500001ull;  // stable, board-specific; not Apple's registry ID space
}

- (BOOL)isLowPower {
    return YES;
}

- (BOOL)isHeadless {
    return NO;
}

- (BOOL)isRemovable {
    return NO;
}

- (BOOL)hasUnifiedMemory {
    return YES;
}

// MTLGPUFamilyApple1..Apple6 = 1001..1006. The bridge withholds the Apple families on
// this hardware (see the reference NativeMetalWithhold); the skeleton reports them
// because CoreAnimation only takes the GPU path when one is present.
- (BOOL)supportsFamily:(NSUInteger)family {
    return family >= 1001 && family <= 1006;
}

- (BOOL)supportsFeatureSet:(NSUInteger)featureSet {
    (void)featureSet;
    return NO;
}

- (BOOL)supportsTextureSampleCount:(NSUInteger)count {
    (void)count;
    return NO;
}

- (NSUInteger)recommendedMaxWorkingSetSize {
    return 0;
}

- (uint64_t)currentAllocatedSize {
    return 0;
}

- (BOOL)areProgrammableSamplePositionsSupported {
    return NO;
}

- (NSString *)label {
    return nil;
}

- (void)setLabel:(NSString *)label {
    (void)label;
}

- (id)newCommandQueue {
    return [[NativeAdrenoMetalCommandQueue alloc] init];
}

- (id)newBufferWithLength:(NSUInteger)length options:(NSUInteger)options {
    (void)length;
    (void)options;
    return nil;
}

- (id)newTextureWithDescriptor:(id)descriptor {
    (void)descriptor;
    return nil;
}

- (id)newDefaultLibrary {
    return nil;
}

- (NSError *)nam_skeletonError:(NSString *)what {
    return [NSError errorWithDomain:@"NativeAdrenoMetal"
                               code:1
                           userInfo:@{
                               NSLocalizedDescriptionKey :
                                   [NSString stringWithFormat:@"%@: %@ device is a CI "
                                                              @"skeleton until the "
                                                              @"metal2vulkan bridge lands",
                                                              what, [self name]]
                           }];
}

- (id)newLibraryWithSource:(NSString *)source options:(id)options error:(NSError **)error {
    (void)source;
    (void)options;
    if (error) *error = [self nam_skeletonError:@"newLibraryWithSource"];
    return nil;
}

- (id)newRenderPipelineStateWithDescriptor:(id)descriptor error:(NSError **)error {
    (void)descriptor;
    if (error) *error = [self nam_skeletonError:@"newRenderPipelineStateWithDescriptor"];
    return nil;
}

- (id)newComputePipelineStateWithFunction:(id)function error:(NSError **)error {
    (void)function;
    if (error) *error = [self nam_skeletonError:@"newComputePipelineStateWithFunction"];
    return nil;
}

@end

// Exported identity string, so `nm -gU` and a future loader can both prove this bundle
// is the one that was built. The class above is what the discovery instantiates.
extern "C" __attribute__((visibility("default"))) const char *NativeAdrenoMetalPluginKind(void) {
    return "NativeAdrenoMetal ios16.5 impl (abi 1)";
}

#if defined(NAM_HOST_TEST)
// The macOS runner path: with no IOAcceleratorES service, both the port Metal passes and
// a bogus port must yield nil and leave the process alive. Return 0 on pass.
extern "C" __attribute__((visibility("default"))) int nam_host_probe_without_service(void) {
    Class cls = NSClassFromString(@"NativeAdrenoMetalDevice");
    if (!cls) return 10;
    id device = [(NativeAdrenoMetalDevice *)[cls alloc] initWithAcceleratorPort:0];
    if (device) return 11;
    device = [(NativeAdrenoMetalDevice *)[cls alloc] initWithAcceleratorPort:0x1234];
    if (device) return 12;
    return 0;
}
#endif
