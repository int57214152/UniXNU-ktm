// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/storage/IOBlockStorageDevice.h>
#include <mach/kmod.h>
#include "KtmUfsBlock.h"

// The same window reader and maximum transfer size used by the UFS transport.
static constexpr uint32_t kDataMax = 128 * 1024;
#include "RootWindowRead.h"

extern "C" {
extern kmod_info_t g_kernel_kmod_info;
kern_return_t OSKextLoadKextWithIdentifier(const char *);
void ktm_storage_static_init() __asm__("__GLOBAL__sub_I_KtmUfsBlock.cpp");
}

class KtmUfsBlock : public IOBlockStorageDevice {
    OSDeclareDefaultStructors(KtmUfsBlock)

    uint64_t absolute = 0;
    uint64_t bytes = 0;
    char label[32] = {};
    IOLock *lock = nullptr;
    uint8_t *bounce = nullptr;
    ReadBlocks readBlocks = nullptr;
    VerifyBlock verifyBlock = nullptr;
    const void *verification = nullptr;
    bool online = false;

public:
    bool configure(const char *name, uint64_t offset, uint64_t size, ReadBlocks read,
                   VerifyBlock verify, const void *context);
    bool start(IOService *provider) override;
    void quiesce();
    bool matchesVerifier(VerifyBlock verify, const void *context) const;
    void stop(IOService *provider) override;
    void free() override;
    IOReturn doEjectMedia() override { return kIOReturnUnsupported; }
    IOReturn doFormatMedia(UInt64) override { return kIOReturnNotWritable; }
    UInt32 doGetFormatCapacities(UInt64 *, UInt32) const override { return 0; }
    char *getVendorString() override { return const_cast<char *>("UniXNU"); }
    char *getProductString() override { return label; }
    char *getRevisionString() override { return const_cast<char *>("1.0"); }
    char *getAdditionalDeviceInfoString() override { return const_cast<char *>("ktm UFS window"); }
    IOReturn reportBlockSize(UInt64 *value) override { *value = 512; return kIOReturnSuccess; }
    IOReturn reportEjectability(bool *value) override { *value = false; return kIOReturnSuccess; }
    IOReturn reportMaxValidBlock(UInt64 *value) override { *value = bytes / 512 - 1; return kIOReturnSuccess; }
    IOReturn reportMediaState(bool *present, bool *changed) override;
    IOReturn reportRemovability(bool *value) override { *value = false; return kIOReturnSuccess; }
    IOReturn reportWriteProtection(bool *value) override { *value = true; return kIOReturnSuccess; }
    IOReturn doSynchronizeCache() override;
    IOReturn doSynchronize(UInt64, UInt64, IOOptionBits) override { return doSynchronizeCache(); }
    IOReturn getWriteCacheState(bool *value) override { *value = false; return kIOReturnSuccess; }
    IOReturn setWriteCacheState(bool) override { return kIOReturnUnsupported; }
    IOReturn doAsyncReadWrite(IOMemoryDescriptor *, UInt64, UInt64,
                             IOStorageAttributes *, IOStorageCompletion *) override;
};
OSDefineMetaClassAndStructors(KtmUfsBlock, IOBlockStorageDevice)

bool
KtmUfsBlock::configure(const char *name, uint64_t offset, uint64_t size, ReadBlocks read,
                       VerifyBlock verify, const void *context)
{
    if (lock || bounce || !name || !name[0] || strlen(name) >= sizeof(label) || !read || !verify ||
        !ufsWindowGeometry(offset, size)) {
        return false;
    }
    lock = IOLockAlloc();
    bounce = static_cast<uint8_t *>(IOMalloc(kDataMax));
    if (!lock || !bounce) {
        return false;
    }
    strlcpy(label, name, sizeof(label));
    absolute = offset;
    bytes = size;
    readBlocks = read;
    verifyBlock = verify;
    verification = context;
    return true;
}

bool
KtmUfsBlock::start(IOService *provider)
{
    if (!readBlocks || !IOBlockStorageDevice::start(provider)) {
        return false;
    }
    __atomic_store_n(&online, true, __ATOMIC_RELEASE);
    registerService();
    return true;
}

void
KtmUfsBlock::quiesce()
{
    IOLockLock(lock);
    __atomic_store_n(&online, false, __ATOMIC_RELEASE);
    IOLockUnlock(lock);
}

void
KtmUfsBlock::stop(IOService *provider)
{
    quiesce();
    IOBlockStorageDevice::stop(provider);
}

void
KtmUfsBlock::free()
{
    if (bounce) {
        IOFree(bounce, kDataMax);
    }
    if (lock) {
        IOLockFree(lock);
    }
    IOBlockStorageDevice::free();
}

IOReturn
KtmUfsBlock::reportMediaState(bool *present, bool *changed)
{
    *present = __atomic_load_n(&online, __ATOMIC_ACQUIRE);
    if (changed) {
        *changed = false;
    }
    return kIOReturnSuccess;
}

kern_return_t ktmStorageInit()
{
    kern_return_t result = OSKextLoadKextWithIdentifier("com.apple.iokit.IOStorageFamily");
    if (result != KERN_SUCCESS) {
        return result;
    }
    const auto name = OSSharedPtr<const OSSymbol>(OSSymbol::withCString("IOBlockStorageDevice"), OSNoRetain);
    const auto *parent = name ? OSMetaClass::getMetaClassWithName(name.get()) : nullptr;
    if (parent != &IOBlockStorageDevice::gMetaClass || parent->getClassSize() != sizeof(IOBlockStorageDevice)) {
        return KERN_INVALID_ARGUMENT;
    }
    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) {
        return KERN_RESOURCE_SHORTAGE;
    }
    ktm_storage_static_init();
    return OSMetaClass::postModLoad(handle);
}

IOService *ktmPublishUfsBlock(IOService *provider, const char *name, uint64_t offset, uint64_t size,
                             ReadBlocks read, VerifyBlock verify, const void *context)
{
    auto *device = OSTypeAlloc(KtmUfsBlock);
    if (!device) {
        return nullptr;
    }
    if (!device->init(static_cast<OSDictionary *>(nullptr)) ||
        !device->configure(name, offset, size, read, verify, context) || !device->attach(provider)) {
        device->release();
        return nullptr;
    }
    if (!device->start(provider)) {
        device->detach(provider);
        device->release();
        return nullptr;
    }
    return device;
}

void ktmQuiesceUfsBlock(IOService *service)
{
    static_cast<KtmUfsBlock *>(service)->quiesce();
}

bool KtmUfsBlock::matchesVerifier(VerifyBlock verify, const void *context) const
{
    return __atomic_load_n(&online, __ATOMIC_ACQUIRE) && verifyBlock == verify && verification == context;
}

bool ktmUfsBlockMatchesVerifier(IORegistryEntry *entry, VerifyBlock verify, const void *context)
{
    auto *device = OSDynamicCast(KtmUfsBlock, entry);
    return device && device->matchesVerifier(verify, context);
}

IOReturn
KtmUfsBlock::doSynchronizeCache()
{
    return __atomic_load_n(&online, __ATOMIC_ACQUIRE) ? kIOReturnSuccess : kIOReturnNotReady;
}

IOReturn
KtmUfsBlock::doAsyncReadWrite(IOMemoryDescriptor *buffer, UInt64 block, UInt64 count,
                             IOStorageAttributes *, IOStorageCompletion *completion)
{
    if (!buffer || !completion || !completion->action || !count || block >= bytes / 512 ||
        count > bytes / 512 - block || buffer->getLength() < count * 512) {
        return kIOReturnBadArgument;
    }
    if (buffer->getDirection() != kIODirectionIn) {
        return kIOReturnNotWritable;
    }
    if (!__atomic_load_n(&online, __ATOMIC_ACQUIRE)) {
        return kIOReturnNotReady;
    }
    struct Operations {
        KtmUfsBlock &device;
        IOMemoryDescriptor &destination;
        void lock() { IOLockLock(device.lock); }
        void unlock() { IOLockUnlock(device.lock); }
        IOReturn read(uint64_t lba, uint32_t blocks, void *data)
        {
            if (!__atomic_load_n(&device.online, __ATOMIC_ACQUIRE)) {
                return kIOReturnNotReady;
            }
            return device.readBlocks(lba, blocks, data);
        }
        IOReturn verify(uint64_t index, const void *data, size_t length)
        {
            return device.verifyBlock(device.verification, index, data, length);
        }
        uint64_t copy(uint64_t offset, const void *data, uint64_t length)
        {
            return destination.writeBytes(offset, data, length);
        }
    } operations = { *this, *buffer };
    const auto result = ufsReadWindow(operations, absolute, bytes, block, count, bounce);
    completion->action(completion->target, completion->parameter, result.status, result.done);
    return kIOReturnSuccess;
}
