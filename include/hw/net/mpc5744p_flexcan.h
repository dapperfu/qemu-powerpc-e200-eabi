/*
 * MPC5744P FlexCAN
 *
 * e200 fork only; not for upstream (docs/devel/code-provenance.rst).
 * Plan: plans/qemu-mpc5744p.md, Q8. Reference: MPC5744PRM Rev. 6
 * chapter 37.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_NET_MPC5744P_FLEXCAN_H
#define HW_NET_MPC5744P_FLEXCAN_H

#include "hw/core/sysbus.h"
#include "net/can_emu.h"
#include "hw/net/can_bit.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define TYPE_MPC5744P_FLEXCAN "mpc5744p-flexcan"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PFlexCANState, MPC5744P_FLEXCAN)

#define MPC5744P_FLEXCAN_MMIO_SIZE  0x4000
#define MPC5744P_FLEXCAN_NUM_MB     64
/* Registers, buffers, masks and the memory error registers up to 0xAFC */
#define MPC5744P_FLEXCAN_NUM_REGS   (0xb00 / 4)
#define MPC5744P_FLEXCAN_FIFO_DEPTH 6

/*
 * Interrupt outputs, in the order of the INTC vectors of one module
 * (MPC5744PRM Table 7-22): error, bus off and warnings, then the message
 * buffer groups 0-3, 4-7, 8-11, 12-15, 16-31, 32-39, 40-47, 48-55, 56-63.
 */
#define MPC5744P_FLEXCAN_NUM_IRQS   11

/*
 * Pin lines, for the SIUL2 (see mpc57xx_siul2.h): "tx" gives the level of
 * CAN Tx and "rx" takes the level of CAN Rx; "tx-routed" and "rx-routed"
 * say whether CAN Tx reaches a pad and CAN Rx comes from one.
 * Unconnected, both count as routed and CAN Rx is recessive.
 * "rx-bus" is the NRZ level of the linked can-bus, for the board RX net.
 */
#define MPC5744P_FLEXCAN_TX         "tx"
#define MPC5744P_FLEXCAN_RX         "rx"
#define MPC5744P_FLEXCAN_TX_ROUTED  "tx-routed"
#define MPC5744P_FLEXCAN_RX_ROUTED  "rx-routed"
#define MPC5744P_FLEXCAN_RX_BUS     "rx-bus"

struct MPC5744PFlexCANState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq[MPC5744P_FLEXCAN_NUM_IRQS];
    CanBusState *canbus;
    CanBusClientState bus_client;
    qemu_irq tx;
    qemu_irq rx_bus;
    bool tx_routed;
    bool rx_routed;

    /* Without a can-bus: the bits of the frames on CAN Tx and CAN Rx */
    uint32_t xosc_hz;
    uint32_t pll_hz;
    QEMUTimer *bit_timer;
    CanBitNode node;
    int64_t bit_start;
    uint8_t bit_phase;
    bool rx_level;
    bool tx_level;
    int tx_mb;

    /*
     * With a can-bus, frames stay whole on that bus. The same classic
     * frames are also played as NRZ bits: TX on "tx", every bus frame
     * on "rx-bus".
     */
    QEMUTimer *mirror_timer;
    qemu_can_frame mirror_q[16];
    bool mirror_tx[16];
    uint8_t mirror_head;
    uint8_t mirror_count;
    uint8_t mirror_bits[CAN_BIT_MAX_STUFFED + 16];
    uint16_t mirror_len;
    uint16_t mirror_pos;
    bool mirror_driving_tx;

    /*
     * Receive buffer lock (MPC5744PRM 45.4.6.3): the locked buffer or -1,
     * the buffers serviced since their last frame (SRV of Table 45-6) and
     * a frame waiting in the SMB for the locked buffer
     */
    int32_t locked_mb;
    uint64_t serviced;
    bool smb_pending;
    qemu_can_frame smb;

    /* Rx FIFO (MPC5744PRM 45.3.29, 45.4.7): frames, IDHIT and time stamps */
    qemu_can_frame fifo[MPC5744P_FLEXCAN_FIFO_DEPTH];
    uint16_t fifo_idhit[MPC5744P_FLEXCAN_FIFO_DEPTH];
    uint16_t fifo_stamp[MPC5744P_FLEXCAN_FIFO_DEPTH];
    uint8_t fifo_head;
    uint8_t fifo_count;

    /* Transmit buffers whose abort waits for the frame on the bus (45.4.6.1) */
    uint64_t abort_pending;

    /* Bus off (45.3.8): runs of 11 recessive bits counted toward recovery */
    QEMUTimer *boff_timer;
    uint32_t boff_runs;
    int64_t recessive_since;

    /* Free running timer: bit times since this value (CTRL1[TSYN] resets) */
    int64_t timer_base;

    /* CAN Rx history for triple sampling (CTRL1[SMP]) */
    int64_t rx_edge_time[2];
    bool rx_edge_level[2];

    /* fc_tx_pending is running: a frame it sends may come back at once */
    bool sending;
    /* Sends remote answers after the frame that asked for them is done */
    QEMUBH *answer_bh;

    /* Last transmitted CRC (CAN_CRCR) */
    uint16_t tx_crc;
    uint8_t tx_crc_mb;

    /* Registers as 32-bit words, indexed by offset / 4 */
    uint32_t regs[MPC5744P_FLEXCAN_NUM_REGS];
};

#endif
