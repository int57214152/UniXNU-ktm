// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// ktm (OnePlus Ace 6, PLQ110) Synaptics S3910 hardware probe.
//
// Phase A only: no IOKit object and no HID device are created here. The probe
// maps the QUPV3_1 GENI SPI engine, votes its clock, enables the ldob4/ldob9
// rails, programs the reset/attention pins, resets the controller and runs the
// TouchComm v1 handshake. Results land in globals that the 120 s checkpoint
// prints, so one device run shows how far the touch hardware path gets without
// risking the object-construction path that panicked earlier.

#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <kern/thread.h>
#include <kern/clock.h>
#include <pexpert/pexpert.h>
#include <sys/errno.h>

#include <Rpmh.h>
#include <Sm8750Platform/SmmuTakeover.h>
#include <Sm8750Platform/PeripheralIO.h>

extern "C" {
#include "S3910.h"
#include <GeniSpi.h>
extern void (*ktm_ui_usb_export)(const char *);
// Kernel console print used for on-screen progress while the probe brings pins up.
int printf(const char *format, ...);
}

#include "KtmTouchBoard.h"

extern "C" uint32_t ktm_touch_stage = 0;
extern "C" uint32_t ktm_touch_version = 0;
extern "C" uint32_t ktm_touch_header = 0;
extern "C" uint32_t ktm_touch_result = 0;
extern "C" uint32_t ktm_touch_bytes = 0;
extern "C" uint64_t ktm_touch_object = 0;
extern "C" uint64_t ktm_touch_vptr = 0;
extern "C" uint64_t ktm_touch_expected = 0;
extern "C" int ktm_touch_started = 0;
extern "C" int ktm_touch_pending = 0;

static OSSharedPtr<IOMemoryMap> gGcc, gSe, gWrapper, gRsc, gCmdDb, gTlmm;
static struct peripheral_io gSeIo = {}, gWrapperIo = {}, gGccIo = {}, gRscIo = {}, gCmdDbIo = {};
static struct geni_spi gSpi = {};
static struct s3910 gController = {};
static uint8_t gProbe[16] = {};
static uint32_t gProbeBytes = 0;
static uint8_t gRaw[8] = {};
static uint32_t gRawValid = 0;
static uint32_t gAttnState = 0xffffffffu;
static unsigned gProbeLevel = 6;
static OSSharedPtr<IOMemoryMap> gSmmu;
static IOBufferMemoryDescriptor *gDma = nullptr;
// Reported-only diagnostics: the GCC vote registers prove that the SE clock is
// running, and the TLMM snapshots prove that the SPI lanes were really muxed.
static uint32_t gGccVote = 0, gGccS4 = 0, gGccAhb = 0;
static uint32_t gPinCtl[4] = {};
static uint32_t gResetIo = 0, gAttnIo = 0;
// Report-path diagnostics: how many poll attempts ran, how many produced a contact
// report, the last message code/length and the first report payload word.
static unsigned gPolls = 0, gReportCount = 0, gContacts = 0;
static uint32_t gLastCode = 0, gLastLen = 0, gReportHead = 0;
static uint32_t gTouchX = 0, gTouchY = 0;
static uint32_t gCodes[4] = {};
static unsigned gCodeCount = 0, gRequestErrors = 0;
static unsigned gLongMessages = 0;
static uint32_t gMaxLen = 0;
static int gSenseResult = 0x7fffffff;
static int gRawResult = 0x7fffffff;
static uint32_t gRawWords[4] = {};
static uint32_t gLbpResult = 0;
static uint32_t gLbpFrame[4] = {};
static uint32_t gDynResult = 0;
static int gWakeResult = 0x7fffffff;
static uint32_t gAttnAfterWake = 0xffffffffu;
static int gStatusSend = 0x7fffffff;
static unsigned gStatusSeen = 0;
static unsigned gWideReads = 0, gWideCode = 0xffffffffu, gWideLen = 0xffffffffu;
static constexpr unsigned kTouchTransferMax = 2048;
static unsigned gWideTransfers = 0;
static int gWideTransferError = 0;
static unsigned gWideResult = 0;
static uint32_t gAttnPull[3] = {0xffffffffu, 0xffffffffu, 0xffffffffu};
static unsigned gAttnChanges = 0;
static uint32_t gAttnFinal = 0xffffffffu;
static uint32_t gWideFirst = 0;
static int gFirstResult = 0x7fffffff;
static uint32_t gFirstWords[4] = {};
static uint32_t gFirstTail[4] = {};
static unsigned gTypeResult = 0;
static unsigned gIdHits = 0, gIdHit[4] = {};
static unsigned gVccDisabled = 0;
static unsigned gCmdHits = 0, gCmdHit[4] = {};
static unsigned gVdynSteps = 0, gVdynAck[4] = {}, gVdynReport = 0;
static unsigned gEn23Ack[4] = {}, gEn23Report = 0;
static unsigned gBareResult = 0, gBareStage = 0, gBareAck[2] = {};
static unsigned gVndDetectWrite = 0, gVndDetectRead = 0, gVndDetectWords[1] = {};
static unsigned gVndIdLen = 0, gVndIdWords[4] = {};
static unsigned gVndAppLen = 0, gVndAppWords[6] = {};
static unsigned gVndCfgLen = 0, gVndCfgWords[6] = {};
static int gVndAck[3] = {};
static unsigned gVndReport = 0;
static bool gVndKnownConfig = false;
static uint8_t gVndConfig[128] = {};
static unsigned gVndConfigBytes = 0;
static unsigned gVndLbpReadback = 0xffffffffu;
static int gVndScanResults[2] = {};
static int gVndConfigWriteResult = 0;
static int gPagFmtWrite = 0x7fffffff;
static int gLbpSteps[9] = {0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff};
static int gLbpSweep[4] = {0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff};
static unsigned gHbpFrames = 0, gHbpMaxLen = 0, gHbpContacts = 0;
static unsigned gHbpFirstX = 0, gHbpFirstY = 0, gHbpShift = 0xffffffffu;
static uint32_t gHbpHead[8] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
static uint32_t gHbpBody[16] = {};
static uint8_t gHbpMin[256] = {};
static uint8_t gHbpMax[256] = {};
static bool gHbpRangeSeen = false;
static uint32_t gHbpVarMask[8] = {};
static uint32_t gHbpVarInfo[8] = {};
static uint8_t gWidePayload[2048] = {};
static unsigned gWidePayloadLen = 0;
static unsigned gMinSteps = 0, gMinAck[4] = {}, gMinReport = 0, gMinConfigSize = 0;
static uint32_t gAppInfo[6] = {};
static unsigned gAppInfoLen = 0, gDumpCode = 0xffffffffu;

// ktm-touch-first=N reads N bytes right after reset, before any TouchComm command.
static unsigned
probe_first(void)
{
    unsigned bytes = 0;
    if (!PE_parse_boot_argn("ktm-touch-first", &bytes, sizeof(bytes))) {
        return 0;
    }
    return bytes > 2048 ? 2048 : bytes;
}
// Raw shape of the poll reads: the first header seen, how many read the 0xa5 start code
// and how many returned the idle 0xff fill pattern.
static uint32_t gPollHead = 0;
static unsigned gPollA5 = 0, gPollIdle = 0;
static bool gCapturePoll = false;
// Values the handshake itself parsed: they prove IDENTIFY/APP_INFO returned real data.
static uint32_t gMode = 0, gMaxWrite = 0;

static uint32_t windowRead(void *context, uint32_t offset);
static void windowWrite(void *context, uint32_t offset, uint32_t value);
static bool mapWindow(OSSharedPtr<IOMemoryMap> &map, uint64_t address, uint64_t size);

// One TLMM window covers every pin this probe touches (48..51, 161, 162). The base is
// chosen once from ktm-touch-base because only one of the two windows answers under XNU.
static uint64_t gPinBase = KTM_TLMM_BASE_PAKALA;

static uint32_t
tlmmReg(unsigned pin, unsigned offset)
{
    const uintptr_t at = gTlmm->getVirtualAddress() + 0x1000ULL * pin + offset;
    return *reinterpret_cast<const volatile uint32_t *>(at);
}

static void
tlmmSet(unsigned pin, unsigned offset, uint32_t value)
{
    const uintptr_t at = gTlmm->getVirtualAddress() + 0x1000ULL * pin + offset;
    *reinterpret_cast<volatile uint32_t *>(at) = value;
}

// The TLMM drive-strength field indexes the {2,4,6,8,10,12,14,16} mA table that
// pinctrl-msm uses, so a milliampere value from the device tree maps to (mA/2-1).
static uint32_t
driveIndex(unsigned milliamps)
{
    return milliamps < 2 ? 0 : milliamps > 16 ? 7 : (milliamps >> 1) - 1;
}

static void
dmaCache(void *bytes, size_t size, unsigned operation)
{
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    uintptr_t line = 4ULL << ((ctr >> 16) & 15), end = (uintptr_t)bytes + size;
    for (uintptr_t at = (uintptr_t)bytes & ~(line - 1); at < end; at += line) {
        if (operation == 0) {
            __asm__ volatile("dc cvac, %0" :: "r"(at) : "memory");
        } else if (operation == 1) {
            __asm__ volatile("dc civac, %0" :: "r"(at) : "memory");
        } else {
            __asm__ volatile("dc ivac, %0" :: "r"(at) : "memory");
        }
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static void dmaClean(void *, void *bytes, size_t size) { dmaCache(bytes, size, 0); }
static void dmaCleanInval(void *, void *bytes, size_t size) { dmaCache(bytes, size, 1); }
static void dmaInval(void *, void *bytes, size_t size) { dmaCache(bytes, size, 2); }

// The GENI FIFO interface can be disabled on this platform, in which case the
// engine only moves data through its DMA master. That path needs the QUP stream
// mapped in apps_smmu (SID 0xa3 on QUPV3_1, same as the reference board).
static bool
setupDma()
{
    constexpr size_t bytes = 4096;
    gDma = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
        static_cast<IOOptionBits>(kIODirectionInOut) | static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous) |
        static_cast<IOOptionBits>(kIOMemoryMapperNone), 2 * bytes, bytes);
    if (!gDma) {
        __atomic_store_n(&ktm_touch_stage, 0x720B, __ATOMIC_RELEASE);
        return false;
    }
    IOByteCount contiguous = 0;
    const uint64_t physical = gDma->getPhysicalSegment(0, &contiguous, kIOMemoryMapperNone);
    auto *virt = static_cast<uint8_t *>(gDma->getBytesNoCopy());
    if (!virt || !physical || (physical & (bytes - 1)) || contiguous < 2 * bytes) {
        __atomic_store_n(&ktm_touch_stage, 0x720C, __ATOMIC_RELEASE);
        return false;
    }
    memset(virt, 0, 2 * bytes);
    dmaCache(virt, 2 * bytes, 1);
    if (!mapWindow(gSmmu, 0x15000000ULL, 0x100000ULL)) {
        __atomic_store_n(&ktm_touch_stage, 0x720D, __ATOMIC_RELEASE);
        return false;
    }
    auto read = [](unsigned at) { return windowRead(gSmmu.get(), at); };
    auto write = [](unsigned at, uint32_t value) { windowWrite(gSmmu.get(), at, value); };
    const uint32_t idr0 = read(0x20), idr1 = read(0x24), idr2 = read(0x28);
    __atomic_store_n(&ktm_touch_object, ((uint64_t)idr0 << 32) | idr1, __ATOMIC_RELEASE);
    __atomic_store_n(&ktm_touch_vptr, (uint64_t)idr2, __ATOMIC_RELEASE);
    // qsmmu-v500 does not match the UFS planner's geometry assumptions, so install a
    // bypass mapping for our stream directly: a free SMR slot pointed at a free context
    // bank whose SCTLR stays 0, which makes the engine use physical addresses.
    const uint32_t idrM = read(0x24), idr0b = read(0x20);
    const unsigned pages = 1U << (((idrM >> 28) & 7) + 1);
    const unsigned banks = idrM & 0xff;
    const unsigned groups = idr0b & 0xff;
    unsigned slot = 0xffffffffU, bank = 0xffffffffU;
    for (unsigned i = 0; i < groups; ++i) {
        if (!(read(0x800 + 4 * i) & 0x80000000u)) {
            slot = i;
            break;
        }
    }
    for (unsigned b = banks; b-- > 0;) {
        bool used = false;
        for (unsigned i = 0; i < groups; ++i) {
            if ((read(0xc00 + 4 * i) & 0xffu) == b) {
                used = true;
                break;
            }
        }
        if (!used && !(read((pages + b) * 4096) & 1u)) {
            bank = b;
            break;
        }
    }
    __atomic_store_n(&ktm_touch_object, ((uint64_t)slot << 32) | bank, __ATOMIC_RELEASE);
    if (slot == 0xffffffffU || bank == 0xffffffffU) {
        __atomic_store_n(&ktm_touch_stage, 0x7211, __ATOMIC_RELEASE);
        return false;
    }
    write(0xc00 + 4 * slot, 0);
    write(0x800 + 4 * slot, 0x80000000u | 0xa3u);
    write((pages + bank) * 4096, 0);
    write(0x1000 + 4 * bank, 0x10000);
    write(0x1800 + 4 * bank, 1);
    write(0xc00 + 4 * slot, bank);
    if (read(0x800 + 4 * slot) != (0x80000000u | 0xa3u) || read(0xc00 + 4 * slot) != bank) {
        __atomic_store_n(&ktm_touch_stage, 0x7212, __ATOMIC_RELEASE);
        return false;
    }
    unsigned syncPolls = 0;
    uint32_t syncStatus = 0;
    if (!syncUfsSmmu(read, write, [&] { IODelay(10); return ++syncPolls >= 1000; }, syncStatus)) {
        __atomic_store_n(&ktm_touch_expected, syncStatus, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_stage, 0x7213, __ATOMIC_RELEASE);
        return false;
    }
    gSpi.use_dma = 1;
    gSpi.dma = {nullptr, dmaClean, dmaCleanInval, dmaInval, virt, virt + bytes, physical, physical + bytes, bytes};
    return true;
}
#if 0
    __atomic_store_n(&ktm_touch_vptr, ((uint64_t)(uint32_t)plan.slot << 32) | (plan.bank & 0xffffu),
                     __ATOMIC_RELEASE);
    if (plan.error) {
        uint32_t firstSmr = 0, firstS2cr = 0;
        for (unsigned i = 0; i < 64; ++i) {
            const uint32_t smr = read(0x800 + 4 * i);
            if (smr & 0x80000000u) {
                firstSmr = smr;
                firstS2cr = read(0xc00 + 4 * i);
                break;
            }
        }
        __atomic_store_n(&ktm_touch_expected, ((uint64_t)firstSmr << 32) | firstS2cr, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_stage, 0x720E, __ATOMIC_RELEASE);
        return false;
    }
    if (plan.error) {
        __atomic_store_n(&ktm_touch_expected, (uint64_t)(uintptr_t)plan.error, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_stage, 0x720E, __ATOMIC_RELEASE);
        return false;
    }
    const char *error = configureUfsSmmu(plan, 0xa3, read, write);
    if (error) {
        __atomic_store_n(&ktm_touch_expected, (uint64_t)(uintptr_t)error, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_stage, 0x720F, __ATOMIC_RELEASE);
        return false;
    }
    unsigned polls = 0;
    uint32_t status = 0;
    if (!syncUfsSmmu(read, write, [&] { IODelay(10); return ++polls >= 10000; }, status)) {
        __atomic_store_n(&ktm_touch_expected, status, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_stage, 0x7210, __ATOMIC_RELEASE);
        return false;
    }
    gSpi.use_dma = 1;
    gSpi.dma = {nullptr, dmaClean, dmaCleanInval, dmaInval, virt, virt + bytes, physical, physical + bytes, bytes};
    return true;
}
#endif

// A trivial static constructor keeps the late constructor symbol this file has
// always produced; the archive build moves it to __DATA,__late_init.
struct KtmTouchProbeInit {
    KtmTouchProbeInit() {}
};
static KtmTouchProbeInit gKtmTouchProbeInit;

static uint32_t
windowRead(void *context, uint32_t offset)
{
    auto *map = static_cast<IOMemoryMap *>(context);
    return *reinterpret_cast<const volatile uint32_t *>(map->getVirtualAddress() + offset);
}

static void
windowWrite(void *context, uint32_t offset, uint32_t value)
{
    auto *map = static_cast<IOMemoryMap *>(context);
    *reinterpret_cast<volatile uint32_t *>(map->getVirtualAddress() + offset) = value;
}

static void
windowDelay(void *, unsigned microseconds)
{
    IODelay(microseconds);
}

static bool
mapWindow(OSSharedPtr<IOMemoryMap> &map, uint64_t address, uint64_t size)
{
    OSSharedPtr<IODeviceMemory> memory(IODeviceMemory::withRange(address, size), OSNoRetain);
    if (!memory) {
        return false;
    }
    map = OSSharedPtr<IOMemoryMap>(memory->map(kIOMapAnywhere | kIOMapInhibitCache), OSNoRetain);
    return map != nullptr;
}

// The touch controller's analogue rail (AVDD) is not an RPMh regulator: the device tree
// switches it with PM8550VE_I GPIO3 (pinctrl state ts_gpio_avdd_on), and that PMIC sits on
// SPMI. The layout below follows spmi-pmic-arb.c - the PPID lookup table lives in the core
// window at +0x2000, and a channel's observation window is obs + ee*0x8000 + apid*0x20 with
// bit 27 of the command register selecting a read.
static OSSharedPtr<IOMemoryMap> gSpmiCore, gSpmiCnfg, gSpmiObs;
static struct peripheral_io gSpmiCoreIo = {}, gSpmiCnfgIo = {}, gSpmiObsIo = {};
static unsigned gSpmiApid = 0xffffffffu;
static unsigned gGpioBlockApid[4] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
static unsigned gGpioBlock[4] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
static unsigned gSpmiWindowTest = 0xffffffffu, gSpmiWindowObs = 0xffffffffu;
static unsigned gSpmiWindowChn = 0xffffffffu, gSpmiWindowApidRead = 0xffffffffu;
static unsigned gSpmiRegs[6] = {0xffffffffu, 0xffffffffu, 0xffffffffu,
                                0xffffffffu, 0xffffffffu, 0xffffffffu};
static int gSpmiFindResult = -1;

static bool
spmiMap(void)
{
    if (gSpmiObsIo.read) {
        return true;
    }
    if (!mapWindow(gSpmiCore, KTM_SPMI_CORE, KTM_SPMI_CORE_SIZE) ||
        !mapWindow(gSpmiCnfg, KTM_SPMI_CNFG, KTM_SPMI_CNFG_SIZE) ||
        !mapWindow(gSpmiObs, KTM_SPMI_OBS, KTM_SPMI_OBS_SIZE)) {
        return false;
    }
    gSpmiCoreIo = {gSpmiCore.get(), windowRead, windowWrite, windowDelay};
    gSpmiCnfgIo = {gSpmiCnfg.get(), windowRead, windowWrite, windowDelay};
    gSpmiObsIo = {gSpmiObs.get(), windowRead, windowWrite, windowDelay};
    return true;
}

static int
spmiFind(unsigned ppid, unsigned ee)
{
    if (!spmiMap()) {
        return -19;
    }
    const uint32_t version = peripheral_read(&gSpmiCoreIo, 0);
    const uint32_t count = peripheral_read(&gSpmiCoreIo, 4) & 0x7ff;
    if (!count || count > 1024 || ppid > 0xfff || ee > 7) {
        return -19;
    }
    int found = -19;
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t map = peripheral_read(&gSpmiCoreIo, 0x2000 + 4 * i);
        if (map && ((map >> 8) & 0xfff) == ppid) {
            if (found < 0 || (peripheral_read(&gSpmiCnfgIo, 4 * i) & 7) == ee) {
                found = (int)i;
            }
        }
    }
    (void)version;
    return found;
}

static int
spmiRead8(unsigned ee, int apid, uint8_t offset, uint8_t *value)
{
    if (ee > 7 || apid < 0 || apid >= 1024 || !value) {
        return -22;
    }
    const uint32_t ch = ee * 0x8000u + (uint32_t)apid * 0x20u;
    peripheral_write(&gSpmiObsIo, ch, (1u << 27) | ((uint32_t)offset << 4));
    for (unsigned n = 0; n < 1000; ++n) {
        const uint32_t status = peripheral_read(&gSpmiObsIo, ch + 8);
        if (status & 0xe) {
            return -5;
        }
        if (status & 1) {
            *value = (uint8_t)peripheral_read(&gSpmiObsIo, ch + 0x18);
            return 0;
        }
        IODelay(1);
    }
    return -110;
}

// Each PMIC GPIO occupies its own 0x100-byte peripheral block, so PM8550VE_I gpio1..gpio4
// are separate PPIDs 0x888..0x88b sharing the same SPMI slave. Read the four registers that
// describe the pin (mode, pull control, output drive control, enable) so the XNU view can be
// compared with what the running Android system reports for the same pins.
static void
probeGpioBlocks(void)
{
    static const uint8_t offsets[4] = {0x40, 0x42, 0x45, 0x46};
    for (unsigned i = 0; i < 4; ++i) {
        gGpioBlockApid[i] = 0xffffffffu;
        gGpioBlock[i] = 0xffffffffu;
        const int apid = spmiFind(KTM_SPMI_GPIO_BASE_PPID + i, KTM_SPMI_EE);
        if (apid < 0) {
            continue;
        }
        gGpioBlockApid[i] = (unsigned)apid;
        uint32_t packed = 0;
        for (unsigned r = 0; r < 4; ++r) {
            uint8_t value = 0xff;
            if (spmiRead8(KTM_SPMI_EE, apid, offsets[r], &value) == 0) {
                packed |= (uint32_t)value << (8 * r);
            }
        }
        gGpioBlock[i] = packed;
    }
}

// Read the PM8550VE_I GPIO3 block associated with AVDD. These offsets include
// pull control (0x42), not an output-level register. Subtype-specific decoding
// is required before concluding whether the physical output is high or low.
static void
probeAvddGpio(void)
{
    gSpmiApid = 0xffffffffu;
    gSpmiFindResult = spmiFind(KTM_SPMI_AVDD_PPID, KTM_SPMI_EE);
    if (gSpmiFindResult < 0) {
        return;
    }
    const uint8_t offsets[6] = {0x40, 0x46, 0x42, 0x45, 0x41, 0x44};
    for (unsigned i = 0; i < 6; ++i) {
        uint8_t value = 0xff;
        if (spmiRead8(KTM_SPMI_EE, gSpmiFindResult, offsets[i], &value) == 0) {
            gSpmiRegs[i] = value;
        }
    }
    gSpmiApid = (unsigned)gSpmiFindResult;
}

static int configure_avdd_gpio(void);
static int gAvddNoop = -EINPROGRESS, gAvddRollback = 0;
static int gAvddSetupResult = -EINPROGRESS;
static uint8_t gAvddBefore[3] = {}, gAvddAfter[3] = {};

static int
run_power_readback(void)
{
    if (!spmiMap()) {
        return -ENXIO;
    }
    static char packet[1024];
    static const uint8_t offsets[] = {0x04, 0x05, 0x10, 0x40, 0x41, 0x42, 0x44, 0x45, 0x46};
    unsigned apply = 0;
    PE_parse_boot_argn("ktm-touch-power-apply", &apply, sizeof(apply));
    const int applyStatus = apply ? configure_avdd_gpio() : 0;
    int used = snprintf(packet, sizeof(packet), "KTM POWER1 version=%08x count=%u\n",
                        peripheral_read(&gSpmiCoreIo, 0), peripheral_read(&gSpmiCoreIo, 4) & 0x7ff);
    if (apply && used > 0 && (size_t)used < sizeof(packet)) {
        const int added = snprintf(packet + used, sizeof(packet) - used,
                    "A rc=%d noop=%d rollback=%d before=%02x%02x%02x after=%02x%02x%02x\n",
                    applyStatus, gAvddNoop, gAvddRollback, gAvddBefore[0], gAvddBefore[1], gAvddBefore[2],
                    gAvddAfter[0], gAvddAfter[1], gAvddAfter[2]);
        if (added < 0 || (size_t)added >= sizeof(packet) - (size_t)used) {
            return -EMSGSIZE;
        }
        used += added;
    }
    for (unsigned pin = 0; pin < 4; ++pin) {
        const unsigned ppid = KTM_SPMI_GPIO_BASE_PPID + pin;
        const int apid = spmiFind(ppid, KTM_SPMI_EE);
        uint8_t values[sizeof(offsets)] = {};
        unsigned valid = 0, owner = 0xffffffffu;
        if (apid >= 0) {
            owner = peripheral_read(&gSpmiCnfgIo, 4 * (unsigned)apid) & 7;
            for (unsigned i = 0; i < sizeof(offsets); ++i) {
                if (spmiRead8(KTM_SPMI_EE, apid, offsets[i], &values[i]) == 0) {
                    valid |= 1u << i;
                }
            }
        }
        if (used < 0 || (size_t)used >= sizeof(packet)) {
            return -EMSGSIZE;
        }
        const int added = snprintf(packet + used, sizeof(packet) - used,
                    "P pin=%u ppid=%03x apid=%d owner=%u valid=%03x data=%02x%02x%02x%02x%02x%02x%02x%02x%02x\n",
                    pin + 1, ppid, apid, owner, valid, values[0], values[1], values[2], values[3],
                    values[4], values[5], values[6], values[7], values[8]);
        if (added < 0 || (size_t)added >= sizeof(packet) - (size_t)used) {
            return -EMSGSIZE;
        }
        used += added;
    }
    auto exporter = __atomic_load_n(&ktm_ui_usb_export, __ATOMIC_ACQUIRE);
    if (!exporter) {
        return -ENXIO;
    }
    exporter(packet);
    return -EIO;
}

// Writes go through the arbiter's channel window (chnls), whose per-channel layout mirrors
// the observer one: CMD at +0x00, STATUS at +0x08, WDATA0 at +0x10, RDATA0 at +0x18.
// The command word is (opcode << 27) | ((addr & 0xff) << 4) | (bc & 0x7) with opcode 0
// (EXT_WRITEL) for a 1..4-byte write, per spmi-pmic-arb.c.
static OSSharedPtr<IOMemoryMap> gSpmiChnls;
static struct peripheral_io gSpmiChnlsIo = {};
static int gSpmiNoopResult = -1, gSpmiRealResult = -1;
static unsigned gSpmiVersion = 0, gSpmiWriteOffset = 0xffffffffu;
static unsigned gSpmiAfterNoop = 0xffffffffu, gSpmiAfterReal = 0xffffffffu;

static bool
spmiMapChnls(void)
{
    if (gSpmiChnlsIo.read) {
        return true;
    }
    if (!mapWindow(gSpmiChnls, KTM_SPMI_CHNLS, KTM_SPMI_CHNLS_SIZE)) {
        return false;
    }
    gSpmiChnlsIo = {gSpmiChnls.get(), windowRead, windowWrite, windowDelay};
    return true;
}

static int
spmiWrite8(unsigned ee, int apid, uint8_t offset, uint8_t value)
{
    if (ee > 7 || apid < 0 || apid >= 1024 || !spmiMap()) {
        return -22;
    }
    if ((peripheral_read(&gSpmiCnfgIo, 4 * (unsigned)apid) & 7) != ee) {
        return -EPERM;
    }
    if (!spmiMapChnls()) {
        return -ENXIO;
    }
    // The read/write and observer channel windows use different offsets. The observer
    // formula that works here (0x8000*ee + 0x20*apid) is the v7 one, so the matching
    // read/write offset is 0x1000*apid (v5 uses 0x10000*apid, v8 uses 0x200*apid).
    const uint32_t version = peripheral_read(&gSpmiCoreIo, 0);
    gSpmiVersion = version;
    uint32_t ch;
    if (version >= 0x80000000u) {
        ch = (uint32_t)apid * 0x200u;
    } else if (version >= 0x70000000u) {
        ch = (uint32_t)apid * 0x1000u;
    } else if (version >= 0x50000000u) {
        ch = (uint32_t)apid * 0x10000u;
    } else {
        return -95;
    }
    gSpmiWriteOffset = ch;
    peripheral_write(&gSpmiChnlsIo, ch + 0x10, value);                 // WDATA0
    const uint32_t cmd = ((uint32_t)offset << 4);
    peripheral_write(&gSpmiChnlsIo, ch + 0x00, cmd);
    for (unsigned n = 0; n < 1000; ++n) {
        const uint32_t status = peripheral_read(&gSpmiChnlsIo, ch + 0x08);
        if (status & 0xe) {
            return -5;
        }
        if (status & 1) {
            return 0;
        }
        IODelay(1);
    }
    return -110;
}

// Board-specific GPIO3 setup, qualified against the saved Android subtype-0x13
// registers. Never use the pull-control register (0x42) as an output value.
static int
configure_avdd_gpio(void)
{
    const int apid = spmiFind(KTM_SPMI_AVDD_PPID, KTM_SPMI_EE);
    if (apid < 0) {
        return apid;
    }
    if ((peripheral_read(&gSpmiCnfgIo, 4 * (unsigned)apid) & 7) != KTM_SPMI_EE) {
        return -EPERM;
    }
    static const uint8_t offsets[] = {0x04, 0x05, 0x40, 0x41, 0x42, 0x44, 0x45, 0x46};
    static const uint8_t inherited[] = {0x10, 0x13, 0x00, 0x01, 0x04, 0x00, 0x01, 0x80};
    uint8_t values[sizeof(offsets)] = {};
    for (unsigned i = 0; i < sizeof(offsets); ++i) {
        const int error = spmiRead8(KTM_SPMI_EE, apid, offsets[i], &values[i]);
        if (error) {
            return error;
        }
    }
    gAvddBefore[0] = gAvddAfter[0] = values[2];
    gAvddBefore[1] = gAvddAfter[1] = values[5];
    gAvddBefore[2] = gAvddAfter[2] = values[6];
    if (memcmp(values, inherited, sizeof(values))) {
        return -ESTALE;  // unexpected hardware state: no writes
    }
    gAvddNoop = spmiWrite8(KTM_SPMI_EE, apid, 0x40, values[2]);
    uint8_t readback = 0xff;
    if (gAvddNoop) {
        return gAvddNoop;
    }
    int status = spmiRead8(KTM_SPMI_EE, apid, 0x40, &readback);
    if (status || readback != values[2]) {
        return status ? status : -EIO;
    }
    // Set drive strength and the high source before enabling output direction.
    static const uint8_t controls[] = {0x45, 0x44, 0x40};
    static const uint8_t target[] = {0x02, 0x80, 0x01};
    for (unsigned i = 0; i < sizeof(controls); ++i) {
        status = spmiWrite8(KTM_SPMI_EE, apid, controls[i], target[i]);
        if (!status) {
            status = spmiRead8(KTM_SPMI_EE, apid, controls[i], &readback);
            if (!status && readback != target[i]) {
                status = -EIO;
            }
        }
        if (status) {
            // Return to input first, then restore the remaining original controls.
            static const uint8_t restoreOffsets[] = {0x40, 0x44, 0x45};
            gAvddRollback = 1;
            for (unsigned r = 0; r < sizeof(restoreOffsets); ++r) {
                if (spmiWrite8(KTM_SPMI_EE, apid, restoreOffsets[r], gAvddBefore[r]) ||
                    spmiRead8(KTM_SPMI_EE, apid, restoreOffsets[r], &gAvddAfter[r]) ||
                    gAvddAfter[r] != gAvddBefore[r]) {
                    gAvddRollback = -EIO;
                }
            }
            return status;
        }
    }
    gAvddAfter[0] = 0x01;
    gAvddAfter[1] = 0x80;
    gAvddAfter[2] = 0x02;
    return 0;
}
// ktm-touch-spmiwin=1 probes whether the arbiter's read/write channel window is reachable at
// all. Reading the observer and core windows works, so those act as controls; the channel
// window read is the experiment. A synchronous external abort here answers the question by
// itself, which is why the test runs early and its result also lands in the snapshot.
static bool
probe_spmi_window(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-spmiwin", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

static void
run_spmi_window_test(void)
{
    if (!spmiMap() || !spmiMapChnls()) {
        gSpmiWindowTest = 0xeeeeeeeeu;
        return;
    }
    gSpmiWindowTest = peripheral_read(&gSpmiCoreIo, 0);
    gSpmiWindowObs = peripheral_read(&gSpmiObsIo, 0);
    // The first channel-window access comes last so everything above is already recorded.
    gSpmiWindowChn = peripheral_read(&gSpmiChnlsIo, 0);
    if (gSpmiFindResult >= 0) {
        gSpmiWindowApidRead = peripheral_read(&gSpmiChnlsIo, (unsigned)gSpmiFindResult * 0x1000u);
    }
}



static bool
powerRails()
{
    printf("KTMTOUCH power: mapping RSC/CMD-DB\n");
    if (!mapWindow(gRsc, KTM_TOUCH_RSC, KTM_TOUCH_RSC_SIZE) ||
        !mapWindow(gCmdDb, KTM_CMD_DB, KTM_CMD_DB_SIZE)) {
        return false;
    }
    gRscIo = {gRsc.get(), windowRead, windowWrite, windowDelay};
    gCmdDbIo = {gCmdDb.get(), windowRead, windowWrite, windowDelay};
    uint32_t vddi = 0, vcc = 0;
    printf("KTMTOUCH power: resolving LDO addresses\n");
    if (rpmh_vrm_address(&gCmdDbIo, KTM_CMD_DB_SIZE, KTM_TOUCH_VDD, &vddi) ||
        rpmh_vrm_address(&gCmdDbIo, KTM_CMD_DB_SIZE, KTM_TOUCH_VCC, &vcc)) {
        return false;
    }
    struct rpmh_result result = {};
    printf("KTMTOUCH power: enabling 1.8 V\n");
    if (sm8750_rpmh_vrm_enable(&gRscIo, vddi, KTM_TOUCH_VDD_MV, &result)) {
        return false;
    }
    // The working Android stack leaves the 3.0 V rail (pm_humu_l9) disabled and runs the
    // touch on 1.8 V alone, so ktm-touch-ldob9=0 reproduces that exactly. Enabling an
    // unexpected rail could hold the controller in a protected state.
    unsigned enableVcc = 1;
    if (PE_parse_boot_argn("ktm-touch-ldob9", &enableVcc, sizeof(enableVcc)) && !enableVcc) {
        printf("KTMTOUCH power: 3.0 V left off (ktm-touch-ldob9=0)\n");
        gVccDisabled = 1;
        IOSleep(KTM_TOUCH_POWER_MS);
        return true;
    }
    printf("KTMTOUCH power: enabling 3.0 V\n");
    if (sm8750_rpmh_vrm_enable(&gRscIo, vcc, KTM_TOUCH_VCC_MV, &result)) {
        return false;
    }
    IOSleep(KTM_TOUCH_POWER_MS);
    printf("KTMTOUCH power: rails on\n");
    return true;
}

// Single-operation pin probes. A TLMM access that stalls the bus cannot report anything,
// so ktm-touch-op boots one operation per run and the USB snapshot itself (present = the
// operation completed, absent = it stalled) is the result.
//   1 read ctl(48..51) and ctl(161)/io(162)      2 write ctl(48) only
//   3 write ctl(48..51)                          4 write ctl(161)+io(161), read io(162)
static void
runPinOp(unsigned op)
{
    if (!mapWindow(gTlmm, gPinBase, KTM_TLMM_SIZE)) {
        __atomic_store_n(&ktm_touch_object, gPinBase, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_expected, KTM_TLMM_SIZE, __ATOMIC_RELEASE);
        return;
    }
    static const unsigned spiPins[4] = {KTM_TOUCH_SPI_MISO, KTM_TOUCH_SPI_MOSI, KTM_TOUCH_SPI_CLK,
                                        KTM_TOUCH_SPI_CS};
    static const unsigned spiDrive[4] = {6, 4, 6, 4};
    if (op == 1) {
        for (unsigned i = 0; i < 4; ++i) {
            gPinCtl[i] = tlmmReg(spiPins[i], 0);
        }
        gResetIo = tlmmReg(KTM_TOUCH_RESET, 0);
        gAttnIo = tlmmReg(KTM_TOUCH_ATTN, 4);
        return;
    }
    if (op == 2) {
        tlmmSet(spiPins[0], 0, (KTM_TOUCH_SPI_FUNC << KTM_TLMM_CTL_FUNC_SHIFT) |
                                 (driveIndex(spiDrive[0]) << KTM_TLMM_CTL_DRV_SHIFT));
        gPinCtl[0] = tlmmReg(spiPins[0], 0);
        return;
    }
    if (op == 3) {
        for (unsigned i = 0; i < 4; ++i) {
            tlmmSet(spiPins[i], 0, (KTM_TOUCH_SPI_FUNC << KTM_TLMM_CTL_FUNC_SHIFT) |
                                      (driveIndex(spiDrive[i]) << KTM_TLMM_CTL_DRV_SHIFT));
            gPinCtl[i] = tlmmReg(spiPins[i], 0);
        }
        return;
    }
    if (op == 4) {
        tlmmSet(KTM_TOUCH_RESET, 0, (driveIndex(8) << KTM_TLMM_CTL_DRV_SHIFT) | KTM_TLMM_CTL_OE);
        tlmmSet(KTM_TOUCH_RESET, 4, KTM_TLMM_IO_OUT);
        gResetIo = tlmmReg(KTM_TOUCH_RESET, 4);
        gAttnIo = tlmmReg(KTM_TOUCH_ATTN, 4);
        return;
    }
}

static unsigned
probe_op(void)
{
    unsigned op = 0;
    if (!PE_parse_boot_argn("ktm-touch-op", &op, sizeof(op))) {
        return 0;
    }
    return op;
}

// ktm-touch-reports bounds the post-handshake poll loop so a snapshot always appears.
static unsigned
probe_reports(void)
{
    unsigned count = 64;
    if (!PE_parse_boot_argn("ktm-touch-reports", &count, sizeof(count))) {
        return 64;
    }
    return count > 512 ? 512 : count;
}

// ktm-touch-req=1 (default) requests each report before reading, the order the vendor
// collector uses; 0 restores plain polling for comparison.
static bool
probe_request(void)
{
    unsigned enabled = 1;
    if (!PE_parse_boot_argn("ktm-touch-req", &enabled, sizeof(enabled))) {
        return true;
    }
    return enabled != 0;
}

// ktm-touch-sense=1 sends command 0x14 after the handshake. The vendor uses it to switch
// the controller to application mode, so it is off by default: the chip already reports
// mode 1 and answering 0x0d suggests the command is not valid in that state.
static bool
probe_sense(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-sense", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

// ktm-touch-raw=N performs one raw N-byte read and reports the first eight bytes, so a
// pushed frame can be seen even when the 4-byte header claims length 0.
static unsigned
probe_raw(void)
{
    unsigned bytes = 0;
    if (!PE_parse_boot_argn("ktm-touch-raw", &bytes, sizeof(bytes))) {
        return 0;
    }
    return bytes > 64 ? 64 : bytes;
}

static void note_code(uint32_t code);
static void note_length(uint32_t length);
static int busRead(void *, uint8_t *buffer, size_t length);
static int busWrite(void *, const uint8_t *buffer, size_t length);

// Read the controller this many times; record the first payload-bearing message and any
// contacts it decodes to. Returns true when data appeared.
static bool
sweep_reads(unsigned attempts)
{
    for (unsigned attempt = 0; attempt < attempts; ++attempt) {
        struct s3910_frame frame = {};
        const int rc = s3910_poll(&gController, &frame);
        note_code(gController.code);
        note_length(gController.length);
        if (gController.length > 0) {
            if (!gLbpFrame[0]) {
                gLbpFrame[0] = ((uint32_t)gController.payload[0] << 24) |
                               ((uint32_t)gController.payload[1] << 16) |
                               ((uint32_t)gController.payload[2] << 8) | gController.payload[3];
                gLbpFrame[1] = gController.code;
                gLbpFrame[2] = gController.length;
                gLbpFrame[3] = ((uint32_t)gController.payload[0] << 8) |
                               (gController.payload[1] & 0xff);
            }
            if (s3910_decode(gController.payload, gController.length, gController.max_x,
                             gController.max_y, &frame) == 0) {
                for (unsigned id = 0; id < S3910_CONTACTS; ++id) {
                    if (frame.contact[id].active) {
                        ++gContacts;
                        gTouchX = frame.contact[id].x;
                        gTouchY = frame.contact[id].y;
                    }
                }
            }
            ++gReportCount;
            return true;
        }
        if (rc != 0) {
            return false;
        }
        IOSleep(4);
    }
    return false;
}

// ktm-touch-status=1 (default) asks the controller for its firmware/error status.
static bool
probe_status(void)
{
    unsigned enabled = 1;
    if (!PE_parse_boot_argn("ktm-touch-status", &enabled, sizeof(enabled))) {
        return true;
    }
    return enabled != 0;
}

// ktm-touch-wake=1 (default) sends command 0x2d, the vendor's "exit sleep".
static bool
probe_wake(void)
{
    unsigned enabled = 1;
    if (!PE_parse_boot_argn("ktm-touch-wake", &enabled, sizeof(enabled))) {
        return true;
    }
    return enabled != 0;
}

// ktm-touch-lbp=1 also sweeps SET_LBP modes 0..2 (recorded as gLbpResult).
static bool
probe_lbp_sweep(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-lbp", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

// ktm-touch-wide=N reads N bytes per message instead of the 4-byte header. The vendor's
// syna_tcm_v1_read_message always pulls a full 2048-byte block and parses it, so a 4-byte
// read may be a short transaction the controller abandons.
static unsigned
probe_wide(void)
{
    unsigned bytes = 0;
    if (!PE_parse_boot_argn("ktm-touch-wide", &bytes, sizeof(bytes))) {
        return 0;
    }
    return bytes > kTouchTransferMax ? kTouchTransferMax : bytes;
}

// A vendor-sized SPI transaction carries a TouchComm header and payload.
// A report-specific poll can consume pending command responses without counting them.
static bool
wide_read(struct s3910_frame *out, uint8_t reportCode = 0)
{
    static uint8_t block[kTouchTransferMax];
    constexpr unsigned headerSize = 4;
    const unsigned cap = probe_wide();
    if (cap < headerSize) {
        return false;
    }
    ++gWideTransfers;
    gWideTransferError = busRead(nullptr, block, cap);
    if (gWideTransferError) {
        return false;
    }
    if (!gWideFirst) {
        gWideFirst = ((uint32_t)block[0] << 24) | ((uint32_t)block[1] << 16) |
                     ((uint32_t)block[2] << 8) | block[3];
    }
    if (block[0] != 0xa5) {
        return false;
    }
    const unsigned code = block[1];
    const unsigned length = block[2] | ((unsigned)block[3] << 8);
    ++gWideReads;
    gWideCode = code;
    gWideLen = length;
    if (reportCode == 0x11) {
        note_code(code);
    }
    if (!length || length > cap - headerSize || (reportCode && code != reportCode)) {
        return false;
    }
    gWidePayloadLen = length < sizeof(gWidePayload) ? length : sizeof(gWidePayload);
    memcpy(gWidePayload, block + headerSize, gWidePayloadLen);
    const bool decoded = out && s3910_decode(block + headerSize, length, gController.max_x,
                                             gController.max_y, out) == 0;
    if (out && reportCode == 0x11 && !decoded) {
        return false;
    }
    if (!gLbpFrame[0]) {
        uint32_t prefix = 0;
        for (unsigned i = 0; i < sizeof(prefix) && i < length; ++i) {
            prefix |= (uint32_t)block[headerSize + i] << (24 - i * 8);
        }
        gLbpFrame[0] = prefix;
        gLbpFrame[1] = code;
        gLbpFrame[2] = length;
        gLbpFrame[3] = prefix >> 16;
    }
    ++gReportCount;
    if (decoded) {
        for (unsigned id = 0; id < S3910_CONTACTS; ++id) {
            if (out->contact[id].active) {
                ++gContacts;
                gTouchX = out->contact[id].x;
                gTouchY = out->contact[id].y;
            }
        }
    }
    return true;
}

// The ATTENTION pad is used as a level-low interrupt on Android (msmgpio 162 Level), so it
// should idle high. Sampling it three ways separates "the controller drives it low" from
// "the pad floats": a floating pad follows the internal pull, a driven pad does not.
static void
attn_pull_test(void)
{
    if (!gTlmm) {
        return;
    }
    const uint32_t base = driveIndex(8) << KTM_TLMM_CTL_DRV_SHIFT;
    static const uint32_t pulls[3] = {3u, 1u, 0u};   // pull-up, pull-down, none
    for (unsigned i = 0; i < 3; ++i) {
        tlmmSet(KTM_TOUCH_ATTN, 0, base | pulls[i]);
        IODelay(50);
        gAttnPull[i] = tlmmReg(KTM_TOUCH_ATTN, 4) & KTM_TLMM_IO_IN;
    }
    tlmmSet(KTM_TOUCH_ATTN, 0, base);
    IODelay(50);
    // Count level changes over a short window so a toggling line is distinguishable from a
    // stuck one even without an interrupt handler.
    uint32_t last = tlmmReg(KTM_TOUCH_ATTN, 4) & KTM_TLMM_IO_IN;
    for (unsigned i = 0; i < 400; ++i) {
        const uint32_t now = tlmmReg(KTM_TOUCH_ATTN, 4) & KTM_TLMM_IO_IN;
        if (now != last) {
            ++gAttnChanges;
            last = now;
        }
        IODelay(500);
    }
    gAttnFinal = last;
}

// Send one command and capture the payload of a single wide reply, so field offsets can be
// read from the controller instead of guessed. Returns the payload length.
static unsigned gDumpIgnored = 0, gDumpIgnoredCommand = 0, gDumpIgnoredCode = 0, gDumpIgnoredLength = 0;
static unsigned
command_dump(uint8_t cmd, uint32_t *words, unsigned wordCount)
{
    const unsigned capacity = probe_wide();
    if (capacity < 4) {
        return 0;
    }
    if (s3910_send_command(&gController, cmd)) {
        return 0;
    }
    IOSleep(20);
    static uint8_t block[kTouchTransferMax];
    // A command reply can arrive as an acknowledgement first and the payload in the next
    // message, so keep reading until a block carries data (or the attempts run out).
    for (unsigned attempt = 0; attempt < 24; ++attempt) {
        memset(block, 0xff, sizeof block);
        if (busRead(nullptr, block, capacity)) {
            return 0;
        }
        if (block[0] != 0xa5) {
            IOSleep(5);
            continue;
        }
        const unsigned length = block[2] | ((unsigned)block[3] << 8);
        if (!length) {
            IOSleep(5);
            continue;
        }
        if (length > capacity - 4) {
            return 0;
        }
        // Active reports may already be queued once the analogue rail is enabled.
        // They are not the reply to APP_INFO or GET_REPORT_CONFIG. IDENTIFY is
        // the one requested command that can complete through REPORT_IDENTIFY.
        if (block[1] != 0x01 && !(cmd == 0x02 && block[1] == 0x10)) {
            ++gDumpIgnored;
            gDumpIgnoredCommand = cmd;
            gDumpIgnoredCode = block[1];
            gDumpIgnoredLength = length;
            IOSleep(5);
            continue;
        }
        const uint8_t *payload = block + 4;
        if (block[1] == 0x01 && cmd == 0x20 && length >= 38) {
            gController.max_x = payload[32] | ((uint16_t)payload[33] << 8);
            gController.max_y = payload[34] | ((uint16_t)payload[35] << 8);
        }
        if (block[1] == 0x01 && cmd == 0x25) {
            gVndKnownConfig = s3910_matches_report_config(payload, length);
            gVndConfigBytes = length < sizeof(gVndConfig) ? length : sizeof(gVndConfig);
            memcpy(gVndConfig, payload, gVndConfigBytes);
        }
        for (unsigned i = 0; i < wordCount; ++i) {
            uint32_t value = 0;
            for (unsigned byte = 0; byte < 4; ++byte) {
                const unsigned at = 4 * i + byte;
                value = (value << 8) | (at < length ? payload[at] : 0xffu);
            }
            words[i] = value;
        }
        gDumpCode = block[1];
        return length;
    }
    return 0;
}

// ktm-touch-min=1 replaces the whole pagani-derived init with the shortest sequence the
// vendor core uses: report config (0x26 then 0x25), then enable report, then poll. It
// deliberately never touches SET_LBP, SET_REPORT(0x23) or GET_LBP, which are the parts of
// the older sequence that could be turning touch reporting off on this panel.
static bool
probe_minimal(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-min", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

static const uint8_t kReportConfig[] = {0x10,0x08, 0xc6,0x30, 0xc7,0xc0, 0x01,0x06, 0x04,0x07,
                                        0x04,0x08, 0x10,0x09, 0x10,0x03, 0x00};

// Returns 1 when any subsequent poll produced a payload.
static bool
run_minimal_init(void)
{
    static uint8_t config[1024];
    memset(config, 0, sizeof config);
    memcpy(config, kReportConfig, sizeof kReportConfig);
    // Read APP_INFO first: the controller reports the maximum report-config size it will
    // accept, and sending the wrong size is a plausible reason a config is echoed but never
    // used for touch reporting.
    gMinConfigSize = 128;
    gAppInfoLen = command_dump(0x20, gAppInfo, 6);
    if (gAppInfoLen >= 14) {
        const uint32_t word = gAppInfo[3];   // payload bytes 12..15
        const unsigned size = (((word >> 16) & 0xffu) << 8) | ((word >> 24) & 0xffu);
        if (size >= sizeof kReportConfig && size <= sizeof config) {
            gMinConfigSize = size;
        }
    }
    // The write helpers expect an established v1 session; the shorthand path talks to the
    // controller directly so mark the small amount of state they check.
    gController.version = 1;
    gController.crc = 0;
    gController.ready = 1;
    // cfg 0x26 (report config), cfg 0x25 (apply), then enable both candidate report types.
    gMinSteps = 0;
    if (s3910_send_payload(&gController, 0x26, config, gMinConfigSize) == 0) {
        gMinSteps |= 1u << 0;
    }
    IOSleep(30);
    gMinAck[0] = sweep_reads(2) ? 1u : 0u;
    if (s3910_send_payload(&gController, 0x25, nullptr, 0) == 0) {
        gMinSteps |= 1u << 1;
    }
    IOSleep(30);
    gMinAck[1] = sweep_reads(2) ? 1u : 0u;
    const uint8_t types[2] = {0x10, 0x11};
    for (unsigned i = 0; i < 2; ++i) {
        if (s3910_send_payload(&gController, 5, &types[i], 1) == 0) {
            gMinSteps |= 1u << (2 + i);
        }
        IOSleep(30);
        gMinAck[2 + i] = sweep_reads(2) ? 1u : 0u;
    }
    for (unsigned attempt = 0; attempt < 400; ++attempt) {
        struct s3910_frame frame = {};
        if (wide_read(&frame)) {
            gMinReport = 1;
            break;
        }
        IOSleep(3);
    }
    return gMinReport != 0;
}

// ktm-touch-idsweep=1 enables every report id 0x00..0xff in turn and polls after each.
static bool
probe_idsweep(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-idsweep", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

// Command 5 enables one report type (vendor semantics). Sweep every id from 0x00 to 0xff
// and keep the ones that make the controller send a payload-bearing frame, so a wrong
// guess for this panel's touch report id cannot hide the answer any more.
static void
run_report_id_sweep(void)
{
    for (unsigned id = 0; id < 256; ++id) {
        const uint8_t type = (uint8_t)id;
        if (s3910_send_payload(&gController, 5, &type, 1)) {
            continue;
        }
        IODelay(2000);
        for (unsigned attempt = 0; attempt < 2; ++attempt) {
            if (probe_wide()) {
                struct s3910_frame frame = {};
                if (wide_read(&frame)) {
                    if (gIdHits < 4) {
                        gIdHit[gIdHits] = id;
                    }
                    ++gIdHits;
                    break;
                }
            } else if (sweep_reads(1)) {
                if (gIdHits < 4) {
                    gIdHit[gIdHits] = id;
                }
                ++gIdHits;
                break;
            }
        }
    }
}

// ktm-touch-cmdsweep=1 walks every TouchComm command byte with a few payload shapes and
// polls after each, so an undocumented "start scanning" command cannot hide behind the
// documented set.
static bool
probe_cmdsweep(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-cmdsweep", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

static void
run_command_sweep(void)
{
    for (unsigned cmd = 0; cmd < 256; ++cmd) {
        for (unsigned variant = 0; variant < 3; ++variant) {
            uint8_t payload[3] = {0, 0, 0};
            unsigned length = 0;
            if (variant == 1) {
                payload[0] = 0x01;
                length = 1;
            } else if (variant == 2) {
                payload[0] = 0x00;
                length = 1;
            }
            if (s3910_send_payload(&gController, (uint8_t)cmd, payload, length)) {
                continue;
            }
            IODelay(1200);
            bool got = false;
            for (unsigned attempt = 0; attempt < 2 && !got; ++attempt) {
                struct s3910_frame frame = {};
                got = wide_read(&frame);
                if (!got) {
                    IODelay(800);
                }
            }
            if (got) {
                if (gCmdHits < 4) {
                    gCmdHit[gCmdHits] = (cmd << 8) | variant;
                }
                ++gCmdHits;
            }
        }
    }
}

// The vendor HAL's real TouchComm writes, captured at the SPI layer on the phone while it
// drove the panel through a screen-off/screen-on cycle. Each entry is command 0x24
// (SET_DYNAMIC_CONFIG) with a 3-byte payload {key, value_lo, value_hi}, exactly the wire
// format this probe already uses.
struct vendor_dyn_config {
    uint8_t key;
    uint16_t value;
};
static const struct vendor_dyn_config kVendorDyn[] = {
    {0x11, 0x0002}, {0x09, 0x0001}, {0xd4, 0x0001}, {0xfe, 0x2040},
    {0x07, 0x0001}, {0xd5, 0x0000}, {0xf2, 0x006e}, {0xf5, 0x0046},
    {0xf8, 0x0000},
};

// ktm-touch-vdyn=1 replays the captured vendor dynamic-config sequence (and its wake
// command 0x2d) instead of guessing which single key starts scanning.
static bool
probe_vendor_dyn(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-vdyn", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

static void
run_vendor_dyn(void)
{
    // 0x2d first: the capture shows the wake/unlock write before the config block.
    gVdynAck[0] = (unsigned)s3910_send_command(&gController, 0x2d);
    IOSleep(30);
    unsigned index = 1;
    for (unsigned i = 0; i < sizeof kVendorDyn / sizeof kVendorDyn[0]; ++i) {
        const uint8_t payload[3] = {kVendorDyn[i].key, (uint8_t)(kVendorDyn[i].value & 0xff),
                                    (uint8_t)(kVendorDyn[i].value >> 8)};
        const int rc = s3910_send_payload(&gController, 0x24, payload, sizeof payload);
        if (rc == 0) {
            gVdynSteps |= 1u << (i & 31);
        }
        if (index < 4) {
            gVdynAck[index] = (unsigned)rc;
        }
        ++index;
        IOSleep(20);
    }
    // Poll for a frame the way the working driver does: a wide read per attempt.
    for (unsigned attempt = 0; attempt < 400; ++attempt) {
        struct s3910_frame frame = {};
        if (wide_read(&frame)) {
            gVdynReport = 1;
            break;
        }
        IOSleep(3);
    }
}

// Captured from the working stack at the SPI layer: the vendor HAL sends
//   05 01 00 23   -> command 5 (enable report) with report type 0x23
// while the pagani-derived handshake instead *disables* 0x23 and enables 0x11.
// ktm-touch-en23=1 enables 0x23 right after the handshake and polls for a frame.
static bool
probe_enable23(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-en23", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

static void
run_enable23(void)
{
    const uint8_t type = 0x23;
    gEn23Ack[0] = (unsigned)s3910_send_payload(&gController, 5, &type, 1);
    IOSleep(40);
    // Also refresh the same dynamic-config keys the HAL writes right after enabling.
    static const struct vendor_dyn_config keys[] = {
        {0x11, 0x0001}, {0xe6, 0x0002}, {0xe8, 0x0020}, {0x07, 0x0001},
    };
    for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        const uint8_t payload[3] = {keys[i].key, (uint8_t)(keys[i].value & 0xff),
                                    (uint8_t)(keys[i].value >> 8)};
        gEn23Ack[1 + (i < 3 ? i : 3)] = (unsigned)s3910_send_payload(&gController, 0x24, payload, 3);
        IOSleep(15);
    }
    for (unsigned attempt = 0; attempt < 600; ++attempt) {
        struct s3910_frame frame = {};
        if (wide_read(&frame)) {
            gEn23Report = 1;
            break;
        }
        IOSleep(3);
    }
}

// The vendor stack sends the 128-byte report configuration only once at boot; the HBP
// firmware in front of the controller may already have programmed a good configuration.
// ktm-touch-bare=1 therefore skips our handshake entirely and compares three stages on the
// freshly reset controller: pure polling, polling after enabling report 0x23, and polling
// after the captured dynamic-config block.
static bool
probe_bare(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-bare", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

static void
run_bare(void)
{
    gBareStage = 0;
    // Stage A: no commands at all.
    for (unsigned attempt = 0; attempt < 120; ++attempt) {
        struct s3910_frame frame = {};
        if (wide_read(&frame)) {
            gBareResult |= 1u;
            break;
        }
        IOSleep(4);
    }
    gBareStage = 1;
    // Stage B: enable the report type the vendor enables.
    gController.version = 1;
    gController.crc = 0;
    gController.ready = 1;
    const uint8_t type = 0x23;
    gBareAck[0] = (unsigned)s3910_send_payload(&gController, 5, &type, 1);
    IOSleep(40);
    for (unsigned attempt = 0; attempt < 300; ++attempt) {
        struct s3910_frame frame = {};
        if (wide_read(&frame)) {
            gBareResult |= 2u;
            break;
        }
        IOSleep(4);
    }
    gBareStage = 2;
    // Stage C: add the vendor's captured dynamic-config writes.
    static const struct vendor_dyn_config keys[] = {
        {0x11, 0x0002}, {0x09, 0x0001}, {0xd4, 0x0001}, {0xfe, 0x2040},
        {0x07, 0x0001}, {0xd5, 0x0000}, {0xf2, 0x006e}, {0xf5, 0x0046},
        {0xf8, 0x0000},
    };
    for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        const uint8_t payload[3] = {keys[i].key, (uint8_t)(keys[i].value & 0xff),
                                    (uint8_t)(keys[i].value >> 8)};
        s3910_send_payload(&gController, 0x24, payload, 3);
        IOSleep(15);
    }
    for (unsigned attempt = 0; attempt < 300; ++attempt) {
        struct s3910_frame frame = {};
        if (wide_read(&frame)) {
            gBareResult |= 4u;
            break;
        }
        IOSleep(4);
    }
    gBareStage = 3;
}

// Faithful port of the vendor's own bring-up, taken from
// vendor/oplus/kernel/tp/hbp/hbp/chips/synaptics/s3910/:
//   syna_tcm_detect_device()  -> write 0x07, read 4 bytes, detect protocol, get app info,
//                                then CMD 0x25 (GET_TOUCH_REPORT_CONFIG) to preserve config
//   syna_enable_hbp_mode()    -> DC_CONTROL_LBP_HBP (dynamic key 0x11): 1 = HBP, 2 = LBP
//   the HAL enables report 0x23 (HBP active frame) or 0x11 (touch)
// Everything the older pagani-derived sequence did (SET_REPORT, SET_LBP, the 0x26 config
// write) is absent from this driver, so ktm-touch-vnd=1 leaves all of it out.
static bool
probe_vendor_faithful(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-vnd", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

// TouchComm v1 status codes describe completed commands. A SPI write only
// confirms delivery to the bus engine, so keep the next command behind STATUS_OK.
static int
vendor_command_ack(uint8_t command, const uint8_t *data = nullptr, unsigned length = 0)
{
    static uint8_t block[kTouchTransferMax];
    const unsigned capacity = probe_wide();
    if (capacity < 4) {
        return -EINVAL;
    }
    const int writeError = s3910_send_payload(&gController, command, data, length);
    if (writeError) {
        return writeError;
    }
    uint64_t deadline;
    clock_interval_to_deadline(2, NSEC_PER_SEC, &deadline);
    for (unsigned attempt = 0; attempt < 150; ++attempt) {
        if (mach_absolute_time() >= deadline) {
            break;
        }
        IOSleep(10);
        const int readError = busRead(nullptr, block, capacity);
        if (readError) {
            return readError;
        }
        if (block[0] != 0xa5) {
            continue;
        }
        const uint8_t code = block[1];
        if (code == 0x01) {
            if (command == 0x23 && length == 1 && data && data[0] == 0x11 &&
                capacity >= 6 && block[2] == 2 && block[3] == 0) {
                gVndLbpReadback = block[4] | ((unsigned)block[5] << 8);
            }
            return 0;
        }
        if (code == 0x10) {
            return -ECONNRESET;
        }
        if ((code >= 0x08 && code <= 0x0f) || code >= 0xfe) {
            return -(0x100 + code);
        }
    }
    return -ETIMEDOUT;
}


// ktm-touch-pagfmt=1 replaces the controller's stored report format with the compact one
// used by the sibling S3910 port, whose touch reports the shared decoder understands.
static bool
probe_pagfmt(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-pagfmt", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

static const uint8_t kPaganiFormat[] = {0x18, 8, 1, 6, 8, 7, 8, 8, 16, 9, 16, 3, 0};

// Returns 0 when the controller accepted the format and read it back unchanged, -1 when the
// write failed, -2 when the read-back differed.
static int
apply_pagani_format(void)
{
    unsigned size = gController.config_size;
    if (!size || size > sizeof(gVndConfig)) {
        size = sizeof(gVndConfig);
    }
    static uint8_t config[128];
    memset(config, 0, size);
    memcpy(config, kPaganiFormat, sizeof(kPaganiFormat));
    const int write = vendor_command_ack(0x26, config, size);
    if (write) {
        return -1;
    }
    static uint32_t words[4] = {};
    const unsigned length = command_dump(0x25, words, 4);
    // command_dump packs the payload big-endian, so the first eight bytes of the format
    // appear as two words.
    if (length != size || words[0] != 0x18080106u || words[1] != 0x08070808u) {
        return -2;
    }
    return 0;
}

// Exit deep sleep before enabling scanning reports.


// Config-driven touch report parser, following syna_tcm_parse_touch_report(): the controller's
// stored configuration is a bytecode that describes how the report payload is bit-packed.
// Codes (from synaptics_touchcom_func_touch.h):
//   0x00 END, 0x01 FOREACH_ACTIVE_OBJECT, 0x02 FOREACH_OBJECT, 0x03 FOREACH_END,
//   0x04 PAD_TO_NEXT_BYTE, 0x05 TIMESTAMP, 0x06 OBJECT_N_INDEX, 0x07 CLASSIFICATION,
//   0x08 X_POSITION, 0x09 Y_POSITION, 0x0b X_WIDTH, 0x0c Y_WIDTH, 0x18 ACTIVE_OBJECTS
static unsigned
read_bits(const uint8_t *report, unsigned size, unsigned offset, unsigned bits)
{
    // Vendor config can contain opaque fields wider than the scalar result.
    // Those fields are skipped by the caller; never shift past this type's width
    // or return a partly read value for a truncated field.
    if (bits > 32 || (uint64_t)offset + bits > (uint64_t)size * 8) {
        return 0;
    }
    unsigned value = 0;
    for (unsigned i = 0; i < bits; ++i) {
        const unsigned at = offset + i;
        if (at / 8 >= size) {
            return value;
        }
        value |= ((report[at / 8] >> (at % 8)) & 1u) << i;
    }
    return value;
}

static unsigned
parse_touch_report(const uint8_t *report, unsigned size, const uint8_t *config,
                   unsigned configSize, unsigned *firstX, unsigned *firstY)
{
    constexpr unsigned kMaxObjects = 10;
    unsigned status[kMaxObjects] = {};
    unsigned x[kMaxObjects] = {};
    unsigned y[kMaxObjects] = {};
    unsigned offset = 0, idx = 0, obj = 0, next = 0, objects = 0, activeObjects = 0;
    bool activeOnly = false, countActive = false;
    while (idx < configSize) {
        const unsigned code = config[idx++];
        if (code == 0x00) {   // END
            break;
        }
        if (code == 0x01 || code == 0x02) {   // FOREACH_ACTIVE_OBJECT / FOREACH_OBJECT
            obj = 0;
            next = idx;
            activeOnly = (code == 0x01);
            continue;
        }
        if (code == 0x03) {   // FOREACH_END
            if (activeOnly) {
                if (countActive) {
                    ++objects;
                    ++obj;
                    if (objects < activeObjects) {
                        idx = next;
                    }
                } else if (offset < size * 8) {
                    ++obj;
                    idx = next;
                }
            } else {
                ++obj;
                if (obj < kMaxObjects) {
                    idx = next;
                }
            }
            continue;
        }
        if (code == 0x04) {   // PAD_TO_NEXT_BYTE
            offset = (offset + 7) & ~7u;
            continue;
        }
        if (idx >= configSize) {
            break;
        }
        const unsigned bits = config[idx++];
        const unsigned value = read_bits(report, size, offset, bits);
        offset += bits;
        if (code == 0x18) {   // NUM_OF_ACTIVE_OBJECTS
            activeObjects = value;
            countActive = true;
        } else if (code == 0x07 && obj < kMaxObjects) {
            status[obj] = value;
        } else if (code == 0x08 && obj < kMaxObjects) {
            x[obj] = value;
        } else if (code == 0x09 && obj < kMaxObjects) {
            y[obj] = value;
        }
    }
    unsigned contacts = 0;
    for (unsigned i = 0; i < kMaxObjects; ++i) {
        if (status[i] == 1 || status[i] == 2) {   // FINGER / GLOVED_OBJECT
            if (!contacts) {
                *firstX = x[i];
                *firstY = y[i];
            }
            ++contacts;
        }
    }
    return contacts;
}

// ktm-touch-hbp=1 runs the mode the device actually uses on Android: select HBP through
// dynamic config key 0x11 = 1, enable report 0x23, and parse the active frames with the
// controller's stored configuration.
static bool
probe_hbp(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-hbp", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

static int
read_hbp_chunks(void)
{
    uint8_t header[4];
    int error = busRead(nullptr, header, sizeof(header));
    if (error) {
        return error;
    }
    if (header[0] != 0xa5) {
        return -EPROTO;
    }
    const unsigned length = header[2] | ((unsigned)header[3] << 8);
    if (length > sizeof(gWidePayload)) {
        return -EMSGSIZE;
    }
    gWideCode = header[1];
    gWideLen = length;
    gWidePayloadLen = 0;
    static uint8_t continuation[512 + 7];
    while (gWidePayloadLen < length) {
        const unsigned left = length - gWidePayloadLen;
        const unsigned bytes = left > 512 ? 512 : left;
        const bool last = bytes == left;
        error = busRead(nullptr, continuation, bytes + (last ? 7 : 2));
        if (error) {
            return error;
        }
        if (continuation[0] != 0xa5 || continuation[1] != 0x03 ||
            (last && continuation[bytes + 2] != 0x5a)) {
            return -EPROTO;
        }
        memcpy(gWidePayload + gWidePayloadLen, continuation + 2, bytes);
        gWidePayloadLen += bytes;
    }
    return length ? 1 : 0;
}

static int
run_hbp_mode(void)
{
    static uint8_t small[8];
    memset(small, 0xff, sizeof small);
    small[0] = 0x07;
    gVndDetectWrite = (unsigned)busWrite(nullptr, small, 1);
    memset(small, 0xee, sizeof small);
    gVndDetectRead = (unsigned)busRead(nullptr, small, 4);
    gController.version = 1;
    gController.crc = 0;
    gController.ready = 1;

    gVndIdLen = command_dump(0x02, gVndIdWords, 4);
    if (!gVndIdLen) {
        (void)s3910_send_command(&gController, 0x04);
        IOSleep(80);
        gVndIdLen = command_dump(0x02, gVndIdWords, 4);
    }
    gVndAppLen = command_dump(0x20, gVndAppWords, 6);
    gVndCfgLen = command_dump(0x25, gVndCfgWords, 6);
    if (!gVndIdLen || !gVndAppLen || !gVndCfgLen || !gVndConfigBytes) {
        return -EIO;
    }

    const uint8_t hbpMode[3] = {0x11, 0x01, 0x00};
    gLbpSteps[0] = vendor_command_ack(0x24, hbpMode, sizeof hbpMode);
    const uint8_t activeFrame = 0x23;
    gLbpSteps[1] = vendor_command_ack(5, &activeFrame, 1);
    if (gLbpSteps[0] || gLbpSteps[1]) {
        return -EPROTO;
    }

    printf("KTMTOUCH probe: tap top-left, then bottom-right\n");
    uint64_t deadline;
    clock_interval_to_deadline(20, NSEC_PER_SEC, &deadline);
    for (unsigned attempt = 0; attempt < 4000; ++attempt) {
        if (mach_absolute_time() >= deadline) {
            break;
        }
        struct s3910_frame unused = {};
        // Accept any report code with a payload: the active frame arrives as 0x23.
        unsigned full = 0;
        PE_parse_boot_argn("ktm-touch-hbp-full", &full, sizeof(full));
        const int chunked = full == 2 ? read_hbp_chunks() : 0;
        if (chunked < 0) {
            return chunked;
        }
        const bool got = full == 2 ? chunked != 0 : wide_read(nullptr, 0);
        if (got && gWideLen > 0) {
            if (gWideCode == 0x23) {
                ++gHbpFrames;
            }
            unsigned sample = 1;
            PE_parse_boot_argn("ktm-touch-hbp-sample", &sample, sizeof(sample));
            if (full && gWideCode == 0x23 && gHbpFrames >= sample) {
                // Seven payload bits per nonzero byte preserve the complete sensor
                // message through the existing bounded string snapshot transport.
                static char packet[2048];
                int used = snprintf(packet, sizeof(packet), "KTM HBRAW1 %u\n", gWidePayloadLen);
                const unsigned encoded = (gWidePayloadLen * 8 + 6) / 7;
                if (used < 0 || (size_t)used + encoded >= sizeof(packet)) {
                    return -EMSGSIZE;
                }
                uint32_t accumulator = 0;
                unsigned bits = 0;
                for (unsigned i = 0; i < gWidePayloadLen; ++i) {
                    accumulator |= (uint32_t)gWidePayload[i] << bits;
                    bits += 8;
                    while (bits >= 7) {
                        packet[used++] = (char)((accumulator & 0x7f) + 1);
                        accumulator >>= 7;
                        bits -= 7;
                    }
                }
                if (bits) {
                    packet[used++] = (char)((accumulator & 0x7f) + 1);
                }
                packet[used] = 0;
                auto exporter = __atomic_load_n(&ktm_ui_usb_export, __ATOMIC_ACQUIRE);
                if (!exporter) {
                    return -ENXIO;
                }
                exporter(packet);
                return -EIO;
            }
            unsigned rawOnly = 0;
            PE_parse_boot_argn("ktm-touch-hbp-raw-only", &rawOnly, sizeof(rawOnly));
            if (full && rawOnly) {
                // Raw collection must not interpret a vendor HBP frame as the
                // unrelated LBP configuration bytecode while awaiting sample N.
                IOSleep(5);
                continue;
            }
            if (gWidePayloadLen >= 40) {
                for (unsigned i = 0; i < 256 && i < gWidePayloadLen; ++i) {
                    if (!gHbpRangeSeen || gWidePayload[i] < gHbpMin[i]) {
                        gHbpMin[i] = gWidePayload[i];
                    }
                    if (!gHbpRangeSeen || gWidePayload[i] > gHbpMax[i]) {
                        gHbpMax[i] = gWidePayload[i];
                    }
                }
                gHbpRangeSeen = true;
            }
            if (gWideLen > gHbpMaxLen) {
                for (unsigned w = 0; w < 16; ++w) {
                    uint32_t bv = 0;
                    for (unsigned b = 0; b < 4 && 32 + 4 * w + b < gWidePayloadLen; ++b) {
                        bv |= (uint32_t)gWidePayload[32 + 4 * w + b] << (24 - 8 * b);
                    }
                    gHbpBody[w] = bv;
                }
                for (unsigned w = 0; w < 8; ++w) {
                    uint32_t v = 0;
                    for (unsigned b = 0; b < 4 && 4 * w + b < gWidePayloadLen; ++b) {
                        v |= (uint32_t)gWidePayload[4 * w + b] << (24 - 8 * b);
                    }
                    gHbpHead[w] = v;
                }
                gHbpMaxLen = gWideLen;
            }
            // Re-read the same block to parse it: wide_read already consumed it, so the
            // payload was captured by the snapshot fields; parse from the stored block.
            unsigned contacts = 0;
            for (unsigned shift = 0; shift <= 16; ++shift) {
                if (shift >= gWidePayloadLen) {
                    break;
                }
                unsigned fx = 0, fy = 0;
                const unsigned found = parse_touch_report(gWidePayload + shift, gWidePayloadLen - shift,
                                                          gVndConfig, gVndConfigBytes, &fx, &fy);
                if (found > contacts) {
                    contacts = found;
                    gHbpFirstX = fx;
                    gHbpFirstY = fy;
                    gHbpShift = shift;
                }
            }
            if (contacts > gHbpContacts) {
                gHbpContacts = contacts;
            }
        }
        if (gWideTransferError) {
            break;
        }
        IOSleep(5);
        (void)unused;
    }
    // Which payload bytes changed between frames? Coordinate fields are exactly the ones that
    // move when the finger moves, so this identifies the layout without the vendor HAL.
    unsigned info = 0;
    for (unsigned i = 0; i < 256 && info < 8; ++i) {
        if (!gHbpRangeSeen || (unsigned)(gHbpMax[i] - gHbpMin[i]) <= 8) {
            continue;
        }
        gHbpVarMask[i / 32] |= 1u << (i % 32);
        gHbpVarInfo[info++] = ((uint32_t)i << 16) | ((uint32_t)gHbpMin[i] << 8) | (uint32_t)gHbpMax[i];
    }
    return 0;
}

// ktm-touch-lbpsweep=1 walks the LBP/HBP dynamic-config value 0..3, enables report 0x11 after
// each and counts how many reports arrive, so a wrong mode value cannot hide the answer.
static bool
probe_lbpsweep_arg(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-lbpsweep", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

static int
run_lbpsweep(void)
{
    static uint8_t small[8];
    for (unsigned index = 0; index < 4; ++index) {
        gLbpSweep[index] = -EINPROGRESS;
    }
    gController.version = 1;
    gController.crc = 0;
    gController.ready = 1;
    const uint8_t touchReport = 0x11;
    const uint8_t frameReport = 0x23;
    // A previous run can leave the controller streaming active frames, which keeps it from
    // answering identify. Clear both reports first and give it time to settle.
    (void)vendor_command_ack(6, &frameReport, 1);
    (void)vendor_command_ack(6, &touchReport, 1);
    IOSleep(50);

    for (unsigned attempt = 0; attempt < 4; ++attempt) {
        memset(small, 0xff, sizeof small);
        small[0] = 0x07;
        (void)busWrite(nullptr, small, 1);
        memset(small, 0xee, sizeof small);
        (void)busRead(nullptr, small, 4);
        gController.version = 1;
        gController.crc = 0;
        gController.ready = 1;
        gVndIdLen = command_dump(0x02, gVndIdWords, 4);
        if (gVndIdLen) {
            break;
        }
        (void)s3910_send_command(&gController, 0x04);
        IOSleep(120);
    }
    if (!gVndIdLen) {
        return -EIO;
    }
    gVndAppLen = command_dump(0x20, gVndAppWords, 6);
    gVndCfgLen = command_dump(0x25, gVndCfgWords, 6);
    if (!gVndAppLen || !gController.max_x || !gController.max_y) {
        return -EIO;
    }
    if (!gVndCfgLen || !gVndKnownConfig) {
        return -EPROTO;
    }
    for (unsigned value = 0; value < 4; ++value) {
        const uint8_t mode[3] = {0x11, (uint8_t)value, 0x00};
        int error = vendor_command_ack(6, &touchReport, 1);
        if (!error) {
            error = vendor_command_ack(0x24, mode, sizeof mode);
        }
        if (!error) {
            error = vendor_command_ack(5, &touchReport, 1);
        }
        if (error) {
            gLbpSweep[value] = error;
            continue;
        }
        int reports = 0;
        uint64_t deadline;
        clock_interval_to_deadline(4, NSEC_PER_SEC, &deadline);
        struct s3910_frame frame = {};
        while (mach_absolute_time() < deadline && reports < 100) {
            if (wide_read(&frame, touchReport)) {
                ++reports;
            } else if (gWideTransferError) {
                break;
            }
            IOSleep(5);
        }
        gLbpSweep[value] = reports;
        (void)vendor_command_ack(6, &touchReport, 1);
    }
    return 0;
}

// the large HBP active-frame report: detect, identify, application info, read and replace the
// report format, disable reports 0x23/0x11, select on-controller LBP mode, enable report 0x11
// and poll for [count][6-byte contact] reports that the shared decoder understands.
static bool
probe_lbponly(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch-lbponly", &enabled, sizeof(enabled))) {
        return false;
    }
    return enabled != 0;
}

static char gNativeLbpFrames[1200] = {};
static unsigned gNativeLbpUsed = 0, gNativeLbpKept = 0;
static struct s3910_frame gNativeLbpPrevious = {};

static bool
probe_native_lbp(void)
{
    unsigned enabled = 0;
    return PE_parse_boot_argn("ktm-touch-lbp-native", &enabled, sizeof(enabled)) && enabled;
}

static void
capture_native_lbp(const struct s3910_frame &frame)
{
    bool changed = !gNativeLbpKept;
    for (unsigned id = 0; id < S3910_CONTACTS; ++id) {
        const auto &a = frame.contact[id];
        const auto &b = gNativeLbpPrevious.contact[id];
        changed |= a.active != b.active || (a.active && (a.x != b.x || a.y != b.y));
    }
    if (!changed || gNativeLbpKept >= 10 ||
        gNativeLbpUsed + 2 * gWidePayloadLen + 48 >= sizeof(gNativeLbpFrames)) {
        return;
    }
    int added = snprintf(gNativeLbpFrames + gNativeLbpUsed, sizeof(gNativeLbpFrames) - gNativeLbpUsed,
                         "F n=%u len=%u data=", gReportCount, gWidePayloadLen);
    if (added <= 0) {
        return;
    }
    gNativeLbpUsed += (unsigned)added;
    static const char hex[] = "0123456789abcdef";
    for (unsigned i = 0; i < gWidePayloadLen; ++i) {
        gNativeLbpFrames[gNativeLbpUsed++] = hex[gWidePayload[i] >> 4];
        gNativeLbpFrames[gNativeLbpUsed++] = hex[gWidePayload[i] & 15];
    }
    gNativeLbpFrames[gNativeLbpUsed++] = '\n';
    gNativeLbpFrames[gNativeLbpUsed] = 0;
    gNativeLbpPrevious = frame;
    ++gNativeLbpKept;
}

static void
export_native_lbp(int result)
{
    static char packet[2048];
    const int used = snprintf(packet, sizeof(packet),
              "KTM LBP1 rc=%d avdd=%d cfg=%u mx=%u my=%u reports=%u kept=%u last=%u/%u err=%d\n"
              "D id=%u ai=%u cfgbytes=%u skipped=%u last=%u/%u/%u\n"
              "S %d,%d,%d,%d,%d,%d,%d,%d,%d\n%s",
              result, gAvddSetupResult, gVndKnownConfig, gController.max_x, gController.max_y,
              gReportCount, gNativeLbpKept, gWideCode, gWideLen, gWideTransferError,
              gVndIdLen, gVndAppLen, gVndConfigBytes, gDumpIgnored, gDumpIgnoredCommand,
              gDumpIgnoredCode, gDumpIgnoredLength,
              gLbpSteps[0], gLbpSteps[1], gLbpSteps[2], gLbpSteps[3], gLbpSteps[4],
              gLbpSteps[5], gLbpSteps[6], gLbpSteps[7], gLbpSteps[8], gNativeLbpFrames);
    auto exporter = __atomic_load_n(&ktm_ui_usb_export, __ATOMIC_ACQUIRE);
    if (used > 0 && (size_t)used < sizeof(packet) && exporter) {
        exporter(packet);
    }
}

static int
run_lbp_only(void)
{
    const bool native = probe_native_lbp();
    if (native) {
        for (unsigned i = 0; i < 9; ++i) {
            gLbpSteps[i] = -EINPROGRESS;
        }
    }
    static uint8_t small[8];
    memset(small, 0xff, sizeof small);
    small[0] = 0x07;
    gVndDetectWrite = (unsigned)busWrite(nullptr, small, 1);
    memset(small, 0xee, sizeof small);
    gVndDetectRead = (unsigned)busRead(nullptr, small, 4);
    gVndDetectWords[0] = ((uint32_t)small[0] << 24) | ((uint32_t)small[1] << 16) |
                         ((uint32_t)small[2] << 8) | small[3];
    gController.version = 1;
    gController.crc = 0;
    gController.ready = 1;

    gVndIdLen = command_dump(0x02, gVndIdWords, 4);
    if (!gVndIdLen) {
        (void)s3910_send_command(&gController, 0x04);
        IOSleep(80);
        gVndIdLen = command_dump(0x02, gVndIdWords, 4);
    }
    gVndAppLen = command_dump(0x20, gVndAppWords, 6);
    gVndCfgLen = command_dump(0x25, gVndCfgWords, 6);
    if (!gVndIdLen || !gVndAppLen || !gVndCfgLen) {
        return -EIO;
    }
    if (native) {
        if (!gVndKnownConfig || !gController.max_x || !gController.max_y) {
            return -EPROTO;
        }
    } else {
        gPagFmtWrite = apply_pagani_format();
        if (gPagFmtWrite) {
            return -EPROTO;
        }
    }

    // Pieces of the vendor's disable-HBP path that the first attempt omitted: leave deep
    // sleep, then stop doze and HSYNC so the controller actually scans in LBP mode.
    gLbpSteps[5] = vendor_command_ack(0x2d);
    const uint8_t disableDoze[3] = {0x01, 0x01, 0x00};
    gLbpSteps[6] = vendor_command_ack(0x24, disableDoze, sizeof disableDoze);
    const uint8_t disableHsync[3] = {0x05, 0x01, 0x00};
    gLbpSteps[7] = vendor_command_ack(0x24, disableHsync, sizeof disableHsync);
    const uint8_t wakeupGesture[3] = {0x09, 0x00, 0x00};
    gLbpSteps[8] = vendor_command_ack(0x24, wakeupGesture, sizeof wakeupGesture);
    if (native) {
        for (unsigned i = 5; i < 9; ++i) {
            if (gLbpSteps[i]) {
                return gLbpSteps[i];
            }
        }
    }

    const uint8_t frameReport = 0x23;
    gLbpSteps[0] = vendor_command_ack(6, &frameReport, 1);
    const uint8_t touchReport = 0x11;
    gLbpSteps[1] = vendor_command_ack(6, &touchReport, 1);
    const uint8_t lbpMode[3] = {0x11, 0x02, 0x00};
    gLbpSteps[2] = vendor_command_ack(0x24, lbpMode, sizeof lbpMode);
    const uint8_t modeKey = 0x11;
    gLbpSteps[3] = vendor_command_ack(0x23, &modeKey, 1);
    gLbpSteps[4] = vendor_command_ack(5, &touchReport, 1);
    if (native) {
        for (unsigned i = 0; i < 5; ++i) {
            if (gLbpSteps[i]) {
                return gLbpSteps[i];
            }
        }
    }

    printf("KTMTOUCH probe: tap top-left, then bottom-right\n");
    struct s3910_frame frame = {};
    uint64_t deadline;
    clock_interval_to_deadline(20, NSEC_PER_SEC, &deadline);
    for (unsigned attempt = 0; attempt < 4000; ++attempt) {
        if (mach_absolute_time() >= deadline) {
            break;
        }
        if (wide_read(&frame, touchReport)) {
            if (native) {
                capture_native_lbp(frame);
            }
            if (gContacts) {
                gVndReport |= 2;
                if (!native) {
                    break;
                }
            }
        }
        if (gWideTransferError) {
            break;
        }
        IOSleep(5);
    }
    return native ? gWideTransferError : 0;
}

static int
run_vendor_faithful(void)
{
    static uint8_t small[8];
    // 1. detection magic: the driver writes a single 0x07 byte and reads 4 bytes back
    memset(small, 0xff, sizeof small);
    small[0] = 0x07;
    gVndDetectWrite = (unsigned)busWrite(nullptr, small, 1);
    memset(small, 0xee, sizeof small);
    gVndDetectRead = (unsigned)busRead(nullptr, small, 4);
    gVndDetectWords[0] = ((uint32_t)small[0] << 24) | ((uint32_t)small[1] << 16) |
                         ((uint32_t)small[2] << 8) | small[3];
    // syna_tcm_v1_detect assumes a v1 session from this point on; the helpers refuse to
    // write unless that state is set.
    gController.version = 1;
    gController.crc = 0;
    gController.ready = 1;

    // 2. the vendor sends CMD_IDENTIFY when the startup packet was not an identify report
    gVndIdLen = command_dump(0x02, gVndIdWords, 4);
    if (!gVndIdLen) {
        (void)s3910_send_command(&gController, 0x04);
        IOSleep(80);
        gVndIdLen = command_dump(0x02, gVndIdWords, 4);
    }
    gVndAppLen = command_dump(0x20, gVndAppWords, 6);
    gVndCfgLen = command_dump(0x25, gVndCfgWords, 6);
    if (!gVndIdLen || !gVndAppLen || !gVndCfgLen) {
        return -EIO;
    }

    // The controller stores a report format that describes 12-byte contact records, which the
    // shared decoder does not understand. The sibling S3910 port instead writes its own
    // compact format - report 0x18 with a 6-bit object, then 7/8/16/16-bit objects - which
    // yields [count][6-byte contact] reports that s3910_decode already handles. Write that
    // format here, verify it by reading it back, and let the rest of the path enable 0x11.
    if (probe_pagfmt()) {
        gPagFmtWrite = apply_pagani_format();
    }

    // Exit deep sleep before enabling scanning reports.
    gWakeResult = vendor_command_ack(0x2d);
    if (gWakeResult) {
        return gWakeResult;
    }

    static const uint8_t hbpMode[3] = {0x11, 0x01, 0x00};
    gVndAck[0] = vendor_command_ack(0x24, hbpMode, sizeof(hbpMode));
    if (gVndAck[0]) {
        return gVndAck[0];
    }
    const uint8_t activeFrame = 0x23;
    gVndAck[1] = vendor_command_ack(5, &activeFrame, 1);
    if (gVndAck[1]) {
        return gVndAck[1];
    }

    // Poll for the active-frame report after enabling it.
    printf("KTMTOUCH probe: sample active frames now\n");
    uint64_t deadline;
    clock_interval_to_deadline(5, NSEC_PER_SEC, &deadline);
    for (unsigned attempt = 0; attempt < 600; ++attempt) {
        if (mach_absolute_time() >= deadline) {
            break;
        }
        if (wide_read(nullptr, activeFrame)) {
            gVndReport = 1;
            break;
        }
        if (gWideTransferError) {
            return gWideTransferError;
        }
        IOSleep(3);
    }
    // LBP produces contact coordinates. Select it explicitly before enabling REPORT_TOUCH.
    int result = vendor_command_ack(6, &activeFrame, 1);
    const uint8_t lbpMode[3] = {0x11, 0x02, 0x00};
    if (!result) {
        result = vendor_command_ack(0x24, lbpMode, sizeof(lbpMode));
    }
    unsigned scanState = 0;
    PE_parse_boot_argn("ktm-touch-scan-state", &scanState, sizeof(scanState));
    if (!result && scanState) {
        const uint8_t modeKey = 0x11;
        result = vendor_command_ack(0x23, &modeKey, 1);
        if (!result && gVndLbpReadback != 2) {
            result = -EPROTO;
        }
        if (!result) {
            const uint8_t wakeupGesture[3] = {0x09, 0x00, 0x00};
            gVndScanResults[0] = vendor_command_ack(0x24, wakeupGesture, sizeof(wakeupGesture));
            result = gVndScanResults[0];
        }
        if (!result) {
            const uint8_t disableHsync[3] = {0x05, 0x01, 0x00};
            gVndScanResults[1] = vendor_command_ack(0x24, disableHsync, sizeof(disableHsync));
            result = gVndScanResults[1];
        }
    }
    if (!result) {
        const uint8_t reportLog = 0x9f;
        result = vendor_command_ack(5, &reportLog, 1);
    }
    if (!result) {
        const uint8_t disableDoze[3] = {0x01, 0x01, 0x00};
        result = vendor_command_ack(0x24, disableDoze, sizeof(disableDoze));
    }
    unsigned resetReport = 0;
    PE_parse_boot_argn("ktm-touch-report-reset", &resetReport, sizeof(resetReport));
    if (!result && resetReport) {
        if (!gVndKnownConfig || gVndConfigBytes != sizeof(gVndConfig)) {
            return -EPROTO;
        }
        uint8_t originalConfig[sizeof(gVndConfig)];
        memcpy(originalConfig, gVndConfig, sizeof(originalConfig));
        gVndConfigWriteResult = vendor_command_ack(0x26, originalConfig, sizeof(originalConfig));
        if (!gVndConfigWriteResult) {
            const unsigned bytes = command_dump(0x25, gVndCfgWords, 6);
            if (bytes != sizeof(originalConfig) ||
                memcmp(originalConfig, gVndConfig, sizeof(originalConfig)) != 0) {
                gVndConfigWriteResult = -EPROTO;
            }
        }
        result = gVndConfigWriteResult;
    }
    const uint8_t touch = 0x11;
    gVndAck[2] = result ? result : vendor_command_ack(5, &touch, 1);
    if (gVndAck[2]) {
        return gVndAck[2];
    }
    if (!gVndKnownConfig || !gController.max_x || !gController.max_y) {
        return -EPROTO;
    }
    printf("KTMTOUCH probe: tap top-left, then bottom-right\n");
    struct s3910_frame frame = {};
    clock_interval_to_deadline(20, NSEC_PER_SEC, &deadline);
    for (unsigned attempt = 0; attempt < 2500; ++attempt) {
        if (mach_absolute_time() >= deadline) {
            break;
        }
        if (wide_read(&frame, touch) && gContacts) {
            gVndReport |= 2;
            break;
        }
        if (gWideTransferError) {
            return gWideTransferError;
        }
        IOSleep(5);
    }
    return 0;
}

// First four distinct message codes seen while polling, so one snapshot shows whether
// the controller ever answered with a report (0x00 in TouchComm v1) instead of only the
// 0x01 command acknowledgement.
static void
note_code(uint32_t code)
{
    for (unsigned i = 0; i < gCodeCount; ++i) {
        if (gCodes[i] == code) {
            return;
        }
    }
    if (gCodeCount < 4) {
        gCodes[gCodeCount++] = code;
    }
}

// Largest payload seen, and how many messages carried any payload at all.
static void
note_length(uint32_t length)
{
    if (!length) {
        return;
    }
    ++gLongMessages;
    if (length > gMaxLen) {
        gMaxLen = length;
    }
}

static void
select_pin_base(void)
{
    unsigned index = 1;   // 1 = f100000 (answers under XNU), 0 = f000000 (Android view)
    if (PE_parse_boot_argn("ktm-touch-base", &index, sizeof(index))) {
        gPinBase = index ? KTM_TLMM_BASE_PAKALA : KTM_TLMM_BASE_SUN;
    }
}

static bool
programPins()
{
    printf("KTMTOUCH pins: mapping TLMM\n");
    if (!mapWindow(gTlmm, gPinBase, KTM_TLMM_SIZE)) {
        __atomic_store_n(&ktm_touch_object, gPinBase, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_expected, KTM_TLMM_SIZE, __ATOMIC_RELEASE);
        printf("KTMTOUCH pins: TLMM map failed\n");
        return false;
    }
    printf("KTMTOUCH pins: TLMM at %llx\n", (unsigned long long)gTlmm->getVirtualAddress());
    // QUP1 SE4 SPI lanes: select the qup1_se4 alternate function so the serial
    // engine's SCLK/MOSI/CS actually reach the pads and MISO comes back from the
    // controller. Pin parameters follow the live DT active states.
    static const unsigned spiPins[4] = {KTM_TOUCH_SPI_MISO, KTM_TOUCH_SPI_MOSI, KTM_TOUCH_SPI_CLK,
                                        KTM_TOUCH_SPI_CS};
    static const unsigned spiDrive[4] = {6, 4, 6, 4};
    for (unsigned i = 0; i < 4; ++i) {
        printf("KTMTOUCH pins: mux gpio%u\n", spiPins[i]);
        tlmmSet(spiPins[i], 0, (KTM_TOUCH_SPI_FUNC << KTM_TLMM_CTL_FUNC_SHIFT) |
                                  (driveIndex(spiDrive[i]) << KTM_TLMM_CTL_DRV_SHIFT));
        gPinCtl[i] = tlmmReg(spiPins[i], 0);
        printf("KTMTOUCH pins: gpio%u ctl=%08x\n", spiPins[i], gPinCtl[i]);
    }
    // RESET (GPIO161): plain GPIO, 8 mA, output enabled and released high first.
    printf("KTMTOUCH pins: reset ctl\n");
    tlmmSet(KTM_TOUCH_RESET, 0, (driveIndex(8) << KTM_TLMM_CTL_DRV_SHIFT) | KTM_TLMM_CTL_OE);
    printf("KTMTOUCH pins: reset io\n");
    tlmmSet(KTM_TOUCH_RESET, 4, KTM_TLMM_IO_OUT);
    gResetIo = tlmmReg(KTM_TOUCH_RESET, 4);
    printf("KTMTOUCH pins: reset io=%08x\n", gResetIo);
    // ATTENTION (GPIO162): plain GPIO input, no bias, 8 mA (value is irrelevant
    // for an input but matches the DT active state).
    printf("KTMTOUCH pins: attention ctl\n");
    tlmmSet(KTM_TOUCH_ATTN, 0, driveIndex(8) << KTM_TLMM_CTL_DRV_SHIFT);
    gAttnIo = tlmmReg(KTM_TOUCH_ATTN, 4);
    printf("KTMTOUCH pins: attention io=%08x\n", gAttnIo);
    return true;
}

static bool
setupBus()
{
    // GCC needs at least 0x60000: sm8750_touch_clock reads 0x52008 and the DFS
    // registers near 0x183dc, so a 0x2000 window would fault.
    if (!mapWindow(gGcc, KTM_GCC_BASE, 0x60000)) {
        __atomic_store_n(&ktm_touch_object, KTM_GCC_BASE, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_expected, 0x60000, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_stage, 0x7201, __ATOMIC_RELEASE);
        return false;
    }
    gGccIo = {gGcc.get(), windowRead, windowWrite, windowDelay};
    unsigned hz = 0, select = 0;
    if (sm8750_touch_clock(&gGccIo, &hz, &select)) {
        __atomic_store_n(&ktm_touch_object, ((uint64_t)hz << 32) | select, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_stage, 0x7202, __ATOMIC_RELEASE);
        return false;
    }
    // 0x52008 is the QUP1 vote register: bit 18 core_2x, 19 core, 20 m_ahb,
    // 21 s_ahb and 26 the SE4 clock (GCC id 96, the device tree's se-clk, halt
    // register 0x183cc). Record it together with the halt state so one snapshot
    // shows whether the SE clock is running without guessing.
    gGccVote = windowRead(gGcc.get(), 0x52008);
    gGccS4 = windowRead(gGcc.get(), 0x183cc);
    gGccAhb = windowRead(gGcc.get(), 0x23140);
    if (!mapWindow(gSe, KTM_TOUCH_SE, KTM_TOUCH_SE_SIZE) ||
        !mapWindow(gWrapper, KTM_TOUCH_WRAPPER, KTM_TOUCH_WRAPPER_SIZE)) {
        __atomic_store_n(&ktm_touch_object, KTM_TOUCH_SE, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_expected, KTM_TOUCH_WRAPPER, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_stage, 0x7203, __ATOMIC_RELEASE);
        return false;
    }
    gSeIo = {gSe.get(), windowRead, windowWrite, windowDelay};
    gWrapperIo = {gWrapper.get(), windowRead, windowWrite, windowDelay};
    gSpi.se = {gSe.get(), windowRead, windowWrite, windowDelay};
    gSpi.wrapper = {gWrapper.get(), windowRead, windowWrite, windowDelay};
    __atomic_store_n(&ktm_touch_object, ((uint64_t)hz << 32) | select, __ATOMIC_RELEASE);
    int info = geni_spi_read_info(&gSpi);
    __atomic_store_n(&ktm_touch_vptr, ((uint64_t)gSpi.info.fw_revision << 32) | (gSpi.info.geni_status & 0xffffffffu),
                     __ATOMIC_RELEASE);
    __atomic_store_n(&ktm_touch_expected, (uint64_t)gSpi.info.protocol, __ATOMIC_RELEASE);
    if (info) {
        __atomic_store_n(&ktm_touch_stage, 0x7204, __ATOMIC_RELEASE);
        return false;
    }
    if (gSpi.info.protocol != GENI_PROTO_SPI) {
        __atomic_store_n(&ktm_touch_stage, 0x7205, __ATOMIC_RELEASE);
        return false;
    }
    if (gSpi.info.geni_status & (GENI_STATUS_M_ACTIVE | (1u << 12))) {
        __atomic_store_n(&ktm_touch_stage, 0x7206, __ATOMIC_RELEASE);
        return false;
    }
    gSpi.poll_only = 1;
    gSpi.poll_limit = 2000;
    // The firmware normally moves this SE through GPI DMA, but the touch payload is
    // small: try the FIFO interface first (Linux does the same when no GPI channel
    // exists) and only fall back to the SE DMA/SMMU path if that is refused.
    gSpi.allow_fifo_disabled = gProbeLevel < 7 ? 1 : 0;
    int init = geni_spi_init(&gSpi);
    if (init) {
        gSpi.allow_fifo_disabled = 0;
        if (!setupDma()) {
            return false;
        }
        gSpi.poll_only = 2;
        init = geni_spi_init(&gSpi);
    }
    if (init) {
        __atomic_store_n(&ktm_touch_expected, ((uint64_t)gSpi.info.if_disable << 32) | (uint32_t)init,
                         __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_stage, 0x7207, __ATOMIC_RELEASE);
        return false;
    }
    int setup = geni_spi_setup(&gSpi, 0, 0);
    if (setup) {
        __atomic_store_n(&ktm_touch_expected, (uint64_t)(uint32_t)setup, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_stage, 0x7208, __ATOMIC_RELEASE);
        return false;
    }
    int clock = geni_spi_set_clock(&gSpi, KTM_TOUCH_HZ, hz, select);
    if (clock) {
        __atomic_store_n(&ktm_touch_expected, ((uint64_t)hz << 32) | (uint32_t)clock, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_stage, 0x7209, __ATOMIC_RELEASE);
        return false;
    }
    struct peripheral_io serialIo = {gSe.get(), windowRead, windowWrite, windowDelay};
    uint32_t readback = 0;
    if (sm8750_spi_timing(&serialIo, KTM_TOUCH_CS_DELAY, KTM_TOUCH_WORD_DELAY, &readback)) {
        __atomic_store_n(&ktm_touch_expected, (uint64_t)readback, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_stage, 0x720A, __ATOMIC_RELEASE);
        return false;
    }
    return true;
}

static int
busRead(void *, uint8_t *buffer, size_t length)
{
    // 2048 bytes is what the vendor driver reads for every message; the earlier 1 KiB
    // buffer silently turned every wide read into -22.
    static uint8_t fill[kTouchTransferMax];
    if (length > sizeof fill) {
        return -22;
    }
    // One full-duplex transfer per TouchComm message: the controller streams the
    // reply, so chip select must stay asserted across the whole read.
    memset(fill, 0xff, length);
    int result = geni_spi_transfer(&gSpi, fill, buffer, length, 0);
    if (!gRawValid && result == 0 && length) {
        size_t keep = length < sizeof gRaw ? length : sizeof gRaw;
        memcpy(gRaw, buffer, keep);
        __atomic_store_n(&gRawValid, (uint32_t)keep, __ATOMIC_RELEASE);
    }
    if (gCapturePoll && result == 0 && length >= 4) {
        const uint32_t head = ((uint32_t)buffer[0] << 24) | ((uint32_t)buffer[1] << 16) |
                              ((uint32_t)buffer[2] << 8) | buffer[3];
        if (!gPollHead) {
            gPollHead = head;
        }
        if (buffer[0] == 0xa5) {
            ++gPollA5;
        }
        if (head == 0xffffffffu) {
            ++gPollIdle;
        }
    }
    return result;
}

static int
busWrite(void *, const uint8_t *buffer, size_t length)
{
    return geni_spi_transfer(&gSpi, buffer, nullptr, length, 0);
}

static void
busSleep(void *, unsigned milliseconds)
{
    IOSleep(milliseconds);
}

static void
ktm_touch_run_probe(void)
{
    unsigned level = 6;
    if (!PE_parse_boot_argn("ktm-touch", &level, sizeof(level)) || !level) {
        return;
    }
    if (level < 1) {
        return;
    }
    gProbeLevel = level;
    select_pin_base();
    printf("KTMTOUCH probe: level=%u start\n", level);
    __atomic_store_n(&ktm_touch_stage, 1, __ATOMIC_RELEASE);
    unsigned powerReadback = 0;
    PE_parse_boot_argn("ktm-touch-power-readback", &powerReadback, sizeof(powerReadback));
    if (powerReadback) {
        // Observe bootloader-inherited GPIO state before touching any rail, pin,
        // controller reset, SPI engine, or SMMU configuration.
        const int status = run_power_readback();
        __atomic_store_n(&ktm_touch_result, (uint32_t)status, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_stage, 6, __ATOMIC_RELEASE);
        return;
    }
    if (!powerRails()) {
        __atomic_store_n(&ktm_touch_stage, 0x7101, __ATOMIC_RELEASE);
        return;
    }
    unsigned enableAvdd = 0;
    PE_parse_boot_argn("ktm-touch-avdd", &enableAvdd, sizeof(enableAvdd));
    if (enableAvdd) {
        gAvddSetupResult = configure_avdd_gpio();
        if (gAvddSetupResult) {
            __atomic_store_n(&ktm_touch_result, (uint32_t)gAvddSetupResult, __ATOMIC_RELEASE);
            __atomic_store_n(&ktm_touch_stage, 0x7104, __ATOMIC_RELEASE);
            if (probe_native_lbp()) {
                export_native_lbp(gAvddSetupResult);
            }
            return;
        }
    }
    if (level < 2) {
        __atomic_store_n(&ktm_touch_stage, 0x7901, __ATOMIC_RELEASE);
        return;
    }
    __atomic_store_n(&ktm_touch_stage, 2, __ATOMIC_RELEASE);
    const unsigned op = probe_op();
    if (op) {
        runPinOp(op);
        __atomic_store_n(&ktm_touch_stage, 0x7920u + op, __ATOMIC_RELEASE);
        return;
    }
    if (!programPins()) {
        __atomic_store_n(&ktm_touch_stage, 0x7102, __ATOMIC_RELEASE);
        return;
    }
    if (level < 3) {
        __atomic_store_n(&ktm_touch_stage, 0x7902, __ATOMIC_RELEASE);
        return;
    }
    __atomic_store_n(&ktm_touch_stage, 3, __ATOMIC_RELEASE);
    if (!setupBus()) {
        // Keep the detailed setupBus code (0x7201..0x7210) instead of overwriting it.
        if (__atomic_load_n(&ktm_touch_stage, __ATOMIC_ACQUIRE) == 3) {
            __atomic_store_n(&ktm_touch_stage, 0x7103, __ATOMIC_RELEASE);
        }
        return;
    }
    if (level < 4) {
        __atomic_store_n(&ktm_touch_stage, 0x7903, __ATOMIC_RELEASE);
        return;
    }
    __atomic_store_n(&ktm_touch_stage, 4, __ATOMIC_RELEASE);
    tlmmSet(KTM_TOUCH_RESET, 4, 0);
    IOSleep(KTM_TOUCH_RESET_MS);
    tlmmSet(KTM_TOUCH_RESET, 4, KTM_TLMM_IO_OUT);
    IOSleep(KTM_TOUCH_STARTUP_MS);
    // The controller raises ATTENTION once its firmware is running; a stuck-low line
    // means it never left reset, which is the difference between a wiring fault and a
    // protocol fault.
    for (unsigned poll = 0; poll < 200; ++poll) {
        gAttnState = tlmmReg(KTM_TOUCH_ATTN, 4) & KTM_TLMM_IO_IN;
        if (gAttnState) {
            break;
        }
        IODelay(1000);
    }
    __atomic_store_n(&ktm_touch_stage, 5, __ATOMIC_RELEASE);
    gController.bus = {nullptr, busRead, busWrite, busSleep};
    // First read of the boot, before any TouchComm command: the vendor opens every exchange
    // with a full block read, and ATTENTION is already asserted here, so a frame the
    // controller queued on its own can be captured before anything disturbs it.
    const unsigned firstBytes = probe_first();
    if (firstBytes) {
        static uint8_t first[kTouchTransferMax];
        memset(first, 0xee, sizeof first);
        const unsigned cap = firstBytes > sizeof first ? sizeof first : firstBytes;
        gFirstResult = busRead(nullptr, first, cap);
        for (unsigned i = 0; i < 4; ++i) {
            gFirstWords[i] = ((uint32_t)first[4 * i] << 24) | ((uint32_t)first[4 * i + 1] << 16) |
                             ((uint32_t)first[4 * i + 2] << 8) | first[4 * i + 3];
        }
        // Bytes 16..31 too, so a two-word header plus payload is visible.
        for (unsigned i = 0; i < 4; ++i) {
            gFirstTail[i] = ((uint32_t)first[16 + 4 * i] << 24) | ((uint32_t)first[17 + 4 * i] << 16) |
                            ((uint32_t)first[18 + 4 * i] << 8) | first[19 + 4 * i];
        }
    }
    int result;
    if (probe_hbp()) {
        const int hbpResult = run_hbp_mode();
        __atomic_store_n(&ktm_touch_stage, 6, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_result, (uint32_t)hbpResult, __ATOMIC_RELEASE);
        return;
    }
    if (probe_lbpsweep_arg()) {
        const int sweepResult = run_lbpsweep();
        __atomic_store_n(&ktm_touch_stage, 6, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_result, (uint32_t)sweepResult, __ATOMIC_RELEASE);
        return;
    }
    if (probe_lbponly()) {
        const int lbpResult = run_lbp_only();
        __atomic_store_n(&ktm_touch_stage, 6, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_result, (uint32_t)lbpResult, __ATOMIC_RELEASE);
        if (probe_native_lbp()) {
            export_native_lbp(lbpResult);
        }
        return;
    }
    if (probe_vendor_faithful()) {
        if (probe_spmi_window()) {
            run_spmi_window_test();
        }
        probeGpioBlocks();
        probeAvddGpio();
        // No PMIC writes are performed; the GPIO helpers only measure the pins.
        const int vendorResult = run_vendor_faithful();
        __atomic_store_n(&ktm_touch_stage, 6, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_result, (uint32_t)vendorResult, __ATOMIC_RELEASE);
        return;
    }
    if (probe_bare()) {
        run_bare();
        __atomic_store_n(&ktm_touch_stage, 6, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_result, 0, __ATOMIC_RELEASE);
        return;
    }
    if (probe_minimal()) {
        // Shortest vendor-shaped init: no LBP, no SET_REPORT(0x23). A negative result just
        // means no report arrived, not that the link failed.
        result = run_minimal_init() ? 0 : -5;
        __atomic_store_n(&ktm_touch_stage, 6, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_result, (uint32_t)result, __ATOMIC_RELEASE);
        return;
    }
    result = s3910_start(&gController);
    // Once the controller is up it streams reports; poll a bounded number of times and
    // keep the shape of what comes back (message codes, lengths, first payload bytes) so
    // one snapshot shows whether touch data actually arrives.
    if (result == 0) {
        // Command 0x14 is the vendor's "switch to application mode"; it is off by default
        // because the chip already reports mode 1.
        if (probe_sense()) {
            gSenseResult = s3910_send_command(&gController, 0x14);
            IOSleep(30);
        }
        // Command 0x2d is the vendor's "exit sleep" write (syna_tcm_sleep with enable=0
        // picks 0x2d, enable=1 picks 0x2c). The controller may sit in doze after reset
        // until it is woken, which would explain commands being accepted while no report
        // is ever produced.
        if (probe_wake()) {
            gWakeResult = s3910_send_command(&gController, 0x2d);
            IOSleep(40);
            gAttnAfterWake = tlmmReg(KTM_TOUCH_ATTN, 4) & KTM_TLMM_IO_IN;
        }
        // Command 0x10 is what the vendor's identify sends last: it returns the firmware
        // mode, boot status and application error status. If the controller refuses to scan
        // because it reports a fault, this shows it.
        if (probe_status()) {
            gStatusSend = s3910_send_command(&gController, 0x10);
            IOSleep(30);
            gStatusSeen = sweep_reads(16) ? 1u : 0u;
        }
        attn_pull_test();
        // Re-ask for APP_INFO and dump its payload so the field offsets come from the
        // controller rather than from the pagani-derived guesses.
        gAppInfoLen = command_dump(0x20, gAppInfo, 6);
        // One wide raw read: if the controller pushes a frame whose 4-byte header claims
        // length 0, the bytes after it still show up here.
        const unsigned rawBytes = probe_raw();
        if (rawBytes) {
            static uint8_t raw[64];
            memset(raw, 0, sizeof raw);
            const int rawResult = busRead(nullptr, raw, rawBytes);
            gRawResult = rawResult;
            gRawWords[0] = ((uint32_t)raw[0] << 24) | ((uint32_t)raw[1] << 16) |
                           ((uint32_t)raw[2] << 8) | raw[3];
            gRawWords[1] = ((uint32_t)raw[4] << 24) | ((uint32_t)raw[5] << 16) |
                           ((uint32_t)raw[6] << 8) | raw[7];
            gRawWords[2] = ((uint32_t)raw[8] << 24) | ((uint32_t)raw[9] << 16) |
                           ((uint32_t)raw[10] << 8) | raw[11];
            gRawWords[3] = ((uint32_t)raw[12] << 24) | ((uint32_t)raw[13] << 16) |
                           ((uint32_t)raw[14] << 8) | raw[15];
        }
        // Wide-block reads: the vendor always reads a full block and parses the header out
        // of it, so try that path across every LBP mode before falling back to header reads.
        if (probe_wide()) {
            for (unsigned mode = 0; mode < 3; ++mode) {
                const uint8_t lbp[3] = {0x11, (uint8_t)mode, 0};
                if (s3910_send_payload(&gController, 0x24, lbp, sizeof lbp)) {
                    continue;
                }
                IOSleep(20);
                for (unsigned attempt = 0; attempt < 80; ++attempt) {
                    struct s3910_frame frame = {};
                    if (wide_read(&frame)) {
                        gWideResult |= 1u << mode;
                        break;
                    }
                    IOSleep(4);
                }
            }
            for (unsigned attempt = 0; attempt < 200; ++attempt) {
                struct s3910_frame frame = {};
                if (wide_read(&frame)) {
                    gWideResult |= 0x100u;
                    break;
                }
                IOSleep(4);
            }
        }
        // Which LBP mode actually makes the controller send a payload-bearing frame?
        // Bit i of gLbpResult is set when mode i produced any message with data.
        if (probe_lbp_sweep()) {
            for (unsigned mode = 0; mode < 3; ++mode) {
                const uint8_t lbp[3] = {0x11, (uint8_t)mode, 0};
                if (s3910_send_payload(&gController, 0x24, lbp, sizeof lbp)) {
                    continue;
                }
                IOSleep(20);
                gLbpResult |= sweep_reads(64) ? (1u << mode) : 0;
            }
        }
        // Command 5 enables one report type and command 6 disables it (the vendor logs
        // "Report 0x%x enabled"). The handshake only enables 0x11, but this panel's touch
        // report id is 0x10, so enable each candidate and poll with both read sizes.
        {
            static const uint8_t types[] = {0x10, 0x11};
            for (unsigned i = 0; i < sizeof types; ++i) {
                if (s3910_send_payload(&gController, 5, &types[i], 1)) {
                    continue;
                }
                IOSleep(30);
                bool got = false;
                for (unsigned attempt = 0; attempt < 60 && !got; ++attempt) {
                    struct s3910_frame frame = {};
                    if (probe_wide()) {
                        got = wide_read(&frame);
                    } else {
                        got = sweep_reads(1);
                    }
                    if (!got) {
                        IOSleep(5);
                    }
                }
                if (!got && !probe_wide()) {
                    got = sweep_reads(60);
                }
                if (got) {
                    gTypeResult |= 1u << i;
                }
            }
        }
        // Dynamic config key 0x07 is the vendor's scan/edge-limit switch; try both values
        // and see which one (if any) produces a report.
        for (unsigned value = 0; value < 2; ++value) {
            const uint8_t dyn[3] = {0x07, (uint8_t)value, 0};
            if (s3910_send_payload(&gController, 0x24, dyn, sizeof dyn)) {
                continue;
            }
            IOSleep(40);
            if (sweep_reads(96)) {
                gDynResult |= 1u << value;
            }
        }
        if (probe_enable23()) {
            run_enable23();
        }
        if (probe_vendor_dyn()) {
            run_vendor_dyn();
        }
        if (probe_cmdsweep()) {
            run_command_sweep();
        }
        if (probe_idsweep()) {
            run_report_id_sweep();
        }
        gPolls = probe_reports();
        gCapturePoll = true;
        for (unsigned poll = 0; poll < gPolls; ++poll) {
            // Vendor order (syna_tcm_collect_reports): write command 5 for the report type,
            // wait for the controller, then write command 6 to release it. The command is
            // acknowledged with a 0x01 response first, so the report itself is the message
            // after that one; read several per request instead of only the acknowledgement.
            if (probe_request()) {
                if (s3910_request_report(&gController, 0x11)) {
                    ++gRequestErrors;
                }
                IOSleep(4);
            }
            for (unsigned read = 0; read < 3; ++read) {
                struct s3910_frame frame = {};
                const int rc = s3910_poll(&gController, &frame);
                gLastCode = gController.code;
                gLastLen = gController.length;
                note_code(gController.code);
                note_length(gController.length);
                // TouchComm v1: 0x00 is a touch report, 0x01 a command response,
                // 0x10 the identify/status report.
                if (gController.code == 0x00 && gController.length > 0) {
                    ++gReportCount;
                    if (gReportHead == 0) {
                        gReportHead = ((uint32_t)gController.payload[0] << 24) |
                                      ((uint32_t)gController.payload[1] << 16) |
                                      ((uint32_t)gController.payload[2] << 8) | gController.payload[3];
                    }
                    if (s3910_decode(gController.payload, gController.length, gController.max_x,
                                     gController.max_y, &frame) == 0) {
                        for (unsigned id = 0; id < S3910_CONTACTS; ++id) {
                            if (frame.contact[id].active) {
                                ++gContacts;
                                gTouchX = frame.contact[id].x;
                                gTouchY = frame.contact[id].y;
                            }
                        }
                    }
                    if (probe_request()) {
                        s3910_request_report(&gController, 0x12);
                    }
                    read = 3;
                    break;
                }
                if (rc != 0) {
                    break;
                }
                if (!probe_request()) {
                    break;
                }
                IOSleep(2);
            }
            if (!probe_request()) {
                IOSleep(20);
            }
        }
        gCapturePoll = false;
    }
    if (!gRawValid && gSpi.use_dma && gSpi.dma.rx_virt && gSpi.dma.size) {
        memcpy(gRaw, gSpi.dma.rx_virt, 8);
        __atomic_store_n(&gRawValid, 8, __ATOMIC_RELEASE);
    }
    gProbeBytes = gController.length < sizeof gProbe ? gController.length : sizeof gProbe;
    if (gProbeBytes) {
        memcpy(gProbe, gController.payload, gProbeBytes);
    }
    gMode = gController.mode;
    gMaxWrite = gController.max_write;
    if (result && gSpi.snap_valid) {
        __atomic_store_n(&ktm_touch_object, ((uint64_t)gSpi.snap_irq << 32) | gSpi.snap_status, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_vptr, ((uint64_t)gSpi.snap_txfs << 32) | gSpi.snap_rxfs, __ATOMIC_RELEASE);
        __atomic_store_n(&ktm_touch_expected,
                         ((uint64_t)(gSpi.snap_dma_tx & 0xffffu) << 48) |
                         ((uint64_t)(gSpi.snap_dma_rx & 0xffffu) << 32) |
                         ((uint64_t)(gSpi.snap_dma_txin & 0xffffu) << 16) | (gSpi.snap_dma_rxin & 0xffffu),
                         __ATOMIC_RELEASE);
    }
    uint32_t header = 0;
    if (gRawValid >= 4) {
        header = ((uint32_t)gRaw[0] << 24) | ((uint32_t)gRaw[1] << 16) | ((uint32_t)gRaw[2] << 8) | gRaw[3];
    } else if (gProbeBytes >= 4) {
        header = ((uint32_t)gProbe[0] << 24) | ((uint32_t)gProbe[1] << 16) | ((uint32_t)gProbe[2] << 8) | gProbe[3];
    }
    __atomic_store_n(&ktm_touch_version, ((gAttnState & 1u) << 8) | (gController.version & 0xffu), __ATOMIC_RELEASE);
    __atomic_store_n(&ktm_touch_header, header, __ATOMIC_RELEASE);
    __atomic_store_n(&ktm_touch_result, (uint32_t)result, __ATOMIC_RELEASE);
    __atomic_store_n(&ktm_touch_bytes, gProbeBytes, __ATOMIC_RELEASE);
    __atomic_store_n(&ktm_touch_stage, 6, __ATOMIC_RELEASE);
    IOLog("KTM touch: version=%u stage=%s result=%d header=%08x bytes=%u\n",
          gController.version, gController.stage ? gController.stage : "none", result, header, gProbeBytes);
}

// ktm-touch-delay (ms) controls when the probe runs: the default 3000 ms keeps the
// historical "3 s after publish" behaviour; 0 defers it to the checkpoint, which runs
// with the display already initialised so progress prints and a panic stay visible.
static unsigned
probe_delay_ms(void)
{
    unsigned delay = 3000;
    if (!PE_parse_boot_argn("ktm-touch-delay", &delay, sizeof(delay))) {
        return 3000;
    }
    return delay;
}

static void
ktm_touch_probe_thread(void *, wait_result_t)
{
    const unsigned delay = probe_delay_ms();
    if (delay) {
        IOSleep(delay);
    }
    ktm_touch_run_probe();
}

extern "C" void
ktm_touch_schedule(void)
{
    if (!__atomic_load_n(&ktm_touch_pending, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&ktm_touch_started, __ATOMIC_ACQUIRE)) {
        return;
    }
    __atomic_store_n(&ktm_touch_started, 1, __ATOMIC_RELEASE);
    thread_t thread = nullptr;
    if (kernel_thread_start(ktm_touch_probe_thread, nullptr, &thread) == KERN_SUCCESS) {
        thread_deallocate(thread);
    }
}

extern "C" int
ktm_publish_touch(void)
{
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("ktm-touch", &enabled, sizeof(enabled)) || !enabled) {
        return 0;
    }
    __atomic_store_n(&ktm_touch_pending, 1, __ATOMIC_RELEASE);
    if (!probe_delay_ms()) {
        return 0;   // the checkpoint runs the probe synchronously, with the console up
    }
    thread_t thread = nullptr;
    if (kernel_thread_start(ktm_touch_probe_thread, nullptr, &thread) != KERN_SUCCESS) {
        return ENOMEM;
    }
    thread_deallocate(thread);
    return 0;
}

extern "C" void
ktm_touch_report(char *buffer, size_t size)
{
    if (!buffer || !size) {
        return;
    }
    if (!probe_delay_ms() && __atomic_load_n(&ktm_touch_pending, __ATOMIC_ACQUIRE) &&
        !__atomic_load_n(&ktm_touch_started, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&ktm_touch_started, 1, __ATOMIC_RELEASE);
        printf("KTMTOUCH probe: running at checkpoint\n");
        ktm_touch_run_probe();
        printf("KTMTOUCH probe: checkpoint run done stage=%u\n", ktm_touch_stage);
    }
    unsigned compact = 0;
    PE_parse_boot_argn("ktm-touch-compact", &compact, sizeof(compact));
    if (compact) {
        int used = snprintf(buffer, size,
                 "stage=%u res=%d n=%u wt=%u/%d rep=%u/%u/%u c=%u l=%u xy=%u,%u"
                 " mx=%u my=%u codes=%x,%x,%x,%x wk=%d/%u wd=%x:%u/%u/%u"
                 " vn=%u/%u,%x/%u,%x/%u,%x/%u,%x/%d,%d,%d/%u scan=%u/%d/%d pf=%d configwrite=%d lbp2=%d,%d,%d,%d,%d lbp3=%d,%d,%d,%d hb=%u/%u/%u/%u,%u lsw=%d,%d,%d,%d hs=%u vm=%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x vi=%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x ",
                 ktm_touch_stage, ktm_touch_result, ktm_touch_bytes, gWideTransfers, gWideTransferError,
                 gPolls, gReportCount, gContacts, gLastCode, gLastLen, gTouchX, gTouchY,
                 gController.max_x, gController.max_y, gCodes[0], gCodes[1], gCodes[2], gCodes[3],
                 gWakeResult, gAttnAfterWake, gWideResult, gWideReads, gWideCode, gWideLen,
                 gVndDetectWrite, gVndDetectRead, gVndDetectWords[0], gVndIdLen, gVndIdWords[0],
                 gVndAppLen, gVndAppWords[0], gVndCfgLen, gVndCfgWords[0],
                 gVndAck[0], gVndAck[1], gVndAck[2], gVndReport,
                 gVndLbpReadback, gVndScanResults[0], gVndScanResults[1], gPagFmtWrite, gVndConfigWriteResult,
                 gLbpSteps[0], gLbpSteps[1], gLbpSteps[2], gLbpSteps[3], gLbpSteps[4],
                 gLbpSteps[5], gLbpSteps[6], gLbpSteps[7], gLbpSteps[8],
                 gHbpFrames, gHbpMaxLen, gHbpContacts, gHbpFirstX, gHbpFirstY,
                 gLbpSweep[0], gLbpSweep[1], gLbpSweep[2], gLbpSweep[3],
                 gHbpShift, gHbpVarMask[0], gHbpVarMask[1], gHbpVarMask[2], gHbpVarMask[3],
                 gHbpVarMask[4], gHbpVarMask[5], gHbpVarMask[6], gHbpVarMask[7],
                 gHbpVarInfo[0], gHbpVarInfo[1], gHbpVarInfo[2], gHbpVarInfo[3],
                 gHbpVarInfo[4], gHbpVarInfo[5], gHbpVarInfo[6], gHbpVarInfo[7]);
        if (used > 0 && (size_t)used < size) {
            int added = snprintf(buffer + used, size - (size_t)used, "cfg=%u:", gVndConfigBytes);
            if (added > 0) {
                used += added;
            }
            for (unsigned index = 0; index < 16 && index < gVndConfigBytes && used > 0 && (size_t)used < size; ++index) {
                added = snprintf(buffer + used, size - (size_t)used, "%02x", gVndConfig[index]);
                if (added < 0) {
                    break;
                }
                used += added;
            }
        }
        return;
    }
    // gcc = QUP1 vote register / SE4 halt / m_ahb halt, pin = TLMM control words for
    // gpio48..51, io = reset and attention pad input values.
    snprintf(buffer, size,
             "stage=%u obj=%llx vptr=%llx exp=%llx ver=%u hdr=%08x res=%d n=%u wt=%u/%d"
             " gcc=%08x/%08x/%08x pin=%04x,%04x,%04x,%04x io=%04x/%04x base=%llx"
             " rep=%u/%u/%u c=%u l=%u rh=%08x xy=%u,%u ph=%08x a5=%u ff=%u"
             " mx=%u my=%u mode=%u mw=%u cfg=%u codes=%x,%x,%x,%x rq=%u nm=%u ml=%u sn=%d"
             " raw=%d:%08x,%08x,%08x,%08x lbp=%x:%08x,c=%u,l=%u,b=%04x dyn=%x wk=%d/%u st=%d/%u wd=%x:%u/%u/%u at=%u,%u,%u/%u/%u gw=%08x fr=%d:%08x,%08x,%08x,%08x/%08x,%08x ty=%x ai=%u/%x:%08x,%08x,%08x,%08x,%08x,%08x mn=%x/%u,%u,%u,%u/%u cs=%u ids=%u,%x,%x,%x,%x v5=%u cmd=%u,%x,%x,%x,%x vd=%x/%u,%u,%u,%u/%u e23=%u,%u,%u,%u/%u br=%x/%u/%u vn=%u/%u,%x/%u,%x/%u,%x/%u,%x/%d,%d,%d/%u av=%d/%x:%02x,%02x,%02x,%02x,%02x,%02x aw=%d/%d/%02x/%02x sp=%x/%x gp=%x/%x/%x/%x gpa=%x/%x/%x/%x sw=%x/%x/%x/%x",
             ktm_touch_stage, (unsigned long long)ktm_touch_object, (unsigned long long)ktm_touch_vptr,
             (unsigned long long)ktm_touch_expected, ktm_touch_version, ktm_touch_header, ktm_touch_result,
             ktm_touch_bytes, gWideTransfers, gWideTransferError,
             gGccVote, gGccS4, gGccAhb, gPinCtl[0], gPinCtl[1], gPinCtl[2], gPinCtl[3],
             gResetIo, gAttnIo, (unsigned long long)gPinBase, gPolls, gReportCount, gContacts, gLastCode,
             gLastLen, gReportHead, gTouchX, gTouchY, gPollHead, gPollA5, gPollIdle,
             gController.max_x, gController.max_y, gMode, gMaxWrite, gController.config_size,
             gCodes[0], gCodes[1], gCodes[2], gCodes[3], gRequestErrors, gLongMessages, gMaxLen, gSenseResult,
             gRawResult, gRawWords[0], gRawWords[1], gRawWords[2], gRawWords[3],
             gLbpResult, gLbpFrame[0], gLbpFrame[1], gLbpFrame[2], gLbpFrame[3], gDynResult, gWakeResult,
             gAttnAfterWake, gStatusSend, gStatusSeen,
             gWideResult, gWideReads, gWideCode, gWideLen,
             gAttnPull[0], gAttnPull[1], gAttnPull[2], gAttnChanges, gAttnFinal, gWideFirst,
             gFirstResult, gFirstWords[0], gFirstWords[1], gFirstWords[2], gFirstWords[3],
             gFirstTail[0], gFirstTail[1], gTypeResult,
             gAppInfoLen, gDumpCode, gAppInfo[0], gAppInfo[1], gAppInfo[2], gAppInfo[3], gAppInfo[4],
             gAppInfo[5], gMinSteps, gMinAck[0], gMinAck[1], gMinAck[2], gMinAck[3], gMinReport,
             gMinConfigSize, gIdHits, gIdHit[0], gIdHit[1], gIdHit[2], gIdHit[3], gVccDisabled,
             gCmdHits, gCmdHit[0], gCmdHit[1], gCmdHit[2], gCmdHit[3],
             gVdynSteps, gVdynAck[0], gVdynAck[1], gVdynAck[2], gVdynAck[3], gVdynReport,
             gEn23Ack[0], gEn23Ack[1], gEn23Ack[2], gEn23Ack[3], gEn23Report,
             gBareResult, gBareStage, gBareAck[0],
             gVndDetectWrite, gVndDetectRead, gVndDetectWords[0], gVndIdLen, gVndIdWords[0],
             gVndAppLen, gVndAppWords[0], gVndCfgLen, gVndCfgWords[0], gVndAck[0], gVndAck[1],
             gVndAck[2], gVndReport, gSpmiFindResult, gSpmiApid, gSpmiRegs[0], gSpmiRegs[1],
             gSpmiRegs[2], gSpmiRegs[3], gSpmiRegs[4], gSpmiRegs[5],
             gSpmiNoopResult, gSpmiRealResult, gSpmiAfterNoop, gSpmiAfterReal,
             gSpmiVersion, gSpmiWriteOffset,
             gGpioBlock[0], gGpioBlock[1], gGpioBlock[2], gGpioBlock[3],
             gGpioBlockApid[0], gGpioBlockApid[1], gGpioBlockApid[2], gGpioBlockApid[3],
             gSpmiWindowTest, gSpmiWindowObs, gSpmiWindowChn, gSpmiWindowApidRead);
}
