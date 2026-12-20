/* Target-local compatibility providers for the official sheng BootProgress layer.
 * This is NOT part of UniXNU-sheng and paints no pixels.  The complete
 * official BootProgress.c renders through the already mapped XNU framebuffer.
 * xnu10063 without sheng's UFS/touch/telemetry archives does not define these
 * strongly referenced symbols.  Keep all unavailable telemetry at zero so
 * absent hardware is never reported as present or accepted.
 */
#include <stdint.h>
#include <stddef.h>

__attribute__((weak)) volatile uint64_t native_ufs_block_reads = 0;
__attribute__((weak)) volatile uint64_t native_ufs_verified_blocks = 0;
__attribute__((weak)) volatile uint64_t native_ufs_block_failures = 0;
__attribute__((weak)) volatile uint32_t native_ufs_integrity_failures = 0;
__attribute__((weak)) volatile uint32_t native_ufs_blocks_published = 0;
__attribute__((weak)) volatile uint32_t native_virtio_ready = 0;
__attribute__((weak)) volatile uint32_t native_virtio_read_requests = 0;
__attribute__((weak)) volatile uint32_t native_virtio_read_failures = 0;
__attribute__((weak)) volatile uint64_t native_virtio_verified_blocks = 0;
__attribute__((weak)) volatile uint64_t native_ram_block_bytes = 0;
__attribute__((weak)) volatile int native_owner_root_accepted = 0;
__attribute__((weak)) volatile uint32_t native_touch_seq = 0;
__attribute__((weak)) volatile int native_touch_xs[12];
__attribute__((weak)) volatile int native_touch_ys[12];
__attribute__((weak)) volatile unsigned boot_process_passes = 0;

__attribute__((weak)) void native_ufs_progress_text(char *out, size_t cap) {
    static const char text[] = "UFS telemetry unavailable on target build";
    size_t i = 0;
    if (!out || !cap) return;
    while (i + 1 < cap && text[i]) { out[i] = text[i]; ++i; }
    out[i] = 0;
}

__attribute__((weak)) uint64_t boot_diag_scan(uint64_t budget) { (void)budget; return 0; }
__attribute__((weak)) int boot_diag_stream(int (*sink)(const void *, uint32_t, void *), void *ctx) {
    (void)sink; (void)ctx; return 0;
}
