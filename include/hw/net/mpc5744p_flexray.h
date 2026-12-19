/*
 * MPC5744P FlexRay communication controller (FLEXRAY_0)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_NET_MPC5744P_FLEXRAY_H
#define HW_NET_MPC5744P_FLEXRAY_H

#include "hw/core/sysbus.h"
#include "net/flexray_emu.h"
#include "qom/object.h"

#define TYPE_MPC5744P_FLEXRAY "mpc5744p-flexray"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PFlexRayState, MPC5744P_FLEXRAY)

#define MPC5744P_FLEXRAY_MMIO_SIZE  0x4000
#define MPC5744P_FLEXRAY_NUM_MB     64
#define MPC5744P_FLEXRAY_NUM_MBDOR  68

/* Sysbus IRQs, in this order: INTC vectors 453-462 (Table 7-28) */
enum {
    MPC5744P_FLEXRAY_IRQ_NCERR,     /* LRNEIF | DRNEIF */
    MPC5744P_FLEXRAY_IRQ_CERR,      /* LRCEIF | DRCEIF */
    MPC5744P_FLEXRAY_IRQ_FNEA,      /* receive FIFO A not empty */
    MPC5744P_FLEXRAY_IRQ_FNEB,      /* receive FIFO B not empty */
    MPC5744P_FLEXRAY_IRQ_WUP,
    MPC5744P_FLEXRAY_IRQ_PRI,
    MPC5744P_FLEXRAY_IRQ_CHI,
    MPC5744P_FLEXRAY_IRQ_TB,
    MPC5744P_FLEXRAY_IRQ_RB,
    MPC5744P_FLEXRAY_IRQ_MI,
    MPC5744P_FLEXRAY_NUM_IRQS
};

struct MPC5744PFlexRayState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq[MPC5744P_FLEXRAY_NUM_IRQS];
    QEMUTimer *timer;

    FlexRayBusState *bus;
    FlexRayBusClientState client;
    bool coldstart_alone;

    /* Registers 0x000-0x0FF; the FIFO-selected ones live in fifo[] */
    uint16_t regs[0x80];
    uint16_t mbccsr[MPC5744P_FLEXRAY_NUM_MB];
    uint16_t mbccfr[MPC5744P_FLEXRAY_NUM_MB];
    uint16_t mbfidr[MPC5744P_FLEXRAY_NUM_MB];
    uint16_t mbidxr[MPC5744P_FLEXRAY_NUM_MB];
    uint16_t mbdor[MPC5744P_FLEXRAY_NUM_MBDOR];
    uint16_t leetr[6];

    /* Receive FIFOs A and B, selected by RFWMSR[SEL] */
    struct {
        uint16_t wm, sir, dsr, midafvr, midafmr, fidrfvr, fidrfmr;
        uint16_t rfcfr, rfctr, sdor;
        uint8_t fill, rd, wr;
    } fifo[2];

    /* Protocol operation control */
    uint8_t poc_state;
    uint8_t startup_state;
    uint8_t slot_mode;
    bool coldstart_allowed;
    bool halt_pending;
    bool startup_rx;            /* a startup frame from a peer, this cycle */
    bool leading;               /* sent startup frames before any peer's */
    uint8_t coldstart_cycles;

    /* The communication cycle, in QEMU_CLOCK_VIRTUAL */
    int64_t cycle_start_ns;
    uint8_t cycle;
    uint16_t next_slot;         /* static slot, or dynamic / end below */
    bool tx_in_slot[FLEXRAY_NUM_CHANNELS];
};

#endif
