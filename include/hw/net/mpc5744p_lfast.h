/*
 * MPC5744P LVDS Fast Asynchronous Serial Transmission (LFAST_0)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * D14. Reference: MPC5744PRM Rev. 6 chapter 48, chip configuration 7.10.2.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_NET_MPC5744P_LFAST_H
#define HW_NET_MPC5744P_LFAST_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_MPC5744P_LFAST "mpc5744p-lfast"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PLFastState, MPC5744P_LFAST)

#define MPC5744P_LFAST_MMIO_SIZE    0x4000

/* Interrupt outputs, in sysbus IRQ order (MPC5744PRM 48.7.8) */
enum {
    MPC5744P_LFAST_IRQ_TX,
    MPC5744P_LFAST_IRQ_TX_EXC,
    MPC5744P_LFAST_IRQ_RX,
    MPC5744P_LFAST_IRQ_RX_EXC,
    MPC5744P_LFAST_IRQ_ICLC,
    MPC5744P_LFAST_NUM_IRQS,
};

#define MPC5744P_LFAST_NUM_UNS      9

struct MPC5744PLFastState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq[MPC5744P_LFAST_NUM_IRQS];

    bool peer;          /* a remote node is attached (SIPI's chardev) */
    bool peer_tx_en;    /* master: the slave's Tx was enabled by ICLC 31h */
    bool msen_locked;   /* MCR[MSEN] is writable once after reset */
    bool ping_pending;  /* slave: an ICLC ping request awaits its answer */

    uint32_t mcr;
    uint32_t scr;
    uint32_t cocr;
    uint32_t tmcr;
    uint32_t alcr;
    uint32_t rcdcr;
    uint32_t slcr;
    uint32_t icr;
    uint32_t picr;
    uint32_t rfcr;
    uint32_t tier;
    uint32_t rier;
    uint32_t riier;
    uint32_t pllcr;
    uint32_t lcr;
    uint32_t unstcr;
    uint32_t unstdr[MPC5744P_LFAST_NUM_UNS];
    uint32_t pisr;
    uint32_t tisr;
    uint32_t risr;
    uint32_t riisr;
    uint32_t plllsr;
};

/*
 * The data link is up: the module, its receiver, transmitter, data frames
 * and Tx arbiter are enabled and the peer answers (for a master, once its
 * ICLC 31h enabled the slave's transmitter).
 */
bool mpc5744p_lfast_link_up(MPC5744PLFastState *s);

/* Attach or detach the remote node */
void mpc5744p_lfast_set_peer(MPC5744PLFastState *s, bool connected);

/*
 * A data frame from the SIPI: returns false, with TISR[TXIEF] set when the
 * transmitter is disabled, if the link cannot carry it.
 */
bool mpc5744p_lfast_data_tx(MPC5744PLFastState *s);

/* A data frame for the SIPI: returns false if the link drops it */
bool mpc5744p_lfast_data_rx(MPC5744PLFastState *s);

#endif
