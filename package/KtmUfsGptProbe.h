// SPDX-License-Identifier: BSD-2-Clause-Patent
// Board adapter for the shared NativeUfs legacy queue and command paths.
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <kern/clock.h>
#include <kern/task.h>
#include <libkern/crc.h>
#if defined(KTM_UFS_ROOT)
#include <IOKit/IOBSD.h>
#include <libkern/crypto/sha2.h>
#include <sys/param.h>
#include <sys/types.h>
#endif
#include "RootDiagnostics.h"
#include "TransferPoll.h"
#if defined(KTM_USB_HANDOFF_PROBE)
#include "KtmDwc3Probe.h"
#endif

namespace {
#include "RootTransportLayout.h"

UfsRootDiagnostics gRootDiagnostic;
struct ProbeTransport {
    IOMemoryMap *hc;
    IOBufferMemoryDescriptor *dma;
    uint8_t *virt;
    uint64_t phys;
    IOLock *lock;
    bool ready;
    bool poisoned;
} gHost;

static uint32_t read32(IOMemoryMap *mapping, unsigned offset)
{
    return read_register(*mapping, offset);
}

static void hostWrite(unsigned offset, uint32_t value)
{
    auto *address = reinterpret_cast<volatile uint32_t *>(gHost.hc->getVirtualAddress() + offset);
    __asm__ volatile("dsb sy" ::: "memory");
    *address = value;
    __asm__ volatile("dsb sy" ::: "memory");
}

// The page-aligned arena dedicates whole cache lines to each DMA area.
static void cacheCivac(const void *start, size_t length)
{
    const auto first = reinterpret_cast<uintptr_t>(start);
    for (uintptr_t line = first; line < first + length; line += 64) {
        __asm__ volatile("dc civac, %0" :: "r"(line) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static void cacheInvalidate(const void *start, size_t length)
{
    const auto first = reinterpret_cast<uintptr_t>(start);
    __asm__ volatile("dsb sy" ::: "memory");
    for (uintptr_t line = first; line < first + length; line += 64) {
        __asm__ volatile("dc ivac, %0" :: "r"(line) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static IOReturn recordTransport(IOReturn result, uint32_t ocs)
{
    gRootDiagnostic.result = static_cast<uint32_t>(result);
    gRootDiagnostic.ocs = ocs;
    return result;
}

#include "RootQueue.h"
#include "RootCommands.h"
#if defined(KTM_USB_HANDOFF_PROBE)
#include "RootWindowRead.h"

// Exercise the same 512-byte-to-4 KiB window reads used by NativeUfsBlock.
static bool read_gpt_window(uint8_t *gpt)
{
    static uint8_t bounce[8192];
    struct Operations {
        uint8_t *destination;
        void lock() {}
        void unlock() {}
        IOReturn read(uint64_t lba, uint32_t blocks, void *out)
        {
            if (lba < 1 || lba > 2 || blocks > 3 - lba) {
                return kIOReturnBadArgument;
            }
            return hostRead4k(0, lba, blocks, out);
        }
        IOReturn verify(uint64_t, const void *, size_t) { return kIOReturnSuccess; }
        uint64_t copy(uint64_t offset, const void *data, uint64_t bytes)
        {
            memcpy(destination + offset, data, bytes);
            return bytes;
        }
    } operations = {gpt};
    const auto first = ufsReadWindow(operations, 4096, 8192, 0, 7, bounce);
    if (first.status != kIOReturnSuccess || first.done != 7 * 512) {
        return false;
    }
    operations.destination += first.done;
    const auto second = ufsReadWindow(operations, 4096, 8192, 7, 9, bounce);
    return second.status == kIOReturnSuccess && second.done == 9 * 512;
}
#endif

static void __attribute__((noreturn))
gpt_failure(const char *reason, IOMemoryMap &smmu, unsigned context, uint32_t fsr_before)
{
    const auto &d = gRootDiagnostic;
    panic("KTM R27 UFS GPT: %s\n"
          "STAGE=%s CMD=%u OP=%02x RESULT=%08x OCS=%02x\n"
          "RSP=%08x SCSI=%04x SENSE=%06x PROTO=%u\n"
          "DB=%08x SEEN=%08x IS=%08x LINK=%x TX=%x->%x\n"
          "DMA=%llx GFSR=%08x FSR=%08x->%08x",
          reason, d.stage, d.command, d.opcode, d.result, d.ocs,
          d.response, d.scsi, d.sense, d.protocol, read32(gHost.hc, 0x58), d.dbSeen,
          read32(gHost.hc, 0x20), d.linkResult, d.txBefore, d.txAfter,
          static_cast<unsigned long long>(gHost.phys), read_register(smmu, 0x48),
          fsr_before, read_register(smmu, context + 0x58));
}

static uint32_t gpt_le32(const uint8_t *field)
{
    return uint32_t(field[0]) | (uint32_t(field[1]) << 8) |
           (uint32_t(field[2]) << 16) | (uint32_t(field[3]) << 24);
}

static uint64_t gpt_le64(const uint8_t *field)
{
    return gpt_le32(field) | (uint64_t(gpt_le32(field + 4)) << 32);
}

#if defined(KTM_UFS_ROOT)
#include "KtmUfsRoot.h"
#endif

#if defined(KTM_UFS_MEDIA_PROBE)
static IOService *media_probe_owner;
static IOMemoryMap *media_probe_smmu;
static unsigned media_probe_context;
static uint32_t media_probe_fsr;
static uint32_t media_probe_reads;

static IOReturn media_probe_read(uint64_t lba, uint32_t blocks, void *data)
{
    if (lba < 1 || lba > 2 || blocks > 3 - lba) {
        return kIOReturnBadArgument;
    }
    return hostRead4k(0, lba, blocks, data);
}

static IOReturn media_probe_verify(const void *expected, uint64_t block, const void *data, size_t length)
{
    if (block >= 2 || length != 4096 || memcmp(data, static_cast<const uint8_t *>(expected) + block * 4096, length)) {
        return kIOReturnIOError;
    }
    __atomic_fetch_or(&media_probe_reads, 1U << block, __ATOMIC_RELAXED);
    return kIOReturnSuccess;
}

static bool media_probe_published(IOService *block)
{
    auto drivers = block->getClientIterator();
    while (drivers) {
        auto *driver = OSDynamicCast(IOService, drivers->getNextObject());
        if (!driver) {
            break;
        }
        auto media = driver->getClientIterator();
        while (media) {
            auto *service = OSDynamicCast(IOService, media->getNextObject());
            if (!service) {
                break;
            }
            const auto *size = OSDynamicCast(OSNumber, service->getProperty("Size"));
            if (service->metaCast("IOMedia") && size && size->unsigned64BitValue() == 8192 &&
                service->getProperty("Whole") == kOSBooleanTrue &&
                service->getProperty("Writable") == kOSBooleanFalse) {
                return true;
            }
        }
    }
    return false;
}

static void media_probe_thread(void *baseline, wait_result_t)
{
    const kern_return_t init = ktmStorageInit();
    IOService *block = init == KERN_SUCCESS ? ktmPublishUfsBlock(media_probe_owner, "ktm-gpt-check", 4096, 8192,
                                                               media_probe_read, media_probe_verify, baseline) : nullptr;
    bool found = false;
    if (block) {
        for (unsigned attempt = 0; attempt < 50; ++attempt) {
            found = media_probe_published(block);
            if (found && __atomic_load_n(&media_probe_reads, __ATOMIC_RELAXED)) {
                break;
            }
            IOSleep(100);
        }
        ktmQuiesceUfsBlock(block);
        // The registry and clients retain the published device until reset.
        block->release();
    }
    const char *why = nullptr;
    if (!hostStopQueue(&why)) {
        gpt_failure(why, *media_probe_smmu, media_probe_context, media_probe_fsr);
    }
    const uint32_t fsr = read_register(*media_probe_smmu, media_probe_context + 0x58);
    if (fsr != media_probe_fsr || read_register(*media_probe_smmu, 0x48)) {
        gpt_failure("SMMU fault changed", *media_probe_smmu, media_probe_context, media_probe_fsr);
    }
    ktm_usb_handoff_probe(static_cast<uint32_t>(init), unsigned(found), fsr, *media_probe_smmu,
                          __atomic_load_n(&media_probe_reads, __ATOMIC_RELAXED));
}
#endif

static void
probe_gpt(IOService *owner, IOService *provider, IOMemoryMap &smmu, unsigned context, uint32_t fsr_before)
{
    constexpr unsigned block_size = 4096;
    constexpr uint32_t expected_last = KTM_UFS_LUN0_LAST;
    static uint8_t gpt[2 * block_size];
    const auto failure = [&](const char *reason) {
        gpt_failure(reason, smmu, context, fsr_before);
    };

    // Keep the arena alive even if the controller times out with an owned slot.
    const auto writable = OSSharedPtr<IODeviceMemory>(
        IODeviceMemory::withRange(UFS_HC_BASE, UFS_HC_SIZE), OSNoRetain);
    const auto host_map = OSSharedPtr<IOMemoryMap>(
        writable ? writable->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr, OSNoRetain);
    if (!host_map) {
        panic("KTM R27 UFS GPT: controller mapping failed");
    }
    gHost.hc = host_map.get();
    gRootDiagnostic.stage = "DMA arena";
    const IOOptionBits dma_options = static_cast<IOOptionBits>(kIODirectionInOut) |
                                    static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous) |
                                    static_cast<IOOptionBits>(kIOMemoryMapperNone);
    gHost.dma = IOBufferMemoryDescriptor::inTaskWithOptions(
        kernel_task, dma_options, kDmaBytes, block_size);
    gHost.lock = IOLockAlloc();
    if (!gHost.dma || !gHost.lock) {
        failure("allocation");
    }
    gHost.virt = static_cast<uint8_t *>(gHost.dma->getBytesNoCopy());
    IOByteCount contiguous = 0;
    gHost.phys = gHost.dma->getPhysicalSegment(0, &contiguous, kIOMemoryMapperNone);
    // R26 ID2 reports 36 bits for IAS, OAS and UBS. Also respect HC CAP.64AS.
    const uint64_t limit = (read32(gHost.hc, 0) & (1U << 24)) ? (1ULL << 36) : (1ULL << 32);
    if (!gHost.virt || !gHost.phys || (gHost.phys & (block_size - 1)) ||
        contiguous < kDmaBytes || gHost.phys > limit - kDmaBytes) {
        failure("DMA range");
    }
    bzero(gHost.virt, kDmaBytes);
    cacheCivac(gHost.virt, kDmaBytes);

    gRootDiagnostic.stage = "legacy queue";
    const char *why = nullptr;
    if (read32(gHost.hc, 0x80) || !hostStopQueue(&why) || !hostStartQueue(&why)) {
        failure(why ? why : "task queue running");
    }
    gRootDiagnostic.stage = "NOP OUT";
    if (hostNop() != kIOReturnSuccess) {
        failure("transport");
    }

    gRootDiagnostic.stage = "power query";
    uint32_t power = 0, scsi = 0;
    if (hostQueryRead(3, 2, &power) != kIOReturnSuccess) {
        failure("current power mode");
    }
    if ((power & 0xff) != 0x11) {
        gRootDiagnostic.stage = "device wake";
        const uint8_t wake[6] = {0x1b, 0, 0, 0, 0x10, 0};
        if (hostScsi(0xd0, wake, sizeof(wake), false, 0, 500000, &scsi) != kIOReturnSuccess) {
            failure("START STOP UNIT");
        }
    }

    gRootDiagnostic.stage = "LUN 0 ready";
    const uint8_t tur[6] = {};
    IOReturn ready = kIOReturnNotReady;
    for (unsigned attempt = 0; attempt < 8; ++attempt) {
        ready = hostScsi(0, tur, sizeof(tur), false, 0, 200000, &scsi);
        if (ready == kIOReturnSuccess || gHost.poisoned || scsi != 2 ||
            (gRootDiagnostic.sense >> 16 != 2 && gRootDiagnostic.sense >> 16 != 6)) {
            break;
        }
        uint64_t deadline;
        clock_interval_to_deadline(10, kMillisecondScale, &deadline);
        while (mach_absolute_time() < deadline) {
            __asm__ volatile("yield");
        }
    }
    if (ready != kIOReturnSuccess) {
        failure("TEST UNIT READY");
    }

    gRootDiagnostic.stage = "capacity";
    const uint8_t capacity[10] = {0x25};
    if (hostScsi(0, capacity, sizeof(capacity), true, 8, 500000, &scsi) != kIOReturnSuccess) {
        failure("READ CAPACITY(10)");
    }
    const auto *data = gHost.virt + kDataOffset;
    const uint32_t last = loadBe32(data);
    const uint32_t sector = loadBe32(data + 4);
    if (last != expected_last || sector != block_size) {
        panic("KTM R27 UFS GPT: capacity mismatch\nLAST=%u BLOCK=%u", last, sector);
    }

    gRootDiagnostic.stage = "GPT blocks";
    gHost.ready = true;
#if defined(KTM_UFS_ROOT)
    start_ktm_root(owner, provider, *host_map, smmu, context, fsr_before);
    return;
#endif
#if defined(KTM_USB_HANDOFF_PROBE)
    if (!read_gpt_window(gpt)) {
        failure("512-byte window READ(10)");
    }
#else
    if (hostRead4k(0, 1, 2, gpt) != kIOReturnSuccess) {
        failure("READ(10)");
    }
#endif
    const uint32_t header_size = gpt_le32(gpt + 12);
    if (memcmp(gpt, "EFI PART", 8) || gpt_le32(gpt + 8) != 0x10000 ||
        header_size < 92 || header_size > block_size || gpt_le32(gpt + 20) ||
        gpt_le64(gpt + 24) != 1 || gpt_le64(gpt + 32) != last || gpt_le64(gpt + 72) != 2 ||
        gpt_le32(gpt + 80) != 32 || gpt_le32(gpt + 84) != 128) {
        failure("GPT geometry");
    }
    const uint32_t header_crc = gpt_le32(gpt + 16);
    const uint32_t table_crc = gpt_le32(gpt + 88);
    bzero(gpt + 16, 4);
    const uint32_t header_actual = crc32(0, gpt, header_size);
    const uint32_t table_actual = crc32(0, gpt + block_size, block_size);

#if defined(KTM_UFS_MEDIA_PROBE)
    if (header_crc != KTM_UFS_GPT_HEADER_CRC || header_actual != header_crc ||
        table_crc != KTM_UFS_GPT_TABLE_CRC || table_actual != table_crc ||
        read_register(smmu, context + 0x58) != fsr_before || read_register(smmu, 0x48)) {
        failure("GPT or SMMU verification");
    }
    memcpy(gpt + 16, &header_crc, sizeof(header_crc));
    if (!owner->IOService::start(provider)) {
        failure("UFS parent start");
    }
    media_probe_owner = owner;
    media_probe_smmu = &smmu;
    media_probe_context = context;
    media_probe_fsr = fsr_before;
    owner->retain();
    smmu.retain();
    host_map->retain();
    thread_t thread = nullptr;
    if (kernel_thread_start(media_probe_thread, gpt, &thread) != KERN_SUCCESS) {
        failure("media thread start");
    }
    thread_deallocate(thread);
    return;
#endif

    gRootDiagnostic.stage = "queue stop";
    if (!hostStopQueue(&why)) {
        failure(why);
    }
    const uint32_t fsr_after = read_register(smmu, context + 0x58);
    const uint32_t gfsr = read_register(smmu, 0x48);
    const bool verified = header_crc == KTM_UFS_GPT_HEADER_CRC && header_actual == header_crc &&
                          table_crc == KTM_UFS_GPT_TABLE_CRC && table_actual == table_crc &&
                          fsr_before == fsr_after && !gfsr;
#if defined(KTM_USB_HANDOFF_PROBE)
    if (verified) {
        ktm_usb_handoff_probe(header_actual, table_actual, fsr_after, smmu);
    }
#endif
    panic("KTM R27 UFS GPT: %s\n"
          "LAST=%u BLOCK=%u HEADER=%08x/%08x TABLE=%08x/%08x\n"
          "GFSR=%08x FSR=%08x->%08x",
          verified ? "PASS" : "MISMATCH", last, sector, header_crc, header_actual,
          table_crc, table_actual, gfsr, fsr_before, fsr_after);
}
} // namespace
