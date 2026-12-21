/*
 * MPC5744P DMA channel multiplexer (DMAMUX)
 *
 * e200 fork only; not for upstream (docs/devel/code-provenance.rst).
 * Reference: MPC5744PRM Rev. 6 chapter 23 and 7.4.8.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_DMA_MPC5744P_DMAMUX_H
#define HW_DMA_MPC5744P_DMAMUX_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_MPC5744P_DMAMUX "mpc5744p-dmamux"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PDMAMUXState, MPC5744P_DMAMUX)

#define MPC5744P_DMAMUX_MMIO_SIZE   0x4000
#define MPC5744P_DMAMUX_NUM_CH      16
#define MPC5744P_DMAMUX_NUM_TRIG    4
/* CHCFG[SOURCE] is six bits wide */
#define MPC5744P_DMAMUX_NUM_SLOTS   64
#define MPC5744P_DMAMUX_NUM_ALWAYS  6

/*
 * GPIO:
 *   in  "slot"[64]      peripheral DMA requests by source slot (level)
 *   in  "trigger"[4]    periodic triggers of channels 0-3 (PIT)
 *   in  "ack"[16]       the eDMA's acknowledge of each channel
 *   out "request"[16]   to the eDMA channels
 *   out "slot-ack"[64]  the acknowledge, back to the selected source
 */
#define MPC5744P_DMAMUX_SLOT        "slot"
#define MPC5744P_DMAMUX_TRIGGER     "trigger"
#define MPC5744P_DMAMUX_ACK         "ack"
#define MPC5744P_DMAMUX_REQUEST     "request"
#define MPC5744P_DMAMUX_SLOT_ACK    "slot-ack"

struct MPC5744PDMAMUXState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq request[MPC5744P_DMAMUX_NUM_CH];
    qemu_irq slot_ack[MPC5744P_DMAMUX_NUM_SLOTS];

    /* Property: the first of the six always-on slots (Tables 7-18/7-19) */
    uint8_t always_first;

    uint8_t chcfg[MPC5744P_DMAMUX_NUM_CH];
    uint64_t slot_level;
    /* A trigger has come and its request is not yet acknowledged */
    bool trig_armed[MPC5744P_DMAMUX_NUM_TRIG];
};

#endif
