// SPDX-License-Identifier: BSD-2-Clause-Patent
// Root queue takeover; shared with the host fault-injection harness.
static bool hostWaitRegister (unsigned offset, uint32_t mask, uint32_t value)
{
  uint64_t deadline;
  clock_interval_to_deadline (100, kMillisecondScale, &deadline);
  do {
    if ((read32 (gHost.hc, offset) & mask) == value) return true;
    IODelay (10);
  } while (mach_absolute_time () < deadline);
  return false;
}

static bool hostStopQueue (const char **why)
{
  printf ("TSDBG stop pre: hce=%08x hcs=%08x is=%08x u58=%08x u78=%08x u60=%08x u5c=%08x u24=%08x\n",
          read32 (gHost.hc, 0x34), read32 (gHost.hc, 0x30), read32 (gHost.hc, 0x20),
          read32 (gHost.hc, 0x58), read32 (gHost.hc, 0x78), read32 (gHost.hc, 0x60),
          read32 (gHost.hc, 0x5c), read32 (gHost.hc, 0x24));
  // Confirm the firmware has no active transfer/task before changing its
  // request list or the storage stream's SMMU routing.
  if (!(read32 (gHost.hc, 0x34) & 1) || (read32 (gHost.hc, 0x30) & 0x0f) != 0x0f) {
    recordTransport (kIOReturnNotReady, 15);
    *why = "controller not ready for takeover";
    return false;
  }
  if (read32 (gHost.hc, 0x58) || read32 (gHost.hc, 0x78)) {
    recordTransport (kIOReturnBusy, 15);
    *why = "firmware request outstanding";
    return false;
  }
  if (read32 (gHost.hc, 0x20) & kUfsFatalStatus) {
    recordTransport (kIOReturnIOError, 15);
    *why = "firmware controller error";
    return false;
  }
  hostWrite (0x24, 0);
  hostWrite (0x60, 0);
  printf ("TSDBG stop post0: u60=%08x u5c=%08x u24=%08x\n",
          read32 (gHost.hc, 0x60), read32 (gHost.hc, 0x5c), read32 (gHost.hc, 0x24));
  if (!hostWaitRegister (0x60, 1, 0)) {
    printf ("TSDBG stop wait failed: u60=%08x\n", read32 (gHost.hc, 0x60));
    recordTransport (kIOReturnTimeout, 15);
    *why = "request list stop";
    return false;
  }
  return true;
}

static bool hostStartQueue (const char **why)
{
  printf ("TSDBG start enter: phys=%llx u50=%08x u54=%08x u60=%08x\n",
          (unsigned long long) gHost.phys, read32 (gHost.hc, 0x50), read32 (gHost.hc, 0x54), read32 (gHost.hc, 0x60));
  hostWrite (0x50, static_cast<uint32_t> (gHost.phys));
  hostWrite (0x54, static_cast<uint32_t> (gHost.phys >> 32));
  if (read32 (gHost.hc, 0x50) != uint32_t (gHost.phys) ||
      read32 (gHost.hc, 0x54) != uint32_t (gHost.phys >> 32)) {
    recordTransport (kIOReturnIOError, 15);
    *why = "request list address";
    return false;
  }
  gRootDiagnostic.isBefore = read32 (gHost.hc, 0x20);
  hostWrite (0x20, gRootDiagnostic.isBefore);
  hostWrite (0x60, 1);
  if (!hostWaitRegister (0x60, 1, 1) || !hostWaitRegister (0x30, 3, 3)) {
    recordTransport (kIOReturnTimeout, 15);
    *why = "request list ready";
    return false;
  }
  return true;
}
