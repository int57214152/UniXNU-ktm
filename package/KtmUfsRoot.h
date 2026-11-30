// SPDX-License-Identifier: BSD-2-Clause-Patent
// Included after the ktm UFS transport. All reads target LUN 0.
#include "RootLayout.h"
#include "KtmRootHashes.generated.h"
#if defined(KTM_UFS_OWNER_ROOT)
#include "verified_root.h"
#include "KtmRootPolicies.generated.h"
extern "C" const struct vr_crypto vr_xnu_crypto;
#endif

static IOService *root_owner;
static uint64_t root_base;

struct KtmRootVerification {
    const KtmRootWindow *window;
#if defined(KTM_UFS_OWNER_ROOT)
    bool policy_verified;
#endif
#if defined(KTM_UFS_PAGED_HASHES)
    uint64_t cached_page = UINT64_MAX;
    uint8_t hashes[4096];
#endif
};
static KtmRootVerification root_verification[2];

static void root_digest(const void *data, size_t size, uint8_t (&digest)[32])
{
    SHA256_CTX context;
    SHA256_Init(&context);
    SHA256_Update(&context, data, size);
    SHA256_Final(digest, &context);
}

static IOReturn root_read(uint64_t lba, uint32_t blocks, void *data)
{
    for (const auto &window : ktm_root_windows) {
        const uint64_t first = (root_base + window.offset) / 4096;
        if (lba >= first && lba - first < window.blocks && blocks <= window.blocks - (lba - first)) {
            return hostRead4k(0, lba, blocks, data);
        }
    }
    return kIOReturnBadArgument;
}

#if defined(KTM_UFS_PAGED_HASHES)
static IOReturn root_hash_page(KtmRootVerification &state, uint64_t page)
{
    if (page >= ktm_root_hash_page_count) {
        return kIOReturnBadArgument;
    }
    if (state.cached_page == page) {
        return kIOReturnSuccess;
    }
    state.cached_page = UINT64_MAX;
    const auto result = hostRead4k(0, (root_base + ktm_root_hash_table_offset) / 4096 + page, 1, state.hashes);
    if (result != kIOReturnSuccess) {
        return result;
    }
    uint8_t digest[32];
    root_digest(state.hashes, sizeof(state.hashes), digest);
    if (memcmp(digest, ktm_root_block_hashes + page * sizeof(digest), sizeof(digest))) {
        return kIOReturnNotPrivileged;
    }
    state.cached_page = page;
    return kIOReturnSuccess;
}
#endif

#if defined(KTM_UFS_OWNER_ROOT)
static bool root_authenticate_policy(unsigned index)
{
    auto &state = root_verification[index];
    const auto &window = ktm_root_windows[index];
    const auto &identity = ktm_root_policy_identities[index];
    const auto *header = ktm_root_signed_headers + index * (VR_HEADER_BYTES + VR_SIGNATURE_BYTES);
    struct vr_view view = {};
    if (vr_open_header(header, VR_HEADER_BYTES + VR_SIGNATURE_BYTES, ktm_root_trusted_key,
                       1, &vr_xnu_crypto, &view) != VR_OK ||
        view.image_bytes != window.size || view.block_count != window.blocks ||
        memcmp(view.volume_uuid, identity.uuid, sizeof(view.volume_uuid)) ||
        memcmp(view.image_sha256, identity.digest, sizeof(view.image_sha256))) {
        return false;
    }
    // Bind the signed table digest to the same pages later used for live reads.
    SHA256_CTX context;
    SHA256_Init(&context);
    uint64_t offset = window.hash_offset;
    uint64_t remaining = window.blocks * 32;
    while (remaining) {
        if (root_hash_page(state, offset / 4096) != kIOReturnSuccess) {
            return false;
        }
        const auto in_page = offset % 4096;
        const auto count = remaining < 4096 - in_page ? remaining : 4096 - in_page;
        SHA256_Update(&context, state.hashes + in_page, count);
        offset += count;
        remaining -= count;
    }
    uint8_t digest[32];
    SHA256_Final(digest, &context);
    // The authenticated VROOT01 header stores the SHA-256 of the hash table here.
    state.policy_verified = !memcmp(digest, header + 88, sizeof(digest));
    return state.policy_verified;
}
#endif

static IOReturn root_verify(const void *context, uint64_t index, const void *data, size_t length)
{
    auto &state = *const_cast<KtmRootVerification *>(static_cast<const KtmRootVerification *>(context));
#if defined(KTM_UFS_OWNER_ROOT)
    if (!state.policy_verified) {
        return kIOReturnNotPrivileged;
    }
#endif
    const auto &window = *state.window;
    if (index >= window.blocks) {
        return kIOReturnBadArgument;
    }
    const uint64_t remaining = window.size - index * 4096;
    if (length != (remaining < 4096 ? remaining : 4096)) {
        return kIOReturnBadArgument;
    }
    uint8_t digest[32];
    root_digest(data, length, digest);
    const uint64_t offset = window.hash_offset + index * sizeof(digest);
#if defined(KTM_UFS_PAGED_HASHES)
    const uint64_t page = offset / 4096;
    // Each window serializes this callback and its bounce buffer under its IOLock.
    const auto result = root_hash_page(state, page);
    if (result != kIOReturnSuccess) {
        return result;
    }
    const auto *expected = state.hashes + offset % 4096;
#else
    const auto *expected = ktm_root_block_hashes + offset;
#endif
    return memcmp(digest, expected, sizeof(digest)) ? kIOReturnNotPrivileged : kIOReturnSuccess;
}

static OSSharedPtr<OSIterator> root_matching_media(const char *uuid)
{
    auto match = OSSharedPtr<OSDictionary>(IOService::serviceMatching("IOMedia"), OSNoRetain);
    auto props = OSSharedPtr<OSDictionary>(OSDictionary::withCapacity(1), OSNoRetain);
    auto name = OSSharedPtr<OSString>(OSString::withCString(uuid), OSNoRetain);
    if (!match || !props || !name || !props->setObject("UUID", name.get()) ||
        !match->setObject("IOPropertyMatch", props.get())) {
        return nullptr;
    }
    return OSSharedPtr<OSIterator>(IOService::getMatchingServices(match.get()), OSNoRetain);
}

static bool root_volume_exists(IOService *block, const char *uuid)
{
    auto services = root_matching_media(uuid);
    for (unsigned i = 0; services && i < 64; ++i) {
        auto *media = OSDynamicCast(IORegistryEntry, services->getNextObject());
        if (!media) {
            break;
        }
        auto parents = IORegistryIterator::iterateOver(media, gIOServicePlane,
            kIORegistryIterateRecursively | kIORegistryIterateParents);
        for (unsigned j = 0; parents && parents->isValid() && j < 256; ++j) {
            auto *entry = parents->getNextObject();
            if (!entry) {
                break;
            }
            if (entry == block && parents->isValid()) {
                return true;
            }
        }
    }
    return false;
}

static bool root_media_device(unsigned index, dev_t &device, char *path, size_t path_size)
{
#if defined(KTM_UFS_OWNER_ROOT)
    if (!root_verification[index].policy_verified) {
        return false;
    }
#endif
    const auto &window = ktm_root_windows[index];
    auto services = root_matching_media(window.uuid);
    if (!services) {
        return false;
    }
    auto *media = OSDynamicCast(IOService, services->getNextObject());
    if (!media || services->getNextObject() || media->isInactive() ||
        media->getProperty("Writable") != kOSBooleanFalse) {
        return false;
    }
    const auto *identity = OSDynamicCast(OSString, media->getProperty("UUID"));
    const auto *major_number = OSDynamicCast(OSNumber, media->getProperty(kIOBSDMajorKey));
    const auto *minor_number = OSDynamicCast(OSNumber, media->getProperty(kIOBSDMinorKey));
    if (!identity || strcmp(identity->getCStringNoCopy(), window.uuid) || !major_number || !minor_number ||
        major_number->unsigned64BitValue() > 255 || minor_number->unsigned64BitValue() > 0xffffff) {
        return false;
    }
    auto parents = IORegistryIterator::iterateOver(media, gIOServicePlane,
        kIORegistryIterateRecursively | kIORegistryIterateParents);
    bool verified = false;
    for (unsigned i = 0; parents && parents->isValid() && i < 256; ++i) {
        auto *entry = parents->getNextObject();
        if (!entry) {
            break;
        }
        if (ktmUfsBlockMatchesVerifier(entry, root_verify, &root_verification[index])) {
            verified = parents->isValid();
            break;
        }
    }
    if (!verified) {
        return false;
    }
    if (path) {
        const auto *name = OSDynamicCast(OSString, media->getProperty(kIOBSDNameKey));
        if (!name || path_size <= 5 || !name->getLength() || name->getLength() >= path_size - 5) {
            return false;
        }
        const char *value = name->getCStringNoCopy();
        for (unsigned i = 0; i < name->getLength(); ++i) {
            const char c = value[i];
            if ((c < 'a' || c > 'z') && (c < '0' || c > '9')) {
                return false;
            }
        }
        snprintf(path, path_size, "/dev/%s", value);
    }
    device = makedev(major_number->unsigned32BitValue(), minor_number->unsigned32BitValue());
    return device != NODEV;
}

static void root_publish_thread(void *, wait_result_t)
{
#if defined(KTM_UFS_OWNER_ROOT)
    for (unsigned index = 0; index < 2; ++index) {
        if (!root_authenticate_policy(index)) {
            panic("KTM root: owner policy rejected for %s", ktm_root_windows[index].name);
        }
    }
#endif
    const kern_return_t status = ktmStorageInit();
    if (status != KERN_SUCCESS) {
        panic("KTM root: IOStorageFamily initialization %x", status);
    }
    // SystemOS must be discoverable when BSD root matching finds the OS volume.
    for (unsigned position = 0; position < 2; ++position) {
        const unsigned index = 1 - position;
        const auto &window = ktm_root_windows[index];
        auto &state = root_verification[index];
        state.window = &window;
        auto *block = ktmPublishUfsBlock(root_owner, window.name, root_base + window.offset, window.size,
                                        root_read, root_verify, &state);
        if (!block) {
            panic("KTM root: %s block publication failed", window.name);
        }
        bool ready = false;
        for (unsigned attempt = 0; attempt < 250 && !ready; ++attempt) {
            ready = root_volume_exists(block, window.uuid);
            if (!ready) {
                IOSleep(100);
            }
        }
        block->release();
        if (!ready) {
            panic("KTM root: %s APFS media %s was not published", window.name, window.uuid);
        }
        IOLog("KTM root: published verified %s volume %s\n", window.name, window.uuid);
    }
}

static void start_ktm_root(IOService *owner, IOService *provider, IOMemoryMap &host,
                           IOMemoryMap &smmu, unsigned context, uint32_t fsr_before)
{
    RootLayout layout;
    const char *why = nullptr;
    if (!findRootLayout(&layout, &why, "unixnu", KTM_UFS_LUN0_LAST)) {
        if (why && !strcmp(why, "no selected root partition") &&
            read_register(smmu, context + 0x58) == fsr_before && !read_register(smmu, 0x48) &&
            hostStopQueue(&why)) {
            ktm_usb_handoff_probe(layout.gptHeaderCrc, layout.gptEntriesCrc, fsr_before, smmu);
        }
        gpt_failure(why ? why : "root partition", smmu, context, fsr_before);
    }
    uint8_t manifest[32];
    root_digest(gScratch, 4096, manifest);
    if (layout.manifestStatus || layout.windows != 2 || memcmp(manifest, ktm_root_manifest, sizeof(manifest))) {
        gpt_failure("root manifest rejected", smmu, context, fsr_before);
    }
#if defined(KTM_UFS_PAGED_HASHES)
    const uint64_t partition_bytes = (layout.userdataLast - layout.userdataFirst + 1) * 4096;
    if (layout.imageBytes != ktm_root_hash_table_offset ||
        ktm_root_hash_page_count > (partition_bytes - layout.imageBytes) / 4096) {
        gpt_failure("root hash table geometry", smmu, context, fsr_before);
    }
#endif
    root_base = layout.userdataFirst * 4096;
    if (read_register(smmu, context + 0x58) != fsr_before || read_register(smmu, 0x48) ||
        !owner->IOService::start(provider)) {
        gpt_failure("root provider start", smmu, context, fsr_before);
    }
    root_owner = owner;
    owner->retain();
    host.retain();
    thread_t thread = nullptr;
    if (kernel_thread_start(root_publish_thread, nullptr, &thread) != KERN_SUCCESS) {
        gpt_failure("root publisher thread", smmu, context, fsr_before);
    }
    thread_deallocate(thread);
}
