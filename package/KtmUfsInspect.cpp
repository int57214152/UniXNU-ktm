// SPDX-License-Identifier: BSD-2-Clause-Patent
// Read the SM8750 UFS handoff registers, using the Pagani register map.
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <kern/debug.h>
#include <pexpert/pexpert.h>
#include <Sm8750Platform/GccUfs.h>
#if defined(KTM_UFS_MEDIA_PROBE) || defined(KTM_UFS_ROOT)
#include "KtmUfsBlock.h"
#include <kern/thread.h>
#endif

class NativeUfs : public IOService {
    OSDeclareDefaultStructors(NativeUfs)
public:
    bool start(IOService *provider) override;
};
OSDefineMetaClassAndStructors(NativeUfs, IOService)

static OSSharedPtr<IOMemoryMap>
map_read_only(uint64_t address, uint64_t size)
{
    OSSharedPtr<IODeviceMemory> memory(IODeviceMemory::withRange(address, size), OSNoRetain);
    if (!memory) {
        return nullptr;
    }
    return OSSharedPtr<IOMemoryMap>(
        memory->map(kIOMapAnywhere | kIOMapInhibitCache | kIOMapReadOnly), OSNoRetain);
}

static uint32_t
read_register(IOMemoryMap &mapping, unsigned offset)
{
    const auto *address = reinterpret_cast<const volatile uint32_t *>(mapping.getVirtualAddress() + offset);
    return *address;
}

#if defined(KTM_UFS_GPT_PROBE)
#include "KtmUfsGptProbe.h"
#endif

#if defined(KTM_UFS_ROOT)
extern "C" int ktm_verified_os_device(dev_t mounted)
{
    dev_t expected = NODEV;
    return mounted != NODEV && root_media_device(0, expected, nullptr, 0) && mounted == expected;
}

#if defined(KTM_UFS_OWNER_ROOT)
extern "C" int native_verified_block_root_authorized(dev_t device)
{
    return ktm_verified_os_device(device);
}
#endif

extern "C" int ktm_verified_systemos_device(dev_t *device, char *path, size_t size)
{
    return device && root_media_device(1, *device, path, size);
}

#if defined(KTM_PID1_USB_CHECKPOINT)
struct KtmPid1Checkpoint {
    uint64_t pc;
    unsigned syscall_number;
};
static KtmPid1Checkpoint pid1_checkpoint;

static void ktm_pid1_usb_thread(void *, wait_result_t)
{
    const auto smmu = map_read_only(0x15000000, 0x100000);
    if (!smmu) {
        panic("KTM PID1 EL0: USB SMMU mapping failed");
    }
    char message[128];
    snprintf(message, sizeof(message), KTM_USB_LABEL " PID1 EL0\nCOMM=launchd PC=%016llx SYSCALL=%u\n",
             static_cast<unsigned long long>(pid1_checkpoint.pc), pid1_checkpoint.syscall_number);
    ktm_usb_handoff_probe(0, 0, 0, *smmu, 0, message);
}

extern "C" void ktm_queue_pid1_checkpoint(uint64_t pc, unsigned syscall_number)
{
    pid1_checkpoint = {pc, syscall_number};
    thread_t thread = nullptr;
    if (kernel_thread_start(ktm_pid1_usb_thread, nullptr, &thread) == KERN_SUCCESS) {
        thread_deallocate(thread);
    } else {
        IOLog("KTM PID1 EL0: could not start USB reporting thread\n");
    }
}
#endif

#if defined(KTM_LATE_USB_CHECKPOINT)
extern "C" void (*ktm_ui_usb_export)(const char *);

extern "C" void __attribute__((noreturn)) ktm_export_late_usb_checkpoint(const char *message)
{
    const auto smmu = map_read_only(0x15000000, 0x100000);
    if (!smmu) {
        panic("%s\nUSB: SMMU mapping failed", message);
    }
    ktm_usb_handoff_probe(0, 0, 0, *smmu, 0, message, true);
}
#endif
#endif

#if KTM_UFS_QUEUE_INSPECT
static void
inspect_queues_and_stream(IOService *owner, IOService *provider, IOMemoryMap &controller,
                          uint32_t cap, uint32_t version)
{
    constexpr uint32_t mcq_capable = 1U << 30;
    const bool has_mcq_config = version >= 0x400 && (cap & mcq_capable);
    const uint32_t mem_cfg = has_mcq_config ? read_register(controller, 0x300) : 0;
    const uint32_t interrupt_status = read_register(controller, 0x20);
    const uint32_t transfer_db = read_register(controller, 0x58);
    const uint32_t transfer_run = read_register(controller, 0x60);
    const uint32_t task_db = read_register(controller, 0x78);
    const uint32_t task_run = read_register(controller, 0x80);

    constexpr unsigned stream = 0x60;
    constexpr unsigned smmu_size = 0x100000;
    const auto smmu = map_read_only(0x15000000, smmu_size);
    if (!smmu) {
        panic("KTM R25: SMMU map failed\nMCQCFG=%u MEMCFG=%08x TDB=%08x MGTDB=%08x",
              unsigned(has_mcq_config), mem_cfg, transfer_db, task_db);
    }

    const uint32_t cr0 = read_register(*smmu, 0x00);
    const uint32_t id0 = read_register(*smmu, 0x20);
    const uint32_t id1 = read_register(*smmu, 0x24);
    const uint32_t id2 = read_register(*smmu, 0x28);
    const uint32_t gfsr = read_register(*smmu, 0x48);
    const bool stream_matching = id0 & (1U << 27);
    const bool extended_ids = cr0 & (1U << 3);
    const unsigned groups = id0 & 0xff;
    const unsigned scanned = stream_matching ? (groups < 128 ? groups : 128) : 0;
    const uint32_t id_mask = extended_ids ? 0xffff : 0x7fff;
    unsigned matches = 0, slot = ~0U;
    uint32_t smr = 0, s2cr = 0;
#if defined(KTM_UFS_CONTEXT_INSPECT)
    uint8_t bank_routes[256] = {};
#endif
    for (unsigned index = 0; index < scanned; ++index) {
        const uint32_t entry = read_register(*smmu, 0x800 + 4 * index);
        const uint32_t route = read_register(*smmu, 0xc00 + 4 * index);
        const bool valid = extended_ids ? (route & (1U << 10)) : (entry & (1U << 31));
        const uint32_t mask = (entry >> 16) & id_mask;
#if defined(KTM_UFS_CONTEXT_INSPECT)
        if (valid && ((route >> 16) & 3) == 0) {
            ++bank_routes[route & 0xff];
        }
#endif
        if (valid && (((entry ^ stream) & id_mask & ~mask) == 0) && ++matches == 1) {
            slot = index;
            smr = entry;
            s2cr = route;
        }
    }

    const unsigned page_size = (id1 & (1U << 31)) ? 0x10000 : 0x1000;
    const unsigned global_pages = 1U << (((id1 >> 28) & 7) + 1);
    const unsigned banks = id1 & 0xff;
    const unsigned bank = s2cr & 0xff;
    const unsigned context = (global_pages + bank) * page_size;
    const bool context_read = matches == 1 && ((s2cr >> 16) & 3) == 0 &&
                              bank < banks && context < smmu_size;
    const uint32_t sctlr = context_read ? read_register(*smmu, context) : 0;
#if defined(KTM_UFS_CONTEXT_INSPECT)
    // GR1 is one register page after GR0. FSR is a read-only observation here.
    const unsigned cbar_offset = page_size + 4 * bank;
    const uint32_t cbar = context_read ? read_register(*smmu, cbar_offset) : 0;
    const uint32_t cba2r = context_read ? read_register(*smmu, cbar_offset + 0x800) : 0;
    const uint32_t fsr = context_read ? read_register(*smmu, context + 0x58) : 0;
#if defined(KTM_UFS_GPT_PROBE)
    // Match the observed ktm route and address widths before issuing DMA.
    if (has_mcq_config && !mem_cfg && !transfer_db && transfer_run == 1 && !task_db && !task_run &&
        context_read && !extended_ids && !(cr0 & 1) && !gfsr && id1 == 0x60000053 &&
        id2 == 0x00005111 && smr == 0x80000060 && s2cr == 1 && bank_routes[bank] == 1 &&
        cbar == 0x0001f000 && cba2r == 1 && sctlr == 0x0a9f00e0 && !(fsr & ~0x400U)) {
        probe_gpt(owner, provider, *smmu, context, fsr);
        return;
    }
    panic("KTM R27 UFS GPT: inherited route check\n"
#else
    panic("KTM R26 UFS/SMMU context\n"
#endif
          "MCQCFG=%u MEMCFG=%08x IS=%08x\n"
          "TDB=%08x TRUN=%08x MGTDB=%08x MGTRUN=%08x\n"
          "CR0=%08x ID0=%08x ID1=%08x ID2=%08x GFSR=%08x\n"
          "SID=60 SCANNED=%u MATCH=%u SLOT=%08x\n"
          "SMR=%08x S2CR=%08x CBREAD=%u BANK=%u REFS=%u\n"
          "CBAR=%08x CBA2R=%08x SCTLR=%08x FSR=%08x",
          unsigned(has_mcq_config), mem_cfg, interrupt_status, transfer_db, transfer_run, task_db, task_run,
          cr0, id0, id1, id2, gfsr, scanned, matches, slot, smr, s2cr, unsigned(context_read),
          bank, unsigned(bank_routes[bank]), cbar, cba2r, sctlr, fsr);
#else
    panic("KTM R25 UFS/SMMU\n"
          "MCQCFG=%u MEMCFG=%08x IS=%08x\n"
          "TDB=%08x TRUN=%08x MGTDB=%08x MGTRUN=%08x\n"
          "CR0=%08x ID0=%08x ID1=%08x ID2=%08x GFSR=%08x\n"
          "SID=60 SCANNED=%u MATCH=%u SLOT=%08x\n"
          "SMR=%08x S2CR=%08x CBREAD=%u SCTLR=%08x",
          unsigned(has_mcq_config), mem_cfg, interrupt_status, transfer_db, transfer_run, task_db, task_run,
          cr0, id0, id1, id2, gfsr, scanned, matches, slot, smr, s2cr, unsigned(context_read), sctlr);
#endif
}
#endif

bool
NativeUfs::start(IOService *provider)
{
    unsigned inspect = 0;
    if (!OSDynamicCast(IOPlatformExpertDevice, provider) ||
        !PE_parse_boot_argn("ktm-ufs-inspect", &inspect, sizeof(inspect)) ||
        (inspect != 1 && (!KTM_UFS_QUEUE_INSPECT || inspect != 2))) {
        return false;
    }

    constexpr unsigned gcc_page = 0x77000;
    const auto gcc = map_read_only(GCC_BASE + gcc_page, 0x1000);
    if (!gcc) {
        panic("KTM UFS: GCC mapping failed");
    }
    const uint32_t gdsc = read_register(*gcc, GCC_UFS_PHY_GDSCR - gcc_page);
    const uint32_t axi = read_register(*gcc, GCC_UFS_PHY_AXI_ENABLE - gcc_page);
    const uint32_t ahb = read_register(*gcc, GCC_UFS_PHY_AHB_ENABLE - gcc_page);
    const uint32_t aggre = read_register(*gcc, GCC_AGGRE_UFS_PHY_AXI_ENABLE - gcc_page);
    if (!ufsBusClocksOn(gdsc, axi, ahb, aggre)) {
        panic("KTM UFS: clock gate\nGDSC=%08x AXI=%08x AHB=%08x AGGRE=%08x",
              gdsc, axi, ahb, aggre);
    }

    const auto controller = map_read_only(UFS_HC_BASE, UFS_HC_SIZE);
    if (!controller) {
        panic("KTM UFS: controller mapping failed");
    }
    const uint32_t cap = read_register(*controller, 0x00);
    const uint32_t ver = read_register(*controller, 0x08);
#if KTM_UFS_QUEUE_INSPECT
    if (inspect == 2) {
        inspect_queues_and_stream(this, provider, *controller, cap, ver);
#if defined(KTM_LATE_USB_CHECKPOINT)
        __atomic_store_n(&ktm_ui_usb_export, ktm_export_late_usb_checkpoint, __ATOMIC_RELEASE);
#endif
        return true;
    }
#endif
    const uint32_t hcs = read_register(*controller, 0x30);
    const uint32_t hce = read_register(*controller, 0x34);
    const uint32_t list_low = read_register(*controller, 0x50);
    const uint32_t list_high = read_register(*controller, 0x54);
    const uint32_t doorbell = read_register(*controller, 0x58);
    const uint32_t run_stop = read_register(*controller, 0x60);
    panic("KTM UFS inspect\n"
          "GDSC=%08x AXI=%08x AHB=%08x AGGRE=%08x\n"
          "CAP=%08x VER=%08x HCS=%08x HCE=%08x\n"
          "UTRL=%08x:%08x DOORBELL=%08x RUN=%08x",
          gdsc, axi, ahb, aggre, cap, ver, hcs, hce, list_high, list_low, doorbell, run_stop);
}
