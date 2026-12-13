// SPDX-License-Identifier: MIT
//
// Host-side check for the plugin's "no kernel service" contract, run on the macOS CI
// runner. NativeAdrenoMetal.mm is built a second time for the host with NAM_HOST_TEST
// (NSObject instead of Metal's private _MTLDevice) so the real probe code runs: with no
// IOAcceleratorES service on the runner, both port 0 and a bogus port must return nil
// from -initWithAcceleratorPort: and the process must stay alive.
//
// The exit code is the contract: 0 pass, 10 class not registered, 11/12 a device was
// returned without a kernel service.

#import <Foundation/Foundation.h>

#include <stdio.h>

extern "C" int nam_host_probe_without_service(void);

int main(void) {
    setvbuf(stdout, nullptr, _IONBF, 0);  // keep the markers if the probe crashes
    printf("running: initWithAcceleratorPort: with no IOAcceleratorES service\n");
    const int code = nam_host_probe_without_service();
    switch (code) {
        case 0:
            printf("PASS: initWithAcceleratorPort: returned nil for port 0 and 0x1234 with no "
                   "IOAcceleratorES service\n");
            return 0;
        case 10:
            printf("FAIL: NativeAdrenoMetalDevice class was not registered\n");
            return 1;
        case 11:
            printf("FAIL: a device was returned for port 0 without a kernel service\n");
            return 1;
        case 12:
            printf("FAIL: a device was returned for a bogus port without a kernel service\n");
            return 1;
        default:
            printf("FAIL: unexpected self-test code %d\n", code);
            return 1;
    }
}
