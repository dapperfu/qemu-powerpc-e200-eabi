/*
 * Bit-level classic CAN node
 *
 * e200 fork only; not an upstream QEMU file
 * (docs/devel/code-provenance.rst).
 *
 * A CAN controller seen from its two pins. Once per bit time the owner
 * asks for the level of CAN Tx with can_bit_level() and gives the level it
 * sampled on CAN Rx to can_bit_sample(). The node codes and decodes the
 * classic CAN frame format: bit stuffing, CRC-15, acknowledgement,
 * arbitration and the active error flag. The bit clock (bit time, sample
 * point, synchronisation) and the error counters are the owner's.
 *
 * A level is 1 when recessive and 0 when dominant.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_NET_CAN_BIT_H
#define HW_NET_CAN_BIT_H

#include "net/can_emu.h"

/* SOF to the last CRC bit of an extended frame with 8 data bytes */
#define CAN_BIT_MAX_PLAIN       (39 + 64 + 15)
/* The same with a stuff bit after every fourth bit but the first */
#define CAN_BIT_MAX_STUFFED     (CAN_BIT_MAX_PLAIN + CAN_BIT_MAX_PLAIN / 4 + 1)

typedef enum CanBitError {
    CAN_BIT_ERR_NONE,
    CAN_BIT_ERR_BIT0,       /* sent dominant, sampled recessive */
    CAN_BIT_ERR_BIT1,       /* sent recessive, sampled dominant */
    CAN_BIT_ERR_STUFF,
    CAN_BIT_ERR_CRC,
    CAN_BIT_ERR_FORM,
    CAN_BIT_ERR_ACK,
} CanBitError;

typedef enum CanBitEvent {
    CAN_BIT_EV_NONE,
    /* A frame from another node is complete: can_bit_frame() */
    CAN_BIT_EV_RX,
    /* The frame given to can_bit_begin_tx() is complete */
    CAN_BIT_EV_TX,
    /* Lost arbitration; the node goes on as a receiver of the winner */
    CAN_BIT_EV_ARB_LOST,
    /* can_bit_error() says which; a frame being sent is abandoned */
    CAN_BIT_EV_ERROR,
    /* The bus has become free: can_bit_idle() is true */
    CAN_BIT_EV_IDLE,
} CanBitEvent;

typedef struct CanBitNode {
    /* Drive the ACK slot for a frame received intact */
    bool ack;
    /* Send six dominant bits after an error */
    bool error_flag;

    uint8_t phase;
    uint8_t count;
    bool transmitting;
    bool crc_ok;
    uint8_t error;

    /* Destuffing */
    bool last;
    uint8_t run;

    /* Bits received since SOF, without the stuff bits */
    uint8_t rx[CAN_BIT_MAX_PLAIN];
    uint16_t rx_len;
    qemu_can_frame frame;

    /* SOF to CRC of the frame being sent, with the stuff bits */
    uint8_t tx[CAN_BIT_MAX_STUFFED];
    uint16_t tx_len;
    uint16_t tx_pos;
    bool tx_extended;
} CanBitNode;

/* CRC-15-CAN over @len bits, one in each byte */
uint16_t can_bit_crc15(const uint8_t *bits, size_t len);

/*
 * SOF to the last CRC bit of @frame, one bit in each byte of @bits, which
 * holds CAN_BIT_MAX_PLAIN. Returns the number of bits.
 */
size_t can_bit_encode(const qemu_can_frame *frame, uint8_t *bits);

/* Add the stuff bits; @out holds CAN_BIT_MAX_STUFFED. Returns its length */
size_t can_bit_stuff(const uint8_t *bits, size_t len, uint8_t *out);

/* Off the bus until eleven recessive bits have gone by */
void can_bit_reset(CanBitNode *n);

/* The bus is free: a frame may start with the next bit */
bool can_bit_idle(const CanBitNode *n);

/* Taking part in a frame: from SOF to the end of the intermission */
bool can_bit_in_frame(const CanBitNode *n);

bool can_bit_transmitting(const CanBitNode *n);

/*
 * While idle: the next bit is the SOF of another node, whose falling edge
 * the owner has seen and aligned its bit clock to.
 */
void can_bit_begin_rx(CanBitNode *n);

/* While idle: the next bit is the SOF of @frame, sent by this node */
void can_bit_begin_tx(CanBitNode *n, const qemu_can_frame *frame);

/* The level of CAN Tx for the bit about to start */
bool can_bit_level(const CanBitNode *n);

/* The level sampled on CAN Rx in the bit that can_bit_level() was for */
CanBitEvent can_bit_sample(CanBitNode *n, bool bus);

/* After CAN_BIT_EV_ERROR */
static inline CanBitError can_bit_error(const CanBitNode *n)
{
    return n->error;
}

/* After CAN_BIT_EV_RX */
static inline const qemu_can_frame *can_bit_frame(const CanBitNode *n)
{
    return &n->frame;
}

#endif
