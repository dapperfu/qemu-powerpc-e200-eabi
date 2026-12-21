/*
 * MPC5744P Serial Interprocessor Interface (SIPI_0)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * D14. Reference: MPC5744PRM Rev. 6 chapter 47.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_NET_MPC5744P_SIPI_H
#define HW_NET_MPC5744P_SIPI_H

#include "hw/core/sysbus.h"
#include "chardev/char-fe.h"
#include "hw/net/e200_busproto.h"
#include "hw/net/mpc5744p_lfast.h"
#include "qom/object.h"

#define TYPE_MPC5744P_SIPI "mpc5744p-sipi"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PSIPIState, MPC5744P_SIPI)

#define MPC5744P_SIPI_MMIO_SIZE     0x4000
#define MPC5744P_SIPI_NUM_CH        4
#define MPC5744P_SIPI_CH2_WORDS     8       /* CDR2_0..CDR2_7 */

/* The chardev used when the "chardev" property is not set */
#define MPC5744P_SIPI_DEFAULT_CHARDEV "sipi0"

/* Interrupt outputs, in sysbus IRQ order (MPC5744PRM Table 7-16) */
enum {
    MPC5744P_SIPI_IRQ_CH0,          /* "read interrupt channel 1" */
    MPC5744P_SIPI_IRQ_CH1,
    MPC5744P_SIPI_IRQ_CH2,
    MPC5744P_SIPI_IRQ_CH3,
    MPC5744P_SIPI_IRQ_ERR1,         /* timeout, transaction ID, ACK */
    MPC5744P_SIPI_IRQ_ERR2,         /* CRC error, maximum count */
    MPC5744P_SIPI_IRQ_TRIGGER,
    MPC5744P_SIPI_NUM_IRQS,
};

/* Named GPIO outputs: the DMA request of each channel */
#define MPC5744P_SIPI_DMA_REQ       "dma-req"

typedef struct MPC5744PSIPIChannel {
    uint32_t ccr;
    uint32_t csr;
    uint32_t cir;
    uint32_t ctor;
    uint32_t ccrc;
    uint32_t car;
    uint32_t cdr[MPC5744P_SIPI_CH2_WORDS];  /* channels 0, 1, 3: cdr[0] */
    uint8_t cmd;            /* command of the request in flight */
    bool awaiting;          /* a reply is due, even after a timeout */
    QEMUTimer *timer;       /* response timeout, CTORn */
    struct MPC5744PSIPIState *sipi;
    int index;
} MPC5744PSIPIChannel;

struct MPC5744PSIPIState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq[MPC5744P_SIPI_NUM_IRQS];
    qemu_irq dma_req[MPC5744P_SIPI_NUM_CH];
    CharFrontend chr;
    E200BusProtoRx rx;

    /* Properties */
    MPC5744PLFastState *lfast;
    uint32_t clock_hz;      /* the peripheral clock of the timeout counter */
    uint32_t chip_id;       /* answer to an ID request */

    MPC5744PSIPIChannel ch[MPC5744P_SIPI_NUM_CH];
    uint32_t mcr;
    uint32_t sr;
    uint32_t maxcr;
    uint32_t arr;
    uint32_t acr;
    uint32_t err;
    bool chnsb_locked;      /* MCR[CHNSB] is writable once after reset */
    uint8_t next_tid;
};

#endif
