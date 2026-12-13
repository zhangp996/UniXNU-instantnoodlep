/* SPDX-License-Identifier: MIT
 *
 * NativeAdrenoMetal plugin <-> self-built kernel IOAcceleratorES service ABI.
 *
 * The service side (kernel worker, ufs186) implements:
 *   - IOService class name matching "IOAcceleratorES"
 *   - properties MetalPluginName = "NativeAdrenoMetal",
 *     MetalPluginClassName = "NativeAdrenoMetalDevice"
 *   - an external-method dispatch table with the selectors below.
 *
 * The plugin side (this bundle) opens the service and calls selector 0 and 1 from
 * -initWithAcceleratorPort:. No input structure is needed for either selector; the
 * reply has a fixed 32-byte shape and both sides must keep the first two words
 * (abi_version, struct_size) and, for selector 1, capabilities in the same place.
 *
 * The plugin asks for the 32-byte reply first and then falls back to 8- and 4-byte
 * structure outputs and to scalar output, so a kernel that declares a smaller (or a
 * scalar-only) dispatch while ufs186 settles the table still answers. The preferred
 * and documented shape is the 32-byte structure below.
 *
 * This header is plain C: the kernel service can include it as is.
 */
#ifndef NATIVE_ADRENO_METAL_ABI_H
#define NATIVE_ADRENO_METAL_ABI_H

#include <stdint.h>

/* Reply layout version. Bump only when a field changes meaning. */
#define NAM_ABI_VERSION 1u

/* sizeof(nam_abi_reply): the structure output size the plugin asks for. */
#define NAM_ABI_REPLY_SIZE 32u

/* External-method selectors. Selector 0 must answer on every service that loads the
 * plugin; selector 1 advertises what the kernel can do. */
#define NAM_SELECTOR_VERSION 0u
#define NAM_SELECTOR_CAPABILITIES 1u

/* Capability bits returned by selector 1. The plugin needs NAM_CAP_DEVICE today; the
 * rest describe the user-client surface ufs186 adds (BO, mapping, submit, fence, queue)
 * so the plugin can gate features instead of guessing. */
#define NAM_CAP_DEVICE (1ull << 0)
#define NAM_CAP_BO_ALLOC (1ull << 1)
#define NAM_CAP_BO_MAP (1ull << 2)
#define NAM_CAP_SUBMIT (1ull << 3)
#define NAM_CAP_FENCE (1ull << 4)
#define NAM_CAP_QUEUE (1ull << 5)

/* IOServiceOpen type the plugin tries after type 0 fails. The kernel's newUserClient
 * may use type 0 (owner) or this plugin type; both are attempted, type 0 first. */
#define NAM_OPEN_TYPE_PLUGIN 0x4147u

/* Selector 0 and 1 reply. Zeroed fields mean "not reported". */
typedef struct {
    uint32_t abi_version;  /* NAM_ABI_VERSION the kernel implements */
    uint32_t struct_size;  /* sizeof(nam_abi_reply) as the kernel sees it */
    uint64_t capabilities; /* NAM_CAP_* bits; zero for selector 0 */
    uint64_t reserved[2];
} nam_abi_reply;

#endif /* NATIVE_ADRENO_METAL_ABI_H */
