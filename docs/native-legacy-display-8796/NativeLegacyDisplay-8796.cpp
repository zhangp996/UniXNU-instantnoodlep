// SPDX-License-Identifier: BSD-2-Clause-Patent
// Minimal 8796 NativeLegacyDisplay (CPU/registry only; no GPU path).
#include "OriginalLegacyFramebufferABI-8796.h"
#include <IOKit/IOLib.h>
#include <pexpert/pexpert.h>

class NativeLegacyDisplay : public IOMobileFramebufferLegacy {
    OSDeclareDefaultStructors(NativeLegacyDisplay)
    PE_Video video = {};
public:
    bool init(OSDictionary *properties) override {
        if (!IOService::init(properties)) return false;
        if (!PE_current_console(&video) || !video.v_baseAddr ||
            !video.v_width || !video.v_height || video.v_depth != 32) return false;
        return true;
    }
    bool start(IOService *provider) override {
        if (!IOService::start(provider)) return false;
        if (!video.v_baseAddr || !video.v_width || !video.v_height) {
            IOLog("kona legacy-display: no 32-bit GOP scanout\n");
            return false;
        }
        setProperty("IOFramebuffer", true);
        setProperty("IOFBSize", (unsigned long long)video.v_width * video.v_height * 4, 64);
        setProperty("IOFBWidth", (unsigned long long)video.v_width, 32);
        setProperty("IOFBHeight", (unsigned long long)video.v_height, 32);
        setProperty("IOFBRowBytes", (unsigned long long)video.v_rowBytes, 32);
        registerService();
        IOLog("kona legacy-display: published class=NativeLegacyDisplay base=0x%lx %lux%lu stride=%lu\n",
            (unsigned long)video.v_baseAddr, (unsigned long)video.v_width,
            (unsigned long)video.v_height, (unsigned long)video.v_rowBytes);
        return true;
    }
    void stop(IOService *provider) override { IOService::stop(provider); }
    void free() override { IOService::free(); }
    IOReturn setProperties(OSObject *properties) override {
        return IOService::setProperties(properties);
    }
    void opaque211() override {}
    void opaque212() override {}
    void opaque242() override {}
    void opaque243() override {}
    void opaque292() override {}
    void opaque293() override {}
    void opaque321() override {}
    void opaque322() override {}
    void opaque329() override {}
};

OSDefineMetaClassAndStructors(NativeLegacyDisplay, IOMobileFramebufferLegacy)

extern "C" IOService *native_legacy_display_create(void);
extern "C" IOService *native_legacy_display_create(void) {
    NativeLegacyDisplay *display = new NativeLegacyDisplay;
    if (display && !display->init(nullptr)) {
        display->release();
        return nullptr;
    }
    return display;
}
