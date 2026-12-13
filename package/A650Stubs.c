/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/*
 * Weak fallbacks for board services the A650 driver references but this port
 * does not provide.
 *
 *   native_gop_handoff_call / native_gop_handoff_memory
 *       The Android port renders through GopFramebuffer; this IN2020 tree
 *       renders through BootProgress into the ABL framebuffer, so the GOP
 *       presenter is not selected. The driver only uses these for the Metal
 *       scanout handoff, which is not part of the kernel build.
 *   boot_log_export_put
 *       BootLog's userspace export (Metal plugin), not built here.
 *   native_gpu_dcvs / native_pmap_user_mappings
 *       The A740 parity source's DVFS table and pmap user-mapping audit; both
 *       are weak imports in the driver and no board module defines them.
 *
 * A static kernel link refuses to leave a weak import undefined, so these
 * definitions have to exist even though no code path in this revision reaches
 * them. They return refusals, not fake success: the GPU probe reads the weak
 * function address before calling it and stays off when the service is absent.
 */
#include <stddef.h>
#include <stdint.h>

/* kIOReturnUnsupported: the driver treats it as "this board has no GOP handoff". */
#define A650_IORETURN_UNSUPPORTED 0xE00002C7u

__attribute__((weak)) uint32_t native_gpu_dcvs[15];

__attribute__((weak)) unsigned int
native_pmap_user_mappings(unsigned int ppnum, void **pmap, uint64_t *va, char *name)
{
	(void)ppnum;
	(void)pmap;
	(void)va;
	(void)name;
	return 0;
}

__attribute__((weak)) int
boot_log_export_put(uint32_t generation, uint32_t total, uint32_t offset,
    const void *data, uint32_t size)
{
	(void)generation;
	(void)total;
	(void)offset;
	(void)data;
	(void)size;
	return -1;
}

__attribute__((weak)) uint32_t
native_gop_handoff_call(uint32_t op, void *task, const void *in, size_t in_size,
    void *out, size_t out_size)
{
	(void)op;
	(void)task;
	(void)in;
	(void)in_size;
	(void)out;
	(void)out_size;
	return A650_IORETURN_UNSUPPORTED;
}

__attribute__((weak)) void *
native_gop_handoff_memory(void)
{
	return NULL;
}
