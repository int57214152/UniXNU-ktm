// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include "KtmUsbLogSnapshot.h"
#include "KtmUsbDescriptors.generated.h"

struct KtmUsbSetup {
    uint8_t type, request;
    uint16_t value, index, length;

    static KtmUsbSetup decode(const uint8_t *data)
    {
        return {data[0], data[1], uint16_t(data[2] | (data[3] << 8)),
                uint16_t(data[4] | (data[5] << 8)), uint16_t(data[6] | (data[7] << 8))};
    }
};

struct KtmUsbReply {
    enum class Kind { Stall, DataIn, StatusIn };
    Kind kind = Kind::Stall;
    unsigned bytes = 0;
    int address = -1;
    int configuration = -1;
    bool receipt = false;
};

static KtmUsbReply
ktm_usb_reply(const KtmUsbSetup &setup, bool configured, const KtmUsbLogSnapshot &snapshot,
              uint8_t *destination, unsigned capacity)
{
    using Kind = KtmUsbReply::Kind;
    using namespace KtmUsbDescriptors;
    const auto in = [&](const uint8_t *data, unsigned bytes) -> KtmUsbReply {
        const unsigned count = bytes < setup.length ? bytes : setup.length;
        if (!count || count > capacity) {
            return {};
        }
        memcpy(destination, data, count);
        return {Kind::DataIn, count};
    };

    if ((setup.type == 0xc0 || setup.type == 0xc1) && setup.request == 0x20 && !setup.value) {
        if (setup.index == 4) {
            return in(ms_compat, sizeof(ms_compat));
        }
        if (setup.index == 5) {
            return in(ms_properties, sizeof(ms_properties));
        }
    }
    if (configured && setup.type == 0xc0) {
        const unsigned count = snapshot.control_in(setup.type, setup.request, setup.value, setup.index,
                                                   setup.length, destination, capacity);
        if (count) {
            return {Kind::DataIn, count, -1, -1, setup.request == 0x53};
        }
    }
    if (setup.type == 0x80 && setup.request == 6) {
        switch (setup.value) {
        case 0x0100: return in(device, sizeof(device));
        case 0x0200: return in(config, sizeof(config));
        case 0x0300: return in(language, sizeof(language));
        case 0x0301: return in(manufacturer, sizeof(manufacturer));
        case 0x0302: return in(product, sizeof(product));
        case 0x03ee: return in(ms_string, sizeof(ms_string));
        case 0x0600: return in(qualifier, sizeof(qualifier));
        case 0x0700: return in(other_speed, sizeof(other_speed));
        }
    }
    const uint8_t zero[2] = {};
    if ((setup.type == 0x80 || (configured && setup.type == 0x81)) && setup.request == 0 &&
        !setup.value && !setup.index && setup.length == 2) {
        return in(zero, sizeof(zero));
    }
    if (setup.type == 0x80 && setup.request == 8 && !setup.value && !setup.index && setup.length == 1) {
        const uint8_t active = configured ? 1 : 0;
        return in(&active, sizeof(active));
    }
    if (configured && setup.type == 0x81 && setup.request == 10 &&
        !setup.value && !setup.index && setup.length == 1) {
        return in(zero, 1);
    }
    if (!setup.length && !setup.index) {
        if (setup.type == 0 && setup.request == 5 && setup.value <= 127) {
            return {Kind::StatusIn, 0, setup.value};
        }
        if (setup.type == 0 && setup.request == 9 && setup.value <= 1) {
            return {Kind::StatusIn, 0, -1, setup.value};
        }
        if (configured && setup.type == 1 && setup.request == 11 && !setup.value) {
            return {Kind::StatusIn};
        }
    }
    return {};
}
