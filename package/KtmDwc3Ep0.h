// SPDX-License-Identifier: BSD-2-Clause-Patent
// Bounded USB2 EP0 polling for the ktm diagnostic snapshot.
#pragma once
#include "KtmUsbSetup.h"

class KtmDwc3Ep0 {
    enum Register : unsigned {
        Usb2Phy = 0x200, EventLow = 0x400, EventHigh = 0x404, EventSize = 0x408,
        EventCount = 0x40c, DeviceConfig = 0x700, DeviceControl = 0x704,
        DeviceEvents = 0x708, DeviceStatus = 0x70c, EndpointEnable = 0x720,
    };
    enum class Phase : unsigned { Setup, Data, WaitStatus, Status };
    enum : unsigned {
        RingBytes = 4096, TrbOffset = 4096, SetupOffset = 4160, StatusOffset = 4224,
        DataOffset = 8192, ArenaBytes = 12288,
        Run = 1U << 31, Halted = 1U << 22, CommandActive = 1U << 10,
    };
    struct Trb { uint32_t low, high, size, control; };

    IOMemoryMap &mapping;
    const KtmUsbLogSnapshot &snapshot;
    uint8_t *arena;
    uint64_t physical;
    unsigned ring_position = 0;
    Phase phase = Phase::Setup;
    unsigned status_endpoint = 0;
    bool data_zlp = false;
    bool configured = false, receipt = false, receipt_done = false;
    bool linked = false;
    int next_configuration = -1;
#if defined(KTM_USB_REBOOT)
    bool reboot_pending = false;
    uint64_t receipt_deadline = 0;
#endif

    uint32_t read(unsigned offset) const { return read_register(mapping, offset); }

    void write(unsigned offset, uint32_t value)
    {
        auto *address = reinterpret_cast<volatile uint32_t *>(mapping.getVirtualAddress() + offset);
        __asm__ volatile("dsb sy" ::: "memory");
        *address = value;
        __asm__ volatile("dsb sy" ::: "memory");
    }

    // The descriptor, setup, status and payload each own full cache lines.
    void cache(unsigned offset, unsigned size, bool invalidate)
    {
        __asm__ volatile("dsb sy" ::: "memory");
        for (unsigned i = 0; i < size; i += 64) {
            const auto address = reinterpret_cast<uintptr_t>(arena + offset + i);
            if (invalidate) {
                __asm__ volatile("dc ivac, %0" :: "r"(address) : "memory");
            } else {
                __asm__ volatile("dc civac, %0" :: "r"(address) : "memory");
            }
        }
        __asm__ volatile("dsb sy" ::: "memory");
    }

    bool wait(unsigned offset, uint32_t mask, uint32_t value, unsigned ms)
    {
        uint64_t deadline;
        clock_interval_to_deadline(ms, kMillisecondScale, &deadline);
        do {
            if ((read(offset) & mask) == value) {
                return true;
            }
            __asm__ volatile("yield");
        } while (mach_absolute_time() < deadline);
        return false;
    }

    bool command(unsigned endpoint, unsigned opcode, uint32_t p0 = 0, uint32_t p1 = 0)
    {
        const unsigned base = 0x800 + 0x10 * endpoint;
        if (!wait(base + 12, CommandActive, 0, 20)) {
            failure = "endpoint already active";
            return false;
        }
        write(base, 0);      // PAR2
        write(base + 4, p1);
        write(base + 8, p0);
        write(base + 12, opcode | CommandActive);
        const bool complete = wait(base + 12, CommandActive, 0, 20);
        last_command = read(base + 12);
        if (!complete || (last_command & 0xf000)) {
            failure = "endpoint command";
            return false;
        }
        return true;
    }

    bool start_transfer(unsigned endpoint, unsigned type, unsigned offset, unsigned bytes, bool zlp = false)
    {
        auto *trb = reinterpret_cast<Trb *>(arena + TrbOffset);
        const auto bus = physical + offset;
        constexpr uint32_t own = 1, last = 2, chain = 4, short_packet = 1U << 10, complete = 1U << 11;
        const uint32_t common = (type << 4) | own | short_packet;
        trb[0] = {uint32_t(bus), uint32_t(bus >> 32), bytes, common | (zlp ? chain : (last | complete))};
        if (zlp) {
            trb[1] = {uint32_t(bus), uint32_t(bus >> 32), 0, common | last | complete};
        }
        cache(TrbOffset, 64, false);
        const auto descriptor = physical + TrbOffset;
        return command(endpoint, 6, uint32_t(descriptor >> 32), uint32_t(descriptor));
    }

    bool arm_setup()
    {
        phase = Phase::Setup;
        return start_transfer(0, 2, SetupOffset, 8);
    }

    bool setup_complete()
    {
        cache(SetupOffset, 64, true);
        const auto setup = KtmUsbSetup::decode(arena + SetupOffset);
        request_word = (uint32_t(setup.type) << 24) | (uint32_t(setup.request) << 16) | setup.value;
        ++setup_count;
#if defined(KTM_USB_REBOOT)
        reboot_pending = configured && receipt_done && setup.type == 0xc0 && setup.request == 0x54 &&
            setup.length == 8 && ((uint32_t(setup.index) << 16) | setup.value) == snapshot.reboot_token();
        if (reboot_pending) {
            uint8_t *response = arena + DataOffset;
            memcpy(response, "BOOT", 4);
            KtmUsbLogSnapshot::put_le(response + 4, snapshot.reboot_token(), 4);
            receipt = false;
            next_configuration = -1;
            status_endpoint = 0;
            phase = Phase::Data;
            data_zlp = false;
            cache(DataOffset, 8, false);
            return start_transfer(1, 5, DataOffset, 8);
        }
#endif
        const auto reply = ktm_usb_reply(setup, configured, snapshot, arena + DataOffset, ArenaBytes - DataOffset);
        receipt = reply.receipt;
        next_configuration = reply.configuration;
        switch (reply.kind) {
        case KtmUsbReply::Kind::Stall:
            ++stalls;
            return command(0, 4) && arm_setup();
        case KtmUsbReply::Kind::DataIn:
            status_endpoint = 0;
            phase = Phase::Data;
            cache(DataOffset, reply.bytes, false);
            data_zlp = reply.bytes < setup.length && !(reply.bytes & 63);
            return start_transfer(1, 5, DataOffset, reply.bytes, data_zlp);
        case KtmUsbReply::Kind::StatusIn:
            status_endpoint = 1;
            phase = Phase::WaitStatus;
            if (reply.address >= 0) {
                write(DeviceConfig, (read(DeviceConfig) & ~(0x7fU << 3)) | (uint32_t(reply.address) << 3));
            }
            return true;
        }
        return false;
    }

    bool event(uint32_t word)
    {
        if (word & 1) {
            if (word & 0xfe) {
                failure = "non-device event";
                return false;
            }
            const unsigned type = (word >> 8) & 0xf;
            if (type == 2) {
                linked = true;
                ++connects;
                speed = read(DeviceStatus) & 7;
                if (speed > 1) {
                    failure = "not USB2";
                    return false;
                }
            } else if (type == 1) {
                ++resets;
                if (phase != Phase::Setup) {
                    failure = "bus reset during control transfer";
                    return false;
                }
                configured = false;
                write(DeviceConfig, read(DeviceConfig) & ~(0x7fU << 3));
            } else if ((type == 0 && linked) || type == 9 || type == 11) {
                failure = "device disconnected or event fault";
                return false;
            }
            return true;
        }

        const unsigned endpoint = (word >> 1) & 31;
        const unsigned type = (word >> 6) & 15;
        const unsigned status = (word >> 12) & 15;
        if (type == 3 && (status & 3) == 2 && phase == Phase::WaitStatus && endpoint == status_endpoint) {
            phase = Phase::Status;
            return start_transfer(endpoint, endpoint ? 3 : 4, StatusOffset, 0);
        }
        if (type != 1) {
            return true;
        }
        cache(TrbOffset, 64, true);
        const auto *trb = reinterpret_cast<const volatile Trb *>(arena + TrbOffset);
        last_trb = trb->size;
        if ((trb->control & 1) || (last_trb >> 28) || (status & 1)) {
            failure = "incomplete or failed TRB";
            return false;
        }
        if (phase == Phase::Setup && endpoint == 0 && !(last_trb & 0xffffff)) {
            return setup_complete();
        }
        if (phase == Phase::Data && endpoint == 1) {
            if ((last_trb & 0xffffff) || (data_zlp && ((trb[1].control & 1) || trb[1].size))) {
                failure = "short control reply";
                return false;
            }
            phase = Phase::WaitStatus;
            return true;
        }
        if (phase == Phase::Status && endpoint == status_endpoint) {
            if (next_configuration >= 0) {
                configured = next_configuration == 1;
            }
#if defined(KTM_USB_REBOOT)
            if (reboot_pending) {
                reboot_received = true;
                return true;
            }
            if (receipt && !receipt_done) {
                clock_interval_to_deadline(10000, kMillisecondScale, &receipt_deadline);
                receipt_done = true;
            }
            return arm_setup();
#else
            receipt_done = receipt;
            return receipt_done || arm_setup();
#endif
        }
        failure = "unexpected EP0 completion";
        return false;
    }

public:
    const char *failure = "timeout waiting for Windows";
    uint32_t last_event = 0, last_command = 0, last_trb = 0, request_word = 0, speed = 0xff;
    uint32_t status_started = 0, status_before_stop = 0;
    unsigned resets = 0, connects = 0, setup_count = 0, stalls = 0;
    bool stopped = false;
#if defined(KTM_USB_REBOOT)
    bool reboot_received = false;
#endif

    KtmDwc3Ep0(IOMemoryMap &regs, const KtmUsbLogSnapshot &log, void *bytes, uint64_t bus)
        : mapping(regs), snapshot(log), arena(static_cast<uint8_t *>(bytes)), physical(bus) {}

    bool run()
    {
        bzero(arena, ArenaBytes);
        cache(0, ArenaBytes, false);
        const uint32_t phy = read(Usb2Phy);
        write(Usb2Phy, phy & ~((1U << 8) | (1U << 6)));
        write(EventLow, uint32_t(physical));
        write(EventHigh, uint32_t(physical >> 32));
        write(EventSize, (1U << 31) | RingBytes); // Mask interrupt, keep the event DMA ring active.
        write(DeviceConfig, read(DeviceConfig) & ~((1U << 22) | 0x3ffU));
        write(DeviceEvents, 7 | (1U << 9) | (1U << 11));
        bool ready = command(0, 9);
        for (unsigned endpoint = 0; ready && endpoint < 2; ++endpoint) {
            const uint32_t events = (endpoint << 25) | (1U << 10) | (1U << 8);
            ready = command(endpoint, 1, 64U << 3, events) && command(endpoint, 2, 1);
        }
        if (ready) {
            write(EndpointEnable, 3);
            ready = arm_setup();
        }
        if (ready) {
            write(DeviceControl, read(DeviceControl) | Run);
            ready = wait(DeviceStatus, Halted, 0, 100);
            if (!ready) {
                failure = "controller did not start";
            }
        }
        status_started = read(DeviceStatus);
        uint64_t deadline;
        clock_interval_to_deadline(45000, kMillisecondScale, &deadline);
#if defined(KTM_USB_REBOOT)
        while (ready && !reboot_received &&
               mach_absolute_time() < (receipt_done ? receipt_deadline : deadline)) {
#else
        while (ready && !receipt_done && mach_absolute_time() < deadline) {
#endif
            const uint32_t count = read(EventCount) & 0xfffc;
            if (count > RingBytes) {
                failure = "event ring overflow";
                break;
            }
            if (!count) {
                __asm__ volatile("yield");
                continue;
            }
            cache(ring_position & ~63U, 64, true);
            const auto *entry = reinterpret_cast<const volatile uint32_t *>(arena + ring_position);
            last_event = *entry;
            ring_position = (ring_position + 4) % RingBytes;
            write(EventCount, 4);
            ready = event(last_event);
        }
        status_before_stop = read(DeviceStatus);
        write(DeviceControl, read(DeviceControl) & ~Run);
        stopped = wait(DeviceStatus, Halted, Halted, 100);
        if (stopped) {
            write(DeviceEvents, 0);
            write(EndpointEnable, 0);
            write(EventSize, 1U << 31);
            write(EventLow, 0);
            write(EventHigh, 0);
            write(Usb2Phy, phy);
        } else {
            failure = "controller halt timeout";
        }
        return receipt_done && stopped;
    }
};
