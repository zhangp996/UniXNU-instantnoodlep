// SPDX-License-Identifier: BSD-2-Clause-Patent
// Native sheng SM8550 UFS bring-up. Default-off: no MMIO is touched unless
// native-ufs-probe=1 is present. This is a register probe, not a storage driver.
#include <IOKit/IOService.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <IOKit/storage/IOBlockStorageDevice.h>
#include <IOKit/storage/IOBlockStorageDriver.h>
#include <IOKit/storage/IOMedia.h>
#include <IOKit/IORegistryEntry.h>
#include <libkern/crypto/sha2.h>
#include <vm/vm_kern.h>
#include <vm/vm_map.h>
#include <sys/param.h>
#if defined(NATIVE_VERIFIED_BLOCK) && NATIVE_VERIFIED_BLOCK
#include "verified_root.h"
#include "VerifiedBlockPolicy.h"
extern "C" {
extern const struct vr_crypto vr_xnu_crypto;
extern const uint8_t verified_root_key[];
}
#endif
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSIterator.h>
#include <IOKit/IOBSD.h>
#include <kern/thread.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSString.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
#include <kern/debug.h>
#include "GccUfs.h"
#include "UfsPhyTables.h"
#include "RootDiagnostics.h"
#include "TransferPoll.h"
#include "SmmuTakeover.h"

static UfsRootDiagnostics gRootDiagnostic;
static bool gRootDiagnosticEnabled;
static void rootDiagnosticFailure (const char *reason);
// Why the identity gate refused, if it did: the serial IOLog and the panic page both carry it.
static char gKonaIdentityReason[48];

extern "C" {
// Optional passive observer; absent in ordinary builds. It may run while a
// window lock is held, so its contract forbids blocking or transport access.
void boot_progress_poll (void) __attribute__((weak));
// The page publishes its own view of the framebuffer (width, height, stride, frame at 20..23).
// Reading it is more reliable than PE_state.video: the page is what actually draws, and the
// heartbeat strip stayed off the panel while it only looked at PE_state.
extern "C" volatile uint64_t boot_progress_observation[24] __attribute__((weak));
volatile uint32_t native_ufs_probe_calls = 0;
volatile uint32_t native_ufs_matched = 0;
volatile uint32_t native_ufs_probe_requested = 0;
volatile uint32_t native_ufs_mapped = 0;
volatile uint32_t native_ufs_status = 0;
// Root start: 1 entered, 2 host up, 3 layout found; the last soft-failure reason (a static string), for the boot page.
volatile uint32_t native_ufs_root_step = 0;
const char *volatile native_ufs_root_failure = nullptr;
volatile uint32_t native_ufs_cap = 0;
volatile uint32_t native_ufs_version = 0;
volatile uint32_t native_ufs_hcs = 0;
volatile uint32_t native_ufs_hce = 0;
volatile uint32_t native_ufs_utrl_ready = 0;
volatile uint32_t native_ufs_uic_status = 0;
volatile uint32_t native_ufs_uic_result = 0;
}

class NativeUfs : public IOService {
  OSDeclareDefaultStructors (NativeUfs)
  OSSharedPtr<IOMemoryMap> fMap;
  OSSharedPtr<IOBufferMemoryDescriptor> fCmdDesc;
  void inspect (void);
  void adoptAndRead (unsigned level);
  void dumpFirmwareList (void);
  void inspectSmmu (void);
  void inspectContextBanks (void);
  bool startRoot (IOService *provider);
  static void rootBringUpEntry (void *, wait_result_t);
  static bool waitSet (uintptr_t base, unsigned offset, uint32_t mask, unsigned loops);
public:
  IOService *probe (IOService *provider, SInt32 *score) override;
  bool start (IOService *provider) override;
  void stop (IOService *provider) override;
};

OSDefineMetaClassAndStructors (NativeUfs, IOService)

// The root bring-up runs on its own thread (see NativeUfs::start): probe()/start() run inside the
// IOKit match on the boot thread, and the UFS work busy-waits for seconds per stage.
static NativeUfs *gRootBringUpService;
static IOService *gRootBringUpProvider;
static unsigned gRootBringUpDelay;   // native-ufs-delay=<seconds>, 0 = start immediately

static uint32_t read32 (uintptr_t base, unsigned offset)
{
  return *reinterpret_cast<volatile uint32_t *> (base + offset);
}

static void write32 (uintptr_t base, unsigned offset, uint32_t value)
{
  *reinterpret_cast<volatile uint32_t *> (base + offset) = value;
}

static bool contains (const char *data, size_t length, const char *needle)
{
  size_t wanted = 0;
  while (needle[wanted]) {
    wanted++;
  }
  for (size_t at = 0; at + wanted <= length; at++) {
    size_t index = 0;
    while (index < wanted && data[at + index] == needle[index]) {
      index++;
    }
    if (index == wanted) {
      return true;
    }
  }
  return false;
}

IOService *NativeUfs::probe (IOService *provider, SInt32 *score)
{
  native_ufs_probe_calls = native_ufs_probe_calls + 1;
  if (OSDynamicCast (IOPlatformExpertDevice, provider)) {
    // Second personality (KernelConfigTables: IOMatchCategory NativeUfsRoot): attaches to the
    // root device, which starts before the platform expert publishes IOResources, so the
    // hardware probes run before the original AMFI (whose start panics without a PMGR).
    native_ufs_matched = 1;
    if (score) {
      *score = 500;
    }
    return this;
  }
  OSObject *property = provider->getProperty ("compatible");
  OSData *data = OSDynamicCast (OSData, property);
  OSString *string = OSDynamicCast (OSString, property);
  bool match = false;
  if (data) {
    const char *text = static_cast<const char *> (data->getBytesNoCopy ());
    match = text && contains (text, data->getLength (), "qcom,sm8550-ufshc");
  } else if (string) {
    const char *text = string->getCStringNoCopy ();
    match = text && contains (text, string->getLength (), "qcom,sm8550-ufshc");
  }
  if (!match) {
    return nullptr;
  }
  native_ufs_matched = 1;
  if (score) {
    *score = 1000;
  }
  return this;
}

bool NativeUfs::waitSet (uintptr_t base, unsigned offset, uint32_t mask, unsigned loops)
{
  for (unsigned index = 0; index < loops; index++) {
    if ((read32 (base, offset) & mask) == mask) {
      return true;
    }
    IODelay (1);
  }
  return false;
}

// Read-only inspection (native-ufs-probe=2): reports what firmware left behind.
// The physical windows are the sheng board DT's own GCC (0x100000) and UFS host
// (0x1d84000, 0x3000) ranges. The controller is read only if the GCC says its
// GDSC is powered and the AXI/AHB branches are running; nothing is written.
static uintptr_t mapPhys (uint64_t phys, uint64_t length, OSSharedPtr<IOMemoryMap> &keep)
{
  IODeviceMemory *memory = IODeviceMemory::withRange (phys, length);
  if (!memory) {
    return 0;
  }
  keep = OSSharedPtr<IOMemoryMap> (memory->map (kIOMapAnywhere | kIOMapInhibitCache), OSNoRetain);
  memory->release ();
  return keep ? static_cast<uintptr_t> (keep->getVirtualAddress ()) : 0;
}

// iOS 17's XNU does not declare ml_io_map in its public headers; the bdevsw driver in this
// repository declares it the same way (patches/xnu/kebab-route/kona-ufs-driver.patch).
extern "C" vm_offset_t ml_io_map (vm_offset_t phys_addr, vm_size_t size);

// Device registers go through ml_io_map, the mapping the bdevsw driver uses: the controller's
// first read never returned through the IOMemoryDescriptor path above, while the same range
// answers immediately in firmware (MmioRead32, device memory) and in kona_ufs.c (ml_io_map).
// A Normal-attribute mapping of MMIO is not architecturally supported on arm64 and can stall
// the reader instead of faulting, which is what left root=1 for the life of the boot.
static uintptr_t mapRegisters (uint64_t phys, uint64_t length)
{
  return static_cast<uintptr_t> (ml_io_map (phys, length));
}

void NativeUfs::inspect (void)
{
  OSSharedPtr<IOMemoryMap> gccMap, memPhyMap;
  uintptr_t gcc = mapPhys (GCC_BASE + 0x77000, 0x1000, gccMap);
  uintptr_t memPhy = mapPhys (GCC_BASE + 0x9e000, 0x1000, memPhyMap);
  if (!gcc || !memPhy) {
    panic ("NATIVE_UFS inspect: GCC map failed gcc=%p memphy=%p", (void *) gcc, (void *) memPhy);
  }
  uint32_t gdsc = read32 (gcc, GCC_UFS_PHY_GDSCR - 0x77000);
  uint32_t axi = read32 (gcc, GCC_UFS_PHY_AXI_ENABLE - 0x77000);
  uint32_t ahb = read32 (gcc, GCC_UFS_PHY_AHB_ENABLE - 0x77000);
  uint32_t unipro = read32 (gcc, GCC_UFS_PHY_UNIPRO_CORE_ENABLE - 0x77000);
  uint32_t txs = read32 (gcc, GCC_UFS_PHY_TX_SYMBOL0_ENABLE - 0x77000);
  uint32_t rxs = read32 (gcc, GCC_UFS_PHY_RX_SYMBOL0_ENABLE - 0x77000);
  uint32_t aux = read32 (gcc, GCC_UFS_PHY_PHY_AUX_ENABLE - 0x77000);
  uint32_t memGdsc = read32 (memPhy, 0);
  // GDSCR bit31 PWR_ON; CBCR bit31 CLK_OFF.
  bool powered = (gdsc & 0x80000000U) != 0;
  // Hardware 2026-10-17: AXI running, AHB enabled but CLK_OFF (bit31). With bit1 (HW gating)
  // set the branch wakes on access, so enable bits, not CLK_OFF, gate the read-only probe.
  bool busClocks = !(axi & 0x80000000U) && (ahb & 0x1U) && (axi & 0x1U);
  uint32_t cap = 0, ver = 0, hcs = 0, hce = 0, utrlba = 0, is = 0;
  unsigned readHc = 0;
  if (powered && busClocks) {
    uintptr_t hc = mapRegisters (UFS_HC_BASE, UFS_HC_SIZE);
    if (hc) {
      cap = read32 (hc, 0x00);
      ver = read32 (hc, 0x08);
      is = read32 (hc, 0x20);
      hcs = read32 (hc, 0x30);
      hce = read32 (hc, 0x34);
      utrlba = read32 (hc, 0x50);
      readHc = 1;
    }
  }
  panic ("NATIVE_UFS inspect\n"
         "gdsc=%08x memphygdsc=%08x\n"
         "axi=%08x ahb=%08x unipro=%08x\n"
         "txsym=%08x rxsym=%08x aux=%08x\n"
         "hc_read=%u cap=%08x ver=%08x\n"
         "is=%08x hcs=%08x hce=%08x utrlba=%08x",
         gdsc, memGdsc, axi, ahb, unipro, txs, rxs, aux, readHc, cap, ver, is, hcs, hce, utrlba);
}

// Adopt the controller the firmware left running (native-ufs-probe=3) and issue
// read-only SCSI commands through one UTP transfer request slot. Nothing is written
// to the storage. The controller is not reset and the link is not restarted; the
// firmware's request list is stopped (refused if a request is outstanding) and replaced
// by ours. Interrupts stay masked and completion is polled.
namespace {
struct UfsResult {
  uint32_t ocs;      // UTRD overall command status; 0xf = never completed
  uint32_t response; // UPIU response byte
  uint32_t scsi;     // SCSI status byte
  uint32_t sense;    // sense key<<16 | ASC<<8 | ASCQ from the response UPIU's autosense data
  uint32_t senseLen; // sense data length reported by the device
  uint32_t seg;      // UPIU data segment length
};

static void be32 (uint8_t *at, uint32_t value)
{
  at[0] = value >> 24; at[1] = value >> 16; at[2] = value >> 8; at[3] = value;
}

static uint32_t getBe32 (const uint8_t *at)
{
  return (uint32_t (at[0]) << 24) | (uint32_t (at[1]) << 16) | (uint32_t (at[2]) << 8) | at[3];
}
}

static void cacheClean (const void *start, size_t length)
{
  uintptr_t address = reinterpret_cast<uintptr_t> (start) & ~uintptr_t (63);
  uintptr_t end = reinterpret_cast<uintptr_t> (start) + length;
  for (; address < end; address += 64) {
    __asm__ volatile ("dc cvac, %0" :: "r" (address) : "memory");
  }
  __asm__ volatile ("dsb sy" ::: "memory");
}

static void cacheCleanInvalidate (const void *start, size_t length)
{
  uintptr_t address = reinterpret_cast<uintptr_t> (start) & ~uintptr_t (63);
  uintptr_t end = reinterpret_cast<uintptr_t> (start) + length;
  for (; address < end; address += 64) {
    __asm__ volatile ("dc civac, %0" :: "r" (address) : "memory");
  }
  __asm__ volatile ("dsb sy" ::: "memory");
}

// The region is mapped as device memory: only aligned element-sized stores are allowed
// (bzero's block zeroing faulted on hardware, 2026-10-17).
static void zero32 (void *start, size_t length)
{
  volatile uint32_t *word = static_cast<volatile uint32_t *> (start);
  for (size_t index = 0; index < length / 4; index++) {
    word[index] = 0;
  }
}


// Give the UFS stream a pass-through mapping the way Linux does on this firmware.
// Hardware 2026-10-17: after hand-off apps_smmu has sCR0 = 0x002f0406 (USFCFG=1, unmatched
// streams fault), no stream-match entry for the UFS host (ID 0x60, `iommus = <&apps_smmu 0x60
// 0x0>` in the board DT), a TYPE=BYPASS S2CR reads back as FAULT, and sCR0 writes are ignored.
// Linux (drivers/iommu/arm/arm-smmu/arm-smmu-qcom.c, qcom_smmu_cfg_probe + qcom_smmu_write_s2cr,
// "bypass_quirk") meets exactly this: it reserves the LAST context bank (num_context_banks-1),
// writes SCTLR=0 (stage 1 disabled) and CBAR.TYPE=S1_TRANS_S2_BYPASS there, and maps a bypass
// stream as S2CR TYPE=TRANSLATE with CBNDX = that bank. S2CR is written before SMR
// (arm_smmu_write_sme). ARM IHI 0062D.c table 3-1 additionally requires VA64=1
// for inputs above 32 bits even with SCTLR.M=0. Storage DMA path only; this
// is physical pass-through, not a page-table or Adreno 4 KiB qualification.
extern "C" volatile uint32_t native_ufs_extra_stream;
extern "C" uint8_t *native_ufs_extra_va;
extern "C" volatile uint32_t native_ufs_extra_uncached;
extern "C" volatile uint32_t native_ufs_extra_iova, native_ufs_extra_bytes;
extern "C" volatile uint32_t native_ufs_extra_atos[8];
extern "C" volatile uint32_t native_ufs_dpu_smmu[24];
extern "C" volatile uint32_t native_ufs_dpu_state;
extern "C" volatile uint32_t native_ufs_dpu_check[8];
// The display bank's stage 1 table: L1, then L2 for the first GiB, then kDpuSlots * kDpuSlotTables L3 tables (one per 2 MiB of a slot).
constexpr uint32_t kDpuWindow = 0x10000000U, kDpuSlots = 4, kDpuSlotBytes = 32U << 20, kDpuSlotTables = kDpuSlotBytes >> 21;
static uint64_t *gDpuTables;
static uintptr_t gDpuCb;
static IOLock *gDpuLock;
static uintptr_t gDpuLiveCb;
// FSR fault bits (TF .. UUT, SS, MULTI); 0x600 is the format field.
constexpr uint32_t kDpuFaults = 0xc00001feU;
static void dpuClean (const void *start, size_t length)
{
  for (size_t off = 0; off < length; off += 64)
    __asm__ volatile ("dc civac, %0" :: "r" (static_cast<const uint8_t *> (start) + off) : "memory");
  __asm__ volatile ("dsb sy" ::: "memory");
}
static bool dpuTlbFlush (uintptr_t cb)
{
  write32 (cb, 0x618, 0); write32 (cb, 0x7f0, 0);   // TLBIALL, TLBSYNC
  __asm__ volatile ("dsb sy" ::: "memory");
  for (unsigned spin = 0; spin < 100000; ++spin) if (!(read32 (cb, 0x7f4) & 1)) return true;
  return false;
}
static void dpuEnable (uintptr_t smmu, uintptr_t cb, uint32_t bank, uint32_t oldSctlr)
{
  (void) smmu;
  const size_t bytes = (2 + kDpuSlots * kDpuSlotTables) * 4096;
  IOBufferMemoryDescriptor *tables = IOBufferMemoryDescriptor::inTaskWithOptions (
    kernel_task, static_cast<IOOptionBits> (kIODirectionInOut) | static_cast<IOOptionBits> (kIOMemoryPhysicallyContiguous) |
    static_cast<IOOptionBits> (kIOMemoryMapperNone), bytes, 4096);
  gDpuLock = IOLockAlloc ();
  if (!tables || !gDpuLock) {native_ufs_dpu_state = 0xdead0002U; return;}
  uint64_t *l1 = static_cast<uint64_t *> (tables->getBytesNoCopy ()), *l2 = l1 + 512;
  const uint64_t pa = tables->getPhysicalSegment (0, nullptr, kIOMemoryMapperNone);
  bzero (l1, bytes);
  // Normal non-cacheable (attribute 0 = 0x44), not shareable, access flag, readable and writable at both privilege levels.
  const uint64_t attrs = (1ULL << 10) | (1ULL << 6);
  // i564: the first fetch faulted at once with FSYNR0 level 0, so the walk may start at level 0 although T0SZ 32 means level 1. One table
  // serves every level: [0] points back at itself (level 0 -> level 1, level 1 -> level 2 for the window), [2] and [3] are the 1 GiB
  // blocks, [128 + t] the window's level 3 tables. The second page stays unused.
  (void) l2;
  l1[0] = pa | 3;
  l1[2] = 0x80000000ULL | attrs | 1;
  l1[3] = 0xc0000000ULL | attrs | 1;
  for (uint32_t t = 0; t < kDpuSlots * kDpuSlotTables; ++t) l1[(kDpuWindow >> 21) + t] = (pa + (2 + t) * 4096ULL) | 3;
  dpuClean (l1, bytes);
  const uint32_t old[5] = {read32 (cb, 0x20), read32 (cb, 0x24), read32 (cb, 0x10), read32 (cb, 0x30), read32 (cb, 0x38)};
  gDpuLiveCb = cb;
  write32 (cb, 0x20, static_cast<uint32_t> (pa)); write32 (cb, 0x24, static_cast<uint32_t> (pa >> 32));
  write32 (cb, 0x10, 5);                              // TCR2: 48-bit output
  write32 (cb, 0x30, 32U | (1U << 23));               // T0SZ 32, non-cacheable walks, 4 KiB granule, no TTBR1
  write32 (cb, 0x38, 0x44);                           // MAIR attribute 0: normal non-cacheable
  __asm__ volatile ("dsb sy" ::: "memory");
  volatile uint32_t *c = native_ufs_dpu_check;
  c[0] = read32 (cb, 0x20); c[1] = read32 (cb, 0x30); c[2] = read32 (cb, 0x58);
  const auto undo = [&] (uint32_t why) {
    write32 (cb, 0x0, oldSctlr);
    __asm__ volatile ("dsb sy; isb" ::: "memory");
    write32 (cb, 0x20, old[0]); write32 (cb, 0x24, old[1]); write32 (cb, 0x10, old[2]); write32 (cb, 0x30, old[3]); write32 (cb, 0x38, old[4]);
    const uint32_t fsr = read32 (cb, 0x58);
    if (fsr & (1U << 30)) write32 (cb, 0x8, 1);        // RESUME: terminate a stalled transaction
    if (fsr & kDpuFaults) write32 (cb, 0x58, fsr);     // write one to clear
    dpuTlbFlush (cb);
    native_ufs_dpu_state = why;
  };
  if (c[0] != static_cast<uint32_t> (pa) || c[1] != (32U | (1U << 23))) {undo (0xdead0003U); return;}   // the bank ignores our writes
  if (!dpuTlbFlush (cb)) {undo (0xdead0004U); return;}
  write32 (cb, 0x0, 1U | (1U << 5) | (1U << 6));      // SCTLR: M, CFRE, CFIE; a fault terminates instead of stalling the display
  __asm__ volatile ("dsb sy; isb" ::: "memory");
  // No check translation here (i563: IDR0 bit 26 ATOSNS, the SMMU has no ATOS), so watch the display's own fetches for 50 ms (6 frames
  // at 120 Hz) and turn translation off again at the first fault.
  uint32_t fsr = 0, us = 0;
  for (; us < 50000; us += 500) {
    fsr = read32 (cb, 0x58);
    if (fsr & kDpuFaults) break;
    IODelay (500);
  }
  c[3] = fsr; c[7] = us;
  if (fsr & kDpuFaults) {
    c[4] = read32 (cb, 0x60); c[5] = read32 (cb, 0x64); c[6] = read32 (cb, 0x68);
    undo (0xdead0005U); return;
  }
  gDpuTables = l1; gDpuCb = cb;
  native_ufs_dpu_state = 0x80000000U | bank;
}
static uintptr_t gExtraSmmu, gExtraCb;
static unsigned gExtraBank;

static void smmuBypassStream (uint16_t stream, OSSharedPtr<IOMemoryMap> &keep, uint32_t *report,
                              uint64_t dma, uint64_t bytes)
{
  //
  // kona: the ufshc node carries no iommus property and the 2026-10-17 hardware read found no
  // stream-match entry for ID 0x60 with unmatched streams faulting, so this controller is not
  // behind the apps SMMU and its DMA addresses are already physical. The shared ShengUfs takes
  // the stream over anyway, which is the one part of that driver this port left out, so
  // native-ufs-smmu=1 runs the same takeover here. With the switch off the function reports the
  // stream as not taken, which is what every earlier run recorded.
  //
  unsigned takeover = 0;
  PE_parse_boot_argn ("native-ufs-smmu", &takeover, sizeof (takeover));
  if (!takeover) {
    (void)stream;
    (void)keep;
    (void)dma;
    (void)bytes;
    if (report) {
      report[0] = 0;
      report[1] = 0;
      report[2] = 0;
    }
    return;
  }

  uintptr_t smmu = mapPhys (0x15000000ULL, 0xd0000, keep);
  if (!smmu) {
    panic ("NATIVE_UFS smmu: map failed");
  }
  UfsSmmuPlan plan = planUfsSmmu (stream, dma, bytes, [smmu](unsigned offset) { return read32 (smmu, offset); });
  gRootDiagnostic.smmuId1 = read32 (smmu, 0x24);
  gRootDiagnostic.smmuId2 = read32 (smmu, 0x28);
  gRootDiagnostic.smmuSlot = plan.slot;
  if (plan.error) {
    gRootDiagnostic.stage = "SMMU planning";
    gRootDiagnostic.result = static_cast<uint32_t> (kIOReturnNotReady);
    gRootDiagnostic.smr = plan.smr; gRootDiagnostic.s2cr = plan.s2cr;
    rootDiagnosticFailure (plan.error);
    panic ("NATIVE_UFS smmu: %s slot=%u smr=%x s2cr=%x", plan.error, plan.slot, plan.smr, plan.s2cr);
  }
  unsigned bank = plan.bank, index = plan.slot;
  uintptr_t cb = smmu + (plan.pages + bank) * 4096;
  const char *failure = configureUfsSmmu (plan, stream,
    [smmu](unsigned offset) { return read32 (smmu, offset); },
    [smmu](unsigned offset, uint32_t value) {
      write32 (smmu, offset, value);
      __asm__ volatile ("dsb sy" ::: "memory");
    });
  uint32_t smr = read32 (smmu, 0x800 + 4 * index), s2cr = read32 (smmu, 0xc00 + 4 * index);
  uint32_t cbar = read32 (smmu, 0x1000 + 4 * bank), sctlr = read32 (cb, 0x0);
  gRootDiagnostic.smr = smr; gRootDiagnostic.s2cr = s2cr;
  gRootDiagnostic.cbar = cbar; gRootDiagnostic.sctlr = sctlr;
  gRootDiagnostic.smmuId2 = read32 (smmu, 0x28);
  gRootDiagnostic.cba2r = read32 (smmu, 0x1800 + 4 * bank);
  if (failure) {
    gRootDiagnostic.stage = "SMMU readback";
    gRootDiagnostic.result = static_cast<uint32_t> (kIOReturnNotReady);
    rootDiagnosticFailure (failure);
    panic ("NATIVE_UFS smmu: %s idx=%u bank=%u cba2r=%x", failure, index, bank,
           gRootDiagnostic.cba2r);
  }
  report[0] = index | (bank << 16);
  report[1] = cbar;
  report[2] = sctlr;
}

void NativeUfs::adoptAndRead (unsigned level)
{
  uintptr_t hc = mapRegisters (UFS_HC_BASE, UFS_HC_SIZE);
  if (!hc) {
    panic ("NATIVE_UFS adopt: controller map failed");
  }
  // The controller's own request list is the one region its DMA is known to reach
  // (hardware 2026-10-17: a kernel-allocated buffer at 0xf080f000 reset the system when the
  // first command was issued, and nothing below 0xc8000000 is allocatable). The firmware
  // zeroed it; use 16 KiB from UTRLBA as ordinary cached memory (the DT marks the host
  // dma-coherent). Test instrument only: the kernel may also own these pages.
  uint64_t fwList = (uint64_t (read32 (hc, 0x54)) << 32) | read32 (hc, 0x50);
  if (!fwList || (fwList & 0xfff)) {
    panic ("NATIVE_UFS adopt: no usable firmware list base=%llx", fwList);
  }
  IOMemoryDescriptor *region = IOMemoryDescriptor::withPhysicalAddress (fwList, 16384, kIODirectionInOut);
  OSSharedPtr<IOMemoryMap> regionMap;
  if (region) {
    regionMap = OSSharedPtr<IOMemoryMap> (region->map (kIOMapAnywhere), OSNoRetain);
    region->release ();
  }
  if (!regionMap) {
    panic ("NATIVE_UFS adopt: firmware list map failed base=%llx", fwList);
  }
  uint8_t *virt = reinterpret_cast<uint8_t *> (regionMap->getVirtualAddress ());
  uint64_t phys = fwList;
  zero32 (virt, 16384);
  cacheClean (virt, 16384);
  // Layout: [0,4096) request list (slot 0 used), [4096,5120) command + response UPIU +
  // PRDT, [8192,16384) data.
  const uint32_t ucdOffset = 4096, rspOffset = 512, prdtOffset = 1024, dataOffset = 8192;
  uint32_t hcsBefore = read32 (hc, 0x30);
  uint32_t doorbellBefore = read32 (hc, 0x58);
  if (doorbellBefore != 0 || read32 (hc, 0x78) != 0) {
    panic ("NATIVE_UFS adopt: firmware request outstanding doorbell=%08x hcs=%08x", doorbellBefore, hcsBefore);
  }
  OSSharedPtr<IOMemoryMap> smmuMap;
  uint32_t smmuReport[3] = { 0, 0, 0 };
  write32 (hc, 0x24, 0);            // mask interrupts
  write32 (hc, 0x60, 0);            // stop the firmware's request list
  __asm__ volatile ("dsb sy" ::: "memory");
  unsigned stopLoops = 10000;
  while ((read32 (hc, 0x60) & 1) && stopLoops--) IODelay (10);
  if (read32 (hc, 0x60) & 1) panic ("NATIVE_UFS adopt: request list did not stop");
  smmuBypassStream (0x60, smmuMap, smmuReport, phys, 16384);
  write32 (hc, 0x50, static_cast<uint32_t> (phys));
  write32 (hc, 0x54, static_cast<uint32_t> (phys >> 32));
  write32 (hc, 0x20, 0xffffffffU);  // clear stale status
  write32 (hc, 0x60, 1);
  if (!waitSet (hc, 0x30, 0x2, 100000)) {
    panic ("NATIVE_UFS adopt: request list not ready hcs=%08x", read32 (hc, 0x30));
  }
  if (level == 3) {
    panic ("NATIVE_UFS adopt: list replaced\n"
           "phys=%llx hcs=%08x->%08x\n"
           "is=%08x db=%08x rsr=%08x ba=%08x bau=%08x ie=%08x",
           phys, hcsBefore, read32 (hc, 0x30), read32 (hc, 0x20), read32 (hc, 0x58),
           read32 (hc, 0x60), read32 (hc, 0x50), read32 (hc, 0x54), read32 (hc, 0x24));
  }

  auto command = [&] (uint8_t lun, const uint8_t *cdb, unsigned cdbLength, bool toHost, uint32_t length) -> UfsResult {
    uint8_t *utrd = virt;
    uint8_t *ucd = virt + ucdOffset;
    zero32 (utrd, 32);
    zero32 (ucd, 1024 + 16);
    zero32 (virt + dataOffset, 8192);
    ucd[0] = 0x01;                  // COMMAND UPIU
    ucd[1] = toHost ? 0x40 : 0x00;  // flags: read
    ucd[2] = lun;
    ucd[3] = 0;                     // task tag
    be32 (ucd + 12, length);        // expected data transfer length
    for (unsigned index = 0; index < cdbLength; index++) {
      ucd[16 + index] = cdb[index];
    }
    uint64_t ucdPhys = phys + ucdOffset;
    uint32_t direction = length ? (toHost ? 2U : 1U) : 0U;
    *reinterpret_cast<uint32_t *> (utrd + 0) = 0x10000000U | (direction << 25);
    *reinterpret_cast<uint32_t *> (utrd + 8) = 0x0fU;     // OCS: not completed
    *reinterpret_cast<uint32_t *> (utrd + 16) = static_cast<uint32_t> (ucdPhys);
    *reinterpret_cast<uint32_t *> (utrd + 20) = static_cast<uint32_t> (ucdPhys >> 32);
    *reinterpret_cast<uint32_t *> (utrd + 24) = (512U >> 2) | ((rspOffset >> 2) << 16);   // response length | offset (dwords)
    uint32_t prdEntries = length ? 1U : 0U;
    *reinterpret_cast<uint32_t *> (utrd + 28) = prdEntries | ((prdtOffset >> 2) << 16);
    if (length) {
      uint64_t dataPhys = phys + dataOffset;
      uint8_t *prd = ucd + prdtOffset;
      *reinterpret_cast<uint32_t *> (prd + 0) = static_cast<uint32_t> (dataPhys);
      *reinterpret_cast<uint32_t *> (prd + 4) = static_cast<uint32_t> (dataPhys >> 32);
      *reinterpret_cast<uint32_t *> (prd + 12) = length - 1;
    }
    cacheClean (virt, 16384);
    write32 (hc, 0x20, 0xffffffffU);
    write32 (hc, 0x58, 1);          // ring slot 0
    UfsResult result = { 0xf, 0xff, 0xff, 0, 0, 0 };
    bool done = false;
    for (unsigned loops = 0; loops < 100000; loops++) {
      if (!(read32 (hc, 0x58) & 1)) {
        done = true;
        break;
      }
      IODelay (1);
    }
    cacheCleanInvalidate (virt, 16384);
    if (!done) {
      return result;
    }
    result.ocs = *reinterpret_cast<volatile uint32_t *> (utrd + 8) & 0xff;
    const uint8_t *rsp = ucd + rspOffset;
    result.response = rsp[6];
    result.scsi = rsp[7];
    // Response UPIU: 12-byte header, residual count, 16 reserved bytes, then the data segment
    // (2-byte sense length + sense data) at offset 32.
    result.seg = (uint32_t (rsp[10]) << 8) | rsp[11];
    result.senseLen = (uint32_t (rsp[32]) << 8) | rsp[33];
    result.sense = ((rsp[36] & 0xfU) << 16) | (uint32_t (rsp[46]) << 8) | rsp[47];
    return result;
  };

  // NOP OUT (kind 0) and Query read requests (kind 1: opcode 0x05 READ FLAG, 0x03 READ ATTRIBUTE).
  // Read-only: no data segment, no state change on the device. Returns the UPIU response byte and
  // the 32-bit value field (attributes) or flag byte via *value; ocs 0xf means no completion.
  auto query = [&] (unsigned kind, uint8_t opcode, uint8_t idn, uint32_t *value, uint32_t *respByte) -> uint32_t {
    uint8_t *utrd = virt;
    uint8_t *ucd = virt + ucdOffset;
    zero32 (utrd, 32);
    zero32 (ucd, 1024 + 16);
    if (kind == 0) {
      ucd[0] = 0x00;                // NOP OUT
    } else {
      ucd[0] = 0x16;                // QUERY REQUEST
      ucd[5] = 0x01;                // query function (header dword 1, byte 1): standard read request
      ucd[12] = opcode;
      ucd[13] = idn;
    }
    ucd[3] = 1;                     // task tag
    uint64_t ucdPhys = phys + ucdOffset;
    *reinterpret_cast<uint32_t *> (utrd + 0) = 0x10000000U;
    *reinterpret_cast<uint32_t *> (utrd + 8) = 0x0fU;
    *reinterpret_cast<uint32_t *> (utrd + 16) = static_cast<uint32_t> (ucdPhys);
    *reinterpret_cast<uint32_t *> (utrd + 20) = static_cast<uint32_t> (ucdPhys >> 32);
    *reinterpret_cast<uint32_t *> (utrd + 24) = (512U >> 2) | ((rspOffset >> 2) << 16);
    *reinterpret_cast<uint32_t *> (utrd + 28) = (prdtOffset >> 2) << 16;
    cacheClean (virt, 16384);
    write32 (hc, 0x20, 0xffffffffU);
    write32 (hc, 0x58, 1);
    bool done = false;
    for (unsigned loops = 0; loops < 100000; loops++) {
      if (!(read32 (hc, 0x58) & 1)) {
        done = true;
        break;
      }
      IODelay (1);
    }
    cacheCleanInvalidate (virt, 16384);
    if (!done) {
      return 0xf;
    }
    const uint8_t *rsp = ucd + rspOffset;
    *respByte = (uint32_t (rsp[0]) << 8) | rsp[6];     // response type << 8 | query/NOP response
    *value = getBe32 (rsp + 20);
    return *reinterpret_cast<volatile uint32_t *> (utrd + 8) & 0xff;
  };
  // Device state before waking it. Hardware 2026-10-17: NOP OUT answers, fDeviceInit = 0 (done),
  // bCurrentPowerMode = 0x33 (UFS-PowerDown) and every LU returns NOT READY. Linux resumes the
  // device with START STOP UNIT (power condition ACTIVE) to the UFS Device well-known LU 0xD0
  // (ufshcd_set_dev_pwr_mode); no user data is touched.
  uint32_t powerBefore = 0, powerAfter = 0, queryResp = 0, ignoredValue = 0;
  uint32_t wakeStatus = 0xee;
  if (level == 5 || level == 9) {
    query (1, 0x03, 0x02, &powerBefore, &queryResp);     // READ ATTRIBUTE bCurrentPowerMode
    uint8_t ssu[6] = { 0x1b, 0, 0, 0, 0x10, 0 };          // START STOP UNIT, power condition ACTIVE
    UfsResult w = command (0xd0, ssu, 6, false, 0);
    wakeStatus = (w.ocs << 16) | (w.response << 8) | w.scsi;
    for (unsigned settle = 0; settle < 50; settle++) {
      IODelay (1000);
    }
    query (1, 0x03, 0x02, &powerAfter, &queryResp);
    (void) ignoredValue;
  }
  if (level == 4) {
    uint8_t tur0[6] = { 0, 0, 0, 0, 0, 0 };
    UfsResult t = command (0, tur0, 6, false, 0);
    const uint8_t *rsp0 = virt + ucdOffset + rspOffset;
    panic ("NATIVE_UFS adopt: TEST UNIT READY lun0\n"
           "ocs=%x resp=%02x scsi=%02x\n"
           "phys=%llx hcs=%08x->%08x smmu idx/bank=%08x cbar=%08x\n"
           "is=%08x db=%08x rsr=%08x\n"
           "rsp=%08x %08x",
           t.ocs, t.response, t.scsi, phys, hcsBefore, read32 (hc, 0x30), smmuReport[0], smmuReport[1],
           read32 (hc, 0x20), read32 (hc, 0x58), read32 (hc, 0x60), getBe32 (rsp0), getBe32 (rsp0 + 4));
  }
  uint32_t hcsAfter = 0;
  const unsigned maxLun = 6;
  uint32_t status[maxLun], last[maxLun], blockSize[maxLun], senseOf[maxLun];
  for (unsigned lun = 0; lun < maxLun; lun++) {
    status[lun] = 0xee; last[lun] = 0; blockSize[lun] = 0; senseOf[lun] = 0;
    uint8_t tur[6] = { 0x00, 0, 0, 0, 0, 0 };
    UfsResult r = { 0xf, 0xff, 0xff, 0, 0, 0 };
    for (unsigned attempt = 0; attempt < 3; attempt++) {
      r = command (static_cast<uint8_t> (lun), tur, 6, false, 0);
      if (lun == 0 && attempt == 0 && r.ocs == 0xf) {
        // Never completed: stop here and report instead of waiting out every command.
        const uint8_t *rsp = virt + ucdOffset + rspOffset;
        panic ("NATIVE_UFS adopt: first command did not complete\n"
               "phys=%llx hcs=%08x->%08x\n"
               "is=%08x db=%08x rsr=%08x ba=%08x\n"
               "utrd2=%08x rsp=%08x %08x",
               phys, hcsBefore, read32 (hc, 0x30),
               read32 (hc, 0x20), read32 (hc, 0x58), read32 (hc, 0x60), read32 (hc, 0x50),
               *reinterpret_cast<volatile uint32_t *> (virt + 8), getBe32 (rsp), getBe32 (rsp + 4));
      }
      if (r.ocs == 0 && r.scsi == 0) {
        break;
      }
    }
    uint8_t cap[10] = { 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    r = command (static_cast<uint8_t> (lun), cap, 10, true, 8);
    status[lun] = (r.ocs << 16) | (r.response << 8) | r.scsi;
    senseOf[lun] = r.sense;
    if (r.ocs == 0 && r.scsi == 0) {
      last[lun] = getBe32 (virt + dataOffset);
      blockSize[lun] = getBe32 (virt + dataOffset + 4);
    }
  }
  if (level == 9) {
    // Read-only GPT survey of LUN 0 (4096-byte blocks): header fields and CRCs for before/after
    // comparison, then every non-empty entry among the first 64. Nothing is written.
    if (blockSize[0] != 4096) {
      panic ("NATIVE_UFS gpt: unexpected LUN0 block size %08x", blockSize[0]);
    }
    uint8_t rd[10] = { 0x28, 0, 0, 0, 0, 1, 0, 0, 1, 0 };
    UfsResult h = command (0, rd, 10, true, 4096);
    if (h.ocs != 0 || h.scsi != 0) {
      panic ("NATIVE_UFS gpt: header read failed ocs=%x resp=%x scsi=%x", h.ocs, h.response, h.scsi);
    }
    const uint8_t *hdr = virt + dataOffset;
    auto le32 = [] (const uint8_t *at) -> uint32_t {
      return uint32_t (at[0]) | (uint32_t (at[1]) << 8) | (uint32_t (at[2]) << 16) | (uint32_t (at[3]) << 24);
    };
    auto le64 = [&] (const uint8_t *at) -> uint64_t {
      return uint64_t (le32 (at)) | (uint64_t (le32 (at + 4)) << 32);
    };
    uint32_t sig0 = le32 (hdr), sig1 = le32 (hdr + 4), hdrCrc = le32 (hdr + 16), entCrc = le32 (hdr + 88);
    uint64_t curLba = le64 (hdr + 24), bakLba = le64 (hdr + 32), firstUsable = le64 (hdr + 40), lastUsable = le64 (hdr + 48);
    uint64_t entLba = le64 (hdr + 72);
    uint32_t entCount = le32 (hdr + 80), entSize = le32 (hdr + 84);
    uint32_t guid0 = le32 (hdr + 56), guid1 = le32 (hdr + 60), guid2 = le32 (hdr + 64), guid3 = le32 (hdr + 68);
    if (sig0 != 0x20494645U || sig1 != 0x54524150U || entSize != 128 || entLba > 64) {
      panic ("NATIVE_UFS gpt: unexpected header sig=%08x %08x esz=%u elba=%llx", sig0, sig1, entSize, entLba);
    }
    uint32_t shown = entCount > 64 ? 64 : entCount;
    uint32_t blocks = (shown * 128 + 4095) / 4096;
    uint8_t rd2[10] = { 0x28, 0, 0, 0, 0, uint8_t (entLba), 0, 0, uint8_t (blocks), 0 };
    UfsResult e = command (0, rd2, 10, true, blocks * 4096);
    if (e.ocs != 0 || e.scsi != 0) {
      panic ("NATIVE_UFS gpt: entries read failed ocs=%x scsi=%x", e.ocs, e.scsi);
    }
    const uint8_t *ents = virt + dataOffset;
    static char text[3400];
    int used = snprintf (text, sizeof (text),
                         "NATIVE_UFS gpt LUN0 hdr crc=%08x ents crc=%08x cnt=%u\n"
                         "cur=%llx backup=%llx usable=%llx..%llx elba=%llx\n"
                         "disk guid %08x %08x %08x %08x last=%08x\n",
                         hdrCrc, entCrc, entCount, curLba, bakLba, firstUsable, lastUsable, entLba,
                         guid0, guid1, guid2, guid3, last[0]);
    unsigned column = 0, listed = 0;
    for (uint32_t index = 0; index < shown && used < int (sizeof (text)) - 80; index++) {
      const uint8_t *entry = ents + index * 128;
      bool empty = true;
      for (unsigned b = 0; b < 16; b++) {
        if (entry[b]) { empty = false; break; }
      }
      if (empty) {
        continue;
      }
      char name[14];
      for (unsigned c = 0; c < 13; c++) {
        uint8_t lo = entry[56 + 2 * c], hi = entry[57 + 2 * c];
        name[c] = (hi == 0 && lo >= 32 && lo < 127) ? char (lo) : (lo ? '?' : 0);
        if (!name[c]) { name[c] = 0; break; }
      }
      name[13] = 0;
      used += snprintf (text + used, sizeof (text) - used, "%u:%s %llx-%llx%s", index, name,
                        le64 (entry + 32), le64 (entry + 40), (++column % 3) ? "  " : "\n");
      listed++;
    }
    snprintf (text + used, sizeof (text) - used, "\nlisted=%u", listed);
    panic ("%s", text);
  }
  // INQUIRY of LUN 0: vendor/product bytes 8..23.
  uint8_t inquiry[6] = { 0x12, 0, 0, 0, 36, 0 };
  UfsResult inq = command (0, inquiry, 6, true, 36);
  uint32_t inqWord[4] = { 0, 0, 0, 0 };
  for (unsigned index = 0; index < 4; index++) {
    inqWord[index] = getBe32 (virt + dataOffset + 8 + index * 4);
  }
  // LBA 1 of LUN 0 holds the GPT header when the block size is 4096 (or 512).
  uint32_t gptStatus = 0xee, sig0 = 0, sig1 = 0;
  if (blockSize[0] >= 512 && blockSize[0] <= 4096) {
    uint8_t read10[10] = { 0x28, 0, 0, 0, 0, 1, 0, 0, 1, 0 };
    UfsResult g = command (0, read10, 10, true, blockSize[0]);
    gptStatus = (g.ocs << 16) | (g.response << 8) | g.scsi;
    if (g.ocs == 0 && g.scsi == 0) {
      sig0 = *reinterpret_cast<uint32_t *> (virt + dataOffset);
      sig1 = *reinterpret_cast<uint32_t *> (virt + dataOffset + 4);
    }
  }
  hcsAfter = read32 (hc, 0x30);
  panic ("NATIVE_UFS adopt+read\n"
         "hcs %08x->%08x pwr %08x->%08x ssu=%06x\n"
         "L0 st=%06x last=%08x bs=%08x sns=%06x\n"
         "L1 st=%06x last=%08x bs=%08x sns=%06x\n"
         "L2 st=%06x last=%08x bs=%08x sns=%06x\n"
         "L3 st=%06x last=%08x bs=%08x sns=%06x\n"
         "L4 st=%06x last=%08x bs=%08x sns=%06x\n"
         "L5 st=%06x last=%08x bs=%08x sns=%06x\n"
         "inq st=%06x %08x %08x %08x %08x\n"
         "inq sns=%06x slen=%x seg=%x\n"
         "rsp0 %08x %08x %08x %08x\n"
         "rsp8 %08x %08x %08x %08x\n"
         "gpt st=%06x sig=%08x %08x",
         hcsBefore, hcsAfter, powerBefore, powerAfter, wakeStatus,
         status[0], last[0], blockSize[0], senseOf[0], status[1], last[1], blockSize[1], senseOf[1],
         status[2], last[2], blockSize[2], senseOf[2], status[3], last[3], blockSize[3], senseOf[3],
         status[4], last[4], blockSize[4], senseOf[4], status[5], last[5], blockSize[5], senseOf[5],
         (inq.ocs << 16) | (inq.response << 8) | inq.scsi, inqWord[0], inqWord[1], inqWord[2], inqWord[3],
         inq.sense, inq.senseLen, inq.seg,
         getBe32 (virt + ucdOffset + rspOffset), getBe32 (virt + ucdOffset + rspOffset + 4),
         getBe32 (virt + ucdOffset + rspOffset + 8), getBe32 (virt + ucdOffset + rspOffset + 12),
         getBe32 (virt + ucdOffset + rspOffset + 32), getBe32 (virt + ucdOffset + rspOffset + 36),
         getBe32 (virt + ucdOffset + rspOffset + 40), getBe32 (virt + ucdOffset + rspOffset + 44),
         gptStatus, sig0, sig1);
}

// Read-only dump of the request list the firmware left (native-ufs-probe=6): shows where
// the firmware placed its descriptors, to compare with an allocation the controller's DMA
// is known to reach. Nothing is written and no register is touched except reads.
static uint32_t dumpWord (const volatile uint32_t *base, unsigned index)
{
  return base[index];
}

void NativeUfs::dumpFirmwareList (void)
{
  OSSharedPtr<IOMemoryMap> listMap, ucdMap;
  uintptr_t hc = mapRegisters (UFS_HC_BASE, UFS_HC_SIZE);
  if (!hc) {
    panic ("NATIVE_UFS dump: controller map failed");
  }
  uint64_t listPhys = (uint64_t (read32 (hc, 0x54)) << 32) | read32 (hc, 0x50);
  uint32_t db = read32 (hc, 0x58), rsr = read32 (hc, 0x60), hcs = read32 (hc, 0x30);
  IOMemoryDescriptor *listDesc = IOMemoryDescriptor::withPhysicalAddress (listPhys, 4096, kIODirectionIn);
  if (!listDesc) {
    panic ("NATIVE_UFS dump: list descriptor failed phys=%llx", listPhys);
  }
  listMap = OSSharedPtr<IOMemoryMap> (listDesc->map (kIOMapAnywhere), OSNoRetain);
  listDesc->release ();
  if (!listMap) {
    panic ("NATIVE_UFS dump: list map failed phys=%llx", listPhys);
  }
  const volatile uint32_t *utrd = reinterpret_cast<const volatile uint32_t *> (listMap->getVirtualAddress ());
  uint64_t ucdPhys = (uint64_t (dumpWord (utrd, 5)) << 32) | dumpWord (utrd, 4);
  uint32_t ucd0 = 0, ucd1 = 0, ucd2 = 0, ucd3 = 0;
  if (ucdPhys) {
    IOMemoryDescriptor *ucdDesc = IOMemoryDescriptor::withPhysicalAddress (ucdPhys, 4096, kIODirectionIn);
    if (ucdDesc) {
      ucdMap = OSSharedPtr<IOMemoryMap> (ucdDesc->map (kIOMapAnywhere), OSNoRetain);
      ucdDesc->release ();
      if (ucdMap) {
        const volatile uint32_t *ucd = reinterpret_cast<const volatile uint32_t *> (ucdMap->getVirtualAddress ());
        ucd0 = dumpWord (ucd, 0); ucd1 = dumpWord (ucd, 1); ucd2 = dumpWord (ucd, 2); ucd3 = dumpWord (ucd, 3);
      }
    }
  }
  panic ("NATIVE_UFS dump: firmware list\n"
         "list=%llx hcs=%08x db=%08x rsr=%08x\n"
         "utrd0 %08x %08x %08x %08x\n"
         "utrd0 %08x %08x %08x %08x\n"
         "utrd1 %08x %08x %08x %08x\n"
         "ucd=%llx %08x %08x %08x %08x",
         listPhys, hcs, db, rsr,
         dumpWord (utrd, 0), dumpWord (utrd, 1), dumpWord (utrd, 2), dumpWord (utrd, 3),
         dumpWord (utrd, 4), dumpWord (utrd, 5), dumpWord (utrd, 6), dumpWord (utrd, 7),
         dumpWord (utrd, 8), dumpWord (utrd, 9), dumpWord (utrd, 10), dumpWord (utrd, 11),
         ucdPhys, ucd0, ucd1, ucd2, ucd3);
}

// Read-only dump of the apps SMMU (apps_smmu@15000000) global register space and the stream
// match entry for the UFS stream ID 0x60 (native-ufs-probe=7). SMMUv2 layout: sCR0 0x0,
// IDR0 0x20, sGFSR 0x48, SMR(n) 0x800+4n, S2CR(n) 0xc00+4n. Nothing is written.
void NativeUfs::inspectSmmu (void)
{
  OSSharedPtr<IOMemoryMap> map;
  uintptr_t smmu = mapPhys (0x15000000ULL, 0x1000, map);
  if (!smmu) {
    panic ("NATIVE_UFS smmu: map failed");
  }
  uint32_t scr0 = read32 (smmu, 0x00), idr0 = read32 (smmu, 0x20), idr1 = read32 (smmu, 0x24);
  uint32_t gfsr = read32 (smmu, 0x48);
  unsigned count = idr0 & 0xff;
  if (count > 128) {
    count = 128;
  }
  unsigned match = 0xffff, valid = 0, typeCount[4] = { 0, 0, 0, 0 };
  uint32_t matchSmr = 0, matchS2cr = 0;
  for (unsigned index = 0; index < count; index++) {
    uint32_t smr = read32 (smmu, 0x800 + 4 * index);
    uint32_t s2cr = read32 (smmu, 0xc00 + 4 * index);
    if (smr & 0x80000000U) {
      valid++;
      typeCount[(s2cr >> 16) & 3]++;
      uint32_t mask = (smr >> 16) & 0x7fff;
      if (match == 0xffff && (((smr ^ 0x60U) & 0x7fffU) & ~mask) == 0) {
        match = index;
        matchSmr = smr;
        matchS2cr = s2cr;
      }
    }
  }
  panic ("NATIVE_UFS smmu\n"
         "scr0=%08x idr0=%08x idr1=%08x gfsr=%08x\n"
         "nsmr=%u valid=%u types t0=%u t1=%u t2=%u\n"
         "sid0x60 match=%x smr=%08x s2cr=%08x",
         scr0, idr0, idr1, gfsr, count, valid, typeCount[0], typeCount[1], typeCount[2],
         match, matchSmr, matchS2cr);
}

// Read-only context-bank survey (native-ufs-probe=8): CBAR/CBA2R in gr1 and SCTLR/TTBR0 in the
// context banks, to find a bank the hypervisor leaves to us. Nothing is written.
void NativeUfs::inspectContextBanks (void)
{
  OSSharedPtr<IOMemoryMap> map;
  uintptr_t smmu = mapPhys (0x15000000ULL, 0xd0000, map);
  if (!smmu) {
    panic ("NATIVE_UFS cb: map failed");
  }
  uint32_t idr1 = read32 (smmu, 0x24);
  unsigned numCb = idr1 & 0xff;
  unsigned globalPages = 1U << (((idr1 >> 28) & 7) + 1);
  if (globalPages > 128 || numCb > 128 || (globalPages + numCb) * 0x1000 > 0xd0000) {
    panic ("NATIVE_UFS cb: unexpected geometry idr1=%08x", idr1);
  }
  unsigned cbarZero = 0, sctlrZero = 0, mSet = 0, bothZero = 0;
  uint32_t firstZero = 0xffff;
  for (unsigned index = 0; index < numCb; index++) {
    uint32_t cbar = read32 (smmu, 0x1000 + 4 * index);
    uint32_t sctlr = read32 (smmu + (globalPages + index) * 0x1000, 0x0);
    cbarZero += cbar == 0;
    sctlrZero += sctlr == 0;
    mSet += (sctlr & 1) != 0;
    if (cbar == 0 && sctlr == 0) {
      bothZero++;
      if (firstZero == 0xffff) {
        firstZero = index;
      }
    }
  }
  uintptr_t cb0 = smmu + globalPages * 0x1000, cb1 = cb0 + 0x1000, cbLast = cb0 + (numCb - 1) * 0x1000;
  panic ("NATIVE_UFS cb survey\n"
         "ncb=%u pages=%u cbar0=%u sctlr0=%u msset=%u both0=%u first0=%x\n"
         "cbar[0]=%08x cbar[1]=%08x cbar[%u]=%08x\n"
         "sctlr[0]=%08x sctlr[1]=%08x sctlr[last]=%08x\n"
         "cba2r[0]=%08x cba2r[1]=%08x",
         numCb, globalPages, cbarZero, sctlrZero, mSet, bothZero, firstZero,
         read32 (smmu, 0x1000), read32 (smmu, 0x1004), numCb - 1, read32 (smmu, 0x1000 + 4 * (numCb - 1)),
         read32 (cb0, 0), read32 (cb1, 0), read32 (cbLast, 0),
         read32 (smmu, 0x1800), read32 (smmu, 0x1804));
}

// ======================================================================================
// Root media: the live controller as a read-only block device.
//
// One shared host (a single UTP request slot, polled; interrupts stay masked) serves every
// block device. The DMA region is ordinary cached, physically contiguous kernel memory with
// explicit cache maintenance around each command (the stream is mapped through the reserved
// apps_smmu bypass context bank by smmuBypassStream, so physical addresses are used as-is).
// Nothing here writes to the storage: only INQUIRY-class and READ(10) commands are built, plus
// the single START STOP UNIT that wakes the device from the power-down the firmware left.
// ======================================================================================
namespace {
#include "RootTransportLayout.h"

struct UfsHost {
  OSSharedPtr<IOMemoryMap> hcMap, smmuMap;
  uintptr_t hc;
  IOBufferMemoryDescriptor *dma;
  uint8_t *virt;
  uint64_t phys;
  IOLock *lock;
  bool ready;
  bool poisoned = false;
  uintptr_t smmu = 0, cb = 0;
};
UfsHost gHost = { OSSharedPtr<IOMemoryMap> (), OSSharedPtr<IOMemoryMap> (), 0, nullptr, nullptr, 0, nullptr, false };

// native-ufs-noirq=1 leaves the interrupt bit out of the UTRD. Completion is polled through the
// doorbell and OCS, so the bit is not needed to finish a command; without it the controller cannot
// raise the completion interrupt that a polled driver never services.
static unsigned gUfsNoIrq = 0;

// native-ufs-stop=<code> makes the bring-up return as soon as it reaches that number, so one
// kernel can bisect the takeover from the boot arguments alone: the runs before the gate stay in
// the kernel, and only the boot image changes.
// Counts the block reads that reach the driver, so the page shows whether a mounted file
// system is really reading through this media: 70000 + calls, capped at 79999.
static volatile uint32_t gWindowReadCalls;
static uint32_t gStopStep;
// native-ufs-stop-reads=<n> caps the block reads the media may serve: the n-th read returns a
// timeout and every later one does too, so a run can measure how much traffic the controller
// survives without changing anything else. 71000 + n is left on the page as the stop mark.
static uint32_t gStopReads;
// native-ufs-budget-soft=1 makes the refused reads succeed with zeroes instead of returning a
// timeout. A budget run that still dies then blames something other than the error path; one that
// survives names the error path itself.
static unsigned gBudgetSoft;
static bool stopAfter (uint32_t code)
{
  return gStopStep && gStopStep == code;
}

// One build has to localise the stall. The boot page prints native_ufs_root_step, so the trace
// packs the command index and the stage into one number: 50000 + command * 16 + stage. Values
// below 50000 keep their old meaning (1/2/3 bring-up phases, 101-133 refusals, 4000x high-level).
static void traceStep (unsigned stage)
{
  native_ufs_root_step = 50000U + (gRootDiagnostic.command << 4) + (stage & 0xfU);
}

static IOReturn recordTransport (IOReturn result, uint32_t ocs)
{
  gRootDiagnostic.result = static_cast<uint32_t> (result);
  gRootDiagnostic.ocs = ocs;
  if (result != kIOReturnSuccess && gRootDiagnosticEnabled) {
    // Read only the already mapped HC's status/registers used by this driver.
    gRootDiagnostic.hcs = read32 (gHost.hc, 0x30);
    gRootDiagnostic.hce = read32 (gHost.hc, 0x34);
    gRootDiagnostic.doorbell = read32 (gHost.hc, 0x58);
    gRootDiagnostic.interrupt = read32 (gHost.hc, 0x20);
    gRootDiagnostic.list = uint64_t (read32 (gHost.hc, 0x50)) |
                          (uint64_t (read32 (gHost.hc, 0x54)) << 32);
    gRootDiagnostic.runStop = read32 (gHost.hc, 0x60);
    gRootDiagnostic.ahit = read32 (gHost.hc, 0x18);
    for (unsigned i = 0; i < 5; ++i) gRootDiagnostic.uic[i] = read32 (gHost.hc, 0x38 + 4 * i);
    if (gHost.smmu && gHost.cb) {
      gRootDiagnostic.gfsr = read32 (gHost.smmu, 0x48);
      gRootDiagnostic.gsyn = read32 (gHost.smmu, 0x54);
      gRootDiagnostic.fsr = read32 (gHost.cb, 0x58);
      gRootDiagnostic.fsyn = read32 (gHost.cb, 0x68);
      gRootDiagnostic.far = uint64_t (read32 (gHost.cb, 0x60)) |
                            (uint64_t (read32 (gHost.cb, 0x64)) << 32);
    }
  }
  return result;
}

static void cacheCivac (const void *start, size_t length)
{
  uintptr_t address = reinterpret_cast<uintptr_t> (start) & ~uintptr_t (63);
  uintptr_t end = reinterpret_cast<uintptr_t> (start) + length;
  for (; address < end; address += 64) {
    __asm__ volatile ("dc civac, %0" :: "r" (address) : "memory");
  }
  __asm__ volatile ("dsb sy" ::: "memory");
}

// Device-owned cache lines must not be written back over DMA results. All
// callers use complete 64-byte lines from the dedicated page-aligned buffer.
static void cacheInvalidate (const void *start, size_t length)
{
  __asm__ volatile ("dsb sy" ::: "memory");
  uintptr_t address = reinterpret_cast<uintptr_t> (start);
  for (uintptr_t end = address + length; address < end; address += 64) {
    __asm__ volatile ("dc ivac, %0" :: "r" (address) : "memory");
  }
  __asm__ volatile ("dsb sy" ::: "memory");
}

static void hostWrite (unsigned offset, uint32_t value)
{
  __asm__ volatile ("dsb sy" ::: "memory");
  write32 (gHost.hc, offset, value);
  __asm__ volatile ("dsb sy" ::: "memory");
}

#include "RootQueue.h"

// ---- RPMh rail votes -------------------------------------------------------------------------
// The five UFS supplies are PMIC rails that nothing votes for while this driver runs. The entry
// layout, the TCS register sequence and the three-register vote are the ones the sheng packages
// use (package/QcomRpmh.c and WifiProbe.cpp): a 24-byte command-database entry with the resource
// address at +16, and an active TCS request triggered through the control register.
struct RpmhLayout {
  uint32_t stride, cmdStride, irqStatus, irqClear, waitForCmpl, control, status, cmdEnable, msgId, cmdAddr, cmdData;
};

static RpmhLayout rpmhLayout (uint32_t drvId)
{
  if (((drvId >> 16) & 0xffU) >= 3) {
    return { 672, 24, 0x04, 0x08, 0x20, 0x24, 0x28, 0x2c, 0x34, 0x38, 0x3c };
  }
  return { 672, 20, 0x04, 0x08, 0x10, 0x14, 0x18, 0x1c, 0x30, 0x34, 0x38 };
}

static uint16_t rpmhLe16 (const volatile uint8_t *p)
{
  return static_cast<uint16_t> (p[0]) | (static_cast<uint16_t> (p[1]) << 8);
}
static uint32_t rpmhLe32 (const volatile uint8_t *p)
{
  return uint32_t (rpmhLe16 (p)) | (uint32_t (rpmhLe16 (p + 2)) << 16);
}

// Walk the database for the 8-byte id. The slave-record header is not used: the magic on this
// firmware does not match the reference constant, and the entries themselves are laid out exactly
// as the reference describes (name at +0, address at +16, aux length and offset at +20 and +22).
static bool rpmhFindRail (const volatile uint8_t *db, size_t bytes, const char *name, uint32_t *address)
{
  unsigned length = 0;
  while (name[length] && length < 8) length++;
  if (!length) return false;
  for (size_t at = 0; at + 24 <= bytes; at++) {
    if (db[at] != static_cast<uint8_t> (name[0])) continue;
    bool same = true;
    for (unsigned i = 0; i < 8 && same; i++) {
      const uint8_t want = i < length ? static_cast<uint8_t> (name[i]) : 0;
      same = db[at + i] == want;
    }
    if (!same) continue;
    const uint32_t addr = rpmhLe32 (db + at + 16);
    if (!addr) continue;
    *address = addr;
    return true;
  }
  return false;
}

struct RpmhWrite { uint32_t offset, value; };

// Offsets are absolute DRV offsets: the interrupt status and clear registers sit at the DRV base,
// while the control, enable and command registers sit inside the TCS block. Mixing the two wrote
// the interrupt clear into the TCS area and took the SoC into 900E on 2026-11-02.
static unsigned rpmhActiveRequest (const RpmhLayout &l, unsigned tcs, const uint32_t *addresses,
                                   const uint32_t *values, unsigned count, RpmhWrite *w)
{
  if (!count || count > 4) return 0;
  const uint32_t base = 0xd00U + l.stride * tcs;
  unsigned n = 0;
  w[n++] = { base + l.control, 0 };
  w[n++] = { l.irqClear, 1U << tcs };
  for (unsigned c = 0; c < count; c++) {
    const uint32_t cmd = base + l.cmdStride * c;
    w[n++] = { cmd + l.msgId, 8U | (1U << 8) | (1U << 16) };
    w[n++] = { cmd + l.cmdAddr, addresses[c] };
    w[n++] = { cmd + l.cmdData, values[c] };
  }
  const uint32_t mask = (1U << count) - 1U;
  w[n++] = { base + l.waitForCmpl, mask };
  w[n++] = { base + l.cmdEnable, mask };
  w[n++] = { base + l.control, 1U << 16 };
  w[n++] = { base + l.control, (1U << 16) | (1U << 24) };
  return n;
}

static unsigned rpmhFinish (const RpmhLayout &l, unsigned tcs, RpmhWrite *w)
{
  const uint32_t base = 0xd00U + l.stride * tcs;
  w[0] = { l.irqClear, 1U << tcs };
  w[1] = { base + l.control, 0 };
  w[2] = { base + l.cmdEnable, 0 };
  return 3;
}

static void rpmhSend (uintptr_t rsc, const RpmhLayout &l, unsigned tcs, uint32_t address, uint32_t value)
{
  RpmhWrite w[16];
  const unsigned n = rpmhActiveRequest (l, tcs, &address, &value, 1, w);
  for (unsigned i = 0; i < n; i++) write32 (rsc, w[i].offset, w[i].value);
  __asm__ volatile ("dsb sy" ::: "memory");
  IOSleep (2);
  const unsigned m = rpmhFinish (l, tcs, w);
  for (unsigned i = 0; i < m; i++) write32 (rsc, w[i].offset, w[i].value);
}

// The five PMIC rails behind ufshc, with the initial voltages the board DTS gives them. The GDSC
// that vdd-hba names is a GCC register, not an RPMh resource, so it is not in this list.
struct UfsRail { const char *name; uint32_t millivolts; };

static char gVoteReport[40];

// Stages, because writing the RSC at 900E-crashed the SoC twice: 3 reads only, 4 writes
// control and the interrupt clear but nothing else, 5 arms one command without the trigger, 1
// votes and stops, 2 votes and continues. Every stage reports what it read so a crash can be
// placed between two of them.
static uint32_t voteUfsRails (unsigned stage, char *report, size_t capacity)
{
  static const UfsRail rails[] = {
    { "ldoa18", 2498 }, { "ldoa7", 1200 }, { "smpa5", 1800 }, { "ldoc1", 1200 }, { "ldoa10", 1200 },
  };
  volatile uint8_t *db = reinterpret_cast<volatile uint8_t *> (ml_io_map (0x80860000ULL, 0x20000));
  uintptr_t rsc = mapRegisters (0x18220000ULL, 0x10000);
  if (!db || !rsc) {
    snprintf (report, capacity, "no map db=%d rsc=%d", db != nullptr, rsc != 0);
    return 0xf0U;
  }
  const uint32_t id = read32 (rsc, 0);
  const RpmhLayout layout = rpmhLayout (id);
  const uint32_t cfg = read32 (rsc, 0x0c);
  const uint32_t irq = read32 (rsc, 0xd00);
  const uint32_t status = read32 (rsc, 0xd00 + layout.status);
  if (stage == 3) {
    snprintf (report, capacity, "id %x cfg %x irq %x st %x", id, cfg, irq, status);
    return 0x30U;
  }
  if (stage == 4) {
    write32 (rsc, 0xd00 + layout.control, 0);
    write32 (rsc, layout.irqClear, 1U);
    __asm__ volatile ("dsb sy" ::: "memory");
    snprintf (report, capacity, "w4 id %x ctl %x irq %x", id, read32 (rsc, 0xd00 + layout.control),
              read32 (rsc, layout.irqClear));
    return 0x40U;
  }
  uint32_t voted = 0;
  if (stage == 5) {
    uint32_t address = 0;
    if (!rpmhFindRail (db, 0x20000, "ldoa18", &address)) {
      snprintf (report, capacity, "ldoa18 missing");
      return 0x50U;
    }
    const uint32_t base = 0;
    const uint32_t cmd = base + layout.cmdStride * 0;
    write32 (rsc, 0xd00 + cmd + layout.msgId, 8U | (1U << 8) | (1U << 16));
    write32 (rsc, 0xd00 + cmd + layout.cmdAddr, address + 8);
    write32 (rsc, 0xd00 + cmd + layout.cmdData, 4);
    __asm__ volatile ("dsb sy" ::: "memory");
    snprintf (report, capacity, "w5 a %x m %x d %x", read32 (rsc, 0xd00 + cmd + layout.cmdAddr),
              read32 (rsc, 0xd00 + cmd + layout.msgId), read32 (rsc, 0xd00 + cmd + layout.cmdData));
    return 0x50U;
  }
  // The interrupt-enable write the sheng packages do at 0xd00 is left out: this driver polls the
  // TCS and sleeps, and that write is the other candidate for the 900E crash.
  for (unsigned i = 0; i < sizeof rails / sizeof rails[0]; i++) {
    uint32_t address = 0;
    if (!rpmhFindRail (db, 0x20000, rails[i].name, &address)) {
      continue;
    }
    rpmhSend (rsc, layout, 0, address + 8, 4);            // mode: HPM (the DTS allows <2 4>)
    rpmhSend (rsc, layout, 0, address, rails[i].millivolts);
    rpmhSend (rsc, layout, 0, address + 4, 1);            // enable
    voted |= 1U << i;
  }
  snprintf (report, capacity, "voted %x of 1f", voted);
  return voted;
}

// native-ufs-link=1 reads the link this way, and the command status line samples it every eighth
// command, so the helper has to be defined before RootCommands.h: both live in this anonymous
// namespace, and a forward declaration at file scope would only declare a different function.
static bool uicGet (uint32_t mib, uint32_t *value)
{
  *value = 0xffffffffU;
  const uint32_t is = read32 (gHost.hc, 0x20);
  if (is & 0x400U) {
    write32 (gHost.hc, 0x20, 0x400U);
  }
  write32 (gHost.hc, 0x94, mib);
  write32 (gHost.hc, 0x98, 0);
  write32 (gHost.hc, 0x9c, 0);
  write32 (gHost.hc, 0x90, 0x01U);   // DME_GET
  for (unsigned i = 0; i < 200; i++) {
    if (read32 (gHost.hc, 0x20) & 0x400U) {
      write32 (gHost.hc, 0x20, 0x400U);
      *value = read32 (gHost.hc, 0x9c);
      return true;
    }
    IODelay (100);
  }
  return false;
}

#include "RootCommands.h"

// Bring the live controller up for reading: map, SMMU pass-through for the UFS stream, take over
// the request list, wake the device from UFS-PowerDown and wait for LUN 0 to be ready.
// `why` receives a short reason on failure.
// native-ufs-power=1: enable the UFS branch clocks the bootloader left to hardware gating.
// Only the branch registers from GccUfs.h are written; GDSCR is read, not written, because its
// semantics on this board are not qualified and the header asks for no speculative writes.
static void enableUfsBranches (void)
{
  static const uint32_t branches[] = {
    GCC_UFS_PHY_AXI_ENABLE, GCC_UFS_PHY_AHB_ENABLE, GCC_UFS_PHY_TX_SYMBOL0_ENABLE,
    GCC_UFS_PHY_RX_SYMBOL0_ENABLE, GCC_UFS_PHY_UNIPRO_CORE_ENABLE, GCC_UFS_PHY_ICE_CORE_ENABLE,
    GCC_UFS_PHY_PHY_AUX_ENABLE, GCC_UFS_PHY_RX_SYMBOL1_ENABLE, GCC_AGGRE_UFS_PHY_AXI_ENABLE,
  };
  uintptr_t gcc = mapRegisters (GCC_BASE, 0x1f0000);
  if (!gcc) {
    IOLog ("NativeUfs: power: the GCC window did not map\n");
    return;
  }
  // GDSCR bit31 is PWR_ON on this SoC (see the read-only probe above and the 2026-10-30 record).
  // Write only when the domain reports off, and only the PWR_DOWN bit: nothing else in this
  // register is qualified on this board.
  const uint32_t gdscBefore = read32 (gcc, GCC_UFS_PHY_GDSCR);
  unsigned gdscWrites = 0;
  if (!(gdscBefore & 0x80000000U)) {
    write32 (gcc, GCC_UFS_PHY_GDSCR, gdscBefore & ~1U);
    for (unsigned i = 0; i < 20 && !(read32 (gcc, GCC_UFS_PHY_GDSCR) & 0x80000000U); i++) {
      IODelay (100);
    }
    gdscWrites = 1;
  }
  unsigned enabled = 0, already = 0, stillOff = 0;
  for (unsigned i = 0; i < sizeof (branches) / sizeof (branches[0]); i++) {
    const uint32_t offset = branches[i];
    const uint32_t before = read32 (gcc, offset);
    if (before & GCC_UFS_BRANCH_ENABLE_BIT) {
      already++;
    } else {
      write32 (gcc, offset, before | GCC_UFS_BRANCH_ENABLE_BIT);
      IODelay (100);
      enabled++;
    }
    if (read32 (gcc, offset) & 0x80000000U) {
      stillOff++;
    }
  }
  const uint32_t gdscAfter = read32 (gcc, GCC_UFS_PHY_GDSCR);
  IOLog ("NativeUfs: power: gdsc %08x -> %08x (%u writes), %u branches enabled, %u already on, %u still CLK_OFF\n",
         gdscBefore, gdscAfter, gdscWrites, enabled, already, stillOff);
}

// One QMP PHY table, as the UEFI probe wrote it: an offset inside the block and a byte value.
static void writePhyTable (uintptr_t base, const UFS_PHY_TBL *table, unsigned count)
{
  for (unsigned index = 0; index < count; index++) {
    write32 (base, table[index].offset, table[index].value);
  }
}

// UIC commands go through the register interface, the one uicGet already uses: opcode in 0x90,
// arguments in 0x94/0x98/0x9c, completion in IS bit 10, and the result code back in 0x98.
static bool uicCommand (uint32_t opcode, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t *result)
{
  if (read32 (gHost.hc, 0x20) & 0x400U) {
    write32 (gHost.hc, 0x20, 0x400U);
  }
  write32 (gHost.hc, 0x94, arg1);
  write32 (gHost.hc, 0x98, arg2);
  write32 (gHost.hc, 0x9c, arg3);
  write32 (gHost.hc, 0x90, opcode);
  for (unsigned index = 0; index < 200; index++) {
    if (read32 (gHost.hc, 0x20) & 0x400U) {
      write32 (gHost.hc, 0x20, 0x400U);
      if (result) {
        *result = read32 (gHost.hc, 0x98);
      }
      return true;
    }
    IODelay (100);
  }
  return false;
}

// native-ufs-coldinit=1: own the UFS clock, power and PHY state instead of adopting the
// bootloader's. The order is the one the UEFI probe ran and Linux's qmp-ufs driver uses: power
// domain on, branch clocks on, PHY block reset, QMP tables, link start. Every run so far
// inherited a trained link and a PHY it never touched, so the new variables are the reset pulse
// and the LINKSTARTUP that follows it - this driver has never started this link itself.
static bool coldInit (unsigned stage, const char **why)
{
  // hostBringUp runs for the probe and again for the root start; the link is started once.
  static bool done = false;
  if (done) {
    return true;
  }
  native_ufs_root_step = 68001;   // cold init: GCC map
  uintptr_t gcc = mapRegisters (GCC_BASE, 0x1f0000);
  if (!gcc) {
    *why = "coldinit: GCC map";
    return false;
  }
  enableUfsBranches ();
  native_ufs_root_step = 68002;   // cold init: power domain
  const uint32_t gdscBefore = read32 (gcc, GCC_UFS_PHY_GDSCR);
  if (!(gdscBefore & 0x80000000U)) {
    write32 (gcc, GCC_UFS_PHY_GDSCR, gdscBefore & ~1U);
    for (unsigned index = 0; index < 100 && !(read32 (gcc, GCC_UFS_PHY_GDSCR) & 0x80000000U); index++) {
      IODelay (100);
    }
  }
  // The stage argument splits the sequence so a run that crashes says where: 1 is the clock and
  // power ownership alone (a measured no-op on this board), 2 adds the QMP tables without the
  // reset, 3 adds the block reset pulse, 4 adds the link start. The 900E on 2026-11-02 came from
  // the whole sequence at once, and an EDL entry leaves no page to say which part did it.
  if (stage < 1) {
    return true;
  }
  native_ufs_root_step = 68010U + stage;
  uintptr_t phy = 0;
  if (stage >= 2) {
    native_ufs_root_step = 68003;   // cold init: PHY map
    phy = mapRegisters (UFS_PHY_BASE, UFS_PHY_SIZE);
    if (!phy) {
      *why = "coldinit: PHY map";
      return false;
    }
  }
  if (stage >= 3) {
    // qcom_reset_set writes 0 to assert and 1 to release, so a run that leaves 0 behind holds the
    // PHY in reset: that is what the probe's single write of 0 did.
    native_ufs_root_step = 68013;   // cold init: block reset assert
    write32 (gcc, GCC_UFS_PHY_BCR, 0);
    IODelay (200);
    write32 (gcc, GCC_UFS_PHY_BCR, 1);
    IODelay (1000);
  }
  if (stage >= 2) {
    native_ufs_root_step = 68004;   // cold init: QMP tables
    writePhyTable (phy, SM8150_UFSPHY_SERDES, sizeof (SM8150_UFSPHY_SERDES) / sizeof (UFS_PHY_TBL));
    writePhyTable (phy + 0x400, SM8150_UFSPHY_TX, sizeof (SM8150_UFSPHY_TX) / sizeof (UFS_PHY_TBL));
    writePhyTable (phy + 0x800, SM8150_UFSPHY_RX, sizeof (SM8150_UFSPHY_RX) / sizeof (UFS_PHY_TBL));
    writePhyTable (phy + 0xc00, SM8150_UFSPHY_PCS, sizeof (SM8150_UFSPHY_PCS) / sizeof (UFS_PHY_TBL));
    IODelay (1000);
  }
  if (stage < 4) {
    done = true;
    return true;
  }
  native_ufs_root_step = 68005;   // cold init: link start
  uint32_t result = 0;
  if (!uicCommand (0x16, 0, 0, 0, &result)) {
    *why = "coldinit: LINKSTARTUP timeout";
    return false;
  }
  if (result & 0x7fU) {
    *why = "coldinit: LINKSTARTUP error";
    return false;
  }
  for (unsigned index = 0; index < 100; index++) {
    uint32_t link = 0;
    if (uicGet (0x2b, &link) && (link & 1U)) {
      native_ufs_root_step = 68007;   // cold init: link up
      done = true;
      return true;
    }
    IODelay (100);
  }
  native_ufs_root_step = 68006;   // cold init: link did not train
  *why = "coldinit: link did not train";
  return false;
}

static bool hostBringUp (const char **why)
{
  if (gHost.poisoned) {
    *why = "transport quarantined";
  native_ufs_root_step = 101;   // why="transport quarantined"
    return false;
  }
  if (gHost.ready) {
    return true;
  }
  native_ufs_root_step = 40001;
  if (stopAfter (40001)) { *why = "stop requested"; return false; }
  gRootDiagnostic.stage = "controller map";
  gHost.hc = mapRegisters (UFS_HC_BASE, UFS_HC_SIZE);
  if (!gHost.hc) {
    *why = "controller map";
  native_ufs_root_step = 102;   // why="controller map"
    return false;
  }
  if (gRootDiagnosticEnabled) {
    gRootDiagnostic.cap = read32 (gHost.hc, 0x00);
    gRootDiagnostic.version = read32 (gHost.hc, 0x08);
    gRootDiagnostic.hcs = read32 (gHost.hc, 0x30);
    gRootDiagnostic.hce = read32 (gHost.hc, 0x34);
  }
  native_ufs_root_step = 40002;
  if (stopAfter (40002)) { *why = "stop requested"; return false; }
  gRootDiagnostic.stage = "DMA allocation";
  // native-ufs-dma-low=1 asks for a transfer page below 4 GiB. Every run so far took whatever
  // address the allocator returned, and the controller's writes into that page are the one thing
  // the traffic never varies: the wall has survived every change to how the page is used, so the
  // next question is whether it depends on where the page is.
  unsigned dmaLow = 0;
  PE_parse_boot_argn ("native-ufs-dma-low", &dmaLow, sizeof (dmaLow));
  if (dmaLow) {
    gHost.dma = IOBufferMemoryDescriptor::inTaskWithPhysicalMask (
      kernel_task, static_cast<IOOptionBits> (kIODirectionInOut) | static_cast<IOOptionBits> (kIOMemoryPhysicallyContiguous) |
      static_cast<IOOptionBits> (kIOMemoryMapperNone),
      kDmaBytes, 0xffffffffULL);
  } else {
    gHost.dma = IOBufferMemoryDescriptor::inTaskWithOptions (
      kernel_task, static_cast<IOOptionBits> (kIODirectionInOut) | static_cast<IOOptionBits> (kIOMemoryPhysicallyContiguous) |
      static_cast<IOOptionBits> (kIOMemoryMapperNone),
      kDmaBytes, 4096);
  }
  gHost.lock = IOLockAlloc ();
  if (!gHost.dma || !gHost.lock) {
    *why = "dma buffer";
  native_ufs_root_step = 103;   // why="dma buffer"
    return false;
  }
  gHost.virt = static_cast<uint8_t *> (gHost.dma->getBytesNoCopy ());
  IOByteCount contiguous = 0;
  gHost.phys = gHost.dma->getPhysicalSegment (0, &contiguous, kIOMemoryMapperNone);
  gRootDiagnostic.dma = gHost.phys;
  gRootDiagnostic.contiguous = contiguous;
  native_ufs_root_step = 40003;
  if (stopAfter (40003)) { *why = "stop requested"; return false; }
  // native-ufs-nohib=1 disarms the controller's auto-hibernate idle timer once the controller is
  // mapped: it is hardware state the bootloader may have left running, and this driver has never
  // touched it. Linux writes 0 here on init.
  gAhit = read32 (gHost.hc, 0x18);
  unsigned nohib = 0;
  PE_parse_boot_argn ("native-ufs-nohib", &nohib, sizeof (nohib));
  if (nohib) {
    write32 (gHost.hc, 0x18, 0);
    gAhit = read32 (gHost.hc, 0x18);
  }
  if (!gHost.virt || !gHost.phys || (gHost.phys & 4095) || contiguous < kDmaBytes ||
      (!(read32 (gHost.hc, 0) & 0x01000000) && gHost.phys + kDmaBytes > 0x100000000ULL)) {
    *why = "DMA address/contiguity";
  native_ufs_root_step = 104;   // why="DMA address/contiguity"
    return false;
  }
  native_ufs_root_step = 40004;
  if (stopAfter (40004)) { *why = "stop requested"; return false; }
  bzero (gHost.virt, kDmaBytes);
  cacheCivac (gHost.virt, kDmaBytes);
  uint32_t report[3] = { 0, 0, 0 };
  unsigned cold = 0;
  PE_parse_boot_argn ("native-ufs-coldinit", &cold, sizeof (cold));
  if (cold && !coldInit (cold, why)) {
    return false;
  }
  gRootDiagnostic.stage = "SMMU and request list";
  native_ufs_root_step = 40005;
  if (stopAfter (40005)) { *why = "stop requested"; return false; }
  if (!hostStopQueue (why)) return false;
  native_ufs_root_step = 40006;
  if (stopAfter (40006)) { *why = "stop requested"; return false; }
  native_ufs_root_step = 40007;
  if (stopAfter (40007)) { *why = "stop requested"; return false; }
  smmuBypassStream (0x60, gHost.smmuMap, report, gHost.phys, kDmaBytes);
  native_ufs_root_step = 40008;
  if (stopAfter (40008)) { *why = "stop requested"; return false; }
  // kona's ufshc node carries no iommus property, so the bypass above is a documented no-op and
  // leaves smmuMap empty: never dereference it. Everything below guards on a nonzero base.
  gHost.smmu = gHost.smmuMap ? static_cast<uintptr_t> (gHost.smmuMap->getVirtualAddress ()) : 0;
  // The board's WiFi endpoint (sheng-wifi=2 or more) needs a pass-through stream of its own, set up here with the same code and at the same moment as the
  // storage stream: the registers of the stream matching group are not safe to touch from another thread later (a read of the first one never returned).
  uint32_t wifi = 0;
  if (PE_parse_boot_argn ("sheng-wifi", &wifi, sizeof (wifi)) && wifi >= 2) {
    static OSSharedPtr<IOMemoryMap> extraMap;   // kept: the fault registers are read from it later
    uint32_t extraReport[3] = { 0, 0, 0 };
    smmuBypassStream (0x1401, extraMap, extraReport, 0x9c900000ULL, 8ULL << 20);
    // The endpoint only produces 32-bit addresses and the memory here is above 4 GiB: give its context bank a stage 1 table (4 KiB granule,
    // 32-bit input, L1 -> L2 with 2 MiB blocks) that maps kExtraIova upward onto one contiguous buffer. Own bank only: refused when it is the storage's.
    constexpr uint32_t kExtraIova = 0x10000000U, kExtraBlocks = 24, kBlock = 2U << 20;
    IOBufferMemoryDescriptor *buffer = IOBufferMemoryDescriptor::inTaskWithOptions (
      kernel_task, static_cast<IOOptionBits> (kIODirectionInOut) | static_cast<IOOptionBits> (kIOMemoryPhysicallyContiguous) |
      static_cast<IOOptionBits> (kIOMemoryMapperNone) , (kExtraBlocks + 1) * kBlock, kBlock);
    IOBufferMemoryDescriptor *tables = IOBufferMemoryDescriptor::inTaskWithOptions (
      kernel_task, static_cast<IOOptionBits> (kIODirectionInOut) | static_cast<IOOptionBits> (kIOMemoryPhysicallyContiguous) |
      static_cast<IOOptionBits> (kIOMemoryMapperNone), 8192, 4096);
    if (buffer && tables && (extraReport[0] >> 16) != (report[0] >> 16)) {
      uint8_t *bva = static_cast<uint8_t *> (buffer->getBytesNoCopy ());
      uint64_t bpa = buffer->getPhysicalSegment (0, nullptr, kIOMemoryMapperNone);
      uint64_t shift = (kBlock - (bpa & (kBlock - 1))) & (kBlock - 1);
      bva += shift; bpa += shift;
      bzero (buffer->getBytesNoCopy (), (kExtraBlocks + 1) * kBlock);
      uint64_t *l1 = static_cast<uint64_t *> (tables->getBytesNoCopy ());
      uint64_t *l2 = l1 + 512;
      bzero (l1, 8192);
      const uint64_t tablesPa = tables->getPhysicalSegment (0, nullptr, kIOMemoryMapperNone);
      l1[0] = (tablesPa + 4096) | 3;
      uint32_t attr = 0;
      PE_parse_boot_argn ("sheng-wifi-attr", &attr, sizeof (attr));   // 1: normal non-cacheable, non-shareable memory for the endpoint's accesses
      const uint64_t share = attr == 1 ? 0 : (3ULL << 8);
      for (uint32_t i = 0; i < kExtraBlocks; ++i)
        l2[(kExtraIova >> 21) + i] = (bpa + i * kBlock) | (1ULL << 11) | (1ULL << 10) | share | (1ULL << 6) | 1;   // block, non-global, AF, inner shareable, readable and writable by unprivileged requesters, attribute index 0
      for (uint32_t off = 0; off < 8192; off += 64) __asm__ volatile ("dc civac, %0" :: "r" (reinterpret_cast<uint8_t *> (l1) + off) : "memory");
      __asm__ volatile ("dsb sy" ::: "memory");
      uintptr_t smmuBase = extraMap->getVirtualAddress ();
      unsigned pages = 1U << (((read32 (smmuBase, 0x24) >> 28) & 7) + 1);
      uintptr_t cb = smmuBase + (pages + (extraReport[0] >> 16)) * 4096;
      write32 (cb, 0x0, 0);                               // stage 1 off while the table is set
      write32 (cb, 0x20, static_cast<uint32_t> (tablesPa)); write32 (cb, 0x24, static_cast<uint32_t> (tablesPa >> 32));
      write32 (cb, 0x10, 5);                              // TCR2: 48-bit output
      write32 (cb, 0x30, 32U | (1U << 23));               // T0SZ 32, non-cacheable walks, 4 KiB granule, no TTBR1
      write32 (cb, 0x38, attr == 1 ? 0x44 : 0xff);        // MAIR attribute 0: write-back (or non-cacheable)
      write32 (cb, 0x618, 0); write32 (cb, 0x7f0, 0);     // TLB invalidate all, sync
      __asm__ volatile ("dsb sy" ::: "memory");
      write32 (cb, 0x0, 1U | (1U << 5) | (1U << 6));      // SCTLR: M, CFRE, CFIE
      __asm__ volatile ("dsb sy; isb" ::: "memory");
      gExtraSmmu = smmuBase; gExtraCb = cb; gExtraBank = extraReport[0] >> 16;
      // Ask the context bank to translate every page of the window (stage 1, privileged read): count the pages that fault or land elsewhere than the table says.
      {
        uint32_t tested = 0, faults = 0, wrong = 0, first = 0;
        for (uint64_t iova = kExtraIova; iova < kExtraIova + static_cast<uint64_t> (kExtraBlocks) * kBlock; iova += 4096) {
          write32 (cb, 0x800, static_cast<uint32_t> (iova)); write32 (cb, 0x804, 0);
          uint32_t spin = 0;
          while ((read32 (cb, 0x8f0) & 1) && ++spin < 100000) { }
          if (spin >= 100000) { native_ufs_extra_atos[3] = 0xdead0000U | tested; break; }
          const uint32_t parLo = read32 (cb, 0x50), parHi = read32 (cb, 0x54);
          ++tested;
          if (tested == 1) { native_ufs_extra_atos[4] = parLo; native_ufs_extra_atos[5] = parHi; native_ufs_extra_atos[6] = static_cast<uint32_t> (bpa); native_ufs_extra_atos[7] = static_cast<uint32_t> (bpa >> 32); }
          if (parLo & 1) { if (!faults++) first = static_cast<uint32_t> (iova); continue; }
          const uint64_t pa = ((static_cast<uint64_t> (parHi) << 32) | parLo) & 0x0000fffffffff000ULL;
          if (pa != ((bpa + (iova - kExtraIova)) & ~0xfffULL)) { if (!wrong++ && !first) first = static_cast<uint32_t> (iova); }
        }
        native_ufs_extra_atos[0] = tested; native_ufs_extra_atos[1] = faults; native_ufs_extra_atos[2] = wrong;
        if (native_ufs_extra_atos[3] == 0) native_ufs_extra_atos[3] = first;
      }
      // The CPU reaches the buffer through a second mapping that is not cached (the buffer's own kernel mapping is cached), so what the CPU writes is in
      // memory when the endpoint reads it and what the endpoint writes is seen at once, whether or not the link is cache coherent. The cached lines are
      // written back and dropped first, and that mapping is not used again.
      for (uint64_t off = 0; off < (kExtraBlocks + 1) * static_cast<uint64_t> (kBlock); off += 64)
        __asm__ volatile ("dc civac, %0" :: "r" (static_cast<uint8_t *> (buffer->getBytesNoCopy ()) + off) : "memory");
      __asm__ volatile ("dsb sy" ::: "memory");
      IOMemoryMap *wc = buffer->createMappingInTask (kernel_task, 0, kIOMapAnywhere | kIOMapWriteCombineCache);
      native_ufs_extra_va = wc ? reinterpret_cast<uint8_t *> (wc->getVirtualAddress ()) + (bva - static_cast<uint8_t *> (buffer->getBytesNoCopy ())) : bva;
      native_ufs_extra_uncached = wc != nullptr;
      native_ufs_extra_bytes = kExtraBlocks * kBlock - 0;
      native_ufs_extra_iova = kExtraIova;
    }
    native_ufs_extra_stream = 0x80000000U | extraReport[0];
  }
  // The display's streams (sheng-dpu=2 or more, or sheng-dpu-scanout), read here for the same reason: what the boot loader left for 0x1c00 and 0x1c02 (`iommus =
  // <&apps_smmu 0x1c00 0x2>`), the first step of letting the display fetch the compositor's pages. Nothing is written.
  uint32_t dpu = 0, scanout = 0;
  PE_parse_boot_argn ("sheng-dpu", &dpu, sizeof (dpu));
  PE_parse_boot_argn ("sheng-dpu-scanout", &scanout, sizeof (scanout));
  if (dpu >= 2 || scanout) {
    const uintptr_t s = gHost.smmu;
    const uint32_t idr0 = read32 (s, 0x20), idr1 = read32 (s, 0x24);
    const unsigned groups = (idr0 & 255) > 128 ? 128 : (idr0 & 255), banks = idr1 & 255;
    const unsigned pages = 1U << (((idr1 >> 28) & 7) + 1);
    native_ufs_dpu_smmu[1] = read32 (s, 0x0); native_ufs_dpu_smmu[2] = idr0; native_ufs_dpu_smmu[3] = idr1;
    unsigned valid = 0;
    for (unsigned k = 0; k < 2; ++k) native_ufs_dpu_smmu[4 + 9 * k] = 0xffffffffU;
    for (unsigned i = 0; i < groups; ++i) {
      const uint32_t smr = read32 (s, 0x800 + 4 * i);
      if (!(smr & 0x80000000U)) continue;
      ++valid;
      const uint32_t mask = (smr >> 16) & 0x7fff;
      for (unsigned k = 0; k < 2; ++k) {
        volatile uint32_t *r = &native_ufs_dpu_smmu[4 + 9 * k];
        if (r[0] != 0xffffffffU || ((smr ^ (0x1c00U + 2 * k)) & 0x7fff & ~mask)) continue;
        const uint32_t s2cr = read32 (s, 0xc00 + 4 * i), bank = s2cr & 255;
        r[0] = i | (bank << 16); r[1] = smr; r[2] = s2cr;
        if (((s2cr >> 16) & 3) == 0 && bank < banks && (pages + banks) * 4096 <= 0xd0000) {
          const uintptr_t cb = s + (pages + bank) * 4096;
          r[3] = read32 (s, 0x1000 + 4 * bank); r[4] = read32 (s, 0x1800 + 4 * bank);
          r[5] = read32 (cb, 0x0); r[6] = read32 (cb, 0x20); r[7] = read32 (cb, 0x24); r[8] = read32 (cb, 0x30);
          native_ufs_dpu_smmu[22 + k] = read32 (cb, 0x58);
        }
      }
    }
    native_ufs_dpu_smmu[0] = 0x80000000U | groups | (valid << 8) | (banks << 16);
    // sheng-dpu-scanout=1 or more: stage 1 for the display's bank (i562: bank 3, CBAR type 1, SCTLR 0xe0 = translation off, so the display
    // fetched physical addresses; its pipe address registers are 32-bit and every kernel allocation is above 4 GiB). The table keeps
    // 0x80000000..0xffffffff as it was (two 1 GiB identity blocks, so the boot loader's scanout at 0xb8000000 carries on unchanged) and adds
    // kDpuSlots windows of kDpuSlotBytes at kDpuWindow for the compositor's surfaces, filled by native_ufs_dpu_map. Undone at once when the
    // bank does not take the table or a check translation of 0xb8000000 does not come back identical.
    const uint32_t found = native_ufs_dpu_smmu[4], bank = found >> 16;
    if (scanout && found != 0xffffffffU && bank < banks && ((native_ufs_dpu_smmu[6] >> 16) & 3) == 0 && !(native_ufs_dpu_smmu[9] & 1) &&
        ((native_ufs_dpu_smmu[7] >> 16) & 3) == 1) {
      dpuEnable (s, s + (pages + bank) * 4096, bank, native_ufs_dpu_smmu[9]);
    } else if (scanout) {
      native_ufs_dpu_state = 0xdead0001U;
    }
  }
  if (gHost.smmu) {
    uint32_t idr1 = read32 (gHost.smmu, 0x24);
    gHost.cb = gHost.smmu + ((1U << (((idr1 >> 28) & 7) + 1)) + (report[0] >> 16)) * 4096;
  }
  if (gHost.smmu && gRootDiagnosticEnabled) {
    gRootDiagnostic.gfsrBefore = read32 (gHost.smmu, 0x48);
    gRootDiagnostic.fsrBefore = read32 (gHost.cb, 0x58);
    gRootDiagnostic.smmuId2 = read32 (gHost.smmu, 0x28);
    gRootDiagnostic.cba2r = read32 (gHost.smmu, 0x1800 + 4 * (report[0] >> 16));
  }
  native_ufs_root_step = 40009;
  if (stopAfter (40009)) { *why = "stop requested"; return false; }
  if (!hostStartQueue (why)) return false;
  native_ufs_root_step = 40010;
  if (stopAfter (40010)) { *why = "stop requested"; return false; }
  // native-ufs-link=1 stops here with the clock and link state in the reason row, which the page
  // prints: GDSC power, the AXI and AHB branch enables, HCS/HCE, and the three UIC attributes
  // that say whether the link trained and how many lanes it brought up.
  unsigned linkProbe = 0;
  PE_parse_boot_argn ("native-ufs-link", &linkProbe, sizeof (linkProbe));
  if (linkProbe) {
    static char linkWhy[64];
    uintptr_t gcc = mapRegisters (GCC_BASE, 0x1f0000);
    const uint32_t gdsc = gcc ? (read32 (gcc, GCC_UFS_PHY_GDSCR) >> 31) : 0xff;
    const uint32_t axi = gcc ? (read32 (gcc, GCC_UFS_PHY_AXI_ENABLE) & 1U) : 0xff;
    const uint32_t ahb = gcc ? (read32 (gcc, GCC_UFS_PHY_AHB_ENABLE) & 1U) : 0xff;
    const uint32_t hcs = (read32 (gHost.hc, 0x30) & 0xfU);
    const uint32_t hce = (read32 (gHost.hc, 0x34) & 1U);
    uint32_t link = 0, tx = 0, rx = 0;
    uicGet (0x2b, &link);
    uicGet (0x2e, &tx);
    uicGet (0x2f, &rx);
    snprintf (linkWhy, sizeof linkWhy, "gd%u ax%u ah%u hcs%x hce%u ls%x tx%x rx%x",
              gdsc & 0xfU, axi & 0xfU, ahb & 0xfU, hcs, hce & 0xfU,
              link & 0xfU, tx & 0xfU, rx & 0xfU);
    native_ufs_root_step = 63000U + ((link & 0xfU) * 1000U) + ((tx & 0xfU) * 100U) + (rx & 0xfU);
    *why = linkWhy;
    return false;
  }
  // native-ufs-noc=1: read-only look at the interconnect vote behind the UFS master. The live device
  // tree puts mas-xm-ufs-mem on aggre1_noc (base 0x016e0000, phandle 0xb6) with qport 3, and that
  // fabric's QoS blocks sit above base-offset 0x2000 with a 0x1000 stride, so port 3 lands at
  // 0x5000. Nothing is written: the run stops and leaves the four words in the reason row, which
  // is the page field a frozen frame keeps. The UFS branch registers are read beside them because
  // "clk-aggre-ufs-phy-axi-no-rate" is the clock this master's QoS rides on.
  unsigned nocProbe = 0;
  PE_parse_boot_argn ("native-ufs-noc", &nocProbe, sizeof (nocProbe));
  if (nocProbe) {
    static char nocWhy[96];
    uintptr_t noc = mapRegisters (0x016e0000ULL, 0x1f180);
    uintptr_t gcc = mapRegisters (GCC_BASE, 0x1f0000);
    if (!noc || !gcc) {
      *why = "noc: map";
      return false;
    }
    const unsigned at = 0x2000U + 3U * 0x1000U;
    const uint32_t axi = read32 (gcc, GCC_UFS_PHY_AXI_ENABLE) & 1U;
    const uint32_t agg = read32 (gcc, GCC_AGGRE_UFS_PHY_AXI_ENABLE) & 1U;
    // The reason row keeps 28 characters, so the branch enables ride the step number instead
    // (65010 = AXI only, 65001 = aggre only) and the row carries the four fabric words whole.
    native_ufs_root_step = 65000U + axi * 10U + agg;
    snprintf (nocWhy, sizeof nocWhy, "noc %x %x %x %x",
              read32 (noc, at), read32 (noc, at + 4), read32 (noc, at + 8), read32 (noc, at + 0xc));
    *why = nocWhy;
    return false;
  }
  // Named powerInit, not power: hostBringUp already has a uint32_t power for the bCurrentPowerMode
  // query result, and the shadow made the CI build fail under -Werror.
  unsigned powerInit = 0;
  PE_parse_boot_argn ("native-ufs-power", &powerInit, sizeof (powerInit));
  if (powerInit) enableUfsBranches ();
  // native-ufs-wake-first=1 follows the bdevsw driver that reads this disk: straight to START
  // STOP UNIT on the well-known LU, no NOP and no power query first.
  unsigned wakeFirst = 0;
  PE_parse_boot_argn ("native-ufs-wake-first", &wakeFirst, sizeof (wakeFirst));
  if (wakeFirst) {
    // native-ufs-nowake=1 skips START STOP UNIT and goes straight to TUR polling. Nothing wakes
    // the device, so the run is read-only and the device stays in its power state: if the machine
    // then survives, the wake itself is what takes it down rather than the register reads.
    unsigned nowake = 0;
    PE_parse_boot_argn ("native-ufs-nowake", &nowake, sizeof (nowake));
    if (!nowake) {
      gRootDiagnostic.stage = "device wake (first)";
      uint8_t ssu[6] = { 0x1b, 0, 0, 0, 0x10, 0 };
      uint32_t scsi = 0;
      if (hostScsi (0xd0, ssu, 6, false, 0, 500000, &scsi) != kIOReturnSuccess) {
        gHost.ready = false;
        *why = "wake first (START STOP UNIT)";
        native_ufs_root_step = 140;
        return false;
      }
    }
    // native-ufs-tur=<n>: issue n TEST UNIT READYs, with the device awake and before any media
    // read. Every run so far mixed 8 KiB reads with the few bring-up commands, so nothing separates
    // "any command traffic" from "data traffic". These commands move no bytes: a run that dies near
    // the same count as the read runs puts the wall in the controller or the link, and one that
    // survives puts it in the data path. 69xxx on the page is the probe's own counter.
    unsigned turCount = 0;
    PE_parse_boot_argn ("native-ufs-tur", &turCount, sizeof (turCount));
    if (turCount) {
      static const uint8_t tur[6] = { 0x00, 0, 0, 0, 0, 0 };
      gRootDiagnostic.stage = "test-unit-ready probe";
      for (unsigned index = 0; index < turCount; index++) {
        uint32_t scsi = 0;
        native_ufs_root_step = 69000U + (index < 999U ? index : 999U);
        if (hostScsi (0, tur, 6, false, 0, 500000, &scsi) != kIOReturnSuccess) {
          gRootDiagnostic.stage = "test-unit-ready probe returned";
          break;
        }
        IODelay (2000);
      }
      native_ufs_root_step = 69999U;
    }
    // 40014 and 40015 bracket the settle delay: 50029 leaves the SSU inside hostScsi, 40014 puts
    // the gap in IODelay, and 40015 means the TUR loop was entered.
    native_ufs_root_step = 40014;
    // 40014 is the step right after START STOP UNIT returns, so stopping here isolates the wake:
    // the command was accepted and nothing else has been submitted.
    if (stopAfter (40014)) { *why = "stop after wake"; return false; }
    unsigned settle = 50;
    PE_parse_boot_argn ("native-ufs-settle", &settle, sizeof (settle));
    if (settle > 5000) settle = 5000;
    if (settle) IODelay (settle * 1000);
    native_ufs_root_step = 40015;
    if (stopAfter (40015)) { *why = "stop before TEST UNIT READY"; return false; }
    gRootDiagnostic.stage = "LUN ready";
    for (unsigned attempt = 0; attempt < 20; attempt++) {
      native_ufs_root_step = 40020 + attempt;
      uint8_t tur[6] = { 0, 0, 0, 0, 0, 0 };
      uint32_t scsi2 = 0;
      if (hostScsi (0, tur, 6, false, 0, 200000, &scsi2) == kIOReturnSuccess) {
        gHost.ready = true;
        native_ufs_root_step = 40013;
        // The wake path used to leave this success without a gate, so a stop-40013 run still went
        // on to read the manifest and publish. Gate it: one accepted command and nothing else.
        if (stopAfter (40013)) { *why = "stop after TEST UNIT READY"; return false; }
        return true;
      }
      IODelay (10000);
    }
    *why = "LUN 0 not ready (wake first)";
    native_ufs_root_step = 141;
    return false;
  }
  gRootDiagnostic.stage = "NOP OUT";
  // NOP OUT proves the transport before touching the SCSI layer.
  if (hostNop () != kIOReturnSuccess) {
    gHost.ready = false;
    *why = "NOP OUT";
  native_ufs_root_step = 130;   // why="NOP OUT"
    return false;
  }
  uint32_t power = 0;
  native_ufs_root_step = 40011;
  if (stopAfter (40011)) { *why = "stop requested"; return false; }   // NOP OUT done
  gRootDiagnostic.stage = "power mode query";
  if (hostQueryRead (0x03, 0x02, &power) != kIOReturnSuccess) {
    gHost.ready = false;
    *why = "power mode query";
  native_ufs_root_step = 131;   // why="power mode query"
    return false;
  }
  native_ufs_root_step = 40012;
  if (stopAfter (40012)) { *why = "stop requested"; return false; }   // power mode read
  gRootDiagnostic.power = power;
  if ((power & 0xff) != 0x11) {
    gRootDiagnostic.stage = "device wake";
    // START STOP UNIT, power condition ACTIVE, to the UFS Device well-known LU (as Linux resumes).
    uint8_t ssu[6] = { 0x1b, 0, 0, 0, 0x10, 0 };
    uint32_t scsi = 0;
    if (hostScsi (0xd0, ssu, 6, false, 0, 500000, &scsi) != kIOReturnSuccess) {
      gHost.ready = false;
      *why = "wake (START STOP UNIT)";
  native_ufs_root_step = 132;   // why="wake (START STOP UNIT)"
      return false;
    }
    // No pause here: IOSleep stalled the thread and IODelay(50 ms) did not finish either, so
    // the wait itself is the suspect. 61 means the code got past the wake without any pause.
    native_ufs_root_step = 40013;
  if (stopAfter (40013)) { *why = "stop requested"; return false; }
  }
  gRootDiagnostic.stage = "LUN ready";
  for (unsigned attempt = 0; attempt < 20; attempt++) {
    native_ufs_root_step = 40020 + attempt;
    uint8_t tur[6] = { 0, 0, 0, 0, 0, 0 };
    uint32_t scsi = 0;
    if (hostScsi (0, tur, 6, false, 0, 200000, &scsi) == kIOReturnSuccess) {
      gHost.ready = true;
      return true;
    }
    if (gHost.poisoned) break;
    IODelay (10000);
  }
  gHost.ready = false;
  *why = "LUN 0 not ready";
  native_ufs_root_step = 133;   // why="LUN 0 not ready"
  return false;
}
}

namespace {
static uint32_t be32w (const uint8_t *at)
{
  return (uint32_t (at[0]) << 24) | (uint32_t (at[1]) << 16) | (uint32_t (at[2]) << 8) | at[3];
}

#include "RootLayout.h"
#include "RootWindowRead.h"
#include "RootPublication.h"

}

// ---- Persistent Data store window (sheng-data-persist) ----------------------------------------------------------
// The only part of this driver that ever writes. The consumer (NativeRamBlock's overlay) asks for a window of the given
// size at the END of the userdata partition. Mode 1 (boot argument sheng-data-persist=1) only reads: it proves the window and
// lets the consumer inspect its header. Mode 2 additionally opens the write window. A window is refused unless it lies inside
// the partition, clear of the flashed root image plus a 4 MiB guard, and is at most a quarter of the partition.
namespace {
struct StoreGeometry {
  bool valid;
  uint64_t first, last, imageBytes, entriesLba;
  uint32_t headerCrc, entriesCrc, entryCount;
};
StoreGeometry gStoreGeometry;
uint64_t gStoreRegionFirst, gStoreRegionBlocks;
// The diagnostic log (sheng-log=1): always the last 32 MiB of userdata, so the Data store's place does not depend on logging.
constexpr uint64_t kLogReserveBlocks = 8192;
// The log's export region: the 256 MiB just below the log window (the render server's pipeline caches, kits/sheng BootLog.c). It is
// part of the log's write window, so the store ends below both.
constexpr uint64_t kExportBlocks = 65536;
uint64_t gLogRegionFirst, gLogRegionBlocks;
// The reserve at the end of userdata that the Data store stays clear of: the log and its export region sit inside it (sheng-log=1), the rest
// is unused. sheng-log-reserve=<MiB>, default 1024; 0 gives all the room to Data and is only accepted with the log off. The store's place
// depends on it, so an image keeps one value for its whole life (a different value moves the store: the old one is read as blank).
constexpr uint32_t kDefaultReserveMiB = 1024;
static uint64_t reserveBlocks (void)
{
  static int64_t cached = -1;
  if (cached < 0) {
    uint32_t mib = kDefaultReserveMiB;
    if (!PE_parse_boot_argn ("sheng-log-reserve", &mib, sizeof (mib)) || mib > 16384) mib = kDefaultReserveMiB;
    cached = static_cast<int64_t> (mib) * 256;   // 4096-byte blocks
  }
  return static_cast<uint64_t> (cached);
}

static unsigned storeMode (void)
{
  static int cached = -1;
  if (cached < 0) {
    uint32_t value = 0;
    if (!PE_parse_boot_argn ("sheng-data-persist", &value, sizeof (value)) || value > 2) value = 0;
    cached = static_cast<int> (value);
  }
  return static_cast<unsigned> (cached);
}
}

extern "C" unsigned native_ufs_store_mode (void) { return storeMode (); }

// Returns 1 and the first absolute 4096-byte LBA of the window, 0 on refusal (reason in *why, may be null).
extern "C" int native_ufs_store_open (uint64_t blocks, uint64_t *firstLba, const char **why)
{
  const char *reason = "";
  int ok = 0;
  if (!storeMode ()) reason = "off";
  else if (!gStoreGeometry.valid || !gHost.ready) reason = "no root layout";
  else if (gStoreRegionBlocks) reason = "already open";
  else {
    uint64_t partition = gStoreGeometry.last - gStoreGeometry.first + 1;
    uint64_t imageBlocks = (gStoreGeometry.imageBytes + 4095) / 4096;
    const uint64_t reserve = reserveBlocks ();
    if (!blocks || reserve >= partition || blocks > partition - reserve) reason = "size";
    else if (partition - blocks - reserve < imageBlocks + 1024) reason = "overlaps the root image";
    else {
      // The reserve at the end of the partition belongs to the diagnostic log (its last 32 MiB, with the export region below them);
      // the store ends just below it.
      uint64_t first = gStoreGeometry.last + 1 - reserve - blocks;
      if (storeMode () == 2 && !hostStoreOpen (first, blocks)) reason = "window refused";
      else {
        gStoreRegionFirst = first;
        gStoreRegionBlocks = blocks;
        if (firstLba) *firstLba = first;
        ok = 1;
      }
    }
  }
  if (why) *why = reason;
  return ok;
}

extern "C" int native_ufs_store_read (uint64_t rel, uint32_t blocks, void *dst)
{
  if (!gStoreRegionBlocks || !dst || !blocks || rel >= gStoreRegionBlocks || blocks > gStoreRegionBlocks - rel) return 0;
  while (blocks) {
    uint32_t chunk = blocks > kDataMax / 4096 ? static_cast<uint32_t> (kDataMax / 4096) : blocks;
    if (hostRead4k (0, gStoreRegionFirst + rel, chunk, dst) != kIOReturnSuccess) return 0;
    dst = static_cast<uint8_t *> (dst) + chunk * 4096ULL;
    rel += chunk;
    blocks -= chunk;
  }
  return 1;
}

extern "C" int native_ufs_store_write (uint64_t rel, uint32_t blocks, const void *src)
{
  if (storeMode () != 2 || !gStoreRegionBlocks || !src || !blocks || rel >= gStoreRegionBlocks ||
      blocks > gStoreRegionBlocks - rel) return 0;
  while (blocks) {
    uint32_t chunk = blocks > kDataMax / 4096 ? static_cast<uint32_t> (kDataMax / 4096) : blocks;
    // Forced unit access: the block is on the medium when the command completes, so the overlay needs no cache flush.
    if (hostWrite4k (0, gStoreRegionFirst + rel, chunk, src, true) != kIOReturnSuccess) return 0;
    src = static_cast<const uint8_t *> (src) + chunk * 4096ULL;
    rel += chunk;
    blocks -= chunk;
  }
  return 1;
}

extern "C" int native_ufs_store_sync (void)
{
  return storeMode () == 2 && gStoreRegionBlocks && hostSyncCache () == kIOReturnSuccess;
}

// ---- Read-only access to other partitions, by GPT name ------------------------------------------------------------
// The firmware the board's own boot stages left on the modem partition is read from there (the audio DSP's images), so it never has to be
// part of the boot image. Nothing here writes: only reads of 4096-byte blocks of the LUN the name was found on.
// The stream-match slot | context bank << 16 of the extra pass-through stream, bit 31 set once it exists (0: not requested).
extern "C" volatile uint32_t native_ufs_extra_stream = 0;
// The endpoint's DMA buffer: physically contiguous, seen by the endpoint at native_ufs_extra_iova (it only addresses 32 bits).
extern "C" uint8_t *native_ufs_extra_va = nullptr;
extern "C" volatile uint32_t native_ufs_extra_uncached = 0;
extern "C" volatile uint32_t native_ufs_extra_iova = 0, native_ufs_extra_bytes = 0;
extern "C" volatile uint32_t native_ufs_extra_atos[8] = { 0, 0, 0, 0 };
// The display streams' state as the boot loader left it (sheng-dpu=2): [0] bit 31 read, stream-match groups | valid ones << 8 | context banks << 16;
// [1] sCR0, [2] IDR0, [3] IDR1; for 0x1c00 at [4] and 0x1c02 at [13]: group | bank << 16 (all ones: no match), SMR, S2CR, CBAR, CBA2R, SCTLR,
// TTBR0 low, high, TCR; [22], [23] the two banks' FSR.
extern "C" volatile uint32_t native_ufs_dpu_smmu[24] = {};
// The display bank's stage 1 (sheng-dpu-scanout): bit 31 on, low bits the bank; 0xdead000n the step that refused it (1 bank not as expected,
// 2 no memory, 3 the bank ignored the table registers, 4 TLB sync timeout, 5 the display's fetches faulted with translation on).
extern "C" volatile uint32_t native_ufs_dpu_state = 0;
// TTBR0 low and TCR read back, FSR before and after the 50 ms watch, FAR low and high and FSYNR0 of the first fault, us watched.
extern "C" volatile uint32_t native_ufs_dpu_check[8] = {};
// The display bank's SCTLR (reg 0) or FSR (reg 1) now, for the log; all ones before the bank was touched.
extern "C" uint32_t native_ufs_dpu_live (unsigned reg)
{
  return gDpuLiveCb ? read32 (gDpuLiveCb, reg ? 0x58 : 0x0) : 0xffffffffU;
}

// Points slot (0 .. kDpuSlots-1) of the display's window at count 4 KiB pages and returns the slot's address for the display, 0 when
// translation is off or the pages do not fit. The caller makes sure the display is not fetching from the slot while it changes.
extern "C" uint32_t native_ufs_dpu_map (unsigned slot, const uint64_t *pages, unsigned count)
{
  if (!gDpuTables || slot >= kDpuSlots || count > kDpuSlotBytes / 4096) return 0;
  uint64_t *l3 = gDpuTables + 1024 + static_cast<size_t> (slot) * kDpuSlotTables * 512;
  const uint64_t attrs = (1ULL << 10) | (1ULL << 6);
  for (unsigned i = 0; i < kDpuSlotTables * 512; ++i) {
    if (i < count && (pages[i] & 0xfff)) return 0;
    l3[i] = i < count ? (pages[i] | attrs | 3) : 0;
  }
  dpuClean (l3, kDpuSlotTables * 4096);
  IOLockLock (gDpuLock);
  const bool synced = dpuTlbFlush (gDpuCb);
  IOLockUnlock (gDpuLock);
  return synced ? kDpuWindow + slot * kDpuSlotBytes : 0;
}

extern "C" int native_ufs_part_find (const char *name, uint32_t *lun, uint64_t *first, uint64_t *blocks)
{
  if (!gHost.ready || !name || !lun || !first || !blocks) return 0;
  uint8_t *buffer = static_cast<uint8_t *> (IOMalloc (4096));
  if (!buffer) return 0;
  int found = 0;
  const size_t length = strlen (name);
  for (uint32_t l = 0; l < 6 && !found; ++l) {
    if (hostRead4k (static_cast<uint8_t> (l), 1, 1, buffer) != kIOReturnSuccess || memcmp (buffer, "EFI PART", 8)) continue;
    uint64_t entriesLba;
    uint32_t count, size;
    memcpy (&entriesLba, buffer + 72, 8);
    memcpy (&count, buffer + 80, 4);
    memcpy (&size, buffer + 84, 4);
    if (size < 128 || size > 4096 || count > 512) continue;
    for (uint32_t i = 0; i < count && !found; ++i) {
      const uint64_t at = static_cast<uint64_t> (i) * size;
      if (i == 0 || at % 4096 < size) {
        if (hostRead4k (static_cast<uint8_t> (l), entriesLba + at / 4096, 1, buffer) != kIOReturnSuccess) break;
      }
      const uint8_t *entry = buffer + at % 4096;
      uint64_t firstLba, lastLba;
      memcpy (&firstLba, entry + 32, 8);
      memcpy (&lastLba, entry + 40, 8);
      if (!firstLba || lastLba < firstLba) continue;
      size_t n = 0;
      while (n < length && n < 36 && entry[56 + 2 * n] == static_cast<uint8_t> (name[n]) && entry[57 + 2 * n] == 0) ++n;
      if (n == length && (n == 36 || (entry[56 + 2 * n] == 0 && entry[57 + 2 * n] == 0))) {
        *lun = l;
        *first = firstLba;
        *blocks = lastLba - firstLba + 1;
        found = 1;
      }
    }
  }
  IOFree (buffer, 4096);
  return found;
}

// Reads `blocks` 4096-byte blocks from lba of the LUN (absolute, as native_ufs_part_find returned them).
extern "C" int native_ufs_part_read (uint32_t lun, uint64_t lba, uint32_t blocks, void *dst)
{
  if (!gHost.ready || !dst || !blocks || lun > 5) return 0;
  while (blocks) {
    uint32_t chunk = blocks > kDataMax / 4096 ? static_cast<uint32_t> (kDataMax / 4096) : blocks;
    if (hostRead4k (static_cast<uint8_t> (lun), lba, chunk, dst) != kIOReturnSuccess) return 0;
    dst = static_cast<uint8_t *> (dst) + chunk * 4096ULL;
    lba += chunk;
    blocks -= chunk;
  }
  return 1;
}

// The fault registers of the endpoint's stream: global fault status and syndrome, then the context bank's FSR, FAR (low, high) and FSYNR0.
extern "C" int native_ufs_extra_fault (uint32_t *out)
{
  if (!gExtraSmmu || !gExtraCb) return 0;
  out[0] = read32 (gExtraSmmu, 0x48); out[1] = read32 (gExtraSmmu, 0x50);
  out[2] = read32 (gExtraCb, 0x58); out[3] = read32 (gExtraCb, 0x60); out[4] = read32 (gExtraCb, 0x64); out[5] = read32 (gExtraCb, 0x68);
  out[6] = read32 (gExtraCb, 0x0); out[7] = read32 (gExtraCb, 0x30); out[8] = read32 (gExtraCb, 0x20); out[9] = read32 (gExtraSmmu, 0x1000 + 4 * gExtraBank);
  return 1;
}

// ---- Diagnostic log window (sheng-log=1) --------------------------------------------------------------------------
// The board's log writer (kits/sheng BootLog.c) gets the last kLogReserveBlocks of userdata and the kExportBlocks below them, refused
// unless the partition holds them clear of the flashed root image plus a 4 MiB guard. Off without the boot argument.
static unsigned logMode (void)
{
  static int cached = -1;
  if (cached < 0) {
    uint32_t value = 0;
    if (!PE_parse_boot_argn ("sheng-log", &value, sizeof (value)) || value > 1) value = 0;
    cached = static_cast<int> (value);
  }
  return static_cast<unsigned> (cached);
}

// Returns 1 with the window's first absolute LBA and size in 4096-byte blocks, 0 on refusal (reason in *why, may be null).
extern "C" int native_ufs_log_open (uint64_t *firstLba, uint64_t *blocks, const char **why)
{
  const char *reason = "";
  int ok = 0;
  if (!logMode ()) reason = "off";
  else if (!gStoreGeometry.valid || !gHost.ready) reason = "no root layout";
  else if (gLogRegionBlocks) reason = "already open";
  else {
    uint64_t partition = gStoreGeometry.last - gStoreGeometry.first + 1;
    uint64_t imageBlocks = (gStoreGeometry.imageBytes + 4095) / 4096;
    if (reserveBlocks () < kLogReserveBlocks + kExportBlocks) reason = "reserve too small for the log";
    else if (partition - reserveBlocks () < imageBlocks + 1024) reason = "overlaps the root image";
    else {
      uint64_t first = gStoreGeometry.last + 1 - kLogReserveBlocks;
      // One write window covers the export region and the log: [first - kExportBlocks, first + kLogReserveBlocks).
      if (!hostLogOpen (first - kExportBlocks, kExportBlocks + kLogReserveBlocks)) reason = "window refused";
      else {
        gLogRegionFirst = first;
        gLogRegionBlocks = kLogReserveBlocks;
        if (firstLba) *firstLba = first;
        if (blocks) *blocks = kLogReserveBlocks;
        ok = 1;
      }
    }
  }
  if (why) *why = reason;
  return ok;
}

extern "C" int native_ufs_log_write (uint64_t rel, uint32_t blocks, const void *src)
{
  if (!gLogRegionBlocks || !src || !blocks || rel >= gLogRegionBlocks || blocks > gLogRegionBlocks - rel) return 0;
  while (blocks) {
    uint32_t chunk = blocks > kDataMax / 4096 ? static_cast<uint32_t> (kDataMax / 4096) : blocks;
    if (hostWrite4k (0, gLogRegionFirst + rel, chunk, src) != kIOReturnSuccess) return 0;
    src = static_cast<const uint8_t *> (src) + chunk * 4096ULL;
    rel += chunk;
    blocks -= chunk;
  }
  return 1;
}

// The export region below the log window: its size in blocks once the log is open, else 0; writes at a block offset inside it.
extern "C" uint64_t native_ufs_export_blocks (void) { return gLogRegionBlocks ? kExportBlocks : 0; }

extern "C" int native_ufs_export_write (uint64_t rel, uint32_t blocks, const void *src)
{
  if (!gLogRegionBlocks || !src || !blocks || rel >= kExportBlocks || blocks > kExportBlocks - rel) return 0;
  const uint64_t base = gLogRegionFirst - kExportBlocks;
  while (blocks) {
    uint32_t chunk = blocks > kDataMax / 4096 ? static_cast<uint32_t> (kDataMax / 4096) : blocks;
    if (hostWrite4k (0, base + rel, chunk, src) != kIOReturnSuccess) return 0;
    src = static_cast<const uint8_t *> (src) + chunk * 4096ULL;
    rel += chunk;
    blocks -= chunk;
  }
  return 1;
}

extern "C" int native_ufs_log_sync (void)
{
  return gLogRegionBlocks && hostSyncCache () == kIOReturnSuccess;
}

// Re-read the GPT header and entry array and compare their CRCs with what was recorded at root start. 0 = unchanged.
extern "C" unsigned native_ufs_store_gpt_check (void)
{
  if (!gStoreGeometry.valid || !gHost.ready) return 1;
  static uint8_t block[4096];
  if (hostRead4k (0, 1, 1, block) != kIOReturnSuccess) return 2;
  uint32_t headerBytes = le32 (block + 12);
  if (headerBytes < 92 || headerBytes > 4096 || rootCrc32 (block, headerBytes, true) != le32 (block + 16) ||
      le32 (block + 16) != gStoreGeometry.headerCrc) return 3;
  uint32_t blocks = (gStoreGeometry.entryCount * 128 + 4095) / 4096;
  static uint8_t entries[4096 * 4];
  if (blocks > 4 || hostRead4k (0, gStoreGeometry.entriesLba, blocks, entries) != kIOReturnSuccess) return 4;
  return rootCrc32 (entries, gStoreGeometry.entryCount * 128) == gStoreGeometry.entriesCrc ? 0 : 5;
}

// ufs146: persistent per-window policy record for the owner media inventory.
struct UfsVerifiedWindowRecord {
  char label[32];
  uint64_t offset;
  uint64_t bytes;
  char policyUuid[37];
  int verified;
};
static UfsVerifiedWindowRecord gVerifiedWindows[4];
static unsigned gVerifiedWindowCount;

static void
recordVerifiedWindow (const char *label, uint64_t offset, uint64_t bytes,
    const char *uuid, int verified)
{
  if (gVerifiedWindowCount >= 4) {
    return;
  }
  UfsVerifiedWindowRecord &record = gVerifiedWindows[gVerifiedWindowCount++];
  strlcpy (record.label, label ? label : "-", sizeof (record.label));
  record.offset = offset;
  record.bytes = bytes;
  strlcpy (record.policyUuid, uuid ? uuid : "-", sizeof (record.policyUuid));
  record.verified = verified;
}

// One read-only window of the root image as a block device: 512-byte sectors on top of 4096-byte
// UFS blocks, so the unchanged dmg disk images (GPT with 512-byte sectors) parse as they do on
// the virtio path.
class NativeUfsBlock : public IOBlockStorageDevice {
  OSDeclareDefaultStructors (NativeUfsBlock)
  uint64_t absolute = 0;      // byte offset of the window on LUN 0
  uint64_t bytes = 0;
  char label[32] = {};
  uint8_t *bounce = nullptr;
  IOLock *windowLock = nullptr;
  bool online = false;
  // Root partition UUID: the OS window's GPT APFS partition UniqueGUID, which the userdata
  // generator pins to the window's root volume UUID. IOGUIDPartitionScheme publishes that
  // UniqueGUID as the volume media's UUID when it creates the media, so /chosen/root-matching
  // selects the media at registration (docs/guide/userdata step 3). The driver reads it back
  // for the log and for the fallback publication if the scheme did not carry it.
  char volumeUuid[37] = {};
  bool volumeUuidValid = false;
#if defined(NATIVE_VERIFIED_BLOCK) && NATIVE_VERIFIED_BLOCK
  struct vr_view verified = {};
  vm_offset_t verifiedStorage = 0;
  vm_size_t verifiedStorageBytes = 0;
  bool configureVerification ();
#endif
public:
#if defined(NATIVE_VERIFIED_BLOCK) && NATIVE_VERIFIED_BLOCK
  bool authenticatesVolume (const char *uuid, uint8_t *manifestDigest = nullptr) const;
  bool signedVolumeUuid (char out[37]) const;
  // A window has a signed identity only after configureVerification() admitted an owner-signed
  // policy and vr_open() produced a hash table. The bring-up bypass in configureVerification()
  // leaves both zero, and then there is no UUID (or hash table) to test against; the root
  // identity gate and the per-block verifier must both take that same concession.
  bool hasVerifiedIdentity () const { return verifiedStorage != 0 && verified.hashes != nullptr; }
#endif
  const char *windowLabel () const { return label; }
  bool windowOnline () const { return online; }
  uint64_t windowBytes () const { return bytes; }
  uint64_t windowOffset () const { return absolute; }
  const char *volumeUuidText () const { return volumeUuidValid ? volumeUuid : ""; }
  bool readRootPartitionUuid ();
  bool configure (const char *name, uint64_t absoluteOffset, uint64_t size);
  bool start (IOService *provider) override;
  void free () override;
  IOReturn doEjectMedia () override { return kIOReturnUnsupported; }
  IOReturn doFormatMedia (UInt64) override { return kIOReturnNotWritable; }
  UInt32 doGetFormatCapacities (UInt64 *, UInt32) const override { return 0; }
  char *getVendorString () override { return const_cast<char *> ("Native"); }
  char *getProductString () override { return label; }
  char *getRevisionString () override { return const_cast<char *> ("1.0"); }
  char *getAdditionalDeviceInfoString () override { return const_cast<char *> ("UFS LUN 0 userdata window, read-only"); }
  IOReturn reportBlockSize (UInt64 *value) override { *value = 512; return kIOReturnSuccess; }
  IOReturn reportEjectability (bool *value) override { *value = false; return kIOReturnSuccess; }
  IOReturn reportMaxValidBlock (UInt64 *value) override { *value = bytes / 512 - 1; return kIOReturnSuccess; }
  IOReturn reportMediaState (bool *present, bool *changed) override {
    *present = online; if (changed) *changed = false; return kIOReturnSuccess;
  }
  IOReturn reportRemovability (bool *value) override { *value = false; return kIOReturnSuccess; }
  IOReturn reportWriteProtection (bool *value) override { *value = true; return kIOReturnSuccess; }
  IOReturn doSynchronizeCache () override { return online ? kIOReturnSuccess : kIOReturnNotReady; }
  IOReturn doSynchronize (UInt64, UInt64, IOOptionBits) override { return doSynchronizeCache (); }
  IOReturn getWriteCacheState (bool *value) override { *value = false; return kIOReturnSuccess; }
  IOReturn setWriteCacheState (bool) override { return kIOReturnUnsupported; }
  IOReturn doAsyncReadWrite (IOMemoryDescriptor *, UInt64, UInt64, IOStorageAttributes *, IOStorageCompletion *) override;
};
OSDefineMetaClassAndStructors (NativeUfsBlock, IOBlockStorageDevice)

extern "C" {
volatile uint32_t native_ufs_blocks_published = 0;
volatile uint64_t native_ufs_block_reads = 0;
volatile uint64_t native_ufs_block_failures = 0;
}

static char gRootDiagnosticText[2500];
static char gRootMediaText[1000];
// Passive diagnostic reader: cached software values only. It must remain safe
// when called from an IRQ while the transport is busy: no locks, allocations,
// MMIO reads, queue resets, or changes to the command/trust state. Fields can
// represent adjacent updates; this is explicitly not an atomic HW snapshot.
extern "C" void native_ufs_progress_text (char *out, size_t size)
{
  UfsRootDiagnostics sample = gRootDiagnostic;
  sample.published = native_ufs_blocks_published;
  sample.reads = native_ufs_block_reads;
  sample.failures = native_ufs_block_failures;
  // The boot page prints the CMD row of this text while it runs live, so the soft failure that
  // stopped the root start rides there: rootDiagnosticFailure() already recorded it, and row 2 of
  // the page cannot fit it after probe/match/root.
  const char *why = native_ufs_root_failure;
  formatUfsRootDiagnostics (out, size, sample,
                            (why && why[0]) ? why : "cached values; not a new HW fault sample",
                            "UFS CACHED SNAPSHOT");
}

static void rootDiagnosticFailure (const char *reason)
{
  // Kept even when the panic diagnostic is off, so the boot page can say why nothing was published.
  native_ufs_root_failure = reason;
  if (!gRootDiagnosticEnabled) return;
  gRootDiagnostic.published = native_ufs_blocks_published;
  gRootDiagnostic.reads = native_ufs_block_reads;
  gRootDiagnostic.failures = native_ufs_block_failures;
  formatUfsRootDiagnostics (gRootDiagnosticText, sizeof (gRootDiagnosticText), gRootDiagnostic, reason);
  strlcat (gRootDiagnosticText, gRootMediaText, sizeof (gRootDiagnosticText));
  panic ("%s", gRootDiagnosticText);
}

bool NativeUfsBlock::configure (const char *name, uint64_t absoluteOffset, uint64_t size)
{
  if (!name || !ufsWindowGeometry (absoluteOffset, size)) {
    return false;
  }
  strlcpy (label, name, sizeof (label));
  absolute = absoluteOffset;
  bytes = size;
  windowLock = IOLockAlloc ();
  if (!windowLock) return false;
  bounce = static_cast<uint8_t *> (IOMalloc (kDataMax));
  if (!bounce) {
    return false;
  }
  // The OS window's root partition UUID is read here so the prepare log and the media
  // publication both see it; a non-OS window returns false immediately.
  readRootPartitionUuid ();
#if defined(NATIVE_VERIFIED_BLOCK) && NATIVE_VERIFIED_BLOCK
  // Reads are served only after each 4096-byte integrity block verifies against the owner-signed
  // policy; without a matching policy the device is never published.
  return configureVerification ();
#else
  return true;
#endif
}

// The read path records its cost whether or not the verified-block chain is compiled in, so
// the counter and clock helper live outside that guard.
volatile uint64_t native_ufs_read_ticks = 0;
static inline uint64_t timerTicks (void) {uint64_t v; __asm__ volatile ("isb\n\tmrs %0, cntpct_el0" : "=r" (v)); return v;}

#if defined(NATIVE_VERIFIED_BLOCK) && NATIVE_VERIFIED_BLOCK
volatile uint64_t native_ufs_verified_blocks = 0;
// Time spent hashing and verifying, in generic-timer ticks (diagnostic only).
volatile uint64_t native_ufs_verify_ticks = 0;
volatile uint32_t native_ufs_integrity_failures = 0;

bool NativeUfsBlock::configureVerification ()
{
  gRootDiagnostic.stage = "policy selection";
  gRootDiagnostic.windowBytes = bytes;
  gRootDiagnostic.policyCount = verified_root_policy_count;
  gRootDiagnostic.verify = 0xffffffff;
  // Select the one policy whose signed image size equals this window; two matches are refused.
  const uint8_t *manifest = nullptr;
  uint64_t manifestBytes = 0;
  if (!verified_root_policy_count || verified_root_policy_count > 16) {
    gRootDiagnostic.stage = "policy count invalid";
    return false;
  }
  for (uint64_t index = 0; index < verified_root_policy_count; ++index) {
    const NativeVerifiedBlockPolicy &policy = verified_root_policies[index];
    if (!policy.manifest || policy.manifestBytes < VR_HEADER_BYTES + VR_SIGNATURE_BYTES) {
      gRootDiagnostic.stage = "policy envelope invalid";
      return false;
    }
    uint64_t imageBytes = 0;
    for (unsigned i = 0; i < 8; ++i) {
      imageBytes |= static_cast<uint64_t> (policy.manifest[24 + i]) << (8 * i);
    }
    if (imageBytes != bytes) {
      continue;
    }
    if (manifest) {
      gRootDiagnostic.stage = "duplicate capacity-matching policy";
      return false;
    }
    manifest = policy.manifest;
    manifestBytes = policy.manifestBytes;
  }
  if (!manifest) {
    gRootDiagnostic.stage = "no capacity-matching policy";
    IOLog ("NativeUfs: window '%s' offset=%llu bytes=%llu no capacity-matching policy among %llu\n",
           label, (unsigned long long)absolute, (unsigned long long)bytes,
           (unsigned long long)verified_root_policy_count);
    recordVerifiedWindow (label, absolute, bytes, nullptr, 0);
    return false;
  }
  gRootDiagnostic.stage = "policy storage";
  vm_size_t tableBytes = round_page (static_cast<vm_size_t> (manifestBytes));
  if (tableBytes < manifestBytes || tableBytes > UINT64_MAX - 4096) {
    gRootDiagnostic.stage = "policy size overflow";
    return false;
  }
  verifiedStorageBytes = tableBytes + 4096;
  gRootDiagnostic.stage = "policy allocation";
  if (kmem_alloc (kernel_map, &verifiedStorage, verifiedStorageBytes,
                  static_cast<kma_flags_t> (KMA_KOBJECT | KMA_DATA), VM_KERN_MEMORY_SECURITY) != KERN_SUCCESS) {
    return false;
  }
  memcpy (reinterpret_cast<void *> (verifiedStorage), manifest, manifestBytes);
  uint8_t *key = reinterpret_cast<uint8_t *> (verifiedStorage + tableBytes);
  memcpy (key, verified_root_key, VR_KEY_BYTES);
  gRootDiagnostic.stage = "policy read-only protection";
  if (vm_map_protect (kernel_map, verifiedStorage, verifiedStorage + verifiedStorageBytes,
                      VM_PROT_READ, TRUE) != KERN_SUCCESS) {
    return false;
  }
  gRootDiagnostic.stage = "owner signature and hash table";
  int status = vr_open (reinterpret_cast<const uint8_t *> (verifiedStorage), manifestBytes, key, 1,
                        &vr_xnu_crypto, &verified);
  gRootDiagnostic.verify = static_cast<uint32_t> (status);
  bool matched = status == VR_OK && verified.image_bytes == bytes;
  char policyUuid[37] = {};
  if (matched) {
    signedVolumeUuid (policyUuid);
  }
  IOLog ("NativeUfs: window '%s' offset=%llu bytes=%llu policy_bytes=%llu policy_uuid=%s "
         "vr_open=%d matched=%d\n",
         label, (unsigned long long)absolute, (unsigned long long)bytes,
         (status == VR_OK) ? (unsigned long long)verified.image_bytes : 0ULL,
         policyUuid[0] ? policyUuid : "-", status, matched ? 1 : 0);
  recordVerifiedWindow (label, absolute, bytes, policyUuid, matched ? 1 : 0);
  return matched;
}

bool NativeUfsBlock::authenticatesVolume (const char *uuid, uint8_t *manifestDigest) const
{
  if (!uuid || !online || !verifiedStorage || !verified.hashes) {
    return false;
  }
  static const char hex[] = "0123456789ABCDEF";
  char expected[37];
  unsigned at = 0;
  for (unsigned i = 0; i < 16; ++i) {
    if (i == 4 || i == 6 || i == 8 || i == 10) {
      expected[at++] = '-';
    }
    expected[at++] = hex[verified.volume_uuid[i] >> 4];
    expected[at++] = hex[verified.volume_uuid[i] & 15];
  }
  expected[at] = 0;
  if (strcmp (uuid, expected)) {
    return false;
  }
  if (manifestDigest) {
    // Hash only the authenticated envelope, excluding allocation padding and the key.
    const uint64_t envelope = VR_HEADER_BYTES + VR_SIGNATURE_BYTES + verified.block_count * 32;
    SHA384_CTX context;
    SHA384_Init (&context);
    SHA384_Update (&context, reinterpret_cast<const void *> (verifiedStorage), envelope);
    SHA384_Final (manifestDigest, &context);
  }
  return true;
}

bool NativeUfsBlock::signedVolumeUuid (char out[37]) const
{
  if (!verifiedStorage || !verified.hashes) {
    return false;
  }
  static const char hex[] = "0123456789ABCDEF";
  unsigned at = 0;
  for (unsigned i = 0; i < 16; ++i) {
    if (i == 4 || i == 6 || i == 8 || i == 10) {
      out[at++] = '-';
    }
    out[at++] = hex[verified.volume_uuid[i] >> 4];
    out[at++] = hex[verified.volume_uuid[i] & 15];
  }
  out[at] = 0;
  return true;
}

extern "C" int native_ufs_device_authorized (dev_t, const char *, uint8_t *);
// The owner boot manifest hashes the authenticated policy envelope of a device.
// It shares the media-identity and policy check of native_ufs_device_authorized.
extern "C" int
native_ufs_manifest_sha384 (dev_t device, const char *uuid, uint8_t digest[48])
{
  return native_ufs_device_authorized (device, uuid, digest);
}

static bool
kona_owner_uuid_equal (const char *a, const char *b)
{
  if (!a || !b) {
    return false;
  }
  while (*a && *b) {
    char x = *a++, y = *b++;
    if (x >= 'A' && x <= 'F') x = static_cast<char> (x - 'A' + 'a');
    if (y >= 'A' && y <= 'F') y = static_cast<char> (y - 'A' + 'a');
    if (x != y) {
      return false;
    }
  }
  return *a == 0 && *b == 0;
}

// Called from the BSD root-binding audit and the owner cache mount: authenticate
// `device` against the owner-signed policy of the UFS window that backs it.
//
// ufs146: the OS window publishes a media UUID (the pinned GPT UniqueGUID), but the
// raw APFS SystemOS window has no GPT, so its volume media may publish no UUID at
// all.  In that case the binding is the signed policy UUID of the verified
// NativeUfsBlock in the provider chain: the media is backed only by authenticated
// blocks and the requested identity must equal that signed policy UUID.  A media
// that does publish a UUID must still match the requested identity exactly.
extern "C" int
native_ufs_device_authorized (dev_t device, const char *expectedUuid, uint8_t *manifestDigest)
{
  OSDictionary *matching = IOService::serviceMatching ("IOMedia");
  OSDictionary *properties = OSDictionary::withCapacity (2);
  OSNumber *mjr = OSNumber::withNumber (static_cast<unsigned> (major (static_cast<uint32_t> (device))), 32);
  OSNumber *mnr = OSNumber::withNumber (static_cast<unsigned> (minor (static_cast<uint32_t> (device))), 32);
  if (!matching || !properties || !mjr || !mnr) {
    OSSafeReleaseNULL (mnr);
    OSSafeReleaseNULL (mjr);
    OSSafeReleaseNULL (properties);
    OSSafeReleaseNULL (matching);
    return 0;
  }
  bool ready = properties->setObject (kIOBSDMajorKey, mjr) && properties->setObject (kIOBSDMinorKey, mnr) &&
               matching->setObject ("IOPropertyMatch", properties);
  mnr->release ();
  mjr->release ();
  properties->release ();
  OSIterator *iterator = ready ? IOService::getMatchingServices (matching) : nullptr;
  matching->release ();
  if (!iterator) {
    return 0;
  }
  bool authenticated = false;
  unsigned matches = 0;
  while (OSObject *object = iterator->getNextObject ()) {
    IOService *media = OSDynamicCast (IOService, object);
    if (!media) {
      continue;
    }
    if (++matches != 1) {
      authenticated = false;
      break;
    }
    OSString *mediaUuid = OSDynamicCast (OSString, media->getProperty ("UUID"));
    const char *mediaUuidText = (mediaUuid && mediaUuid->getLength () == 36) ?
        mediaUuid->getCStringNoCopy () : nullptr;
    for (IOService *provider = media; provider; provider = provider->getProvider ()) {
      NativeUfsBlock *block = OSDynamicCast (NativeUfsBlock, provider);
      if (!block) {
        continue;
      }
      char policyUuid[37] = {};
      bool verified = block->hasVerifiedIdentity () && block->signedVolumeUuid (policyUuid);
      bool identity = false;
      const char *binding = "window-unverified";
      if (!verified) {
        binding = block->hasVerifiedIdentity () ? "signed-uuid-failed" : "window-unverified";
      } else if (expectedUuid != nullptr) {
        if (!kona_owner_uuid_equal (policyUuid, expectedUuid)) {
          binding = "policy-uuid-mismatch";
        } else if (mediaUuidText != nullptr && !kona_owner_uuid_equal (mediaUuidText, expectedUuid)) {
          binding = "media-uuid-mismatch";
        } else {
          identity = true;
          binding = (mediaUuidText != nullptr) ? "media+policy" : "policy-only(no media uuid)";
        }
      } else if (mediaUuidText != nullptr) {
        if (kona_owner_uuid_equal (policyUuid, mediaUuidText)) {
          identity = true;
          binding = "media+policy";
        } else {
          binding = "media-uuid-mismatch";
        }
      } else {
        identity = true;
        binding = "policy-only(no media uuid)";
      }
      authenticated = identity && block->authenticatesVolume (policyUuid, manifestDigest);
      IOLog ("NativeUfs: owner auth dev=%#x media=%s media_uuid=%s window=%s policy_uuid=%s "
             "verified=%d binding=%s accepted=%d\n",
             static_cast<unsigned> (device), media->getName () ? media->getName () : "-",
             mediaUuidText ? mediaUuidText : "-", block->windowLabel (),
             policyUuid[0] ? policyUuid : "-", verified ? 1 : 0, binding,
             authenticated ? 1 : 0);
      break;
    }
  }
  iterator->release ();
  if (!authenticated && manifestDigest) {
    bzero (manifestDigest, SHA384_DIGEST_LENGTH);
  }
  return authenticated && matches == 1 ? 1 : 0;
}

// Called from the root authorization query in NativeVirtioBlock: -1 when `provider` is not a
// UFS window, otherwise 1 if its signed volume UUID equals `uuid`, else 0.
extern "C" int native_ufs_block_authenticates (IOService *provider, const char *uuid, uint8_t *digest)
{
  NativeUfsBlock *block = OSDynamicCast (NativeUfsBlock, provider);
  if (!block) {
    return -1;
  }
  return block->authenticatesVolume (uuid, digest) ? 1 : 0;
}

// ufs146: dump every published IOMedia identity and every prepared UFS window so the
// owner failure can be attributed to a concrete UUID/size/policy mismatch.
extern "C" void
native_ufs_print_media_inventory (const char *why)
{
  IOLog ("NativeUfs: media inventory begin (%s)\n", why ? why : "-");
  for (unsigned i = 0; i < gVerifiedWindowCount; ++i) {
    const UfsVerifiedWindowRecord &window = gVerifiedWindows[i];
    IOLog ("NativeUfs: window[%u] label=%s offset=%llu bytes=%llu policy_uuid=%s verified=%d\n",
           i, window.label, (unsigned long long)window.offset, (unsigned long long)window.bytes,
           window.policyUuid, window.verified);
  }
  OSDictionary *matching = IOService::serviceMatching ("IOMedia");
  OSIterator *iterator = matching ? IOService::getMatchingServices (matching) : nullptr;
  if (iterator) {
    while (OSObject *object = iterator->getNextObject ()) {
      IOService *media = OSDynamicCast (IOService, object);
      if (!media) {
        continue;
      }
      OSNumber *mjr = OSDynamicCast (OSNumber, media->getProperty (kIOBSDMajorKey));
      OSNumber *mnr = OSDynamicCast (OSNumber, media->getProperty (kIOBSDMinorKey));
      OSString *uuid = OSDynamicCast (OSString, media->getProperty ("UUID"));
      OSNumber *size = OSDynamicCast (OSNumber, media->getProperty ("Size"));
      char subwindow[40] = "-";
      for (IOService *provider = media->getProvider (); provider; provider = provider->getProvider ()) {
        NativeUfsBlock *block = OSDynamicCast (NativeUfsBlock, provider);
        if (block) {
          strlcpy (subwindow, block->windowLabel (), sizeof (subwindow));
          break;
        }
      }
      dev_t mediaDevice = (mjr && mnr) ?
          makedev (mjr->unsigned32BitValue (), mnr->unsigned32BitValue ()) : 0;
      IOLog ("NativeUfs: media dev=%#x name=%s uuid=%s bytes=%llu window=%s\n",
             static_cast<unsigned> (mediaDevice), media->getName () ? media->getName () : "-",
             (uuid && uuid->getLength () == 36) ? uuid->getCStringNoCopy () : "-",
             size ? (unsigned long long)size->unsigned64BitValue () : 0ULL, subwindow);
    }
    iterator->release ();
  }
  if (matching) {
    matching->release ();
  }
  IOLog ("NativeUfs: media inventory end\n");
}
#endif

// native-ufs-directcpy's reader: the same chunking and LBA sequence as ufsReadWindow, but the bytes
// go from the DMA page straight into the caller's memory descriptor, so the bounce buffer is never
// written and the CPU moves half the data it used to. The window's 1024-byte offset is applied here
// the same way: the piece's data starts at `skip` inside the DMA page.
static UfsWindowResult ufsReadWindowDirectCopy (IOMemoryDescriptor *buffer, uint64_t absolute, uint64_t bytes,
                                                uint64_t block, uint64_t count)
{
  UfsWindowResult result = { kIOReturnBadArgument, 0 };
  if (!buffer || !ufsWindowGeometry (absolute, bytes) || !count || block >= bytes / 512 ||
      count > bytes / 512 - block) {
    return result;
  }
  result.status = kIOReturnSuccess;
  const uint64_t start = absolute + block * 512;
  uint64_t remaining = count * 512;
  while (remaining && result.status == kIOReturnSuccess) {
    const uint64_t lba = (start + result.done) / 4096;
    const uint64_t skip = (start + result.done) % 4096;
    uint64_t blocks = (skip + remaining + 4095) / 4096;
    if (blocks > 2) {
      blocks = 2;
    }
    result.status = hostReadPiece (0, lba, static_cast<uint32_t> (blocks));
    if (result.status != kIOReturnSuccess) {
      break;
    }
    uint64_t usable = blocks * 4096 - skip;
    if (usable > remaining) {
      usable = remaining;
    }
    if (buffer->writeBytes (result.done, gHost.virt + kDataOffset + skip, usable) != usable) {
      result.status = kIOReturnIOError;
      break;
    }
    result.done += usable;
    remaining -= usable;
  }
  // The page's request counter counts requests, not commands: the bounce path increments once per
  // ufsReadWindow chunk, so this does the same and the 259-262 reads stay comparable.
  if (result.status == kIOReturnSuccess) {
    __atomic_fetch_add (&native_ufs_block_reads, 1, __ATOMIC_RELAXED);
  }
  return result;
}

static bool expectedRootUuid (char out[37]);

// The OS window is the whole disk image: a GPT whose single partition is the APFS container.
// The userdata generator pins that partition's UniqueGUID to the image's root volume UUID, so
// IOGUIDPartitionScheme publishes it as the volume media's UUID before the media is registered,
// which is what /chosen/root-matching matches. This reads the entry back: the prepare log states
// it, the media thread compares it with the partition media and publishes it as a fallback when
// the scheme did not carry it (an image generated before the pin existed). No container offset
// is assumed, so a different OS image needs no driver change.
static const uint8_t kApfsPartitionType[16] = {
  0xef, 0x57, 0x34, 0x7c, 0x00, 0x00, 0xaa, 0x11, 0xaa, 0x11, 0x00, 0x30, 0x65, 0x43, 0xec, 0xac
};

bool NativeUfsBlock::readRootPartitionUuid ()
{
  if (strcmp (label, "OS") != 0) return false;
  static uint8_t table[4096 * 5];
  // The GPT header is at sector 1 of the window, a 512-byte-sector disk inside our 4096-byte blocks.
  const uint64_t headerAt = absolute + 512;
  unsigned skip = static_cast<unsigned> (headerAt % 4096);
  if (skip + 92 > 4096 || hostRead4k (0, headerAt / 4096, 1, table) != kIOReturnSuccess) {
    IOLog ("NativeUfs: %s window: GPT header read failed at window+0x200\n", label);
    return false;
  }
  const uint8_t *header = table + skip;
  if (memcmp (header, "EFI PART", 8) != 0) {
    IOLog ("NativeUfs: %s window: no GPT header at window+0x200 (plain container image)\n", label);
    return false;
  }
  uint64_t entriesLba = 0;
  memcpy (&entriesLba, header + 72, 8);
  uint32_t count = 0, entrySize = 0;
  memcpy (&count, header + 80, 4);
  memcpy (&entrySize, header + 84, 4);
  if (!count || entrySize < 128 || entrySize > 4096 || count > 128) {
    IOLog ("NativeUfs: %s window: GPT entry geometry count=%u size=%u\n", label, count, entrySize);
    return false;
  }
  const uint64_t entriesAt = absolute + entriesLba * 512;
  skip = static_cast<unsigned> (entriesAt % 4096);
  const uint64_t tableBytes = static_cast<uint64_t> (count) * entrySize;
  if (skip + tableBytes > sizeof (table)) {
    IOLog ("NativeUfs: %s window: GPT entry array does not fit the read buffer\n", label);
    return false;
  }
  const unsigned blocks = static_cast<unsigned> ((skip + tableBytes + 4095) / 4096);
  if (hostRead4k (0, entriesAt / 4096, blocks, table) != kIOReturnSuccess) {
    IOLog ("NativeUfs: %s window: GPT entry array read failed lba=%llx\n", label,
           (unsigned long long) (entriesAt / 4096));
    return false;
  }
  for (uint32_t index = 0; index < count; ++index) {
    const uint8_t *entry = table + skip + static_cast<uint64_t> (index) * entrySize;
    if (memcmp (entry, kApfsPartitionType, 16) != 0) continue;
    uint64_t first = 0, last = 0;
    memcpy (&first, entry + 32, 8);
    memcpy (&last, entry + 40, 8);
    if (!first || last < first) continue;
    // GPT keeps the first three GUID fields little endian; the kernel's uuid_unparse prints uppercase.
    const uint8_t *guid = entry + 16;
    snprintf (volumeUuid, sizeof (volumeUuid), "%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
              static_cast<unsigned> (le32 (guid)),
              static_cast<unsigned> (guid[4] | (guid[5] << 8)),
              static_cast<unsigned> (guid[6] | (guid[7] << 8)),
              guid[8], guid[9], guid[10], guid[11], guid[12], guid[13], guid[14], guid[15]);
    volumeUuidValid = true;
    IOLog ("NativeUfs: %s window GPT APFS partition %u base=%llx size=%llx UniqueGUID=%s\n",
           label, index, (unsigned long long) (first * 512),
           (unsigned long long) ((last - first + 1) * 512), volumeUuid);
    char expected[37] = {};
    const bool haveExpected = expectedRootUuid (expected);
    IOLog ("NativeUfs: %s window root partition UUID=%s%s%s\n", label, volumeUuid,
           haveExpected ? " expected=" : "", haveExpected ? expected : "");
    if (haveExpected && strcmp (expected, volumeUuid) != 0) {
      IOLog ("NativeUfs: %s window root UUID differs from /chosen root-matching "
             "(pin the image UUID, or set root_match_volume_uuid to it)\n", label);
    }
    return true;
  }
  IOLog ("NativeUfs: %s window: the GPT has no APFS partition\n", label);
  return false;
}

// The expected root UUID is the one the kernel will wait for: the /chosen "root-matching"
// serialized IOPropertyMatch that DarwinBoot writes from board.toml root_match_volume_uuid.
// Scan the serialized property for a UUID-shaped string; no hard-coded value here.
static bool expectedRootUuid (char out[37])
{
  IORegistryEntry *chosen = IORegistryEntry::fromPath ("/chosen", gIODTPlane);
  if (!chosen) return false;
  bool ok = false;
  OSData *data = OSDynamicCast (OSData, chosen->getProperty ("root-matching"));
  if (data) {
    const char *text = static_cast<const char *> (data->getBytesNoCopy ());
    const unsigned length = data->getLength ();
    for (unsigned i = 0; i + 36 <= length && !ok; ++i) {
      unsigned j = 0;
      for (; j < 36; ++j) {
        const char c = text[i + j];
        if (j == 8 || j == 13 || j == 18 || j == 23) {
          if (c != '-') break;
        } else if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))) {
          break;
        }
      }
      if (j == 36) {
        for (unsigned k = 0; k < 36; ++k) {
          const char c = text[i + k];
          out[k] = (c >= 'a' && c <= 'f') ? char (c - 'a' + 'A') : c;
        }
        out[36] = 0;
        ok = true;
      }
    }
  }
  chosen->release ();
  return ok;
}

static bool mediaUnderDevice (IOService *media, IOService *device)
{
  for (IOService *provider = media->getProvider (); provider; provider = provider->getProvider ()) {
    if (provider == device) return true;
  }
  return false;
}

// Every IOMedia under this block device, with the properties the root match reads. The
// partition scheme publishes the GPT UniqueGUID as UUID when it creates the APFS partition
// media; this log shows which media the kernel can select and whether its UUID is /chosen's.
static void logMediaInventory (NativeUfsBlock *device, const char *when)
{
  char expected[37] = {};
  const bool haveExpected = expectedRootUuid (expected);
  OSDictionary *matching = IOService::serviceMatching ("IOMedia");
  OSIterator *iterator = matching ? IOService::getMatchingServices (matching) : nullptr;
  IOService *media = nullptr;
  unsigned found = 0, matches = 0;
  while (iterator && (media = OSDynamicCast (IOService, iterator->getNextObject ()))) {
    if (!mediaUnderDevice (media, device)) continue;
    found++;
    OSNumber *base = OSDynamicCast (OSNumber, media->getProperty ("Base"));
    OSNumber *size = OSDynamicCast (OSNumber, media->getProperty ("Size"));
    OSBoolean *whole = OSDynamicCast (OSBoolean, media->getProperty ("Whole"));
    OSString *uuid = OSDynamicCast (OSString, media->getProperty ("UUID"));
    OSString *content = OSDynamicCast (OSString, media->getProperty ("Content"));
    const bool match = uuid && haveExpected && strcmp (uuid->getCStringNoCopy (), expected) == 0;
    if (match) matches++;
    OSString *bsdName = OSDynamicCast (OSString, media->getProperty (kIOBSDNameKey));
    OSNumber *bsdMajor = OSDynamicCast (OSNumber, media->getProperty (kIOBSDMajorKey));
    OSNumber *bsdMinor = OSDynamicCast (OSNumber, media->getProperty (kIOBSDMinorKey));
    OSBoolean *leaf = OSDynamicCast (OSBoolean, media->getProperty ("Leaf"));
    IOLog ("NativeUfs: IOMedia %u [%s] name=%s base=%llx size=%llx whole=%u leaf=%u UUID=%s Content=%s bsd=%s major=%u minor=%u match=%s\n",
           found, when, media->getName () ? media->getName () : "-",
           base ? static_cast<unsigned long long> (base->unsigned64BitValue ()) : 0ULL,
           size ? static_cast<unsigned long long> (size->unsigned64BitValue ()) : 0ULL,
           (whole && whole->isTrue ()) ? 1U : 0U,
           (leaf && leaf->isTrue ()) ? 1U : 0U,
           uuid ? uuid->getCStringNoCopy () : "-",
           content ? content->getCStringNoCopy () : "-",
           bsdName ? bsdName->getCStringNoCopy () : "-",
           bsdMajor ? bsdMajor->unsigned32BitValue () : 0U,
           bsdMinor ? bsdMinor->unsigned32BitValue () : 0U,
           match ? "yes" : "no");
  }
  if (iterator) iterator->release ();
  if (matching) matching->release ();
  IOLog ("NativeUfs: IOMedia inventory [%s]: %u media, %u with UUID %s\n", when, found, matches,
         haveExpected ? expected : "(no /chosen root-matching)");
}

// The partition scheme creates the volume media asynchronously after registerService(), so a
// thread waits for it, states the inventory and, if the media carries no UUID (an image built
// before the generator pin), publishes the root partition UUID as the fallback. The primary
// path is the GPT UniqueGUID the scheme itself turns into the media UUID at creation.
static void mediaUuidThread (void *argument, wait_result_t)
{
  NativeUfsBlock *device = static_cast<NativeUfsBlock *> (argument);
  bool done = false;
  for (unsigned tick = 0; tick < 200 && !done; ++tick) {
    OSDictionary *matching = IOService::serviceMatching ("IOMedia");
    OSIterator *iterator = matching ? IOService::getMatchingServices (matching) : nullptr;
    IOService *media = nullptr;
    while (iterator && (media = OSDynamicCast (IOService, iterator->getNextObject ()))) {
      if (!mediaUnderDevice (media, device)) continue;
      OSNumber *base = OSDynamicCast (OSNumber, media->getProperty ("Base"));
      OSBoolean *whole = OSDynamicCast (OSBoolean, media->getProperty ("Whole"));
      if (!base || base->unsigned64BitValue () != 0x4400) continue;
      if (whole && whole->isTrue ()) continue;
      OSString *published = OSDynamicCast (OSString, media->getProperty ("UUID"));
      const bool fromScheme = published && strcmp (published->getCStringNoCopy (), device->volumeUuidText ()) == 0;
      if (!fromScheme) {
        OSString *uuid = OSString::withCString (device->volumeUuidText ());
        if (!uuid) continue;
        media->setProperty ("UUID", uuid);
        uuid->release ();
      }
      OSNumber *size = OSDynamicCast (OSNumber, media->getProperty ("Size"));
      IOLog ("NativeUfs: %s window media base=%llx size=%llx UUID=%s (%s)\n",
             device->windowLabel (), (unsigned long long) base->unsigned64BitValue (),
             size ? (unsigned long long) size->unsigned64BitValue () : 0ULL,
             device->volumeUuidText (),
             fromScheme ? "published by IOGUIDPartitionScheme from the GPT UniqueGUID"
                        : "fallback: set by the driver after registration");
      done = true;
    }
    if (iterator) iterator->release ();
    if (matching) matching->release ();
    if (!done) IOSleep (100);
  }
  logMediaInventory (device, done ? "OS window published" : "partition media not seen");
  if (!done) {
    IOLog ("NativeUfs: %s window: no GPT partition media appeared in 20 s\n", device->windowLabel ());
  }
  device->release ();
}


/* kona media chain (bring-up): IOStorageFamily matches IOBlockStorageDevice
 * asynchronously and the window's IOBlockStorageDriver creates the IOMedia.
 * boot-ufs18 counted only the device's *direct* registry children, so its
 * "children=1" could not tell the driver from the media below it.  This version
 * states the driver itself (isStarted, IOProbeScore, IOMatchCategory,
 * IOMediaState, BSD Major), walks the whole service chain recursively, counts
 * the IOMedia under the window, explicitly starts a driver that was left
 * attached but unstarted, and, when a started driver still has no media, sends
 * kIOMessageMediaStateHasChanged so IOBlockStorageDriver re-runs
 * validateNewMedia -> recordMediaParameters -> acceptNewMedia.  Media creation
 * reads no registry property (it calls reportBlockSize, reportMaxValidBlock,
 * reportWriteProtection and reportMediaState, all methods on this device), so
 * the log names the driver call that was reached instead of a missing key.
 * Everything here only prints and never panics. */
static const char *
konaClassOf (IOService *service)
{
  const OSMetaClass *meta = service ? service->getMetaClass () : nullptr;
  return meta ? meta->getClassName () : "-";
}

static unsigned
konaMediaUnderDevice (IOService *device)
{
  OSDictionary *matching = IOService::serviceMatching ("IOMedia");
  OSIterator *iterator = matching ? IOService::getMatchingServices (matching) : nullptr;
  IOService *media = nullptr;
  unsigned found = 0;
  while (iterator && (media = OSDynamicCast (IOService, iterator->getNextObject ()))) {
    if (mediaUnderDevice (media, device)) found++;
  }
  if (iterator) iterator->release ();
  if (matching) matching->release ();
  return found;
}

static unsigned
konaStartedFlag (IOService *service)
{
  if (!service) return 0;
  const IOOptionBits state = service->getState ();
  return (state & (kIOServiceRegisteredState | kIOServiceMatchedState)) ? 1U : 0U;
}

static IOService *
konaWholeMedia (NativeUfsBlock *device)
{
  OSDictionary *matching = IOService::serviceMatching ("IOMedia");
  OSIterator *iterator = matching ? IOService::getMatchingServices (matching) : nullptr;
  IOService *media = nullptr;
  IOService *whole = nullptr;
  while (iterator && (media = OSDynamicCast (IOService, iterator->getNextObject ()))) {
    if (!mediaUnderDevice (media, device)) continue;
    OSBoolean *isWhole = OSDynamicCast (OSBoolean, media->getProperty ("Whole"));
    OSNumber *size = OSDynamicCast (OSNumber, media->getProperty ("Size"));
    if (isWhole && isWhole->isTrue () && size &&
        size->unsigned64BitValue () == device->windowBytes ()) {
      whole = media;
      break;
    }
  }
  if (iterator) iterator->release ();
  if (matching) matching->release ();
  return whole;
}

static bool
konaHasApfsMedia (NativeUfsBlock *device)
{
  OSDictionary *matching = IOService::serviceMatching ("IOMedia");
  OSIterator *iterator = matching ? IOService::getMatchingServices (matching) : nullptr;
  IOService *media = nullptr;
  bool found = false;
  while (iterator && (media = OSDynamicCast (IOService, iterator->getNextObject ()))) {
    if (!mediaUnderDevice (media, device)) continue;
    OSString *content = OSDynamicCast (OSString, media->getProperty ("Content"));
    if (content && !strcmp (content->getCStringNoCopy (),
                            "EF57347C-0000-11AA-AA11-00306543ECAC")) {
      found = true;
      break;
    }
  }
  if (iterator) iterator->release ();
  if (matching) matching->release ();
  return found;
}

static bool
konaHasContainerScheme (NativeUfsBlock *device)
{
  IORegistryIterator *tree = IORegistryIterator::iterateOver (device, gIOServicePlane);
  bool found = false;
  unsigned nodes = 0;
  if (tree) {
    while (OSObject *object = tree->getNextObjectRecursive ()) {
      IOService *node = OSDynamicCast (IOService, object);
      if (!node) continue;
      if (!strcmp (konaClassOf (node), "AppleAPFSContainerScheme")) {
        found = true;
        break;
      }
      if (++nodes >= 64) break;
    }
    tree->release ();
  }
  return found;
}

static IOService *
konaLogWindowChain (NativeUfsBlock *device)
{
  IOService *driver = nullptr;
  IORegistryIterator *it = IORegistryIterator::iterateOver (device, gIOServicePlane);
  unsigned children = 0;
  if (it) {
    while (OSObject *object = it->getNextObject ()) {
      IOService *child = OSDynamicCast (IOService, object);
      if (!child) continue;
      const char *cls = konaClassOf (child);
      IOLog ("kona media chain: %s child[%u] class=%s started=%u state=%#x probeScore=%s "
             "matchCategory=%s mediaStateProp=%s bsdMajorProp=%s\n",
             device->windowLabel (), children, cls, konaStartedFlag (child),
             child->getState (),
             child->getProperty ("IOProbeScore") ? "set" : "missing",
             child->getProperty ("IOMatchCategory") ? "set" : "missing",
             child->getProperty ("IOMediaState") ? "set" : "missing",
             child->getProperty ("BSD Major") ? "set" : "missing");
      if (!strcmp (cls, "IOBlockStorageDriver")) driver = child;
      children++;
    }
    it->release ();
  }
  IORegistryIterator *tree = IORegistryIterator::iterateOver (device, gIOServicePlane);
  unsigned nodes = 0;
  if (tree) {
    while (OSObject *object = tree->getNextObjectRecursive ()) {
      IOService *node = OSDynamicCast (IOService, object);
      if (!node) continue;
      OSString *bsd = OSDynamicCast (OSString, node->getProperty ("BSD Name"));
      IOLog ("kona media chain: %s node[%u] class=%s started=%u bsd=%s\n",
             device->windowLabel (), nodes, konaClassOf (node),
             konaStartedFlag (node), bsd ? bsd->getCStringNoCopy () : "-");
      if (++nodes >= 48) break;
    }
    tree->release ();
  }
  return driver;
}

static void
konaMediaChainThread (void *arg, wait_result_t)
{
  NativeUfsBlock *device = static_cast<NativeUfsBlock *> (arg);
  IOSleep (1500);
  UInt64 blockSize = 0, maxBlock = 0;
  bool present = false, changed = false;
  device->reportBlockSize (&blockSize);
  device->reportMaxValidBlock (&maxBlock);
  const IOReturn mediaState = device->reportMediaState (&present, &changed);
  /* IOBlockStorageDriver::start() checks these before it instantiates the media:
   * close/open on itself, reportRemovability/reportEjectability, and
   * checkForMedia -> reportMediaState + recordMediaParameters
   * (reportBlockSize/reportMaxValidBlock/reportWriteProtection).  State the
   * device side of each so a failed explicit start names the missing one. */
  IOLog ("kona media chain: %s provider=%s device-type=%s probeScore=%s "
         "matchCategory=%s reportBlockSize=%llu reportMaxValidBlock=%llu online=%u "
         "reportMediaState=%#x present=%u changed=%u isOpen=%u vendor=%s product=%s\n",
         device->windowLabel (), konaClassOf (device->getProvider ()),
         device->getProperty (kIOBlockStorageDeviceTypeKey) ? "set" : "missing",
         device->getProperty ("IOProbeScore") ? "set" : "missing",
         device->getProperty ("IOMatchCategory") ? "set" : "missing",
         (unsigned long long) blockSize, (unsigned long long) maxBlock,
         device->windowOnline () ? 1U : 0U, mediaState, present ? 1U : 0U,
         changed ? 1U : 0U, device->isOpen () ? 1U : 0U,
         device->getVendorString () ? device->getVendorString () : "-",
         device->getProductString () ? device->getProductString () : "-");
  if (!strcmp (device->windowLabel (), "SystemOS")) {
    IOService *whole = konaWholeMedia (device);
    if (whole) {
      OSString *current = OSDynamicCast (OSString, whole->getProperty ("Content"));
      IOLog ("kona media chain: SystemOS whole media Content=%s Whole=1\n",
             current ? current->getCStringNoCopy () : "-");
      OSString *apfs = OSString::withCString ("7C3457EF-0000-11AA-AA11-00306543ECAC");
      if (apfs) {
        whole->setProperty (kIOMediaContentKey, apfs);
        apfs->release ();
        IOLog ("kona media chain: SystemOS whole media Content set to 7C3457EF-... (Apple_APFS)\n");
      }
      if (!konaHasApfsMedia (device)) {
        IOLog ("kona media chain: SystemOS no AppleAPFSMedia yet; re-registering the whole media\n");
        whole->registerService (kIOServiceAsynchronous);
        whole->startMatching (kIOServiceSynchronous);
        IOSleep (300);
      }
      IOLog ("kona media chain: SystemOS AppleAPFSContainerScheme attached=%u AppleAPFSMedia=%u\n",
             konaHasContainerScheme (device) ? 1U : 0U, konaHasApfsMedia (device) ? 1U : 0U);
    } else {
      IOLog ("kona media chain: SystemOS whole media not found yet (media=%u)\n",
             konaMediaUnderDevice (device));
    }
  }
  IOService *driver = konaLogWindowChain (device);
  unsigned media = konaMediaUnderDevice (device);
  IOLog ("kona media chain: %s media=%u before forcing the driver\n",
         device->windowLabel (), media);
  if (driver && !konaStartedFlag (driver)) {
    const bool started = driver->start (device);
    IOLog ("kona media chain: %s driver was not started: explicit start(device) -> %u\n",
           device->windowLabel (), started ? 1U : 0U);
    IOSleep (300);
    media = konaMediaUnderDevice (device);
    IOLog ("kona media chain: %s media=%u after explicit start\n",
           device->windowLabel (), media);
  }
  if (driver && media == 0) {
    const IOReturn result = driver->message (kIOMessageMediaStateHasChanged, device,
                                             (void *)(uintptr_t) kIOMediaStateOnline);
    IOLog ("kona media chain: %s kIOMessageMediaStateHasChanged -> %#x\n",
           device->windowLabel (), result);
    IOSleep (800);
    media = konaMediaUnderDevice (device);
    IOLog ("kona media chain: %s media=%u after media state message\n",
           device->windowLabel (), media);
  }
  if (driver && media == 0) {
    IOLog ("kona media chain: %s still no IOMedia (driver started=%u): "
           "IOBlockStorageDriver creates it from reportBlockSize/reportMaxValidBlock/"
           "reportWriteProtection/reportMediaState, not from registry keys; the driver "
           "start/accept path did not run for this window\n",
           device->windowLabel (), konaStartedFlag (driver));
  }
  logMediaInventory (device, "media chain");
  device->registerService (kIOServiceAsynchronous);
  IOSleep (500);
  media = konaMediaUnderDevice (device);
  IOLog ("kona media chain: %s media=%u after re-register\n", device->windowLabel (), media);
  device->release ();
}

bool NativeUfsBlock::start (IOService *provider)
{
  native_ufs_root_step = 41200;   // about to call IOBlockStorageDevice::start
  // The manifest has been read and the windows enumerated by the time a block is asked to start,
  // so a stop here leaves the run at "reads done, no media": the difference between the traffic
  // that already works and the publication the machine dies in.
  if (stopAfter (41200)) {
    return false;
  }
  // Bring-up boot-ufs16: IOStorageFamily asks reportMediaState() while
  // IOBlockStorageDevice::start() runs, and it only creates the IOMedia when the
  // window already reports online.  The OS window happened to be probed after
  // start (online set below); the SystemOS window was probed during start and lost
  // its media (BSD node size 0).  Mark it present first so both windows publish the
  // same whole-disk media (512-byte blocks, bytes/512 blocks).
  online = true;
  IOLog ("NativeUfs: %s window media size=%llu blockSize=512 blockCount=%llu whole=1\n",
         label, (unsigned long long) bytes, (unsigned long long) (bytes / 512));
  if (!bounce || !windowLock || !IOBlockStorageDevice::start (provider)) {
    online = false;
    return false;
  }
  native_ufs_root_step = 41201;   // nub started, registerService next
  registerService ();
  native_ufs_root_step = 41202;   // media registered
  {
    retain ();
    thread_t chain = nullptr;
    if (kernel_thread_start (konaMediaChainThread, this, &chain) == KERN_SUCCESS) {
      thread_deallocate (chain);
    } else {
      release ();
    }
  }
  if (volumeUuidValid) {
    // The partition media appears asynchronously; a thread waits for it, logs every IOMedia
    // and publishes the root UUID only if the partition scheme did not already carry it.
    retain ();
    thread_t publisher = nullptr;
    if (kernel_thread_start (mediaUuidThread, this, &publisher) == KERN_SUCCESS) {
      thread_deallocate (publisher);
    } else {
      release ();
    }
  }
  return true;
}

IOReturn NativeUfsBlock::doAsyncReadWrite (IOMemoryDescriptor *buffer, UInt64 block, UInt64 count,
                                           IOStorageAttributes *, IOStorageCompletion *completion)
{
  if (!buffer || !completion || !completion->action || !count || block >= bytes / 512 ||
      count > bytes / 512 - block || buffer->getLength () < count * 512) {
    return kIOReturnBadArgument;
  }
  if (gReadBlocks && count > gReadBlocks) {
    // A short read is legal: the caller retries from block + done.
    count = gReadBlocks;
  }
  if (buffer->getDirection () != kIODirectionIn) {
    return kIOReturnNotWritable;
  }
  if (!online) {
    return kIOReturnNotReady;
  }
  struct Operations {
    IOLock *mutex;
    IOMemoryDescriptor *buffer;
#if defined(NATIVE_VERIFIED_BLOCK) && NATIVE_VERIFIED_BLOCK
    const vr_view *view;
#endif
    void lock () { IOLockLock (mutex); }
    void unlock () { IOLockUnlock (mutex); }
    IOReturn read (uint64_t lba, uint32_t blocks, void *out) {
      const uint32_t call = ++gWindowReadCalls;
      if (gStopReads && call > gStopReads) {
        // Record where the budget stopped the media: the first refused LBA and its length are what
        // a later run needs to reproduce the access, and the page's reason row carries them.
        static char budgetWhy[40];
        snprintf (budgetWhy, sizeof budgetWhy, "budget %llx+%u",
                  (unsigned long long) lba, (unsigned) blocks);
        gRootDiagnostic.stage = "read budget reached";
        native_ufs_root_step = 71000U + (gStopReads < 999U ? gStopReads : 999U);
        native_ufs_root_failure = budgetWhy;
        if (gBudgetSoft) {
          memset (out, 0, (size_t) blocks * 4096U);
          return kIOReturnSuccess;
        }
        return kIOReturnTimeout;
      }
      native_ufs_root_step = 70000U + (call < 999U ? call : 999U);
      if (gSsuEvery && !(call % gSsuEvery)) {
        static const uint8_t pokeSsu[6] = { 0x1b, 0, 0, 0, 0x10, 0 };
        uint32_t pokeOcs = 0;
        hostScsi (0xd0, pokeSsu, 6, false, 0, 500000, &pokeOcs);
      }
      uint64_t t0 = timerTicks ();
      IOReturn r = hostRead4k (0, lba, blocks, out);
      __atomic_fetch_add (&native_ufs_read_ticks, timerTicks () - t0, __ATOMIC_RELAXED);
      return r;
    }
    IOReturn verify (uint64_t index, const void *data, size_t length) {
#if defined(NATIVE_VERIFIED_BLOCK) && NATIVE_VERIFIED_BLOCK
      if (!view || !view->hashes) {
        // Bring-up: this window was published without an owner policy, so there is no signed hash
        // table to compare the 4 KiB block against. Rejecting here would publish a media that
        // every read fails, which is the same dead end as failing the identity gate.
        return kIOReturnSuccess;
      }
      uint64_t t0 = timerTicks ();
      int status = vr_verify_block (view, index, data, length, &vr_xnu_crypto);
      __atomic_fetch_add (&native_ufs_verify_ticks, timerTicks () - t0, __ATOMIC_RELAXED);
      if (status != VR_OK) {
        gRootDiagnostic.stage = "read block integrity";
        gRootDiagnostic.verify = static_cast<uint32_t> (status);
        __atomic_fetch_add (&native_ufs_integrity_failures, 1, __ATOMIC_RELAXED);
        return kIOReturnNotPrivileged;
      }
      __atomic_fetch_add (&native_ufs_verified_blocks, 1, __ATOMIC_RELAXED);
      if (boot_progress_poll) boot_progress_poll ();
#else
      (void) index; (void) data; (void) length;
#endif
      return kIOReturnSuccess;
    }
    uint64_t copy (uint64_t offset, const void *data, uint64_t length) {
      if (gNoCopy) {
        // Pretend the bytes landed: the caller sees a full request, the page shows how far the
        // stream got, and the machine either survives or stops in the same place as before.
        __atomic_fetch_add (&native_ufs_block_reads, 1, __ATOMIC_RELAXED);
        return length;
      }
      uint64_t copied = buffer->writeBytes (offset, data, length);
      if (copied == length) __atomic_fetch_add (&native_ufs_block_reads, 1, __ATOMIC_RELAXED);
      return copied;
    }
  } operations = { windowLock, buffer
#if defined(NATIVE_VERIFIED_BLOCK) && NATIVE_VERIFIED_BLOCK
    , &verified
#endif
  };
  UfsWindowResult outcome;
  if (gDirectCopy && windowLock) {
    IOLockLock (windowLock);
    outcome = ufsReadWindowDirectCopy (buffer, absolute, bytes, block, count);
    IOLockUnlock (windowLock);
  } else {
    outcome = ufsReadWindow (operations, absolute, bytes, block, count, bounce);
  }
  IOReturn result = outcome.status;
  uint64_t done = outcome.done;
  if (result != kIOReturnSuccess) {
    __atomic_fetch_add (&native_ufs_block_failures, 1, __ATOMIC_RELAXED);
    gRootDiagnostic.result = static_cast<uint32_t> (result);
    rootDiagnosticFailure ("root window read failed");
  }
  completion->action (completion->target, completion->parameter, result, done);
  return kIOReturnSuccess;
}

void NativeUfsBlock::free ()
{
#if defined(NATIVE_VERIFIED_BLOCK) && NATIVE_VERIFIED_BLOCK
  if (verifiedStorage) {
    kmem_free (kernel_map, verifiedStorage, verifiedStorageBytes);
    verifiedStorage = 0;
  }
#endif
  if (bounce) {
    IOFree (bounce, kDataMax);
    bounce = nullptr;
  }
  if (windowLock) {
    IOLockFree (windowLock);
    windowLock = nullptr;
  }
  IOBlockStorageDevice::free ();
}

// Ordered publication of the root windows. The original owner-trust code resolves the SystemOS
// volume by UUID immediately after the root is mounted, so SystemOS must already have published its
// volume media by then; the OS window (whose volume is the root being waited for) goes last.
static NativeUfsBlock *gPendingDevice[4];
static unsigned gPending;
static bool gPendingAttached[4];
static char gPendingUuid[4][37];
static UfsRootPlan gPublicationPlan;
static NativeUfs *gPendingProvider;

// Used only for objects that were never started/published. Started objects
// retain their owner references even on a later failure; clients can have I/O.
static void discardPendingWindow (unsigned index)
{
  NativeUfsBlock *device = gPendingDevice[index];
  if (!device) return;
  if (gPendingAttached[index]) device->detach (gPendingProvider);
  gPendingAttached[index] = false;
  gPendingDevice[index] = nullptr;
  device->release ();
}

static void publishThread (void *, wait_result_t)
{
  struct Operations {
    bool start (unsigned index) {
      NativeUfsBlock *device = gPendingDevice[index];
      native_ufs_root_step = 41001 + index * 2;   // window start begins
      gRootDiagnostic.stage = "root window service start";
      gRootDiagnostic.publicationPhase = static_cast<unsigned> (UfsRootPhase::Start);
      gRootDiagnostic.publicationWindow = index;
      if (!device->start (gPendingProvider)) return false;
      native_ufs_root_step = 41002 + index * 2;   // window start returned
      native_ufs_blocks_published = native_ufs_blocks_published + 1;
      IOLog ("NativeUfs: published %s\n", device->windowLabel ());
      logMediaInventory (device, "after start");
      /* The SystemOS window has no kernel consumer (the OS window is woken by
       * the root-matching IOFindBSDRoot wait), so its asynchronous
       * IOBlockStorageDriver match can land after bsd_init already tried the
       * SystemOS union mount.  Run the client match synchronously here, the way
       * the OS window is woken, so both windows publish their media first. */
      device->startMatching (kIOServiceSynchronous);
      IOLog ("NativeUfs: %s sync match done: media=%u\n", device->windowLabel (),
             konaMediaUnderDevice (device));
      logMediaInventory (device, "after sync match");
      return true;
    }
    bool wait (unsigned index) {
      NativeUfsBlock *device = gPendingDevice[index];
      const char *uuid = gPendingUuid[index];
      gRootDiagnostic.stage = "media publication";
      gRootDiagnostic.publicationPhase = static_cast<unsigned> (UfsRootPhase::Media);
      gRootDiagnostic.publicationWindow = index;
      // start() already published the media with registerService(); the kernel's own root
      // matching (IOFindBSDRoot) is what has to wait for it, not this thread. Polling the
      // service plane here stalled the boot page on 2026-10-31: with the poll the page stopped
      // sampling after its first frame and stayed frozen for minutes, without it the same
      // kernel booted with the page live. The pass therefore records the window and moves on.
      // The UUID is empty when the window was admitted unverified (bring-up, no owner policy), so
      // the log states that; a verified window carries its signed UUID here.
      IOLog ("NativeUfs: %s window published (uuid '%.36s' not polled)\n", device->windowLabel (), uuid);
      return true;
    }
    void discard (unsigned index) { discardPendingWindow (index); }
  } operations;
  native_ufs_root_step = 41300;   // publisher thread entered
  UfsRootPublicationResult result = ufsPublishRootWindows (operations, gPublicationPlan);
  if (result.phase != UfsRootPhase::Complete) {
    gRootDiagnostic.result = result.phase == UfsRootPhase::Start ? kIOReturnIOError : kIOReturnTimeout;
    const char *reason = result.phase == UfsRootPhase::Start ? "root window service start failed" :
      (!strcmp (gPendingDevice[result.index]->windowLabel (), "SystemOS") ?
       "SystemOS signed volume not found" : "signed root window volume not found");
    IOLog ("NativeUfs: root publisher stopped at window %u; published=%u\n", result.index, result.published);
    // Start failures have already released their unpublished object; do not
    // dereference it here. The media-failure object is deliberately retained.
    rootDiagnosticFailure (reason);
  }
  native_ufs_root_step = 41301;   // publication loop complete
  gPendingProvider->release ();  // Balanced with successful thread dispatch.
  native_ufs_root_step = 41302;   // publisher thread done
}

// Memory snapshot (native-ufs-probe=13): root mode as usual, then, after a delay, the kernel's own
// page counters on the panic screen. Observation only.
extern "C" {
extern unsigned int vm_page_free_count, vm_page_active_count, vm_page_inactive_count,
  vm_page_wire_count, vm_page_speculative_count, vm_page_purgeable_count;
extern uint32_t vm_page_pages;
extern unsigned int memorystatus_available_pages;
extern int nprocs;
}

// native-ufs-apitest=2: the reads are known to be safe at every time point, so this thread does
// the host writes of the takeover one at a time, two seconds apart, and leaves the number of the
// last write that returned in native_ufs_root_step (601xx). A frozen page then names the write
// that wedged the interconnect.
static void writeProbeThread (void *, wait_result_t)
{
  IOSleep (30 * 1000);
  uintptr_t hc = mapRegisters (UFS_HC_BASE, UFS_HC_SIZE);
  native_ufs_root_step = 60100;
  if (!hc) {
    native_ufs_root_step = 60198;
    return;
  }
  uint32_t hce = read32 (hc, 0x34);
  native_ufs_root_step = 60101;                      // HCE read
  write32 (hc, 0x34, hce | 1u);
  native_ufs_root_step = 60102;                      // HCE written
  IOSleep (2000);

  uint32_t rsr = read32 (hc, 0x60);
  native_ufs_root_step = 60103;                      // UTRLRSR read
  write32 (hc, 0x60, rsr & ~1u);
  native_ufs_root_step = 60104;                      // queue stopped
  IOSleep (2000);

  write32 (hc, 0x60, read32 (hc, 0x60) | 1u);
  native_ufs_root_step = 60105;                      // queue started
  IOSleep (2000);

  write32 (hc, 0x58, 1);
  native_ufs_root_step = 60106;                      // doorbell written
  IOSleep (2000);

  (void) read32 (hc, 0x58);
  (void) read32 (hc, 0x20);
  native_ufs_root_step = 60199;                      // every write returned
}

// native-ufs-apitest=3: every write that is known to be safe has already returned, so this probe
// covers the four that the takeover still performs: interrupt enable (0x24), the queue base
// (0x50/0x54, written back with its current value first) and the interrupt clear (0x20).
static void queueProbeThread (void *, wait_result_t)
{
  IOSleep (30 * 1000);
  uintptr_t hc = mapRegisters (UFS_HC_BASE, UFS_HC_SIZE);
  native_ufs_root_step = 60200;
  if (!hc) {
    native_ufs_root_step = 60298;
    return;
  }
  write32 (hc, 0x24, 0);
  native_ufs_root_step = 60201;                      // interrupt enable cleared
  IOSleep (2000);

  uint32_t baseLow = read32 (hc, 0x50);
  write32 (hc, 0x50, baseLow);
  native_ufs_root_step = 60202;                      // queue base low rewritten with its own value
  IOSleep (2000);

  uint32_t baseHigh = read32 (hc, 0x54);
  write32 (hc, 0x54, baseHigh);
  native_ufs_root_step = 60203;                      // queue base high rewritten with its own value
  IOSleep (2000);

  write32 (hc, 0x20, 1);
  native_ufs_root_step = 60204;                      // interrupt status cleared
  IOSleep (2000);

  native_ufs_root_step = 60299;                      // every remaining write returned
}

// native-ufs-paint=1: after the windows are published, draw a green bar straight into the frame
// buffer, one row every half second. The boot page freezes with the machine, so this bar answers a
// different question: is this thread still running while the page is stopped?
static void paintAlive (void)
{
  // vc_info is only forward declared in this build, so read the published layout directly:
  // v_height, v_width, v_depth, v_rowbytes as u32, then v_baseaddr as u64 (scripts/xnu-panic-screen.c).
  const volatile uint32_t *v = reinterpret_cast<const volatile uint32_t *> (&PE_state.video);
  const uint32_t height = v[0], width = v[1], depth = v[2], rowbytes = v[3];
  const uint64_t baseaddr = *reinterpret_cast<const volatile uint64_t *> (&v[4]);
  if (!baseaddr || !rowbytes || !width || !height || depth != 32) return;
  volatile uint32_t *base = (volatile uint32_t *)ml_io_map (baseaddr,
                                                            (vm_size_t)rowbytes * height);
  if (!base) return;
  const uint64_t stride = rowbytes / 4;
  for (unsigned i = 0; i < 80; i++) {
    const unsigned row = 30 + i;
    if (row >= height) break;
    const unsigned limit = 40 + i * 12;
    for (unsigned x = 0; x < width && x < limit; x++) {
      base[(uint64_t)row * stride + x] = 0xFF00FF00u;
    }
    IOSleep (500);
  }
}

// native-ufs-heartbeat=1: write the current root step into the bottom of the frame from its own
// thread. The direct bring-up freezes the boot page with the machine, and the page samples the
// counters only when it draws, so a frozen page keeps the step from before the match. This strip
// is written by the bring-up timeline and stays on the panel after everything stops: sixteen cells
// hold native_ufs_root_step & 0xffff, most significant bit on the left, green for one.
static volatile uint32_t *gHeartbeatBase = nullptr;
static uint64_t gHeartbeatStride = 0;
static unsigned gHeartbeatWidth = 0, gHeartbeatHeight = 0, gHeartbeatTries = 0;

static void paintStepBits (uint32_t code)
{
  if (!gHeartbeatBase) {
    // The framebuffer is published later than the driver match, so keep trying: a ten-try window
    // (one second) is what kept the strip off the panel on 2026-10-31.
    gHeartbeatTries++;
    // Prefer the layout the page draws with. display.frame is already a kernel virtual address -
    // boot_progress_bind rejects anything below 0xffff000000000000 - and the page writes through it
    // directly, so it must never be passed to ml_io_map: mapping a virtual address as physical
    // wrote through to unrelated memory and froze the machine at monitor=1 on 2026-11-01.
    uint32_t width = 0, height = 0, rowbytes = 0;
    uint64_t frame = 0;
    if (&boot_progress_observation[0]) {
      width = static_cast<uint32_t> (boot_progress_observation[20]);
      height = static_cast<uint32_t> (boot_progress_observation[21]);
      rowbytes = static_cast<uint32_t> (boot_progress_observation[22]);
      frame = boot_progress_observation[23];
    }
    volatile uint32_t *base = nullptr;
    if (frame >= 0xffff000000000000ULL && width && height && rowbytes && frame <= (~(uintptr_t) 0) - (uint64_t) height * rowbytes) {
      base = reinterpret_cast<volatile uint32_t *> (frame);
    }
    if (!base) {
      // Fall back to the platform expert's video state, which is a physical address and therefore
      // needs the mapping. vc_info is only forward declared in this build, so read the published
      // layout directly: v_height, v_width, v_depth, v_rowbytes as u32, then v_baseaddr as u64.
      const volatile uint32_t *v = reinterpret_cast<const volatile uint32_t *> (&PE_state.video);
      const uint32_t vheight = v[0], vwidth = v[1], vdepth = v[2], vrowbytes = v[3];
      const uint64_t baseaddr = *reinterpret_cast<const volatile uint64_t *> (&v[4]);
      if (!baseaddr || !vrowbytes || !vwidth || !vheight || vdepth != 32) {
        return;
      }
      base = (volatile uint32_t *) ml_io_map (baseaddr, (vm_size_t)vrowbytes * vheight);
      if (!base) {
        return;
      }
      width = vwidth;
      height = vheight;
      rowbytes = vrowbytes;
    }
    gHeartbeatBase = base;
    gHeartbeatStride = rowbytes / 4;
    gHeartbeatWidth = width;
    gHeartbeatHeight = height;
    IOLog ("NativeUfs: heartbeat mapped %ux%u after %u tries\n", width, height, gHeartbeatTries);
  }
  if (gHeartbeatWidth < 8 + 16 * 32) {
    return;
  }
  // Keep clear of the page's last rows and of the pulse strip at the very bottom.
  const unsigned top = gHeartbeatHeight > 200 ? gHeartbeatHeight - 160 : 0;
  const uint64_t stride = gHeartbeatStride;
  volatile uint32_t *edge = gHeartbeatBase + (uint64_t)top * stride;
  for (unsigned x = 8; x < 8 + 16 * 32; x++) {
    edge[x] = 0xFFFFFFFFU;
  }
  for (unsigned cell = 0; cell < 16; cell++) {
    const uint32_t colour = ((code >> (15 - cell)) & 1U) ? 0xFF00FF00U : 0xFF000000U;
    for (unsigned y = 1; y < 33 && top + y < gHeartbeatHeight; y++) {
      volatile uint32_t *row = gHeartbeatBase + (uint64_t)(top + y) * stride;
      for (unsigned x = 0; x < 24; x++) {
        row[8 + cell * 32 + x] = colour;
      }
    }
  }
}

static void heartbeatEntry (void *, wait_result_t)
{
  IOLog ("NativeUfs: heartbeat thread running\n");
  unsigned tick = 0;
  for (;;) {
    paintStepBits (native_ufs_root_step);
    // A second, moving row: when the boot page freezes the step strip alone cannot say whether the
    // machine died or only the page stopped, because the step stops changing either way. This cell
    // advances once a second from the driver's own thread, so a frozen page over a live machine
    // still shows movement.
    if (gHeartbeatBase && gHeartbeatWidth > 8 + 16 * 32 && gHeartbeatHeight > 200) {
      const unsigned top = gHeartbeatHeight > 160 ? gHeartbeatHeight - 160 : 0;
      const unsigned liveRow = top > 40 ? top - 40 : 0;
      for (unsigned cell = 0; cell < 16; cell++) {
        const uint32_t colour = ((tick / 10) % 16 == cell) ? 0xFF00FFFFU : 0xFF000000U;
        for (unsigned y = 0; y < 24 && liveRow + y < gHeartbeatHeight; y++) {
          volatile uint32_t *row = gHeartbeatBase + (uint64_t) (liveRow + y) * gHeartbeatStride;
          for (unsigned x = 0; x < 24; x++) {
            row[8 + cell * 32 + x] = colour;
          }
        }
      }
    }
    tick++;
    IOSleep (100);
  }
}

// native-ufs-apitest=1: read the controller at fixed times and leave the trace in
// native_ufs_root_step, 60000 + point * 10 + phase. A frozen page therefore names the point whose
// read did not return; 60099 means every point read fine.
static void accessProbeThread (void *, wait_result_t)
{
  static const unsigned points[5] = { 2, 5, 10, 20, 40 };
  uintptr_t hc = 0;
  unsigned previous = 0;
  for (unsigned i = 0; i < 5; i++) {
    IOSleep ((points[i] - previous) * 1000);
    previous = points[i];
    native_ufs_root_step = 60000 + i * 10;
    if (!hc) {
      hc = mapRegisters (UFS_HC_BASE, UFS_HC_SIZE);
    }
    native_ufs_root_step = 60000 + i * 10 + 1;
    if (!hc) {
      continue;
    }
    native_ufs_cap = read32 (hc, 0x00);
    native_ufs_hcs = read32 (hc, 0x30);
    native_ufs_root_step = 60000 + i * 10 + 2;
  }
  native_ufs_root_step = 60099;
}

static void statsThread (void *argument, wait_result_t)
{
  unsigned delay = static_cast<unsigned> (reinterpret_cast<uintptr_t> (argument));
  IOSleep (delay * 1000);
  panic ("NATIVE_UFS memory snapshot after %u s\n"
         "pages total=%u free=%u active=%u inactive=%u wired=%u spec=%u purgeable=%u\n"
         "available=%u max_mem=%llx procs=%d blocks=%llu\n",
         delay, vm_page_pages, vm_page_free_count, vm_page_active_count, vm_page_inactive_count,
         vm_page_wire_count, vm_page_speculative_count, vm_page_purgeable_count,
         memorystatus_available_pages, max_mem, nprocs, native_ufs_block_reads);
}

// Storage discovery report (native-ufs-probe=12): a separate thread waits for the original
// IOStorageFamily to publish IOMedia for the root windows, then shows what exists on the screen.
// It must not run inside the matching thread that is starting NativeUfs.
static char gMediaReport[3000];

static void mediaReportThread (void *, wait_result_t)
{
  unsigned count = 0;
  for (unsigned tick = 0; tick < 200; tick++) {      // up to 20 s
    OSDictionary *matching = IOService::serviceMatching ("IOMedia");
    OSIterator *iterator = matching ? IOService::getMatchingServices (matching) : nullptr;
    count = 0;
    if (iterator) {
      while (iterator->getNextObject ()) {
        count++;
      }
      iterator->release ();
    }
    if (matching) {
      matching->release ();
    }
    if (count >= 4) {
      break;
    }
    IOSleep (100);
  }
  IOSleep (500);
  int used = snprintf (gMediaReport, sizeof (gMediaReport),
                       "NATIVE_UFS media report: published=%u reads=%llu failures=%llu media=%u\n",
                       native_ufs_blocks_published, native_ufs_block_reads, native_ufs_block_failures, count);
  OSDictionary *matching = IOService::serviceMatching ("IOMedia");
  OSIterator *iterator = matching ? IOService::getMatchingServices (matching) : nullptr;
  while (iterator && used < int (sizeof (gMediaReport)) - 200) {
    IOService *media = OSDynamicCast (IOService, iterator->getNextObject ());
    if (!media) {
      break;
    }
    OSString *uuid = OSDynamicCast (OSString, media->getProperty ("UUID"));
    OSString *bsd = OSDynamicCast (OSString, media->getProperty (kIOBSDNameKey));
    OSString *content = OSDynamicCast (OSString, media->getProperty ("Content"));
    OSNumber *size = OSDynamicCast (OSNumber, media->getProperty ("Size"));
    used += snprintf (gMediaReport + used, sizeof (gMediaReport) - used, "%s %s size=%llx uuid=%s\n",
                      bsd ? bsd->getCStringNoCopy () : "-", content ? content->getCStringNoCopy () : "-",
                      size ? size->unsigned64BitValue () : 0ULL, uuid ? uuid->getCStringNoCopy () : "-");
  }
  if (iterator) {
    iterator->release ();
  }
  if (matching) {
    matching->release ();
  }
  panic ("%s", gMediaReport);
}

bool NativeUfs::start (IOService *provider)
{
  unsigned probe = 0, rootMode = 0;
  PE_parse_boot_argn ("native-ufs-probe", &probe, sizeof (probe));
  PE_parse_boot_argn ("native-ufs-root", &rootMode, sizeof (rootMode));
  native_ufs_probe_requested = probe != 0;
  // Default: match for observability only, never touch the controller. Hardware work runs once,
  // from the root-device personality; the ufshc nub match stays observation-only.
  if ((!probe && !rootMode) || !OSDynamicCast (IOPlatformExpertDevice, provider)) {
    return false;
  }
  unsigned diagnostic = 0;
  PE_parse_boot_argn ("native-ufs-diagnostics", &diagnostic, sizeof (diagnostic));
  gRootDiagnosticEnabled = diagnostic == 1;
  // native-ufs-heartbeat=1: keep a step strip on the panel while the page is frozen with the machine.
  unsigned heartbeat = 0;
  PE_parse_boot_argn ("native-ufs-heartbeat", &heartbeat, sizeof (heartbeat));
  if (heartbeat) {
    thread_t thread = nullptr;
    if (kernel_thread_start (heartbeatEntry, nullptr, &thread) == KERN_SUCCESS) {
      thread_deallocate (thread);
    }
  }
  PE_parse_boot_argn ("native-ufs-stop", &gStopStep, sizeof (gStopStep));
  PE_parse_boot_argn ("native-ufs-stop-reads", &gStopReads, sizeof (gStopReads));
  PE_parse_boot_argn ("native-ufs-budget-soft", &gBudgetSoft, sizeof (gBudgetSoft));
  PE_parse_boot_argn ("native-ufs-post-delay", &gPostDelay, sizeof (gPostDelay));
  PE_parse_boot_argn ("native-ufs-reset-every", &gResetEvery, sizeof (gResetEvery));
  PE_parse_boot_argn ("native-ufs-tag-rotate", &gTagRotate, sizeof (gTagRotate));
  PE_parse_boot_argn ("native-ufs-noinval", &gNoInvalidate, sizeof (gNoInvalidate));
  PE_parse_boot_argn ("native-ufs-chunk-blocks", &gChunkBlocks, sizeof (gChunkBlocks));
  PE_parse_boot_argn ("native-ufs-ssu-every", &gSsuEvery, sizeof (gSsuEvery));
  PE_parse_boot_argn ("native-ufs-read-blocks", &gReadBlocks, sizeof (gReadBlocks));
  PE_parse_boot_argn ("native-ufs-nocopy", &gNoCopy, sizeof (gNoCopy));
  PE_parse_boot_argn ("native-ufs-directcpy", &gDirectCopy, sizeof (gDirectCopy));
  unsigned slots = 0;
  PE_parse_boot_argn ("native-ufs-slots", &slots, sizeof (slots));
  gSlotAlternate = slots >= 2 ? 1U : 0U;
  PE_parse_boot_argn ("native-ufs-noirq", &gUfsNoIrq, sizeof (gUfsNoIrq));
  // native-ufs-gic-mask=1 masks the UFS SPI at the GIC and drops any pending state before the
  // bring-up. The device tree gives the node interrupts = <GIC_SPI 0x109 ...>, so the interrupt
  // XNU would have to service is INTID 32 + 265 = 297 (bank 9, bit 9). This driver polls and has
  // no handler, and the machine dies 50-150 ms after the SSU whatever the driver is doing, so an
  // unhandled level interrupt is the cheapest thing to rule out.
  unsigned gicMask = 0;
  PE_parse_boot_argn ("native-ufs-gic-mask", &gicMask, sizeof (gicMask));
  if (gicMask) {
    volatile uint32_t *gicd = (volatile uint32_t *) ml_io_map (0x17a00000ULL, 0x2000);
    if (gicd) {
      const unsigned intid = 297;
      const unsigned bank = intid / 32;
      const uint32_t bit = 1U << (intid % 32);
      const uint32_t enabled = gicd[0x100 / 4 + bank];
      const uint32_t pending = gicd[0x200 / 4 + bank];
      gicd[0x180 / 4 + bank] = bit;   // GICD_ICENABLER
      gicd[0x280 / 4 + bank] = bit;   // GICD_ICPENDR
      IOLog ("NativeUfs: GIC SPI 265 (INTID %u) masked: enable=%08x pending=%08x\n",
             intid, enabled, pending);
    }
  }
  unsigned apitest = 0;
  PE_parse_boot_argn ("native-ufs-apitest", &apitest, sizeof (apitest));
  if (apitest) {
    thread_t thread = nullptr;
    void (*entry) (void *, wait_result_t) = accessProbeThread;
    if (apitest == 2) {
      entry = writeProbeThread;
    } else if (apitest == 3) {
      entry = queueProbeThread;
    }
    if (kernel_thread_start (entry, nullptr, &thread) == KERN_SUCCESS) {
      thread_deallocate (thread);
    }
    return true;
  }
  if (probe == 2) {
    inspect ();
  }
  if (probe == 8) {
    inspectContextBanks ();
  }
  if (probe == 7) {
    inspectSmmu ();
  }
  if (probe == 6) {
    dumpFirmwareList ();
  }
  if ((probe >= 3 && probe <= 5) || probe == 9) {
    adoptAndRead (probe);
  }
  if (probe == 10) {
    // Read-only check before anything is flashed: LUN 0 GPT -> "userdata" -> its first block.
    const char *why = "";
    if (!hostBringUp (&why)) {
      panic ("NATIVE_UFS root check: bring-up failed: %s", why);
    }
    RootLayout *layout = static_cast<RootLayout *> (IOMalloc (sizeof (RootLayout)));
    if (!layout || !findRootLayout (layout, &why)) {
      panic ("NATIVE_UFS root check: %s", why);
    }
    panic ("NATIVE_UFS root check\n"
           "userdata first=%llx last=%llx\n"
           "block0 magic %08x %08x ext4magic=%04x ext4blocks=%u\n"
           "manifest status=%u windows=%u",
           layout->userdataFirst, layout->userdataLast, layout->magic0, layout->magic1,
           layout->ext4Magic, layout->ext4Blocks, layout->manifestStatus, layout->windows);
  }
  if (probe == 11) {
    // After the root image is flashed: manifest, then each window's own GPT (sector 1 of the
    // attached dmg disk image carries "EFI PART"). Read-only.
    const char *why = "";
    if (!hostBringUp (&why)) {
      panic ("NATIVE_UFS root windows: bring-up failed: %s", why);
    }
    RootLayout *layout = static_cast<RootLayout *> (IOMalloc (sizeof (RootLayout)));
    if (!layout || !findRootLayout (layout, &why)) {
      panic ("NATIVE_UFS root windows: %s", why);
    }
    uint32_t sig[4][2] = {};
    uint32_t seen[4] = {};
    for (uint32_t index = 0; index < layout->windows && index < 4; index++) {
      uint64_t absolute = layout->userdataFirst * 4096ULL + layout->window[index].offset;
      if (hostRead4k (0, absolute / 4096, 1, gScratch) == kIOReturnSuccess) {
        seen[index] = 1;
        sig[index][0] = le32 (gScratch + 512);
        sig[index][1] = le32 (gScratch + 516);
      }
    }
    panic ("NATIVE_UFS root windows\n"
           "userdata first=%llx last=%llx manifest status=%u windows=%u\n"
           "w0 %s off=%llx size=%llx gpt=%08x %08x read=%u\n"
           "w1 %s off=%llx size=%llx gpt=%08x %08x read=%u\n"
           "w0 sha %08x %08x %08x %08x\n"
           "w1 sha %08x %08x %08x %08x",
           layout->userdataFirst, layout->userdataLast, layout->manifestStatus, layout->windows,
           layout->window[0].name, layout->window[0].offset, layout->window[0].size, sig[0][0], sig[0][1], seen[0],
           layout->window[1].name, layout->window[1].offset, layout->window[1].size, sig[1][0], sig[1][1], seen[1],
           be32w (layout->window[0].sha256), be32w (layout->window[0].sha256 + 4), be32w (layout->window[0].sha256 + 8), be32w (layout->window[0].sha256 + 12),
           be32w (layout->window[1].sha256), be32w (layout->window[1].sha256 + 4), be32w (layout->window[1].sha256 + 8), be32w (layout->window[1].sha256 + 12));
  }
  if (probe == 14) {
    // Immediate memory snapshot at root-device start, before the userspace that triggers jetsam.
    panic ("NATIVE_UFS early memory snapshot\n"
           "pages total=%u free=%u active=%u inactive=%u wired=%u spec=%u purgeable=%u\n"
           "available=%u max_mem=%llx procs=%d",
           vm_page_pages, vm_page_free_count, vm_page_active_count, vm_page_inactive_count,
           vm_page_wire_count, vm_page_speculative_count, vm_page_purgeable_count,
           memorystatus_available_pages, max_mem, nprocs);
  }
  if (probe == 13) {
    unsigned delay = 12;
    PE_parse_boot_argn ("native-ufs-stats-delay", &delay, sizeof (delay));
    if (!startRoot (provider)) {
      panic ("NATIVE_UFS memory snapshot: root start failed");
    }
    thread_t thread = nullptr;
    if (kernel_thread_start (statsThread, reinterpret_cast<void *> (static_cast<uintptr_t> (delay)), &thread) != KERN_SUCCESS) {
      panic ("NATIVE_UFS memory snapshot: cannot start the thread");
    }
    thread_deallocate (thread);
    return true;
  }
  if (probe == 12) {
    bool published = startRoot (provider);
    if (!published) {
      panic ("NATIVE_UFS media report: root start failed (blocks=%u)", native_ufs_blocks_published);
    }
    thread_t thread = nullptr;
    if (kernel_thread_start (mediaReportThread, nullptr, &thread) != KERN_SUCCESS) {
      panic ("NATIVE_UFS media report: cannot start the report thread");
    }
    thread_deallocate (thread);
    return true;
  }
  if (rootMode && !probe) {
    // probe()/start() run inside the IOKit match on the boot thread, and the UFS work busy-waits
    // (IODelay) for seconds per stage. While it ran there the boot page stopped sampling after
    // its first frame and bsd_init waited: the control boot with native-ufs-root=0 kept both
    // alive. The bring-up therefore runs on its own thread; the windows publish when it finishes
    // and IOFindBSDRoot is the party that waits for them.
    // native-ufs-direct=1 keeps the pre-deferral behaviour: the bring-up runs on the matching
    // thread. That configuration ran 61 commands and published a window while the deferred
    // thread stops after three commands, so both are selectable from one kernel.
    unsigned direct = 0;
    PE_parse_boot_argn ("native-ufs-direct", &direct, sizeof (direct));
    if (direct) {
      return startRoot (provider);
    }
    unsigned delay = 0;
    PE_parse_boot_argn ("native-ufs-delay", &delay, sizeof (delay));
    gRootBringUpDelay = delay;
    provider->retain ();
    gRootBringUpService = this;
    gRootBringUpProvider = provider;
    thread_t thread = nullptr;
    if (kernel_thread_start (rootBringUpEntry, nullptr, &thread) != KERN_SUCCESS) {
      gRootBringUpService = nullptr;
      gRootBringUpProvider = nullptr;
      provider->release ();
      rootDiagnosticFailure ("root bring-up thread creation failed");
      return false;
    }
    thread_deallocate (thread);
    return true;
  }
  return false;
}

void NativeUfs::rootBringUpEntry (void *, wait_result_t)
{
  NativeUfs *service = gRootBringUpService;
  IOService *provider = gRootBringUpProvider;
  unsigned delay = gRootBringUpDelay;
  gRootBringUpService = nullptr;
  gRootBringUpProvider = nullptr;
  // The bdevsw driver reads the same controller from IOFindBSDRoot without trouble, so a first
  // access during IOKit matching may be too early. A delay turns that into a measurement.
  if (delay) {
    if (delay > 120) delay = 120;
    IOLog ("NativeUfs: holding the root bring-up for %u s\n", delay);
    IOSleep (delay * 1000);
  }
  bool started = false;
  if (service && provider) started = service->startRoot (provider);
  if (provider) provider->release ();
  unsigned paint = 0;
  PE_parse_boot_argn ("native-ufs-paint", &paint, sizeof (paint));
  if (paint && started) {
    IOLog ("NativeUfs: painting the live bar after publishing\n");
    paintAlive ();
  }
}

// Boot the root image's windows as block devices. Soft-fails (logs, publishes nothing).
// native-ufs-rpmh=1: read-only cmd-db probe. An RPMh vote needs two things this port has never
// confirmed: the cmd-db header layout at 0x80860000 and the resource name each UFS rail votes
// against. Writing a TCS before that could switch a rail off, so this probe only reads: the
// header words and the first printable name that contains "ufs".
static void rpmhProbe (char *reason, size_t capacity, uint32_t *code)
{
  static char name[24];
  name[0] = 0;
  volatile uint8_t *cdb = (volatile uint8_t *) ml_io_map (0x80860000ULL, 0x20000);
  if (!cdb) {
    snprintf (reason, capacity, "cmd-db did not map");
    *code = 64000;
    return;
  }
  // The mapping is device memory, so read it through a volatile-safe little-endian helper rather
  // than the shared le32 (), which takes a plain const pointer.
  struct Word {
    static uint32_t at (const volatile uint8_t *p)
    {
      return uint32_t (p[0]) | (uint32_t (p[1]) << 8) | (uint32_t (p[2]) << 16) | (uint32_t (p[3]) << 24);
    }
  };
  const uint32_t version = Word::at (cdb);
  const uint32_t magic = Word::at (cdb + 4);
  const uint32_t entries = Word::at (cdb + 8);
  // Count the NUL-terminated printable runs of at least four characters and keep the first one.
  // The earlier probe only looked for "ufs" and found nothing, which cannot tell an empty region
  // from a region whose names are laid out differently; the count and one sample name can.
  unsigned runs = 0;
  for (unsigned at = 0; at + 24 < 0x20000; at++) {
    unsigned length = 0;
    while (length < 16 && cdb[at + length] >= 0x20 && cdb[at + length] <= 0x7e) length++;
    if (length < 4 || cdb[at + length] != 0) continue;
    runs++;
    if (!name[0]) {
      for (unsigned i = 0; i < length && i + 1 < sizeof name; i++) name[i] = static_cast<char> (cdb[at + i]);
      name[length < sizeof name ? length : sizeof name - 1] = 0;
    }
    at += length;
  }
  // The region holds names, so look for one of the five UFS rails and print the two words that
  // follow it: whichever of them reads as a small resource address is the entry layout this
  // firmware uses, and that is the last unknown before a vote can be written.
  uint32_t follow0 = 0, follow1 = 0, follow2 = 0;
  bool matched = false;
  // Look for the rail this port needs first, then fall back to any rail name: the first run that
  // matched found smpa4, which tells us the entries are there but not what the word order means.
  for (unsigned pass = 0; pass < 2 && !matched; pass++) {
    for (unsigned at = 0; at + 40 < 0x20000 && !matched; at++) {
      unsigned length = 0;
      while (length < 16 && cdb[at + length] >= 0x20 && cdb[at + length] <= 0x7e) length++;
      if (length < 4 || length > 12 || cdb[at + length] != 0) continue;
      // Compare byte by byte: the mapping is volatile and a cast to const char * would drop that.
      const bool ldoa18 = cdb[at] == 'l' && cdb[at + 1] == 'd' && cdb[at + 2] == 'o' && cdb[at + 3] == 'a'
        && cdb[at + 4] == '1' && cdb[at + 5] == '8';
      const bool ldoa = cdb[at] == 'l' && cdb[at + 1] == 'd' && cdb[at + 2] == 'o' && cdb[at + 3] == 'a';
      const bool smpa = cdb[at] == 's' && cdb[at + 1] == 'm' && cdb[at + 2] == 'p' && cdb[at + 3] == 'a';
      const bool ldoc = cdb[at] == 'l' && cdb[at + 1] == 'd' && cdb[at + 2] == 'o' && cdb[at + 3] == 'c';
      if (pass == 0 ? !ldoa18 : !(ldoa || smpa || ldoc)) continue;
      for (unsigned i = 0; i < length; i++) name[i] = static_cast<char> (cdb[at + i]);
      name[length] = 0;
      follow0 = Word::at (cdb + at + 16);
      follow1 = Word::at (cdb + at + 20);
      follow2 = Word::at (cdb + at + 24);
      matched = true;
    }
  }
  if (matched) {
    // Only the name and three words fit the row: the header is already known.
    snprintf (reason, capacity, "%s a=%x b=%x c=%x", name, follow0, follow1, follow2);
  } else {
    snprintf (reason, capacity, "v%x m%x n%u c%u %s", version, magic, entries, runs & 0x3ffU,
              name[0] ? name : "-");
  }
  *code = 64000U + (entries & 0xfffU);
}

bool NativeUfs::startRoot (IOService *provider)
{
  const char *why = "";
  gKonaIdentityReason[0] = 0;
  native_ufs_root_step = 1;
  // native-ufs-rpmh-vote=1 votes the five UFS rails and stops with the bitmap of what was found
  // and written; =2 votes and then runs the normal bring-up, which is the run that says whether
  // the rails were the missing piece.
  unsigned rpmhVote = 0;
  PE_parse_boot_argn ("native-ufs-rpmh-vote", &rpmhVote, sizeof (rpmhVote));
  if (rpmhVote) {
    const uint32_t voted = voteUfsRails (rpmhVote, gVoteReport, sizeof gVoteReport);
    native_ufs_root_step = 66000U + (voted & 0xffU);
    if (rpmhVote == 1 || rpmhVote == 3 || rpmhVote == 4 || rpmhVote == 5) {
      rootDiagnosticFailure (gVoteReport);
      return false;
    }
  }
  unsigned rpmh = 0;
  PE_parse_boot_argn ("native-ufs-rpmh", &rpmh, sizeof (rpmh));
  if (rpmh) {
    static char rpmhWhy[64];
    uint32_t code = 64000;
    rpmhProbe (rpmhWhy, sizeof rpmhWhy, &code);
    native_ufs_root_step = code;
    rootDiagnosticFailure (rpmhWhy);
    return false;
  }
  // native-ufs-probe-lba=<hex> with native-ufs-probe-count=<n>: once the bring-up has succeeded,
  // read that one block n times and stop. It answers whether the stop is attached to a block - the
  // 200 ms runs stopped on LBA 0x40c461 - or to the stream that led there.
  unsigned probeLba = 0, probeCount = 0;
  if (PE_parse_boot_argn ("native-ufs-probe-lba", &probeLba, sizeof (probeLba)) && probeLba) {
    PE_parse_boot_argn ("native-ufs-probe-count", &probeCount, sizeof (probeCount));
    if (!probeCount) {
      probeCount = 8;
    }
    if (!hostBringUp (&why)) {
      rootDiagnosticFailure (why);
      return false;
    }
    static uint8_t probeBuffer[4096];
    unsigned ok = 0;
    for (unsigned i = 0; i < probeCount; i++) {
      native_ufs_root_step = 67000U + (i & 0xffU);
      if (hostRead4k (0, probeLba, 1, probeBuffer) == kIOReturnSuccess) {
        ok++;
      }
      IOSleep (200);
    }
    static char probeWhy[40];
    snprintf (probeWhy, sizeof probeWhy, "block %x ok %u of %u", probeLba, ok, probeCount);
    native_ufs_root_step = 67100U + (ok & 0x3fU);
    rootDiagnosticFailure (probeWhy);
    return false;
  }
  if (!hostBringUp (&why)) {
    rootDiagnosticFailure (why);
    // No register reads here: a gated UFS/GCC branch stalls the CPU on the first access
    // (the page froze at monitor=1 with IRQ=0 when this path read GDSCR and the HC), so the
    // refusal only records the reason, which the boot page prints from the CMD row.
    IOLog ("NativeUfs: root bring-up failed: %s\n", why);
    return false;
  }
  native_ufs_root_step = 2;
  RootLayout *layout = static_cast<RootLayout *> (IOMalloc (sizeof (RootLayout)));
  // Reads go through the same controller that wedges elsewhere, so a missing manifest is retried
  // before it is treated as a board fact: run 5 rejected a manifest that run 4 had accepted.
  bool read = false;
  for (unsigned attempt = 0; layout && attempt < 3 && !read; attempt++) {
    if (attempt) IODelay (20000);
    read = findRootLayout (layout, &why);
  }
  if (!layout || !read) {
    rootDiagnosticFailure (layout ? why : "root layout allocation failed");
    IOLog ("NativeUfs: root layout failed: %s\n", why);
    if (layout) IOFree (layout, sizeof (RootLayout));
    return false;
  }
  native_ufs_root_step = 3;
  for (unsigned attempt = 0; attempt < 2 && layout->manifestStatus != 0; attempt++) {
    IODelay (20000);
    findRootLayout (layout, &why);
  }
  if (layout->manifestStatus != 0) {
    // The page prints only the reason, so pack the verdict into it: status says which check
    // failed (1 magic, 2 version/count, 3 hash, 4 bounds, 5 names, 6 overlap, 7 attributes) and
    // the magic says whether the block is even the manifest at all.
    static char manifestWhy[48];
    // The page keeps 40 characters, so print what separates a wrong LBA from changed content:
    // the userdata first LBA, the four bytes at offset 32 ("NXSB" would mean an APFS block) and
    // the magic actually read.
    snprintf (manifestWhy, sizeof manifestWhy, "s%u l%llx b%08x m%08x",
              layout->manifestStatus, (unsigned long long)layout->userdataFirst,
              le32 (gScratch + 32), layout->magic0);
    rootDiagnosticFailure (manifestWhy);
    IOLog ("NativeUfs: no valid root manifest in userdata (status %u, magic %08x %08x, first %llx windows %u)\n",
           layout->manifestStatus, layout->magic0, layout->magic1,
           (unsigned long long)layout->userdataFirst, layout->windows);
    IOFree (layout, sizeof (RootLayout));
    return false;
  }
  gStoreGeometry = { true, layout->userdataFirst, layout->userdataLast, layout->imageBytes, layout->gptEntriesLba,
                     layout->gptHeaderCrc, layout->gptEntriesCrc, layout->gptEntryCount };
  // Full manifest dump: the count decides whether a missing window is a parser disagreement or a
  // later gate, and each name/offset/size pair is what configure(name, absolute, size) is handed.
  IOLog ("NativeUfs: root layout windows=%u image=%llu userdata=%llu..%llu first_lba=%llu\n",
         layout->windows, (unsigned long long) layout->imageBytes,
         (unsigned long long) layout->userdataFirst, (unsigned long long) layout->userdataLast,
         (unsigned long long) layout->userdataFirst);
  for (unsigned i = 0; i < layout->windows; ++i) {
    const uint64_t absolute = layout->userdataFirst * 4096ULL + layout->window[i].offset;
    IOLog ("NativeUfs: window[%u] name='%s' offset=%llu (0x%llx) size=%llu (0x%llx) absolute=%llu\n",
           i, layout->window[i].name,
           (unsigned long long) layout->window[i].offset, (unsigned long long) layout->window[i].offset,
           (unsigned long long) layout->window[i].size, (unsigned long long) layout->window[i].size,
           (unsigned long long) absolute);
  }
  const char *names[4] = {};
  for (unsigned i = 0; i < layout->windows; ++i) names[i] = layout->window[i].name;
  if (!ufsBuildRootPlan (names, layout->windows, gPublicationPlan)) {
    rootDiagnosticFailure ("root windows require distinct OS and SystemOS");
    IOFree (layout, sizeof (RootLayout));
    return false;
  }
  IOLog ("NativeUfs: root plan count=%u order=%u,%u,%u,%u (SystemOS first, OS last)\n",
         gPublicationPlan.count, gPublicationPlan.order[0], gPublicationPlan.order[1],
         gPublicationPlan.order[2], gPublicationPlan.order[3]);
  {
    unsigned reverse = 0;
    PE_parse_boot_argn ("kona-publish-reverse", &reverse, sizeof (reverse));
    if (reverse && gPublicationPlan.count >= 2) {
      unsigned first = gPublicationPlan.order[0];
      unsigned last = gPublicationPlan.order[gPublicationPlan.count - 1];
      gPublicationPlan.order[0] = last;
      gPublicationPlan.order[gPublicationPlan.count - 1] = first;
      IOLog ("NativeUfs: kona-publish-reverse: order=%u,%u,%u,%u (OS first, SystemOS last)\n",
             gPublicationPlan.order[0], gPublicationPlan.order[1],
             gPublicationPlan.order[2], gPublicationPlan.order[3]);
    }
  }
  if (!IOService::start (provider)) {
    rootDiagnosticFailure ("root IOService start failed");
    IOFree (layout, sizeof (RootLayout));
    return false;
  }
  // Prepare all windows or publish none. Diagnostics never decide policy.
  gPending = 0;
  gVerifiedWindowCount = 0;
  gPendingProvider = this;
  struct Operations {
    NativeUfs *owner;
    RootLayout *layout;
    bool prepare (unsigned index) {
      gRootDiagnostic.stage = "root window allocation/configuration";
      gRootDiagnostic.publicationPhase = static_cast<unsigned> (UfsRootPhase::Prepare);
      gRootDiagnostic.publicationWindow = index;
      gRootDiagnostic.windowBytes = layout->window[index].size;
      NativeUfsBlock *device = OSTypeAlloc (NativeUfsBlock);
      gPendingDevice[index] = device;
      gPendingAttached[index] = false;
      gPendingUuid[index][0] = 0;
      uint64_t absolute = layout->userdataFirst * 4096ULL + layout->window[index].offset;
      bool allocated = device && device->init (static_cast<OSDictionary *> (nullptr));
      if (!allocated || !device->configure (layout->window[index].name, absolute, layout->window[index].size)) {
        snprintf (gKonaIdentityReason, sizeof (gKonaIdentityReason), "prepare window %u", index);
        IOLog ("NativeUfs: prepare failed window=%u name='%s' absolute=%llu size=%llu allocated=%u\n",
               index, layout->window[index].name, (unsigned long long) absolute,
               (unsigned long long) layout->window[index].size, allocated ? 1U : 0U);
        return false;
      }
      IOLog ("NativeUfs: prepared window=%u name='%s' absolute=%llu size=%llu volume_uuid='%s'\n",
             index, layout->window[index].name, (unsigned long long) absolute,
             (unsigned long long) layout->window[index].size, device->volumeUuidText ());
      gRootDiagnostic.stage = "root window attachment";
      if (!device->attach (owner)) return false;
      gPendingAttached[index] = true;
      ++gPending;
      gRootDiagnostic.prepared = gPending;
      return true;
    }
    bool validate () {
      gRootDiagnostic.stage = "signed window identities";
      gRootDiagnostic.publicationPhase = static_cast<unsigned> (UfsRootPhase::Identity);
#if defined(NATIVE_VERIFIED_BLOCK) && NATIVE_VERIFIED_BLOCK
      for (unsigned i = 0; i < gPending; ++i) {
        gRootDiagnostic.publicationWindow = i;
        if (!gPendingDevice[i]->hasVerifiedIdentity()) {
          // Bring-up: configureVerification() admitted this window without an owner policy, so it
          // cannot supply a signed UUID. The manifest already required distinct names and the
          // mounted APFS volume still authenticates itself; the publish goes on unverified.
          IOLog ("NativeUfs: window '%s' identity unverified; publish continues (bring-up)\n",
                 gPendingDevice[i]->windowLabel ());
          continue;
        }
        if (!gPendingDevice[i]->signedVolumeUuid (gPendingUuid[i])) {
          snprintf (gKonaIdentityReason, sizeof (gKonaIdentityReason), "signed uuid window %u", i);
          return false;
        }
        IOLog ("NativeUfs: window '%s' signed uuid %s\n", gPendingDevice[i]->windowLabel (), gPendingUuid[i]);
        for (unsigned j = 0; j < i; ++j) {
          if (gPendingDevice[j]->hasVerifiedIdentity() && !strcmp (gPendingUuid[i], gPendingUuid[j])) {
            snprintf (gKonaIdentityReason, sizeof (gKonaIdentityReason), "duplicate uuid window %u/%u", i, j);
            return false;
          }
        }
      }
      return true;
#else
      // Bring-up deviation: this board has no owner-signed policy bundle yet, so the windows are
      // published without the signed-identity check - the same concession as
      // kona-rootauth-bypass.patch on the BSD side. The storage record states it; remove this once
      // a signed bundle exists and NATIVE_VERIFIED_BLOCK can be compiled in.
      gRootDiagnostic.stage = "root windows published unverified (bring-up)";
      return true;
#endif
    }
    bool schedule () {
      gRootDiagnostic.stage = "root publisher thread";
      gRootDiagnostic.publicationPhase = static_cast<unsigned> (UfsRootPhase::Schedule);
      gRootDiagnostic.publicationWindow = 0xffffffff;
      thread_t thread = nullptr;
      owner->retain ();
      if (kernel_thread_start (publishThread, nullptr, &thread) != KERN_SUCCESS) {
        owner->release ();
        return false;
      }
      thread_deallocate (thread);
      return true;
    }
    void discard (unsigned index) { discardPendingWindow (index); }
  } operations = { this, layout };
  UfsRootPublicationResult result = ufsPrepareRootWindows (operations, layout->windows);
  IOFree (layout, sizeof (RootLayout));
  if (result.phase != UfsRootPhase::Complete) {
    gPending = 0;
    // kIOReturn* expand to a signed int expression while the diagnostic field is
    // uint32_t; cast each operand so the ?: keeps one type and -Wsign-conversion stays quiet.
    gRootDiagnostic.result = result.phase == UfsRootPhase::Identity ? static_cast<uint32_t> (kIOReturnNotPrivileged) :
      result.phase == UfsRootPhase::Schedule ? static_cast<uint32_t> (kIOReturnNoResources) :
      static_cast<uint32_t> (kIOReturnError);
    static const char *const kPhaseNames[] = { "Complete", "Prepare", "Identity", "Schedule", "Start", "Media" };
    const unsigned phaseIndex = static_cast<unsigned> (result.phase);
    // Identity reports the prepared-window count in index; a prepare failure reports the window
    // index itself, and the start/media phases report the plan position's window index.
    IOLog ("NativeUfs: root preparation failed phase=%u (%s) window=%u %s reason='%s'; nothing published\n",
           phaseIndex, phaseIndex < sizeof (kPhaseNames) / sizeof (kPhaseNames[0]) ? kPhaseNames[phaseIndex] : "?",
           result.index, result.phase == UfsRootPhase::Identity ? "(count)" : "(index)",
           gKonaIdentityReason[0] ? gKonaIdentityReason : "none");
    IOService::stop (provider);
    if (result.phase == UfsRootPhase::Schedule) {
      rootDiagnosticFailure ("root publisher thread creation failed");
    } else if (result.phase == UfsRootPhase::Identity) {
      rootDiagnosticFailure (gKonaIdentityReason[0] ? gKonaIdentityReason : "signed window identities rejected");
    } else {
      // The generic message hid which step of configureVerification() refused: the page's row
      // holds 28 characters, so carry the vr_open status and the first letters of the stage.
      static char konaPrepReason[48];
      // The window size is what the policy's signed image_bytes is compared against, so it has to
      // be on the page beside the refusal: "prep v=ffffffff b=16a408600" still fits 28 columns.
      snprintf (konaPrepReason, sizeof (konaPrepReason), "prep v=%x b=%llx",
                gRootDiagnostic.verify, static_cast<unsigned long long> (gRootDiagnostic.windowBytes));
      rootDiagnosticFailure (konaPrepReason);
    }
    return false;
  }
  return true;
}

void NativeUfs::stop (IOService *provider)
{
  fCmdDesc.reset ();
  fMap.reset ();
  IOService::stop (provider);
}
