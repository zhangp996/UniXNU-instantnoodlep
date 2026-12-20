// SPDX-License-Identifier: BSD-2-Clause-Patent
// IN2020 wiring for the alioth mode 11 service and one bounded client submission.
#include <IOKit/IOUserClient.h>
#include <IOKit/IOLib.h>
#include "AdrenoPM4.h"
#include "NativeAdrenoGpuContext.h"
#include "NativeAdrenoMemory.h"
#include "NativeAdrenoUserClient.h"
#include "NativeAdrenoVm.h"

extern "C" IOReturn native_adreno_publish(NativeAdrenoVm *, NativeAdrenoSubmit *, NativeAdrenoRing *,
    const NativeAdrenoRingClock *, const NativeAdrenoTimer *, const NativeAdrenoAbiDeviceInfo *, uint32_t, uint32_t);
extern "C" IOService *native_adreno_published_service();
extern "C" void sm8250_alioth_metal_backend_ready();
extern "C" {
boolean_t PE_parse_boot_argn(const char *, void *, int);
vm_offset_t ml_io_map_unmappable(vm_offset_t, vm_size_t, uint32_t);
void ml_io_unmap(vm_offset_t, vm_size_t);
extern volatile uint32_t native_adreno_owned_coherent;
extern volatile uint32_t native_adreno_io_coherent;
}

// The alioth shader-cache export endpoint expects its board's persistent log.
extern "C" int boot_log_export_put(uint32_t, uint32_t, uint32_t, const void *, uint32_t) { return -1; }

namespace {
constexpr NativeAdrenoAbiDeviceInfo kDeviceInfo{
    0x06050002u, 0x120000u, 0, 0x1fffffffff000ull, 0x20000000ull, 0x60000000ull,
    16, 6, 1, 4, NativeAdrenoDeviceClientIova, 0
};
constexpr uint32_t kMarker = 0x0badc0de;
constexpr uint32_t kProbeWimgIO = 0x7; // VM_WIMG_IO (coherent + not cacheable + guarded)
NativeAdrenoSubmit *gSubmit;
NativeAdrenoTimer *gTimer;

bool dramPage(uint64_t physical, uint32_t *out)
{
    const uint64_t pageMask = 4095;
    const vm_offset_t page = ml_io_map_unmappable(vm_offset_t(physical & ~pageMask), 4096, kProbeWimgIO);
    if (!page)
        return false;
    const volatile uint32_t *src = reinterpret_cast<const volatile uint32_t *>(page + vm_offset_t(physical & pageMask));
    for (unsigned i = 0; i < 1024; ++i)
        out[i] = src[i];
    ml_io_unmap(page, 4096);
    return true;
}

bool gpuCopyPage(NativeAdrenoRing *ring, const NativeAdrenoRingClock *clock, uint64_t src, uint64_t dst,
                 uint32_t *copyFail)
{
    if (!ring || !clock) {
        *copyFail = 1;
        return false;
    }
    uint32_t words[8] = {};
    if (AdrenoPM4Type7(0x75, 5, &words[0]) != AdrenoPM4Success) {
        *copyFail = 2;
        return false;
    }
    words[1] = 1024;
    words[2] = uint32_t(src);
    words[3] = uint32_t(src >> 32);
    words[4] = uint32_t(dst);
    words[5] = uint32_t(dst >> 32);
    if (AdrenoPM4Type7(0x12, 0, &words[6]) != AdrenoPM4Success) {
        *copyFail = 3;
        return false;
    }
    uint32_t fence = 0, seen = 0;
    const IOReturn submitted = ring->submit(words, 7, &fence);
    if (submitted) {
        *copyFail = 0x100 | (uint32_t(submitted) & 0xff);
        return false;
    }
    if (ring->wait(fence, clock, 200000, &seen) != NativeAdrenoRingFenceComplete) {
        *copyFail = 4;
        return false;
    }
    return true;
}

void runCoherenceProbe(NativeAdrenoVm *vm, NativeAdrenoRing *ring, const NativeAdrenoRingClock *clock, uint32_t outputBits)
{
    unsigned wanted = 1, owned = 0;
    PE_parse_boot_argn("gpu-coherent", &wanted, sizeof wanted);
    PE_parse_boot_argn("gpu-owned-coherent", &owned, sizeof owned);
    native_adreno_owned_coherent = owned ? 1u : 0u;
    native_adreno_io_coherent = 0;
    if (!wanted || !vm || !ring || !clock) {
        printf("GPU61 coherence skip owned=%u wanted=%u vm=%u ring=%u clock=%u\n",
               owned, wanted, vm != nullptr, ring != nullptr, clock != nullptr);
        return;
    }
    constexpr uint64_t kIova = 0x18000000;
    constexpr size_t kBytes = 4 * 4096;
    uint8_t *buf = static_cast<uint8_t *>(IOMallocAligned(kBytes, 4096));
    NativeAdrenoMemory mem;
    uint64_t handle = 0;
    IOReturn status = buf ? mem.importTask(kernel_task, uint64_t(uintptr_t(buf)), kBytes, outputBits, kBytes) : kIOReturnNoMemory;
    uint32_t stage = 0;
    if (!status) {
        stage = 1;
        status = vm->map(&mem, 0, kIova, 3, 1, 3, &handle);
    }
    uint64_t phys[4] = {};
    if (!status) {
        for (size_t j = 0; j < mem.spanCount(); ++j) {
            const NativeAdrenoPhysicalSpan &span = mem.spans()[j];
            for (size_t at = 0; at < span.bytes; at += 4096) {
                const size_t index = size_t((span.offset + at) >> 12);
                if (index < 4)
                    phys[index] = span.physical + at;
            }
        }
        if (!phys[0] || !phys[1] || !phys[2] || !phys[3]) {
            status = kIOReturnUnsupported;
            stage = 2;
        }
    }
    uint32_t attempts = 0, dirtyLines = 0, readNew = 0, readOld = 0, writeCached = 0, writeDram = 0, copyFail = 0;
    bool dirty = false, pass = false;
    static uint32_t words[1024];
    if (!status) {
        volatile uint32_t *S = reinterpret_cast<volatile uint32_t *>(buf), *D = S + 1024, *R = S + 2048, *T = S + 3072;
        for (unsigned attempt = 0; attempt < 8 && !dirty; ++attempt) {
            attempts = attempt + 1;
            for (unsigned i = 0; i < 1024; ++i) {
                S[i] = 0x11110000u | i;
                D[i] = 0;
                R[i] = 0x33330000u | i;
                T[i] = 0x44440000u | i;
            }
            status = NativeAdrenoMaintainOwnedPages(buf, kBytes, NativeAdrenoCleanInvalidate);
            for (unsigned i = 0; i < 1024; ++i)
                S[i] = 0x22220000u | i;
            __asm__ volatile("dsb sy" ::: "memory");
            dirtyLines = 0;
            if (!status && dramPage(phys[0], words))
                for (unsigned i = 0; i < 1024; i += 16)
                    dirtyLines += words[i] == (0x11110000u | i);
            dirty = dirtyLines >= 48;
        }
        if (!status && dirty) {
            stage = 3;
            if (gpuCopyPage(ring, clock, kIova, kIova + 4096, &copyFail) && dramPage(phys[1], words)) {
                stage = 4;
                for (unsigned i = 0; i < 1024; ++i) {
                    readNew += words[i] == (0x22220000u | i);
                    readOld += words[i] == (0x11110000u | i);
                }
            } else if (!status) {
                status = kIOReturnIOError;
            }
        }
        if (!status && stage == 4) {
            status = NativeAdrenoMaintainOwnedPages(const_cast<uint32_t *>(T), 4096, NativeAdrenoClean);
            uint32_t touch = 0;
            for (unsigned i = 0; i < 1024; ++i)
                touch += T[i];
            __asm__ volatile("dsb sy" ::: "memory");
            (void)touch;
            if (!status && gpuCopyPage(ring, clock, kIova + 8192, kIova + 12288, &copyFail)) {
                stage = 5;
                for (unsigned i = 0; i < 1024; ++i)
                    writeCached += T[i] == (0x33330000u | i);
                if (dramPage(phys[3], words))
                    for (unsigned i = 0; i < 1024; ++i)
                        writeDram += words[i] == (0x33330000u | i);
            } else if (!status) {
                status = kIOReturnIOError;
            }
        }
        pass = !status && dirty && readNew == 1024 && readOld == 0 && writeCached == 1024 && writeDram == 1024;
    }
    if (handle)
        (void)vm->unmap(handle);
    if (buf)
        (void)NativeAdrenoMaintainOwnedPages(buf, kBytes, NativeAdrenoCleanInvalidate);
    if (mem.backed() || mem.quarantined())
        (void)mem.release();
    if (buf)
        IOFreeAligned(buf, kBytes);
    native_adreno_io_coherent = pass ? 1u : 0u;
    printf("GPU61 coherence owned=%u want=%u io=%u pass=%u stage=%u status=%x copyfail=%u att=%u dirty=%u rnew=%u rold=%u wc=%u wd=%u\n",
           owned, wanted, native_adreno_io_coherent, pass ? 1u : 0u, stage, uint32_t(status), copyFail, attempts,
           dirtyLines, readNew, readOld, writeCached, writeDram);
}

IOReturn clientCall(IOUserClient *client, uint32_t method, const void *input, void *output)
{
    IOExternalMethodArguments args{};
    args.version = kIOExternalMethodArgumentsCurrentVersion;
    args.selector = method;
    args.structureInput = input;
    args.structureInputSize = uint32_t(NativeAdrenoUserClient::inputSize(method));
    args.structureOutput = output;
    args.structureOutputSize = uint32_t(NativeAdrenoUserClient::outputSize(method));
    return client->externalMethod(method, &args, nullptr, nullptr, nullptr);
}

struct ClientBuffer {
    NativeAdrenoAbiBoAllocReply buffer{};
    IOMemoryDescriptor *descriptor = nullptr;
    IOMemoryMap *map = nullptr;

    ~ClientBuffer()
    {
        if (map)
            map->release();
        if (descriptor)
            descriptor->release();
    }

    IOReturn open(IOUserClient *client, uint64_t iova, uint32_t permissions)
    {
        const NativeAdrenoAbiBoAlloc allocate{4096, 12, 0};
        IOReturn status = clientCall(client, NativeAdrenoMethodBoAlloc, &allocate, &buffer);
        if (status)
            return status;
        const NativeAdrenoAbiBoMap mapRequest{buffer.handle, iova, permissions, 0, 2, 0};
        NativeAdrenoAbiBoMapReply mapped{};
        status = clientCall(client, NativeAdrenoMethodBoMap, &mapRequest, &mapped);
        if (status)
            return status;
        const NativeAdrenoAbiBoCpuMap cpuMap{buffer.handle};
        NativeAdrenoAbiBoCpuMapReply cpuView{};
        status = clientCall(client, NativeAdrenoMethodBoCpuMap, &cpuMap, &cpuView);
        if (status)
            return status;
        IOOptionBits options = 0;
        status = client->clientMemoryForType(cpuView.token, &options, &descriptor);
        if (status)
            return status;
        if (descriptor)
            map = descriptor->createMappingInTask(kernel_task, 0, options);
        return map ? kIOReturnSuccess : kIOReturnNoMemory;
    }
};

IOReturn submitOnce(IOUserClient *client, const char *&phase, uint64_t &fence, uint32_t &marker)
{
    constexpr uint64_t ibIova = 0x20004000, targetIova = 0x20005000;
    ClientBuffer ib, target;
    phase = "ib map";
    IOReturn status = ib.open(client, ibIova, 1);
    if (status)
        return status;
    phase = "target map";
    status = target.open(client, targetIova, 3);
    if (status)
        return status;

    auto *commands = reinterpret_cast<volatile uint32_t *>(ib.map->getVirtualAddress());
    auto *scratch = reinterpret_cast<volatile uint32_t *>(target.map->getVirtualAddress());
    uint32_t header = 0;
    if (AdrenoPM4Type7(0x3d, 3, &header) != AdrenoPM4Success)
        return kIOReturnInternalError;
    *scratch = 0;
    commands[0] = header;
    commands[1] = uint32_t(targetIova);
    commands[2] = uint32_t(targetIova >> 32);
    commands[3] = kMarker;
    asm volatile("dsb sy" ::: "memory");

    phase = "submit";
    NativeAdrenoAbiSubmit request{};
    request.buffer_count = 1;
    request.buffers[0] = {ib.buffer.handle, ibIova, 4 * sizeof(uint32_t)};
    NativeAdrenoAbiSubmitReply submitted{};
    status = clientCall(client, NativeAdrenoMethodSubmit, &request, &submitted);
    if (status)
        return status;
    phase = "fence";
    fence = submitted.fence;
    const NativeAdrenoAbiWaitFence wait{fence, 2000000000ull};
    status = clientCall(client, NativeAdrenoMethodWaitFence, &wait, nullptr);
    asm volatile("dsb sy" ::: "memory");
    marker = *scratch;
    if (status)
        return status;
    phase = "readback";
    return marker == kMarker ? kIOReturnSuccess : kIOReturnIOError;
}
}

extern "C" void sm8250_alioth_publish(unsigned mode, NativeAdrenoRing *ring, const NativeAdrenoRingClock *clock,
    const NativeAdrenoTimeIo *timerIo, uint32_t outputBits)
{
    NativeAdrenoVm *vm = NativeAdrenoGpuContextVm();
    gSubmit = new NativeAdrenoSubmit;
    gTimer = new NativeAdrenoTimer;
    if (!vm || !gSubmit || !gTimer) {
        printf("GPU58 mode11 result service allocation failed\n");
        return;
    }
    const IOReturn submitted = gSubmit->attach(vm, ring);
    const IOReturn timed = gTimer->attach(timerIo, NativeAdrenoTimeCp);
    if (mode >= 12)
        runCoherenceProbe(vm, ring, clock, outputBits);
    const IOReturn published = submitted ? submitted :
        native_adreno_publish(vm, gSubmit, ring, clock, timed ? nullptr : gTimer, &kDeviceInfo, 31, outputBits);
    if (published) {
        printf("GPU58 mode11 result publish=%x submit=%x timer=%x\n", published, submitted, timed);
        return;
    }
    if (mode == 12) {
        sm8250_alioth_metal_backend_ready();
        return;
    }
    IOUserClient *client = nullptr;
    IOService *service = native_adreno_published_service();
    const IOReturn opened = service ? service->newUserClient(kernel_task, nullptr, 0x4147, nullptr, &client) : kIOReturnNotReady;
    if (opened || !client) {
        printf("GPU58 mode11 result publish=0 open=%x client=%u\n", opened, client != nullptr);
        return;
    }
    const char *phase = "open";
    uint64_t fence = 0;
    uint32_t marker = 0;
    const IOReturn tested = submitOnce(client, phase, fence, marker);
    const IOReturn closed = client->clientClose();
    client->release();
    printf("GPU58 mode11 result status=%x publish=0 timer=%x phase=%s fence=%llu marker=%08x close=%x\n",
           tested ? tested : closed, timed, phase, static_cast<unsigned long long>(fence), marker, closed);
}
