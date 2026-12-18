/* Local offline trial: register source UFS adapter after original storage family. */
#include <IOKit/IOService.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/storage/IOBlockStorageDevice.h>
#include <libkern/OSKextLib.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSSymbol.h>
#include <pexpert/pexpert.h>
#include <mach/kmod.h>
extern kmod_info_t g_kernel_kmod_info;
extern "C" void target_base_init(void) __asm__("__GLOBAL__sub_I_IOBlockStorageDevice.cpp");
extern "C" void target_ufs_init(void) __asm__("__GLOBAL__sub_I_NativeUfs.cpp");
static const OSMetaClass *targetStorageParent;
extern "C" const OSMetaClass *native_source_storage_parent(void) {
    if (!targetStorageParent) panic("TSREG: parent requested before original family lookup");
    return targetStorageParent;
}
extern "C" void native_source_storage_start(void);
extern "C" __attribute__((noinline)) void native_source_storage_start(void) {
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("native-source-storage", &enabled, sizeof(enabled)) || enabled != 1) return;
    printf("TSREG: begin target local trial\n");
    OSReturn status = OSKextLoadKextWithIdentifier("com.apple.iokit.IOStorageFamily");
    printf("TSREG: load family status=0x%x\n", (unsigned)status);
    if (status != kOSReturnSuccess) return;
    const OSSymbol *name = OSSymbol::withCString("IOBlockStorageDevice");
    targetStorageParent = name ? OSMetaClass::getMetaClassWithName(name) : nullptr;
    unsigned long originalSize = targetStorageParent ? targetStorageParent->getClassSize() : 0UL;
    printf("TSREG: parent=%p class_size=%lu expected=%lu\n", (void *)targetStorageParent, originalSize, (unsigned long)sizeof(IOBlockStorageDevice));
    if (name) name->release();
    if (!targetStorageParent || originalSize != sizeof(IOBlockStorageDevice)) { printf("TSREG: original ABI unavailable or mismatch; no classes registered\n"); return; }
    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) { printf("TSREG: preModLoad failed\n"); return; }
    printf("TSREG: preModLoad handle=%p\n", handle);
    target_base_init();
    target_ufs_init();
    status = OSMetaClass::postModLoad(handle);
    printf("TSREG: postModLoad status=0x%x\n", (unsigned)status);
    if (status != kOSReturnSuccess) return;
    OSDictionary *matching = IOService::serviceMatching("IOPlatformExpertDevice");
    IOService *provider = matching ? IOService::waitForMatchingService(matching, 5000000000ULL) : nullptr;
    if (matching) matching->release();
    printf("TSREG: platform provider=%p\n", provider);
    if (!provider) return;
    IOService *driver = OSDynamicCast(IOService, OSMetaClass::allocClassWithName("NativeUfs"));
    printf("TSREG: NativeUfs service=%p\n", driver);
    if (!driver) return;
    const char *step = !driver->init() ? "init" : !driver->attach(provider) ? "attach" : !driver->start(provider) ? "start-returned-false" : "started";
    printf("TSREG: NativeUfs %s\n", step);
}
