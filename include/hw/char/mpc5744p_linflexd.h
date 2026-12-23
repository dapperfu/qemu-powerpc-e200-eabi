/*
 * MPC5744P LINFlexD (LIN controller with UART mode)
 *
 * e200 fork only; not for upstream (docs/devel/code-provenance.rst).
 * Plan: plans/qemu-mpc5744p.md, Q2. Reference: MPC5744PRM Rev. 6
 * chapter 52, chip configuration 7.10.6.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_CHAR_MPC5744P_LINFLEXD_H
#define HW_CHAR_MPC5744P_LINFLEXD_H

#include "hw/core/sysbus.h"
#include "hw/core/clock.h"
#include "chardev/char-fe.h"
#include "qom/object.h"

#define TYPE_MPC5744P_LINFLEXD "mpc5744p-linflexd"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PLinFlexDState, MPC5744P_LINFLEXD)

/* Size of a LINFlexD slot in the memory map (MPC5744PRM Table 5-1) */
#define MPC5744P_LINFLEXD_MMIO_SIZE  0x4000

/* Interrupt outputs, in sysbus IRQ order (MPC5744PRM Table 52-19) */
enum {
    MPC5744P_LINFLEXD_IRQ_RX,
    MPC5744P_LINFLEXD_IRQ_TX,
    MPC5744P_LINFLEXD_IRQ_ERR,
    MPC5744P_LINFLEXD_NUM_IRQS,
};

#define MPC5744P_LINFLEXD_NUM_FILTERS 16

/*
 * Pin lines, for the SIUL2 (see mpc57xx_siul2.h): "txd" gives the level
 * of TXD; "txd-routed" and "rxd-routed" say whether TXD reaches a pad and
 * RXD comes from one. Unconnected, both count as routed.
 */
#define MPC5744P_LINFLEXD_TXD           "txd"
#define MPC5744P_LINFLEXD_TXD_ROUTED    "txd-routed"
#define MPC5744P_LINFLEXD_RXD_ROUTED    "rxd-routed"

/*
 * The DMA requests (52.3.5), for the DMAMUX: levels, high while the UART
 * Tx FIFO has room or the Rx FIFO has data, and in LIN mode while the
 * Tx or Rx DMA state machine of Figures 52-22 to 52-28 waits for the DMA.
 */
#define MPC5744P_LINFLEXD_DMA_TX        "dma-tx"
#define MPC5744P_LINFLEXD_DMA_RX        "dma-rx"

struct MPC5744PLinFlexDState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    CharFrontend chr;
    qemu_irq irq[MPC5744P_LINFLEXD_NUM_IRQS];
    qemu_irq txd;
    qemu_irq dma_tx;
    qemu_irq dma_rx;
    bool tx_routed;
    bool rx_routed;
    const char *name;   /* QOM child name, for traces and logs */
    QEMUTimer *rx_timer;        /* paces LIN reception */
    QEMUTimer *tx_timer;        /* the end of a LIN transmission */
    QEMUTimer *timeout_timer;   /* LIN header and response timeout */
    QEMUTimer *uart_tx_timer;   /* the end of a UART character */
    QEMUTimer *cto_timer;       /* UARTCTO reaching UARTPTO */

    /* Properties */
    uint32_t clock_hz;
    Clock *clk;
    bool echo;

    uint32_t lincr1;
    uint32_t linier;
    uint32_t linsr;     /* flags only; LINS and RDI are computed */
    uint32_t linesr;
    uint32_t uartcr;
    uint32_t uartsr;    /* flags only; RDI is computed */
    uint32_t lintcsr;
    uint32_t linocr;
    uint32_t lintocr;
    uint32_t linfbrr;
    uint32_t linibrr;
    uint32_t lincfr;
    uint32_t lincr2;
    uint32_t bidr;
    uint8_t bdr[8];     /* DATA0..DATA7 */
    uint32_t ifer;
    uint32_t ifmi;
    uint32_t ifmr;
    uint32_t ifcr[MPC5744P_LINFLEXD_NUM_FILTERS];
    uint32_t gcr;
    uint32_t uartpto;
    uint32_t dmatxe;
    uint32_t dmarxe;

    /* UART buffer-mode receiver: bytes of the frame being received */
    uint8_t rx_frame[4];
    uint32_t rx_count;

    /* LIN: the receiver state (a LINSR[LINS] value) and the data so far */
    uint32_t lin_state;
    uint8_t lin_data[8];
    bool lin_tx;        /* sending the response; lin_state is LINS_DATA */
    int64_t rx_next;    /* when the next byte may be taken */

    /* UART transmitter: bytes still to go, from the buffer or Tx FIFO */
    uint8_t tx_queue[4];
    uint32_t tx_count;
    bool tx_busy;       /* a character is on the line */
    bool tx_frame;      /* buffer mode: DTF when the queue has gone */
    /* UART receiver: the bytes of a character, and the Rx FIFO */
    uint8_t rx_char[2];
    uint32_t rx_char_n;
    uint8_t rx_fifo[4];
    uint32_t rx_fifo_count;
    /* UART timeout counter (UARTCTO) */
    bool cto_running;
    int64_t cto_base;   /* when it last started from zero */
    uint32_t rx_frames; /* characters since then, for UARTCR[NEF] */

    /* LIN: frames longer than eight bytes, and the DMA state machines */
    uint32_t lin_done;  /* data bytes already sent or handed over */
    uint32_t lin_sum;   /* the checksum so far */
    bool lin_wait;      /* waiting for software or DMA: DBEF or DBFF */
    uint32_t lin_rdc;   /* LINSR[RDC] */
    bool autosync;      /* LINSR[AUTOSYNC_COMP] */
    bool lin_discard;   /* DMA frame with DDRQ: the response is dropped */
    bool dma_ddrq;      /* LINCR2[DDRQ] as the DMA wrote it */
    bool dma_rx_token;  /* Figure 52-22 Token_DMA_Rx */
};

#endif
