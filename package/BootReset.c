// SPDX-License-Identifier: MIT
// Board-level reboot into the OnePlus 8 Pro (IN2020, SM8250 / A650) bootloader.
//
// The stock msm-poweroff.c path writes two reboot-reason cells before resetting:
// the IMEM restart_reason word (qcom,msm-imem@146bf000 + 0x65c) and the PM8150 PON
// spare cell (SPMI SID 0, PPID 0x008, register 0x88f). The first is the direct
// word read by Qualcomm ABL; the second is the PMIC copy the same vendor function
// records. After both are written and read back, PSCI SYSTEM_RESET restarts the SoC.
//
// The SPMI layout is the SM8250 v5 map already used by this tree's Sm8250Keys /
// Sm8250TouchPower drivers (arbiter version 0x50010000, qcom,ee = 0, PM8150 PON
// subtype 0x04). Reads use the observer lane, writes the read/write channel slice
// owned by EE 0, and every poll is bounded.
#include <kern/clock.h>
#include <machine/machine_routines.h>
#include <vm/memory_types.h>
#include <stddef.h>
#include "BootResetCore.h"

extern vm_offset_t ml_io_map_unmappable(vm_offset_t, vm_size_t, uint32_t);
extern void ml_io_unmap(vm_offset_t, vm_size_t);
extern int snprintf(char *, size_t, const char *, ...);

enum {
    ImemBase = BR_IMEM_BASE,
    ImemSize = BR_IMEM_WINDOW,

    SpmiCore = 0x0c440000, SpmiCoreSize = 0x2000,
    SpmiCnfg = 0x0c40a000, SpmiCnfgSize = 0x26000,
    SpmiObs = 0x0e600000, SpmiObsSize = 0x100000,
    SpmiChnls = 0x0c600000, SpmiChnlsStride = 0x10000, SpmiChnlsSlice = 0x1000,

    SpmiApidMap = 0x0900, SpmiOwnership = 0x0700, SpmiMaxApids = 512,
    SpmiCmd = 0x00, SpmiStatus = 0x08, SpmiWdata0 = 0x10, SpmiRdata0 = 0x18,
    SpmiOpRead = 15u, SpmiOpWritel = 0u,
    SpmiStatusDone = 1u << 0, SpmiStatusErrors = 0x0eu,
    SpmiPollLimit = 1000,

    PonPpid = 0x008u, PonSubtype = 0x0805u, PonSpare = 0x088fu,
    PonGen2Subtype = 0x04u, PonReasonBootloader = 0x02u,

    PsciSystemReset = 0x84000009u
};

static inline uint32_t
spmi_rd(vm_offset_t base, uint32_t offset)
{
    uint32_t value = *(volatile uint32_t *)(base + offset);
    __asm__ volatile("dmb sy" ::: "memory");
    return value;
}

static inline void
spmi_wr(vm_offset_t base, uint32_t offset, uint32_t value)
{
    *(volatile uint32_t *)(base + offset) = value;
    __asm__ volatile("dsb sy" ::: "memory");
}

static uint64_t
psci(uint64_t fid, uint64_t arg)
{
    register uint64_t x0 __asm__("x0") = fid;
    register uint64_t x1 __asm__("x1") = arg;
    register uint64_t x2 __asm__("x2") = 0;
    register uint64_t x3 __asm__("x3") = 0;
    __asm__ volatile("smc #0"
                     : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3)
                     :
                     : "memory", "x4", "x5", "x6", "x7", "x8", "x9", "x10",
                       "x11", "x12", "x13", "x14", "x15", "x16", "x17");
    return x0;
}

// APID serving the PM8150 PON PPID on this EE, or -1. Prefers the mapping owned
// by EE 0 because only that one accepts writes.
static int
pon_find_apid(vm_offset_t core, vm_offset_t cnfg)
{
    int first = -1;
    for (uint32_t i = 0; i < SpmiMaxApids; ++i) {
        const uint32_t map = spmi_rd(core, SpmiApidMap + 4u * i);
        if (!map || ((map >> 8) & 0xfffu) != PonPpid) {
            continue;
        }
        if (first < 0) {
            first = (int)i;
        }
        if ((spmi_rd(cnfg, SpmiOwnership + 4u * i) & 7u) == 0u) {
            return (int)i;
        }
    }
    return first;
}

static int
pon_obs_read(vm_offset_t obs, int apid, uint32_t reg, uint8_t *value)
{
    const uint32_t off = (uint32_t)apid * 0x80u;
    spmi_wr(obs, off + SpmiCmd, (SpmiOpRead << 27) | ((reg & 0xffu) << 4));
    uint32_t status = 0;
    for (uint32_t polls = 0; polls < SpmiPollLimit; ++polls) {
        status = spmi_rd(obs, off + SpmiStatus);
        if (status & SpmiStatusDone) {
            break;
        }
        delay(1);
    }
    if (!(status & SpmiStatusDone)) {
        return 1;
    }
    if (status & SpmiStatusErrors) {
        return 2;
    }
    *value = (uint8_t)(spmi_rd(obs, off + SpmiRdata0) & 0xffu);
    return 0;
}

static int
pon_rw_write(vm_offset_t chnl, uint32_t reg, uint8_t value)
{
    spmi_wr(chnl, SpmiWdata0, value);
    spmi_wr(chnl, SpmiCmd, (SpmiOpWritel << 27) | ((reg & 0xffu) << 4));
    uint32_t status = 0;
    for (uint32_t polls = 0; polls < SpmiPollLimit; ++polls) {
        status = spmi_rd(chnl, SpmiStatus);
        if (status & SpmiStatusDone) {
            break;
        }
        delay(1);
    }
    if (!(status & SpmiStatusDone)) {
        return 1;
    }
    if (status & SpmiStatusErrors) {
        return 2;
    }
    return 0;
}

static int
pon_mark_bootloader(char *text, unsigned cap)
{
    vm_offset_t core = 0, cnfg = 0, obs = 0, chnl = 0;
    int rc = 1;

    core = ml_io_map_unmappable((vm_offset_t)SpmiCore, (vm_size_t)SpmiCoreSize, VM_WIMG_IO);
    cnfg = ml_io_map_unmappable((vm_offset_t)SpmiCnfg, (vm_size_t)SpmiCnfgSize, VM_WIMG_IO);
    obs = ml_io_map_unmappable((vm_offset_t)SpmiObs, (vm_size_t)SpmiObsSize, VM_WIMG_IO);
    if (!core || !cnfg || !obs) {
        snprintf(text, cap, "pon map refused core=%u cnfg=%u obs=%u",
                 core ? 1u : 0u, cnfg ? 1u : 0u, obs ? 1u : 0u);
        goto out;
    }

    const int apid = pon_find_apid(core, cnfg);
    if (apid < 0) {
        snprintf(text, cap, "pon apid not found ppid=%x", (unsigned)PonPpid);
        goto out;
    }

    uint8_t subtype = 0, before = 0, after = 0;
    rc = pon_obs_read(obs, apid, PonSubtype, &subtype);
    if (rc) {
        snprintf(text, cap, "pon apid=%x subtype read rc=%d", (unsigned)apid, rc);
        goto out;
    }

    // PM8150 PON subtype 0x04 is Gen2 (bits 7:1); older parts use bits 7:2.
    const uint32_t shift = subtype >= PonGen2Subtype ? 1u : 2u;
    const uint8_t mask = (uint8_t)(0xffu << shift);
    const uint8_t want = (uint8_t)(PonReasonBootloader << shift);

    rc = pon_obs_read(obs, apid, PonSpare, &before);
    if (!rc) {
        chnl = ml_io_map_unmappable(
            (vm_offset_t)(SpmiChnls + SpmiChnlsStride * (uint32_t)apid),
            (vm_size_t)SpmiChnlsSlice, VM_WIMG_IO);
        if (!chnl) {
            rc = 7;
        } else {
            const uint8_t next = (uint8_t)((before & (uint8_t)~mask) | want);
            rc = pon_rw_write(chnl, PonSpare, next);
            if (!rc) {
                rc = pon_obs_read(obs, apid, PonSpare, &after);
            }
        }
    }

    const int ok = !rc && (after & mask) == want;
    snprintf(text, cap, "pon apid=%x subtype=%02x spare %02x->%02x want %02x rc=%d %s",
             (unsigned)apid, subtype, before, after, want, rc, ok ? "ok" : "NOT TAKEN");
    rc = ok ? 0 : 8;

out:
    if (chnl) ml_io_unmap(chnl, SpmiChnlsSlice);
    if (obs) ml_io_unmap(obs, SpmiObsSize);
    if (cnfg) ml_io_unmap(cnfg, SpmiCnfgSize);
    if (core) ml_io_unmap(core, SpmiCoreSize);
    return rc;
}

// Writes "bootloader" into the IMEM restart-reason cell and the PMIC PON spare
// cell, verifies them, then issues PSCI SYSTEM_RESET. Returns only when something
// refused (text says what); a refusal leaves the cells as they were.
int
boot_reset_bootloader(char *text, unsigned cap)
{
    if (!text || !cap) {
        return 1;
    }

    volatile uint32_t *imem = (volatile uint32_t *)
        ml_io_map_unmappable((vm_offset_t)ImemBase, (vm_size_t)ImemSize, VM_WIMG_IO);
    if (!imem) {
        snprintf(text, cap, "reset refused: imem map refused");
        return 1;
    }

    uint32_t before = 0, after = 0;
    int rc = br_mark(imem, BR_REASON_BOOTLOADER, &before, &after);
    ml_io_unmap((vm_offset_t)imem, ImemSize);
    if (rc) {
        snprintf(text, cap, "reset refused: imem %08x -> %08x rc=%d", before, after, rc);
        return 10 + rc;
    }

    char pon[96];
    pon[0] = '\0';
    const int pon_rc = pon_mark_bootloader(pon, sizeof(pon));
    snprintf(text, cap, "reset: imem %08x -> %08x | %s pon_rc=%d",
             before, after, pon, pon_rc);

    // PSCI SYSTEM_RESET works on this firmware; it only returns if firmware refused.
    psci(PsciSystemReset, 0);
    return 99;
}
