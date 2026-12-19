/*
 * Framed bus protocol for the e200 boards' chardev and socket peers
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * D14. The Python side is tests/e200/busproto.py.
 *
 * One frame, all fields big-endian:
 *
 *   u16  length       bytes that follow this field, CRC included
 *   u8   bus type     E200_BUSPROTO_*
 *   u8   channel      bus-specific (FlexRay A/B, SENT channel, SIPI channel)
 *   u64  timestamp    virtual time of the sender, in ns
 *   ...  payload      bus-specific
 *   u16  CRC          CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) over
 *                     bus type, channel, timestamp and payload
 *
 * Frames with a bad CRC or an unknown bus type are dropped by the receiver,
 * which logs them as guest errors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_NET_E200_BUSPROTO_H
#define HW_NET_E200_BUSPROTO_H

#include "qemu/bswap.h"

#define E200_BUSPROTO_LIN       1
#define E200_BUSPROTO_SPI       2
#define E200_BUSPROTO_FLEXRAY   3
#define E200_BUSPROTO_SENT      4
#define E200_BUSPROTO_ZIPWIRE   5

#define E200_BUSPROTO_HDR       12      /* length, type, channel, time */
#define E200_BUSPROTO_MAX_PAYLOAD 1024
#define E200_BUSPROTO_MAX_FRAME (E200_BUSPROTO_HDR + \
                                 E200_BUSPROTO_MAX_PAYLOAD + 2)

typedef struct E200BusProtoFrame {
    uint8_t type;
    uint8_t channel;
    uint64_t time_ns;
    uint16_t len;
    uint8_t payload[E200_BUSPROTO_MAX_PAYLOAD];
} E200BusProtoFrame;

/* Receive-side reassembly of frames from a byte stream */
typedef struct E200BusProtoRx {
    uint8_t buf[E200_BUSPROTO_MAX_FRAME];
    unsigned int fill;
} E200BusProtoRx;

static inline uint16_t e200_busproto_crc16(const uint8_t *p, size_t len)
{
    uint16_t crc = 0xffff;
    int i;

    while (len--) {
        crc ^= (uint16_t)*p++ << 8;
        for (i = 0; i < 8; i++) {
            crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1;
        }
    }
    return crc;
}

/*
 * Encode @f into @out (at least E200_BUSPROTO_MAX_FRAME bytes); returns
 * the number of bytes to send.
 */
static inline size_t e200_busproto_encode(const E200BusProtoFrame *f,
                                          uint8_t *out)
{
    size_t n = 2 + 1 + 1 + 8 + f->len;

    stw_be_p(out, n);                   /* covers the CRC as well */
    out[2] = f->type;
    out[3] = f->channel;
    stq_be_p(out + 4, f->time_ns);
    memcpy(out + E200_BUSPROTO_HDR, f->payload, f->len);
    stw_be_p(out + n, e200_busproto_crc16(out + 2, n - 2));
    return n + 2;
}

/*
 * Feed one byte. Returns 1 when a complete good frame is in @f, -1 when a
 * frame was dropped (bad length or CRC), 0 otherwise.
 */
static inline int e200_busproto_rx_byte(E200BusProtoRx *rx, uint8_t b,
                                        E200BusProtoFrame *f)
{
    unsigned int want;

    rx->buf[rx->fill++] = b;
    if (rx->fill < 2) {
        return 0;
    }
    want = lduw_be_p(rx->buf);
    if (want < 12 || want > E200_BUSPROTO_MAX_FRAME - 2) {
        rx->fill = 0;
        return -1;
    }
    if (rx->fill < want + 2) {
        return 0;
    }
    rx->fill = 0;
    if (e200_busproto_crc16(rx->buf + 2, want - 2) !=
        lduw_be_p(rx->buf + want)) {
        return -1;
    }
    f->type = rx->buf[2];
    f->channel = rx->buf[3];
    f->time_ns = ldq_be_p(rx->buf + 4);
    f->len = want - 12;
    memcpy(f->payload, rx->buf + E200_BUSPROTO_HDR, f->len);
    return 1;
}

#endif
