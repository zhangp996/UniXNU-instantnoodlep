// SPDX-License-Identifier: BSD-2-Clause-Patent
// IN2020 DSI0 backlight service (AMD678UW01 panel), using the reference
// AppleARMBacklight OS interface and DSI brightness transport.
#include <IOKit/IOLib.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <kern/clock.h>
#include <kern/thread_call.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSSymbol.h>
#include <sys/proc.h>

#include "In2020BacklightTransport.h"
#include "In2020BacklightService.h"

extern "C" void in2020_backlight_static_init(void) __asm__("__GLOBAL__sub_I_In2020BacklightBoard.cpp");

extern "C" void in2020_backlight_start(void)
{
    startIn2020Backlight();
}
