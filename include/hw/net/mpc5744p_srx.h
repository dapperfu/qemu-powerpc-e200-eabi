/*
 * MPC5744P SENT receiver (SRX, SAE J2716)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md.
 * Reference: MPC5744PRM Rev. 6 chapter 51 and section 7.10.5.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_NET_MPC5744P_SRX_H
#define HW_NET_MPC5744P_SRX_H

#include "hw/core/sysbus.h"
#include "chardev/char-fe.h"
#include "hw/net/e200_busproto.h"
#include "qom/object.h"

#define TYPE_MPC5744P_SRX "mpc5744p-srx"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PSRXState, MPC5744P_SRX)

#define MPC5744P_SRX_MMIO_SIZE      0x4000
#define MPC5744P_SRX_NUM_CH         2       /* 7.10.5 */
#define MPC5744P_SRX_FIFO_DEPTH     4       /* 7.10.5 */
#define MPC5744P_SRX_BUF_DEPTH      2       /* 51.4.4: two per channel */
/* Per channel: fast, slow, error */
#define MPC5744P_SRX_NUM_IRQS       (3 * MPC5744P_SRX_NUM_CH)

/* One received message as it is read out: three words */
typedef struct MPC5744PSRXMsg {
    uint32_t w[3];
} MPC5744PSRXMsg;

typedef struct MPC5744PSRXQueue {
    MPC5744PSRXMsg msg[MPC5744P_SRX_BUF_DEPTH];
    uint32_t count;
    uint32_t read_mask;     /* words of msg[0] read so far */
} MPC5744PSRXQueue;

typedef struct MPC5744PSRXChannel {
    uint32_t clk_ctrl;
    uint32_t status;
    uint32_t config;

    MPC5744PSRXQueue fast;
    MPC5744PSRXQueue slow;

    /* Receiver state between messages */
    uint32_t last_cal_ns;   /* 0: none yet */
    uint32_t last_pp_ratio; /* calibration / message length, 2^-24 */
    uint32_t last_data;     /* data nibbles of the last good message */
    bool have_last_data;
    uint32_t cal_errs;      /* successive calibration errors, option 2 */
    /* Serial message: bits 3 and 2 of the status nibbles, newest in bit 0 */
    uint32_t sbit3;
    uint32_t sbit2;
    uint32_t snum;          /* status nibbles collected */
} MPC5744PSRXChannel;

struct MPC5744PSRXState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq[MPC5744P_SRX_NUM_IRQS];
    qemu_irq dma_req[2];    /* fast, slow */
    Clock *clk;

    uint32_t gbl_ctrl;
    uint32_t chnl_en;
    uint32_t gbl_status;
    uint32_t fmsg_rdy;
    uint32_t smsg_rdy;
    uint32_t data_ctrl1;
    uint32_t fdma_ctrl;
    uint32_t sdma_ctrl;
    uint32_t frdy_ie;
    uint32_t srdy_ie;

    MPC5744PSRXChannel ch[MPC5744P_SRX_NUM_CH];

    /* Fast message DMA FIFO, shared by all channels */
    MPC5744PSRXMsg fifo[MPC5744P_SRX_FIFO_DEPTH];
    uint32_t fifo_count;
    uint32_t fifo_word;     /* next word of fifo[0] to read */
    /* Round robin position of the DMA register sets (FIFO off) */
    uint32_t fdma_rr;
    uint32_t sdma_rr;

    CharFrontend chr;
    char *chardev_id_default;
    E200BusProtoRx rx;
};

#endif
