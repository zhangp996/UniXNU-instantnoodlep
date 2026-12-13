// SPDX-License-Identifier: MIT
//
// in2020-gputest: the on-device Metal discovery probe for the self-built iOS 16.5 GPU
// stack. A launchd daemon runs it at boot with stdout/stderr on the USB CDC console
// (/dev/console); run it by hand for the same output on the serial console.
//
// What it answers, in order:
//   1. does Metal hand out a device at all? That is the whole discovery path through
//      IOAcceleratorES -> MetalPluginName -> NativeAdrenoMetal.bundle ->
//      -initWithAcceleratorPort: of our plugin;
//   2. which class answers, and what it reports for name/registryID/families;
//   3. can it make a command queue and a compute pipeline from MSL source, and what does
//      the skeleton answer when it cannot?
//
// The plugin's own "[NativeAdrenoMetal] ..." lines land on stderr in the same log, so a
// nil device is explained by the probe lines directly above it.
//
// Every line starts with "[in2020-gputest] " so a serial log or `log show` can be grepped
// for it. The last line is always "done rc=N".

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <TargetConditionals.h>

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void out(const char *fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    printf("[in2020-gputest] %s\n", line);
    fflush(stdout);
}

// The iOS serial console is the USB CDC console at /dev/console; /var/log is not readable
// on the device. launchd redirects stdout/stderr there through StandardOutPath, and the
// program does the same itself so a manual run prints to the console too.
static int gConsoleError;
static bool console_output(void) {
    const int fd = open("/dev/console", O_WRONLY | O_NOCTTY);
    bool attached = false;
    if (fd >= 0) {
        attached = dup2(fd, STDOUT_FILENO) == STDOUT_FILENO &&
                   dup2(fd, STDERR_FILENO) == STDERR_FILENO;
        if (fd > STDERR_FILENO) close(fd);
    } else {
        gConsoleError = errno;
    }
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    return attached;
}

static const char *yesno(BOOL value) {
    return value ? "yes" : "no";
}

static void family(id<MTLDevice> device, const char *name, MTLGPUFamily value) {
    out("  supportsFamily %-8s = %s", name, yesno([device supportsFamily:value]));
}

static void deviceLine(id<MTLDevice> device) {
    out("  class: %s", NSStringFromClass([device class]).UTF8String ?: "(nil)");
    out("  name: %s", device.name.UTF8String ?: "(nil)");
    out("  registryID: 0x%llx", (unsigned long long)device.registryID);
    out("  conformsToProtocol(MTLDevice): %s",
        yesno([device conformsToProtocol:@protocol(MTLDevice)]));
    family(device, "Apple6", MTLGPUFamilyApple6);
    family(device, "Apple7", MTLGPUFamilyApple7);
    family(device, "Common1", MTLGPUFamilyCommon1);
    family(device, "Common2", MTLGPUFamilyCommon2);
}

int main(void) {
    const bool console = console_output();
    out("start pid=%d uid=%d console=%s", (int)getpid(), (int)geteuid(),
        console ? "/dev/console" : "inherited (open failed)");
    if (!console) out("  /dev/console errno=%d (%s); launchd stdout/stderr kept", gConsoleError,
                      strerror(gConsoleError));

    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        out("MTLCreateSystemDefaultDevice: %s", device ? "device" : "nil");
        if (device == nil) {
            out("  no device: read the [NativeAdrenoMetal] lines above for the reason "
                "(service open / selector 0 / selector 1), and confirm the daemon runs "
                "outside the sandbox");
            out("done rc=1");
            return 1;
        }
        deviceLine(device);

#if TARGET_OS_OSX
        NSArray<id<MTLDevice>> *all = MTLCopyAllDevices();
        out("MTLCopyAllDevices: %lu", (unsigned long)all.count);
        for (id<MTLDevice> other in all) {
            out("  device: class=%s name=%s registryID=0x%llx",
                NSStringFromClass([other class]).UTF8String ?: "(nil)",
                other.name.UTF8String ?: "(nil)", (unsigned long long)other.registryID);
        }
#else
        out("MTLCopyAllDevices: not available on iOS (macOS only)");
#endif

        id<MTLCommandQueue> queue = [device newCommandQueue];
        out("newCommandQueue: %s", queue ? "ok" : "nil");
        if (queue) {
            id<MTLCommandBuffer> buffer = [queue commandBuffer];
            out("commandBuffer: %s", buffer ? "ok" : "nil");
            if (buffer) {
                out("commit: submitting one empty command buffer");
                [buffer commit];
                [buffer waitUntilCompleted];
                out("commit: returned");
            }
        }

        NSError *error = nil;
        NSString *source =
            @"#include <metal_stdlib>\n"
             "using namespace metal;\n"
             "kernel void in2020_gputest(device uint *out [[buffer(0)]],\n"
             "                           uint gid [[thread_position_in_grid]]) {\n"
             "    out[gid] = gid;\n"
             "}\n";
        id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:&error];
        out("newLibraryWithSource: %s", library ? "library" : "nil");
        if (error) out("  error: %s", error.localizedDescription.UTF8String);
        if (library) {
            id<MTLFunction> function = [library newFunctionWithName:@"in2020_gputest"];
            out("newFunctionWithName: %s", function ? "function" : "nil");
            if (function) {
                error = nil;
                id<MTLComputePipelineState> pipeline =
                    [device newComputePipelineStateWithFunction:function error:&error];
                out("newComputePipelineStateWithFunction: %s", pipeline ? "pipeline" : "nil");
                if (error) out("  error: %s", error.localizedDescription.UTF8String);
            }
        }
    }

    out("done rc=0");
    return 0;
}
