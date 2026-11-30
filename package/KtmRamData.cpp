// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <IOKit/IOLib.h>
#include <IOKit/storage/IOBlockStorageDevice.h>
#include <mach/kmod.h>
#include <sys/errno.h>
#include <sys/types.h>

extern "C" {
extern kmod_info_t g_kernel_kmod_info;
void ktm_ram_static_init() __asm__("__GLOBAL__sub_I_NativeRamBlock.cpp");
int native_ram_block_volume_device(const char *, dev_t *, char *, size_t);
}

extern "C" int ktm_prepare_ram_data(const char *uuid)
{
    const auto storage = OSSharedPtr<const OSSymbol>(OSSymbol::withCString("IOBlockStorageDevice"), OSNoRetain);
    const auto *parent = storage ? OSMetaClass::getMetaClassWithName(storage.get()) : nullptr;
    if (parent != &IOBlockStorageDevice::gMetaClass || parent->getClassSize() != sizeof(IOBlockStorageDevice)) {
        return ENXIO;
    }
    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) {
        return ENOMEM;
    }
    ktm_ram_static_init();
    if (OSMetaClass::postModLoad(handle) != KERN_SUCCESS) {
        return ENXIO;
    }

    const auto object = OSSharedPtr<OSObject>(OSMetaClass::allocClassWithName("NativeRamBlock"), OSNoRetain);
    auto *ram = OSDynamicCast(IOService, object.get());
    auto *provider = IOService::getResourceService();
    if (!ram || !provider || !ram->init() || !ram->attach(provider)) {
        return ENXIO;
    }
    if (!ram->start(provider)) {
        ram->detach(provider);
        return EIO;
    }

    dev_t device;
    char path[64];
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        if (native_ram_block_volume_device(uuid, &device, path, sizeof(path))) {
            IOLog("KTM Data: RAM APFS %s is %s\n", uuid, path);
            return 0;
        }
        IOSleep(50);
    }
    return ETIMEDOUT;
}
