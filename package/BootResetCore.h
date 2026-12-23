// SPDX-License-Identifier: MIT
// Reboot-into-fastboot control for the OnePlus 8 Pro (IN2020, SM8250 / A650):
// one word of the Qualcomm IMEM restart-reason cell, written and read back
// before PSCI SYSTEM_RESET. Register facts come from the phone's own stock
// flattened device tree (instantnoodlep-stock-fdt.dtb):
//
//   qcom,msm-imem@146bf000   reg = <0x146bf000 0x1000>
//   restart_reason@65c       reg = <0x65c 0x04>          -> physical 0x146bf65c
//   psci                     compatible = "arm,psci-1.0", method = "smc"
//
// The stock bootloader reads that word as the reboot reason; 0x77665500 is what
// Qualcomm's msm-poweroff.c writes for "bootloader".
#ifndef BOOT_RESET_CORE_H
#define BOOT_RESET_CORE_H
#ifndef BOOT_RESET_CORE_TYPES
#include <stdint.h>
#endif

enum {
  BR_IMEM_BASE = 0x146bf000,
  BR_IMEM_WINDOW = 0x1000,
  BR_IMEM_REASON_BYTE = 0x65c,
  BR_REASON_BOOTLOADER = 0x77665500u,
  BR_REASON_RECOVERY = 0x77665501u
};

// The compiler must not move the store after the caller's reset, and the read-back
// must observe the written value rather than a cached one.
#if defined(__aarch64__)
#define BR_BARRIER() __asm__ volatile("dsb sy" ::: "memory")
#else
#define BR_BARRIER() __asm__ volatile("" ::: "memory")
#endif

// Writes the reason word and reads it back. 0 = written and verified.
static inline int br_mark(volatile uint32_t *imem, uint32_t value, uint32_t *before, uint32_t *after) {
  volatile uint32_t *cell = imem + BR_IMEM_REASON_BYTE / 4;
  *before = *cell;
  *cell = value;
  BR_BARRIER();
  *after = *cell;
  return *after == value ? 0 : 1;
}

// Reads the cell without writing. 0 = read.
static inline int br_read(volatile uint32_t *imem, uint32_t *value) {
  *value = imem[BR_IMEM_REASON_BYTE / 4];
  return 0;
}

// A value the bootloader will consume as a reason it knows.
static inline int br_known(uint32_t value) {
  return value == 0 || value == BR_REASON_BOOTLOADER || value == BR_REASON_RECOVERY;
}
#endif
