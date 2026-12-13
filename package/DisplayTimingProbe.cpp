// SPDX-License-Identifier: BSD-2-Clause-Patent
// SM8250 (kona) display-controller timing probe: a read-only look at the state
// the boot loader left in the MDSS/SDE block, following the official
// DisplayTimingProbe.cpp contract (package/DisplayTimingProbe.cpp in
// UniXNU-sheng) but using this board's own devicetree facts.
//
// Devicetree facts (data/partitions/fdt.dtb, node qcom,mdss_mdp@ae00000):
//   reg = <0xae00000 0x84208 ...>; qcom,sde-off = <0x1000>;
//   qcom,sde-ctl-off = <0x2000 ...>; qcom,sde-intf-off = <0x6b000 0x6b800 ...>;
//   qcom,sde-intf-size = <0x2b8>.
// The SDE interface register offsets are the SDE/DPU-1.0 set used by SM8250
// (upstream drivers/gpu/drm/msm/disp/dpu1/dpu_hw_intf.c, which this SoC uses):
//   TIMING_ENGINE_EN 0x000, CONFIG 0x004, HSYNC_CTL 0x008,
//   VSYNC_PERIOD_F0 0x00c, FRAME_LINE_COUNT_EN 0x0a8, FRAME_COUNT 0x0ac,
//   LINE_COUNT 0x0b0, STATUS 0x26c.
// These are NOT the SM8550 offsets (0x6c/0x26c timing engine, 0xa8 counts):
// SM8550 uses a newer DPU catalog, so the sheng probe is not copied verbatim.
//
// dpu=1 samples the controller frame/line counters and the hsync/vsync period
// for DSI0/DSI1, so the display driver can take its refresh timing from the
// hardware instead of assuming the firmware mode.  dpu=2/3 (pipe snapshot and
// flush-latch timing) need the VIG pipe offsets, which this board's devicetree
// does not publish; they are recorded as not-ported instead of guessing.
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IODeviceMemory.h>
#include <kern/thread.h>
#include <pexpert/pexpert.h>

// [0] stage (1 mapped, 2 first sample, 3 second sample; negative: failed step),
// [1] SDE top hardware version, per interface i at [2 + 8 * i]: timing engine
// enable, config, frame/line counter enable, frame count at the first sample,
// frame count one second later, line count, vsync period (lines), status;
// [18] microseconds between the two samples; [19] the frame period in
// microseconds timed on interface 0's line counter (0: the counter does not
// move).
extern "C" {volatile uint32_t native_dpu_stats[20];}
// Per pipe (VIG 0..3, DMA 0..5): source size, source address 0, stride 0, source
// format; [40] the boot framebuffer's physical address (low 32 bits), [41] high.
// Not filled by dpu=1 on SM8250 (no VIG offsets in this board's DT).
extern "C" {volatile uint32_t native_dpu_pipes[54];}
// [37] and [38] the horizontal sync control of interfaces 0 and 1
// (pulse width, period << 16), which with the vsync period names the panel mode
// the boot loader set.
extern "C" {volatile uint32_t native_dpu_more[40];}

namespace {
// From data/partitions/fdt.dtb (qcom,mdss_mdp@ae00000).
constexpr uint64_t kMdp = 0xae00000, kMdpBytes = 0x84208;
constexpr uint32_t kSdeTop = 0x1000;             // qcom,sde-off
constexpr uint32_t kIntf[2] = {0x6b000, 0x6b800}; // qcom,sde-intf-off (DSI0, DSI1)
// SDE/DPU-1.0 interface registers (upstream dpu_hw_intf.c).
constexpr uint32_t kTimingEnable = 0x000, kConfig = 0x004, kHsyncControl = 0x008,
                   kVsyncPeriod = 0x00c, kCountEnable = 0x0a8, kFrameCount = 0x0ac,
                   kLineCount = 0x0b0, kStatus = 0x26c;
unsigned gLevel;

// The frame period in microseconds on an interface's line counter: the
// shortest time between two wraps seen within 100 ms.  A wrap is a count that
// fell below half the one before it; a missed wrap only makes an interval
// longer, so the shortest is the period.  0 when the counter does not move.
uint32_t framePeriodUs(volatile uint32_t *mdp, uint32_t intf) {
    const uint64_t began = mach_absolute_time();
    uint64_t lastWrap = 0;
    uint32_t best = 0, previous = mdp[(intf + kLineCount) / 4];
    for (;;) {
        const uint32_t line = mdp[(intf + kLineCount) / 4];
        const uint64_t now = mach_absolute_time();
        uint64_t ns = 0;
        absolutetime_to_nanoseconds(now - began, &ns);
        if (ns > 100000000ull) break;
        if (line < previous / 2) {
            if (lastWrap) {
                uint64_t gap = 0;
                absolutetime_to_nanoseconds(now - lastWrap, &gap);
                const uint32_t us = uint32_t(gap / 1000);
                if (us && (!best || us < best)) best = us;
            }
            lastWrap = now;
        }
        previous = line;
        IODelay(10);
    }
    return best;
}

void dpuThread(void *, wait_result_t) {
    thread_set_thread_name(current_thread(), "kona-dpu");
    // The legacy display publishes the GOP framebuffer early; 15 s is enough for
    // the panel to be driven while the kernel still has the boot clocks on.
    IOSleep(15000);
    IODeviceMemory *memory = IODeviceMemory::withRange(kMdp, kMdpBytes);
    IOMemoryMap *map = memory ? memory->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
    if (memory) memory->release();
    if (!map) {native_dpu_stats[0] = uint32_t(-1); return;}
    volatile uint32_t *mdp = reinterpret_cast<volatile uint32_t *>(map->getVirtualAddress());
    auto rd = [&](uint32_t offset) {return mdp[offset / 4];};
    native_dpu_stats[0] = 1;
    native_dpu_stats[1] = rd(kSdeTop);  // SDE top hardware version
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t b = kIntf[i];
        volatile uint32_t *s = &native_dpu_stats[2 + 8 * i];
        s[0] = rd(b + kTimingEnable); s[1] = rd(b + kConfig); s[2] = rd(b + kCountEnable);
        s[3] = rd(b + kFrameCount); s[5] = rd(b + kLineCount); s[6] = rd(b + kVsyncPeriod);
        s[7] = rd(b + kStatus);
        native_dpu_more[37 + i] = rd(b + kHsyncControl);
    }
    native_dpu_stats[0] = 2;
    const uint64_t began = mach_absolute_time();
    IOSleep(1000);
    uint64_t elapsed = 0;
    for (unsigned i = 0; i < 2; ++i) native_dpu_stats[2 + 8 * i + 4] = rd(kIntf[i] + kFrameCount);
    absolutetime_to_nanoseconds(mach_absolute_time() - began, &elapsed);
    native_dpu_stats[18] = uint32_t(elapsed / 1000);
    native_dpu_stats[19] = framePeriodUs(mdp, kIntf[0]);
    {
        // One line for the system log: interface 0 rate by both measurements, in
        // thousandths of a hertz.
        const uint32_t frames = native_dpu_stats[6] - native_dpu_stats[5], us = native_dpu_stats[18],
                       period = native_dpu_stats[19];
        const uint32_t counted = us ? uint32_t(uint64_t(frames) * 1000000000ull / us) : 0,
                       timed = period ? 1000000000u / period : 0;
        IOLog("kona-dpu: interface 0 counted %u frames in %u us (%u.%03u Hz), frame period %u us "
              "(%u.%03u Hz), hsync %#x vsync period %u, timing %u counters %u\n",
              frames, us, counted / 1000, counted % 1000, period, timed / 1000, timed % 1000,
              native_dpu_more[37], native_dpu_stats[8], native_dpu_stats[2], native_dpu_stats[4]);
    }
    PE_Video video = {};
    if (!PE_current_console(&video)) {
        native_dpu_pipes[40] = uint32_t(video.v_baseAddr);
        native_dpu_pipes[41] = uint32_t(uint64_t(video.v_baseAddr) >> 32);
        IOLog("kona-dpu: GOP %ux%u depth %u rowBytes %u phys %#llx\n",
              (unsigned)video.v_width, (unsigned)video.v_height, (unsigned)video.v_depth,
              (unsigned)video.v_rowBytes, (unsigned long long)video.v_baseAddr);
    }
    if (gLevel >= 2) {
        // The VIG pipe offsets are not in this board's devicetree (the SM8550
        // catalog publishes them; SM8250 does not).  Do not guess an offset.
        IOLog("kona-dpu: dpu=%u VIG/CTL pipe snapshot not ported for SM8250 "
              "(no qcom,sde-vig-off in this board's DT); use dpu=1 counters\n", gLevel);
    }
    native_dpu_stats[0] = 3;
    map->release();
}
}  // namespace

extern "C" void kona_dpu_probe(void) {
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("dpu", &enabled, sizeof enabled) || !enabled || enabled > 3 ||
        native_dpu_stats[0]) return;
    gLevel = enabled;
    thread_t thread = nullptr;
    if (kernel_thread_start(dpuThread, nullptr, &thread) == KERN_SUCCESS) thread_deallocate(thread);
    else native_dpu_stats[0] = uint32_t(-7);
}
