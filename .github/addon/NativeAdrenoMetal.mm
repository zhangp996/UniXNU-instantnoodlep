// SPDX-License-Identifier: MIT
//
// Minimal NativeAdrenoMetal plugin for iOS 16.5 (xnu-8796), arm64.
//
// Discovery contract this bundle plugs into (drivers/Adreno650/NativeAdrenoAccelerator.cpp):
//   IOServiceMatching("IOAcceleratorES") -> accelerator property MetalPluginName
//   -> /System/Library/Extensions/<MetalPluginName>.bundle
//   -> Info.plist MetalPluginClassName -> [[cls alloc] initWithAcceleratorPort:port].
//
// This is the CI skeleton: the class exists, the MTLDevice base is the original private
// _MTLDevice, and the initializer returns nil so the original software renderer keeps the
// device. The metal2vulkan/Turnip device replaces the body of -initWithAcceleratorPort:
// and fills in the MTLDevice methods; nothing else about the bundle changes.

#import <Foundation/Foundation.h>

#include <dlfcn.h>
#include <os/log.h>
#include <objc/runtime.h>

// _MTLDevice is Metal's private device base class. Declaring the same superclass name
// here inherits Metal's real ivars at runtime without a private SDK header at build time;
// the public Metal.framework headers only declare the MTLDevice protocol, not this class.
@interface _MTLDevice : NSObject
@end

@interface NativeAdrenoMetalDevice : _MTLDevice
- (instancetype)initWithAcceleratorPort:(unsigned int)port;
@end

@implementation NativeAdrenoMetalDevice

+ (void)load {
    // One line of evidence that the process has the Metal framework the plugin will bind
    // to. dlsym avoids a hard link-time dependency on any single MTL entry point.
    void *metal = dlopen("/System/Library/Frameworks/Metal.framework/Metal",
                         RTLD_LAZY | RTLD_LOCAL);
    const bool hasCreate = metal && dlsym(metal, "MTLCreateSystemDefaultDevice") != nullptr;
    os_log_error(OS_LOG_DEFAULT,
                 "[NativeAdrenoMetal] load: Metal.framework=%s MTLCreateSystemDefaultDevice=%s",
                 metal ? "yes" : "no", hasCreate ? "yes" : "no");
    if (metal) dlclose(metal);
}

- (instancetype)initWithAcceleratorPort:(unsigned int)port {
    // Skeleton: no accelerator connection yet, so answer nil and let the original
    // discovery keep the software renderer. Logged on the process's own log so a
    // bring-up run shows the plugin was reached even when no device appears.
    os_log_error(OS_LOG_DEFAULT,
                 "[NativeAdrenoMetal] initWithAcceleratorPort:%u skeleton (no GPU) -> nil",
                 port);
    (void)port;
    return nil;
}

@end

// Exported identity string, so `nm -gU` and a future loader can both prove this bundle is
// the one that was built. The class above is what the discovery actually instantiates.
extern "C" __attribute__((visibility("default"))) const char *NativeAdrenoMetalPluginKind(void) {
    return "NativeAdrenoMetal ios16.5-arm64 skeleton";
}
