// SPDX-License-Identifier: MIT
// Board-owned stubs for the A650 bring-up subset. The GPU hand-off symbols
// belong to the GOP presenter, which this iOS 16 display path does not use yet.
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOTypes.h>
#include <mach/mach_types.h>
#include <stdint.h>
#include <stddef.h>
extern "C" IOReturn native_gop_handoff_call(uint32_t, task_t, const void *, size_t, void *, size_t)
{
    return kIOReturnUnsupported;
}
extern "C" IOMemoryDescriptor *native_gop_handoff_memory(void)
{
    return nullptr;
}
