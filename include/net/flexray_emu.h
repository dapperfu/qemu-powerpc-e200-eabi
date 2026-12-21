/*
 * FlexRay bus emulation
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Modelled on the can-bus object
 * (include/net/can_emu.h).
 *
 * A flexray-bus carries frames on channels A and B. A frame is addressed
 * by its communication cycle (0-63) and its slot, which is the frame ID
 * (1-2047). The bus does not keep a schedule of its own: the
 * communication controllers attached to it do, in QEMU_CLOCK_VIRTUAL.
 *
 * Frames reach the other clients in two ways:
 *
 *  - flexray_bus_send(): the frame is on the wire now. A controller sends
 *    at the end of its own slot; every other client's receive() is called
 *    at once.
 *
 *  - flexray_bus_schedule(): the frame is to be on the wire when the
 *    schedule reaches its cycle and slot. Host peers use this, so that
 *    they can act ahead of the guest and never have to answer within a
 *    guest instruction. A controller collects those frames with
 *    flexray_bus_take() when its schedule reaches the slot.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef NET_FLEXRAY_EMU_H
#define NET_FLEXRAY_EMU_H

#include "qemu/queue.h"
#include "qom/object.h"

#define FLEXRAY_CH_A            0
#define FLEXRAY_CH_B            1
#define FLEXRAY_NUM_CHANNELS    2

#define FLEXRAY_MAX_CYCLE       63
#define FLEXRAY_ANY_CYCLE       0xff    /* scheduled: the slot's next turn */
#define FLEXRAY_MAX_FRAME_ID    2047
#define FLEXRAY_MAX_PAYLOAD_WORDS 127   /* payload length in 16-bit words */

/* FlexRayFrame.flags */
#define FLEXRAY_F_PPI           0x01    /* payload preamble indicator */
#define FLEXRAY_F_NULL          0x02    /* null frame (NFI = 0 on the wire) */
#define FLEXRAY_F_SYNC          0x04    /* sync frame indicator */
#define FLEXRAY_F_STARTUP       0x08    /* startup frame indicator */
#define FLEXRAY_F_ERR_SYNTAX    0x40    /* injected: syntax error */
#define FLEXRAY_F_ERR_CRC       0x80    /* injected: header/frame CRC error */
#define FLEXRAY_F_ERR_MASK      (FLEXRAY_F_ERR_SYNTAX | FLEXRAY_F_ERR_CRC)

typedef struct FlexRayFrame {
    uint8_t channel;            /* FLEXRAY_CH_A or FLEXRAY_CH_B */
    uint8_t cycle;              /* 0-63, or FLEXRAY_ANY_CYCLE */
    uint16_t frame_id;          /* 1-2047, the slot */
    uint8_t flags;              /* FLEXRAY_F_* */
    uint8_t length;             /* payload length in 16-bit words */
    uint16_t header_crc;        /* 11 bits */
    uint8_t data[2 * FLEXRAY_MAX_PAYLOAD_WORDS];
} FlexRayFrame;

typedef struct FlexRayBusClientState FlexRayBusClientState;

#define TYPE_FLEXRAY_BUS "flexray-bus"
OBJECT_DECLARE_SIMPLE_TYPE(FlexRayBusState, FLEXRAY_BUS)

typedef struct FlexRayBusClientInfo {
    /* A frame another client has put on the wire now */
    void (*receive)(FlexRayBusClientState *client, const FlexRayFrame *frame);
} FlexRayBusClientInfo;

struct FlexRayBusClientState {
    const FlexRayBusClientInfo *info;
    FlexRayBusState *bus;
    QTAILQ_ENTRY(FlexRayBusClientState) next;
};

int flexray_bus_insert_client(FlexRayBusState *bus,
                              FlexRayBusClientState *client);
int flexray_bus_remove_client(FlexRayBusClientState *client);

/* Put @frame on the wire now; returns the number of clients reached */
int flexray_bus_send(FlexRayBusClientState *client, const FlexRayFrame *frame);

/* Queue @frame until a schedule reaches its cycle and slot */
void flexray_bus_schedule(FlexRayBusClientState *client,
                          const FlexRayFrame *frame);

/*
 * Take the scheduled frame of another client for @channel in @cycle with
 * the lowest frame ID in [@id_lo, @id_hi]. Returns false if there is none.
 */
bool flexray_bus_take(FlexRayBusClientState *client, uint8_t channel,
                      uint8_t cycle, uint16_t id_lo, uint16_t id_hi,
                      FlexRayFrame *frame);

#endif
