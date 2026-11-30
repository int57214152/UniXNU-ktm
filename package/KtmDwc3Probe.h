// SPDX-License-Identifier: BSD-2-Clause-Patent
// SM8750 USB clock and DWC3 state after ExitBootServices.
#include <libkern/crc.h>
#include "KtmUsbLogSnapshot.h"
#if defined(KTM_USB_DMA32)
#define KTM_USB_TEXT_(value) #value
#define KTM_USB_TEXT(value) KTM_USB_TEXT_(value)
#define KTM_USB_LABEL "KTM R" KTM_USB_TEXT(KTM_USB_REVISION)
#endif
#if defined(KTM_USB_EP0_PROBE)
#include "KtmDwc3Ep0.h"
#endif

#if defined(KTM_USB_REBOOT)
static uint64_t ktm_psci_reset()
{
    register uint64_t x0 __asm__("x0") = 0x84000009; // PSCI SYSTEM_RESET
    register uint64_t x1 __asm__("x1") = 0;
    register uint64_t x2 __asm__("x2") = 0;
    register uint64_t x3 __asm__("x3") = 0;
    __asm__ volatile("dsb sy\n\tsmc #0"
        : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3)
        :
        : "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "memory");
    return x0;
}
#endif

static void __attribute__((noreturn))
ktm_usb_handoff_probe(uint32_t first, uint32_t second, uint32_t fsr, IOMemoryMap &smmu,
                      unsigned reads = 0, const char *checkpoint = nullptr,
                      bool keep_checkpoint_on_screen = false)
{
#if defined(KTM_WIDE_DMA_CHECKPOINT)
    unsigned dwc_address_bits = 0;
    unsigned dma_bits = 32;
    uint64_t dma_address = 0;
    uint64_t dma_span = 0;
#endif
    const auto keep_checkpoint = [&](const char *reason) {
        if (keep_checkpoint_on_screen) {
#if defined(KTM_WIDE_DMA_CHECKPOINT)
            panic("%s\nUSB: %s aw=%u bits=%u pa=%llx span=%llu", checkpoint, reason,
                  dwc_address_bits, dma_bits, static_cast<unsigned long long>(dma_address),
                  static_cast<unsigned long long>(dma_span));
#else
            panic("%s\nUSB: %s", checkpoint, reason);
#endif
        }
    };
    char ufs_message[160];
    const int ufs_length = checkpoint ? 0 : snprintf(ufs_message, sizeof(ufs_message),
#if defined(KTM_UFS_MEDIA_PROBE)
        "KTM R32 UFS MEDIA\nINIT=%08x WHOLE=%u FSR=%08x READ=%x\n",
        first, second, fsr, reads);
#elif defined(KTM_USB_DMA32)
        KTM_USB_LABEL " NO UNIXNU PARTITION\nHEADER=%08x TABLE=%08x FSR=%08x\n",
        first, second, fsr);
#elif defined(KTM_UFS_PAGED_HASHES)
        "KTM R34 NO UNIXNU PARTITION\nHEADER=%08x TABLE=%08x FSR=%08x\n",
        first, second, fsr);
#elif defined(KTM_UFS_ROOT)
        "KTM R33 NO UNIXNU PARTITION\nHEADER=%08x TABLE=%08x FSR=%08x\n",
        first, second, fsr);
#else
#if defined(KTM_USB_REBOOT)
        "KTM R31 UFS WINDOW PASS\nHEADER=%08x TABLE=%08x FSR=%08x\n",
#elif defined(KTM_USB_SESSION_VALID)
        "KTM R30 UFS WINDOW PASS\nHEADER=%08x TABLE=%08x FSR=%08x\n",
#elif defined(KTM_USB_EP0_PROBE)
        "KTM R29 UFS WINDOW PASS\nHEADER=%08x TABLE=%08x FSR=%08x\n",
#else
        "KTM R28 UFS WINDOW PASS\nHEADER=%08x TABLE=%08x FSR=%08x\n",
#endif
        first, second, fsr);
#endif
    const char *message = checkpoint ? checkpoint : ufs_message;
    const auto length = checkpoint ? strnlen(checkpoint, KtmUsbLogSnapshot::max_bytes + 1) :
        (ufs_length > 0 && ufs_length < int(sizeof(ufs_message)) ? unsigned(ufs_length) : 0);
    KtmUsbLogSnapshot snapshot;
    uint8_t reply[64] = {};
    if (!length || length > KtmUsbLogSnapshot::max_bytes ||
        !snapshot.freeze(message, static_cast<unsigned>(length), mach_absolute_time()) ||
        snapshot.control_in(0xc0, 0x50, 0, 0, 32, reply, sizeof(reply)) != 32 ||
        memcmp(reply, "UXLG0001", 8) ||
        snapshot.control_in(0xc0, 0x53, uint16_t(snapshot.crc), uint16_t(snapshot.crc >> 16),
                            8, reply, sizeof(reply)) != 8 || memcmp(reply, "DONE", 4)) {
        panic("KTM R28 USB: snapshot self-check failed");
    }
    for (unsigned offset = 0; offset < snapshot.size;) {
        const unsigned remaining = snapshot.size - offset;
        const unsigned chunk = remaining < sizeof(reply) ? remaining : sizeof(reply);
        if (snapshot.control_in(0xc0, 0x51, uint16_t(offset), 0, chunk, reply, sizeof(reply)) != chunk ||
            memcmp(reply, message + offset, chunk)) {
            keep_checkpoint("snapshot readback failed");
            panic("KTM R28 USB: snapshot readback failed");
        }
        offset += chunk;
    }

    // R26 validated GR0 geometry. Preserve the USB stream and record its existing route.
    const uint32_t cr0 = read_register(smmu, 0x00);
    const uint32_t id0 = read_register(smmu, 0x20);
    const bool extended_ids = cr0 & (1U << 3);
    const uint32_t id_mask = extended_ids ? 0xffff : 0x7fff;
    const unsigned groups = id0 & 0xff;
    const unsigned scanned = (id0 & (1U << 27)) ? (groups < 128 ? groups : 128) : 0;
    unsigned matches = 0, slot = ~0U;
#if defined(KTM_USB_EP0_PROBE)
    unsigned bank2_routes = 0;
#endif
    uint32_t smr = 0, s2cr = 0;
    for (unsigned i = 0; i < scanned; ++i) {
        const uint32_t entry = read_register(smmu, 0x800 + 4 * i);
        const uint32_t route = read_register(smmu, 0xc00 + 4 * i);
        const bool valid = extended_ids ? (route & (1U << 10)) : (entry & (1U << 31));
#if defined(KTM_USB_EP0_PROBE)
        if (valid && ((route >> 16) & 3) == 0 && (route & 0xff) == 2) {
            ++bank2_routes;
        }
#endif
        if (valid && !((entry ^ 0x40U) & id_mask & ~(entry >> 16)) && ++matches == 1) {
            slot = i;
            smr = entry;
            s2cr = route;
        }
    }

    const auto gcc = map_read_only(GCC_BASE + 0x39000, 0x1000);
    if (!gcc) {
        keep_checkpoint("GCC map failed");
        panic("KTM R28 USB: GCC map failed\n%s", message);
    }
    const uint32_t power = read_register(*gcc, 0x004);
    const uint32_t master = read_register(*gcc, 0x018);
    const uint32_t iface = read_register(*gcc, 0x08c);
    const uint32_t aggre = read_register(*gcc, 0x090);
    const uint32_t utmi = read_register(*gcc, 0x02c);
    constexpr uint32_t high_bit = 1U << 31;
    const bool clocked = (power & high_bit) && !(master & high_bit) && !(iface & high_bit);
    if (!clocked) {
        keep_checkpoint("clock gate");
        panic("KTM R28 USB: clock gate\n%s"
              "SNAP=%u CRC=%08x\nGDSC=%08x MASTER=%08x IFACE=%08x AGGRE=%08x UTMI=%08x\n"
              "SID40 MATCH=%u SLOT=%x SMR=%08x S2CR=%08x",
              message, snapshot.size, snapshot.crc, power, master, iface, aggre, utmi,
              matches, slot, smr, s2cr);
    }

    const auto dwc = map_read_only(0x0a60c000, 0x1000);
    if (!dwc) {
        keep_checkpoint("DWC3 map failed");
        panic("KTM R28 USB: DWC3 map failed\n%s", message);
    }
    const uint32_t id = read_register(*dwc, 0x120);
    if ((id >> 16) != 0x5533 && (id >> 16) != 0x3331 && (id >> 16) != 0x3332) {
        keep_checkpoint("DWC3 signature");
        panic("KTM R28 USB: DWC3 signature %08x\n%s", id, message);
    }
#if defined(KTM_USB_EP0_PROBE)
    const uint32_t id1 = read_register(smmu, 0x24);
    const uint32_t id2 = read_register(smmu, 0x28);
    if (matches != 1 || slot != 2 || smr != 0x80000040 || s2cr != 2 || bank2_routes != 1 ||
        id1 != 0x60000053 || id2 != 0x00005111 || extended_ids || (cr0 & 1)) {
        keep_checkpoint("SID 40 route check failed");
        panic("KTM R29 USB: SID 40 route check\nMATCH=%u SLOT=%x SMR=%08x S2CR=%08x REFS=%u\n"
              "ID1=%08x ID2=%08x CR0=%08x", matches, slot, smr, s2cr, bank2_routes, id1, id2, cr0);
    }
    constexpr unsigned bank2 = 0x82000;
    const uint32_t cbar = read_register(smmu, 0x1008);
    const uint32_t cba2r = read_register(smmu, 0x1808);
    const uint32_t sctlr = read_register(smmu, bank2);
    const uint32_t fsr_before = read_register(smmu, bank2 + 0x58);
    const uint32_t gfsr_before = read_register(smmu, 0x48);
    if (((cbar >> 16) & 3) != 1 || cba2r != 1 || (sctlr & 1) || (fsr_before & ~0x400U) || gfsr_before) {
        keep_checkpoint("bank 2 DMA check failed");
        panic("KTM R29 USB: bank 2 DMA check\nCBAR=%08x CBA2R=%08x SCTLR=%08x FSR=%08x GFSR=%08x",
              cbar, cba2r, sctlr, fsr_before, gfsr_before);
    }
    const uint32_t dctl = read_register(*dwc, 0x704);
    const uint32_t dsts = read_register(*dwc, 0x70c);
    if (id != 0x33313130 || ((read_register(*dwc, 0x110) >> 12) & 3) != 2 ||
        (dctl & (3U << 30)) || !(dsts & (1U << 22)) || (dsts & (1U << 29)) ||
        read_register(*dwc, 0x720) || read_register(*dwc, 0x400) || read_register(*dwc, 0x404) ||
        (read_register(*dwc, 0x408) & 0xffff) || (read_register(*dwc, 0x40c) & 0xfffc)) {
        keep_checkpoint("controller ownership check failed");
        panic("KTM R29 USB: controller ownership check\nID=%08x DCTL=%08x DSTS=%08x", id, dctl, dsts);
    }
    const auto region = OSSharedPtr<IODeviceMemory>(IODeviceMemory::withRange(0x0a60c000, 0x1000), OSNoRetain);
    const auto regs = OSSharedPtr<IOMemoryMap>(
        region ? region->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr, OSNoRetain);
    if (!regs) {
        keep_checkpoint("controller write mapping failed");
        panic("KTM R29 USB: controller write mapping failed");
    }
    constexpr unsigned arena_size = 12288;
    const IOOptionBits options = static_cast<IOOptionBits>(kIODirectionInOut) |
                                 static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous) |
                                 static_cast<IOOptionBits>(kIOMemoryMapperNone);
    // Keep the DMA allocation until reset, including any failure to stop the controller.
#if defined(KTM_USB_DMA32)
    uint64_t dma_limit = 1ULL << 32;
#if defined(KTM_WIDE_DMA_CHECKPOINT)
    if (keep_checkpoint_on_screen) {
        constexpr unsigned hwparams0 = 0x140;
        // The route checks above require the inherited bank 2 and IDR2 0x5111.
        // IDR2 permits 36-bit upstream and output addresses on this SMMU.
        constexpr unsigned smmu_address_bits = 36;
        dwc_address_bits = read_register(*dwc, hwparams0) >> 24;
        if (dwc_address_bits < 32 || dwc_address_bits > 64) {
            keep_checkpoint("unsupported DWC3 address width");
        }
        dma_bits = dwc_address_bits < smmu_address_bits ? dwc_address_bits : smmu_address_bits;
        dma_limit = 1ULL << dma_bits;
    }
#endif
    const uint64_t dma_page_mask = dma_limit - 4096;
    auto *dma = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task, options, arena_size, dma_page_mask);
#else
    constexpr uint64_t dma_limit = 1ULL << 32;
    auto *dma = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, options, arena_size, 4096);
#endif
    IOByteCount contiguous = 0;
    const auto bus = dma ? dma->getPhysicalSegment(0, &contiguous, kIOMemoryMapperNone) : 0;
#if defined(KTM_WIDE_DMA_CHECKPOINT)
    dma_address = bus;
    dma_span = contiguous;
#endif
    if (!dma || !dma->getBytesNoCopy() || !bus || (bus & 4095) || contiguous < arena_size ||
        bus > dma_limit - arena_size) {
        keep_checkpoint("DMA buffer unavailable");
#if defined(KTM_USB_DMA32)
        panic(KTM_USB_LABEL " USB: DMA32 buffer\nALLOC=%u BUS=%llx CONTIG=%llu", unsigned(dma != nullptr),
              static_cast<unsigned long long>(bus), static_cast<unsigned long long>(contiguous));
#else
        panic("KTM R29 USB: DMA buffer");
#endif
    }
#if defined(KTM_USB_SESSION_VALID)
    // QSCRATCH controls the core's session-valid input in peripheral mode.
    // This doesn't control the connector's VBUS power supply.
    const auto scratch_region = OSSharedPtr<IODeviceMemory>(
        IODeviceMemory::withRange(0x0a6f8000, 0x1000), OSNoRetain);
    const auto scratch = OSSharedPtr<IOMemoryMap>(
        scratch_region ? scratch_region->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr, OSNoRetain);
    if (!scratch) {
        keep_checkpoint("QSCRATCH mapping failed");
        panic("KTM R30 USB: QSCRATCH mapping failed");
    }
    constexpr unsigned hs_phy_ctrl = 0x810;
    constexpr uint32_t session_valid = (1U << 28) | (1U << 20);
    const uint32_t hs_before = read_register(*scratch, hs_phy_ctrl);
    const auto set_session = [&](uint32_t value) {
        auto *reg = reinterpret_cast<volatile uint32_t *>(scratch->getVirtualAddress() + hs_phy_ctrl);
        *reg = (*reg & ~session_valid) | (value & session_valid);
        __asm__ volatile("dsb sy" ::: "memory");
    };
    set_session(hs_before | session_valid);
    const uint32_t hs_active = read_register(*scratch, hs_phy_ctrl);
    if ((hs_active & session_valid) != session_valid) {
        set_session(hs_before);
        keep_checkpoint("session-valid readback failed");
        panic("KTM R30 USB: session-valid readback\nHS=%08x->%08x", hs_before, hs_active);
    }
#endif
    KtmDwc3Ep0 endpoint(*regs, snapshot, dma->getBytesNoCopy(), bus);
    const bool delivered = endpoint.run();
#if defined(KTM_USB_SESSION_VALID)
    set_session(hs_before);
#endif
    const uint32_t fsr_after = read_register(smmu, bank2 + 0x58);
    const uint32_t gfsr_after = read_register(smmu, 0x48);
#if defined(KTM_USB_REBOOT)
    const bool restored = !((read_register(*scratch, hs_phy_ctrl) ^ hs_before) & session_valid);
    const bool unchanged = fsr_after == fsr_before && !gfsr_after;
    if (endpoint.reboot_received && delivered && unchanged && restored) {
        const uint64_t error = ktm_psci_reset();
        panic("KTM R31 USB EP0: PSCI reset returned %llx", static_cast<unsigned long long>(error));
    }
    const char *reason = !delivered ? endpoint.failure : !unchanged ? "SMMU fault changed" :
                         !restored ? "USB session restore failed" : "snapshot saved; reboot request absent";
    keep_checkpoint(reason);
#if defined(KTM_UFS_MEDIA_PROBE)
    panic("KTM R32 USB EP0: %s\nINIT=%08x WHOLE=%u READ=%x\nGFSR=%08x FSR=%08x->%08x",
          reason, first, second, reads, gfsr_after, fsr_before, fsr_after);
#elif defined(KTM_USB_DMA32)
    panic(KTM_USB_LABEL " USB EP0: %s\nSTOP=%u BOOTREQ=%u GFSR=%08x FSR=%08x->%08x",
          reason, unsigned(endpoint.stopped), unsigned(endpoint.reboot_received), gfsr_after, fsr_before, fsr_after);
#elif defined(KTM_UFS_PAGED_HASHES)
    panic("KTM R34 USB EP0: %s\nSTOP=%u BOOTREQ=%u GFSR=%08x FSR=%08x->%08x",
          reason, unsigned(endpoint.stopped), unsigned(endpoint.reboot_received), gfsr_after, fsr_before, fsr_after);
#elif defined(KTM_UFS_ROOT)
    panic("KTM R33 USB EP0: %s\nSTOP=%u BOOTREQ=%u GFSR=%08x FSR=%08x->%08x",
          reason, unsigned(endpoint.stopped), unsigned(endpoint.reboot_received), gfsr_after, fsr_before, fsr_after);
#else
    panic("KTM R31 USB EP0: %s\nSTOP=%u BOOTREQ=%u REQ=%08x\nGFSR=%08x FSR=%08x->%08x",
          reason, unsigned(endpoint.stopped), unsigned(endpoint.reboot_received), endpoint.request_word,
          gfsr_after, fsr_before, fsr_after);
#endif
#else
    const char *result = !delivered ? endpoint.failure :
        (fsr_after == fsr_before && !gfsr_after ? "PASS" : "SMMU fault changed");
#if defined(KTM_USB_SESSION_VALID)
    panic("KTM R30 USB EP0: %s\nSNAP=%u CRC=%08x STOP=%u SPEED=%x\n"
          "RESET=%u CONNECT=%u SETUP=%u STALL=%u REQ=%08x\n"
          "EVENT=%08x CMD=%08x TRB=%08x GFSR=%08x FSR=%08x->%08x\n"
          "HS=%08x->%08x DSTS=%08x->%08x",
          result, snapshot.size, snapshot.crc, unsigned(endpoint.stopped), endpoint.speed,
          endpoint.resets, endpoint.connects, endpoint.setup_count, endpoint.stalls, endpoint.request_word,
          endpoint.last_event, endpoint.last_command, endpoint.last_trb, gfsr_after, fsr_before, fsr_after,
          hs_before, hs_active, endpoint.status_started, endpoint.status_before_stop);
#else
    panic("KTM R29 USB EP0: %s\nSNAP=%u CRC=%08x STOP=%u SPEED=%x\n"
          "RESET=%u CONNECT=%u SETUP=%u STALL=%u REQ=%08x\n"
          "EVENT=%08x CMD=%08x TRB=%08x GFSR=%08x FSR=%08x->%08x",
          result, snapshot.size, snapshot.crc, unsigned(endpoint.stopped), endpoint.speed,
          endpoint.resets, endpoint.connects, endpoint.setup_count, endpoint.stalls, endpoint.request_word,
          endpoint.last_event, endpoint.last_command, endpoint.last_trb, gfsr_after, fsr_before, fsr_after);
#endif
#endif
#else
    panic("KTM R28 USB: DWC3 handoff\n%s"
          "SNAP=%u CRC=%08x\nID=%08x GCTL=%08x USB2PHY=%08x\n"
          "DCFG=%08x DCTL=%08x DSTS=%08x DALEP=%08x\n"
          "EVT=%08x:%08x SIZE=%08x COUNT=%08x\nSID40 MATCH=%u SLOT=%x SMR=%08x S2CR=%08x",
          message, snapshot.size, snapshot.crc, id, read_register(*dwc, 0x110),
          read_register(*dwc, 0x200), read_register(*dwc, 0x700), read_register(*dwc, 0x704),
          read_register(*dwc, 0x70c), read_register(*dwc, 0x720), read_register(*dwc, 0x404),
          read_register(*dwc, 0x400), read_register(*dwc, 0x408), read_register(*dwc, 0x40c),
          matches, slot, smr, s2cr);
#endif
}
