/*
 * Bit-level classic CAN node
 *
 * e200 fork only (github.com/dapperfu/qemu-powerpc-e200-eabi, branch
 * e200-vle-mpc5744p). Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU.
 *
 * The frame format is that of classic CAN (CAN 2.0A and 2.0B):
 *
 *   SOF | identifier, RTR (SRR, IDE, extension, RTR) | IDE or r1, r0, DLC |
 *   data | CRC-15 | CRC delimiter | ACK slot | ACK delimiter | 7 EOF |
 *   3 intermission
 *
 * SOF to the end of the CRC is sent with a stuff bit of the opposite level
 * after five equal bits, the last CRC bit included. The CRC covers SOF to
 * the end of the data, without the stuff bits.
 *
 * A transmitter that sends a recessive bit of the arbitration field and
 * samples a dominant one has lost arbitration and receives the rest of
 * the frame. A node that finds an error sends an active error flag (six
 * dominant bits) with the next bit, a CRC error after the ACK delimiter,
 * and is back on the bus after eleven recessive bits: the eight of the
 * error delimiter and the three of the intermission.
 *
 * Not here: the error counters, the error-passive and bus-off states
 * (the node is always error-active), overload frames (an overload flag
 * takes the node off the bus until it is free again), CAN FD.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/net/can_bit.h"

#define RECESSIVE   true
#define DOMINANT    false

#define HEADER_STD      19      /* SOF to DLC, standard format */
#define HEADER_EXT      39
#define CRC_BITS        15
#define CRC_POLY        0x4599
#define BUS_FREE_BITS   11
#define ERROR_FLAG_BITS 6
#define EOF_BITS        7
#define INTERMISSION    3
/* The last bit of the arbitration field: RTR */
#define ARB_LAST_STD    12
#define ARB_LAST_EXT    32

enum {
    PHASE_INTEGRATING,      /* count: recessive bits seen */
    PHASE_IDLE,
    PHASE_DATA,             /* SOF to CRC, stuffed */
    PHASE_FINAL_STUFF,      /* the stuff bit after the last CRC bit */
    PHASE_CRC_DELIM,
    PHASE_ACK_SLOT,
    PHASE_ACK_DELIM,
    PHASE_EOF,              /* count: EOF bits seen */
    PHASE_INTERMISSION,     /* count: intermission bits seen */
    PHASE_ERROR_FLAG,       /* count: dominant bits still to send */
};

uint16_t can_bit_crc15(const uint8_t *bits, size_t len)
{
    uint16_t crc = 0;
    size_t i;

    for (i = 0; i < len; i++) {
        bool feedback = !!bits[i] ^ !!(crc & 0x4000);

        crc = (crc << 1) & 0x7fff;
        if (feedback) {
            crc ^= CRC_POLY;
        }
    }
    return crc;
}

static size_t put_bits(uint8_t *bits, size_t at, uint32_t val, unsigned count)
{
    while (count--) {
        bits[at++] = (val >> count) & 1;
    }
    return at;
}

static uint32_t get_bits(const uint8_t *bits, size_t at, unsigned count)
{
    uint32_t val = 0;

    while (count--) {
        val = (val << 1) | bits[at++];
    }
    return val;
}

size_t can_bit_encode(const qemu_can_frame *frame, uint8_t *bits)
{
    bool rtr = frame->can_id & QEMU_CAN_RTR_FLAG;
    unsigned dlc = MIN(frame->can_dlc, 8);
    size_t n = 0;
    unsigned i;

    bits[n++] = DOMINANT;                               /* SOF */
    if (frame->can_id & QEMU_CAN_EFF_FLAG) {
        uint32_t id = frame->can_id & QEMU_CAN_EFF_MASK;

        n = put_bits(bits, n, id >> 18, 11);
        bits[n++] = RECESSIVE;                          /* SRR */
        bits[n++] = RECESSIVE;                          /* IDE */
        n = put_bits(bits, n, id & 0x3ffff, 18);
        bits[n++] = rtr;
        bits[n++] = DOMINANT;                           /* r1 */
        bits[n++] = DOMINANT;                           /* r0 */
    } else {
        n = put_bits(bits, n, frame->can_id & QEMU_CAN_SFF_MASK, 11);
        bits[n++] = rtr;
        bits[n++] = DOMINANT;                           /* IDE */
        bits[n++] = DOMINANT;                           /* r0 */
    }
    n = put_bits(bits, n, dlc, 4);
    for (i = 0; !rtr && i < dlc; i++) {
        n = put_bits(bits, n, frame->data[i], 8);
    }
    return put_bits(bits, n, can_bit_crc15(bits, n), CRC_BITS);
}

size_t can_bit_stuff(const uint8_t *bits, size_t len, uint8_t *out)
{
    bool last = RECESSIVE;
    unsigned run = 0;
    size_t n = 0;
    size_t i;

    for (i = 0; i < len; i++) {
        if (run && bits[i] == last) {
            run++;
        } else {
            last = bits[i];
            run = 1;
        }
        out[n++] = bits[i];
        if (run == 5) {
            last = !last;
            run = 1;
            out[n++] = last;
        }
    }
    return n;
}

void can_bit_reset(CanBitNode *n)
{
    n->phase = PHASE_INTEGRATING;
    n->count = 0;
    n->transmitting = false;
    n->crc_ok = false;
    n->error = CAN_BIT_ERR_NONE;
    n->rx_len = 0;
    n->tx_len = 0;
    n->tx_pos = 0;
}

bool can_bit_idle(const CanBitNode *n)
{
    return n->phase == PHASE_IDLE;
}

bool can_bit_in_frame(const CanBitNode *n)
{
    return n->phase != PHASE_IDLE && n->phase != PHASE_INTEGRATING;
}

bool can_bit_transmitting(const CanBitNode *n)
{
    return n->transmitting;
}

static void begin_frame(CanBitNode *n)
{
    n->phase = PHASE_DATA;
    n->run = 0;
    n->rx_len = 0;
    n->crc_ok = false;
    n->transmitting = false;
}

void can_bit_begin_rx(CanBitNode *n)
{
    assert(n->phase == PHASE_IDLE);
    begin_frame(n);
}

void can_bit_begin_tx(CanBitNode *n, const qemu_can_frame *frame)
{
    uint8_t plain[CAN_BIT_MAX_PLAIN];

    assert(n->phase == PHASE_IDLE);
    begin_frame(n);
    n->tx_len = can_bit_stuff(plain, can_bit_encode(frame, plain), n->tx);
    n->tx_pos = 0;
    n->tx_extended = frame->can_id & QEMU_CAN_EFF_FLAG;
    n->transmitting = true;
}

bool can_bit_level(const CanBitNode *n)
{
    switch (n->phase) {
    case PHASE_DATA:
    case PHASE_FINAL_STUFF:
        if (n->transmitting && n->tx_pos < n->tx_len) {
            return n->tx[n->tx_pos];
        }
        return RECESSIVE;
    case PHASE_ACK_SLOT:
        return !(n->ack && !n->transmitting && n->crc_ok);
    case PHASE_ERROR_FLAG:
        return DOMINANT;
    default:
        return RECESSIVE;
    }
}

static CanBitEvent fail(CanBitNode *n, CanBitError error)
{
    n->error = error;
    n->transmitting = false;
    n->count = n->error_flag ? ERROR_FLAG_BITS : 0;
    n->phase = n->error_flag ? PHASE_ERROR_FLAG : PHASE_INTEGRATING;
    return CAN_BIT_EV_ERROR;
}

/* Decode the bits of rx[] once the last CRC bit is there */
static bool frame_complete(CanBitNode *n)
{
    size_t header, crc_at;
    bool ext, rtr;
    unsigned dlc, len, i;

    if (n->rx_len <= 13) {
        return false;
    }
    ext = n->rx[13];
    header = ext ? HEADER_EXT : HEADER_STD;
    if (n->rx_len < header) {
        return false;
    }
    rtr = n->rx[ext ? ARB_LAST_EXT : ARB_LAST_STD];
    dlc = get_bits(n->rx, header - 4, 4);
    len = rtr ? 0 : MIN(dlc, 8);
    crc_at = header + 8 * len;
    if (n->rx_len < crc_at + CRC_BITS) {
        return false;
    }

    memset(&n->frame, 0, sizeof(n->frame));
    if (ext) {
        n->frame.can_id = get_bits(n->rx, 1, 11) << 18 |
                          get_bits(n->rx, 14, 18) | QEMU_CAN_EFF_FLAG;
    } else {
        n->frame.can_id = get_bits(n->rx, 1, 11);
    }
    if (rtr) {
        n->frame.can_id |= QEMU_CAN_RTR_FLAG;
    }
    n->frame.can_dlc = MIN(dlc, 8);
    for (i = 0; i < len; i++) {
        n->frame.data[i] = get_bits(n->rx, header + 8 * i, 8);
    }
    n->crc_ok = can_bit_crc15(n->rx, crc_at) ==
                get_bits(n->rx, crc_at, CRC_BITS);
    return true;
}

/* One level of the stuffed part of a frame, SOF included */
static CanBitEvent sample_data(CanBitNode *n, bool bus)
{
    CanBitEvent ev = CAN_BIT_EV_NONE;
    bool stuff;

    if (n->transmitting) {
        bool sent = can_bit_level(n);
        unsigned arb_last = n->tx_extended ? ARB_LAST_EXT : ARB_LAST_STD;

        n->tx_pos++;
        if (sent != bus) {
            if (sent == RECESSIVE && n->phase == PHASE_DATA &&
                n->rx_len <= arb_last) {
                n->transmitting = false;
                ev = CAN_BIT_EV_ARB_LOST;
            } else {
                return fail(n, sent == DOMINANT ? CAN_BIT_ERR_BIT0 :
                                                  CAN_BIT_ERR_BIT1);
            }
        }
    }

    if (n->run == 5) {
        if (bus == n->last) {
            return fail(n, CAN_BIT_ERR_STUFF);
        }
        stuff = true;
        n->last = bus;
        n->run = 1;
    } else {
        stuff = false;
        if (n->run && bus == n->last) {
            n->run++;
        } else {
            n->last = bus;
            n->run = 1;
        }
    }

    if (n->phase == PHASE_FINAL_STUFF) {
        /* run was 5, so this was the stuff bit or a stuff error */
        n->phase = PHASE_CRC_DELIM;
        return ev;
    }
    if (stuff) {
        return ev;
    }
    if (n->rx_len == 0 && bus == RECESSIVE) {
        /* No SOF after all: an edge shorter than a bit */
        n->transmitting = false;
        n->phase = PHASE_IDLE;
        return CAN_BIT_EV_IDLE;
    }
    assert(n->rx_len < CAN_BIT_MAX_PLAIN);
    n->rx[n->rx_len++] = bus;
    if (frame_complete(n)) {
        n->phase = n->run == 5 ? PHASE_FINAL_STUFF : PHASE_CRC_DELIM;
    }
    return ev;
}

CanBitEvent can_bit_sample(CanBitNode *n, bool bus)
{
    switch (n->phase) {
    case PHASE_INTEGRATING:
        if (bus == DOMINANT) {
            n->count = 0;
        } else if (++n->count >= BUS_FREE_BITS) {
            n->phase = PHASE_IDLE;
            return CAN_BIT_EV_IDLE;
        }
        break;
    case PHASE_IDLE:
        break;
    case PHASE_DATA:
    case PHASE_FINAL_STUFF:
        return sample_data(n, bus);
    case PHASE_CRC_DELIM:
        if (bus == DOMINANT) {
            return fail(n, CAN_BIT_ERR_FORM);
        }
        n->phase = PHASE_ACK_SLOT;
        break;
    case PHASE_ACK_SLOT:
        if (n->transmitting && bus == RECESSIVE) {
            return fail(n, CAN_BIT_ERR_ACK);
        }
        n->phase = PHASE_ACK_DELIM;
        break;
    case PHASE_ACK_DELIM:
        if (bus == DOMINANT) {
            return fail(n, CAN_BIT_ERR_FORM);
        }
        if (!n->transmitting && !n->crc_ok) {
            return fail(n, CAN_BIT_ERR_CRC);
        }
        n->phase = PHASE_EOF;
        n->count = 0;
        break;
    case PHASE_EOF:
        /*
         * A dominant last bit of EOF is an overload condition for a
         * receiver, which keeps the frame, and an error for a transmitter.
         */
        if (bus == DOMINANT && (n->count + 1 < EOF_BITS || n->transmitting)) {
            return fail(n, CAN_BIT_ERR_FORM);
        }
        if (++n->count == EOF_BITS) {
            bool sent = n->transmitting;

            n->transmitting = false;
            n->phase = PHASE_INTERMISSION;
            n->count = 0;
            return sent ? CAN_BIT_EV_TX : CAN_BIT_EV_RX;
        }
        break;
    case PHASE_INTERMISSION:
        if (bus == DOMINANT) {
            if (n->count + 1 == INTERMISSION) {
                /* SOF in the third bit of the intermission */
                begin_frame(n);
                return sample_data(n, bus);
            }
            /* An overload flag */
            n->phase = PHASE_INTEGRATING;
            n->count = 0;
        } else if (++n->count == INTERMISSION) {
            n->phase = PHASE_IDLE;
            return CAN_BIT_EV_IDLE;
        }
        break;
    case PHASE_ERROR_FLAG:
        if (--n->count == 0) {
            n->phase = PHASE_INTEGRATING;
        }
        break;
    default:
        g_assert_not_reached();
    }
    return CAN_BIT_EV_NONE;
}
