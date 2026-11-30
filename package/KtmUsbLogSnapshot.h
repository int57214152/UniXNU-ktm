// SPDX-License-Identifier: BSD-2-Clause-Patent
// Wire format for one immutable KTM XNU log snapshot.
#pragma once

struct KtmUsbLogSnapshot {
    static constexpr unsigned max_bytes = 2048;
    uint8_t header[32] = {};
    uint8_t data[max_bytes] = {};
    unsigned size = 0;
    uint32_t crc = 0;
    uint64_t session_id = 0;

    uint32_t reboot_token() const
    {
        return uint32_t(session_id) ^ uint32_t(session_id >> 32) ^ crc;
    }

    static void put_le(uint8_t *dest, uint64_t value, unsigned length)
    {
        for (unsigned i = 0; i < length; ++i) {
            dest[i] = static_cast<uint8_t>(value >> (8 * i));
        }
    }

    bool freeze(const void *text, unsigned bytes, uint64_t session)
    {
        if (size || !text || !bytes || bytes > max_bytes) {
            return false;
        }
        memcpy(data, text, bytes);
        crc = crc32(0, data, bytes);
        memcpy(header, "UXLG0001", 8);
        put_le(header + 8, session, 8);
        put_le(header + 16, bytes, 4);
        put_le(header + 20, crc, 4);
        session_id = session;
        size = bytes;
        return true;
    }

    // EP0 dispatch must supply the exact setup packet and a bounded output buffer.
    unsigned control_in(uint8_t type, uint8_t request, uint16_t value, uint16_t index,
                        unsigned length, uint8_t *out, unsigned capacity) const
    {
        if (!size || type != 0xc0 || !out || length > capacity) {
            return 0;
        }
        const uint32_t argument = (uint32_t(index) << 16) | value;
        switch (request) {
        case 0x50:
            if (argument || length != sizeof(header)) {
                return 0;
            }
            memcpy(out, header, length);
            return length;
        case 0x51:
            if (!length || length > 4096 || argument >= size || length > size - argument) {
                return 0;
            }
            memcpy(out, data + argument, length);
            return length;
        case 0x53:
            if (argument != crc || length != 8) {
                return 0;
            }
            memcpy(out, "DONE", 4);
            put_le(out + 4, crc, 4);
            return length;
        default:
            return 0;
        }
    }
};
