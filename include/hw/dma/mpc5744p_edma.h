/*
 * MPC5744P Enhanced Direct Memory Access controller (eDMA)
 *
 * e200 fork only; not for upstream (docs/devel/code-provenance.rst).
 * Reference: MPC5744PRM Rev. 6 chapter 22.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_DMA_MPC5744P_EDMA_H
#define HW_DMA_MPC5744P_EDMA_H

#include "hw/core/sysbus.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define TYPE_MPC5744P_EDMA "mpc5744p-edma"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PEDMAState, MPC5744P_EDMA)

#define MPC5744P_EDMA_MMIO_SIZE     0x4000
#define MPC5744P_EDMA_NUM_CH        32
#define MPC5744P_EDMA_TCD_SIZE      32

/*
 * GPIO:
 *   in  "dma-req"[32]  hardware service request of each channel (level)
 *   out "dma-ack"[32]  pulsed when a minor loop started by the hardware
 *                      request completes
 * sysbus IRQs 0-31 are the channel interrupts (INT), 32 the combined
 * error interrupt.
 */
#define MPC5744P_EDMA_DMA_REQ       "dma-req"
#define MPC5744P_EDMA_DMA_ACK       "dma-ack"
#define MPC5744P_EDMA_IRQ_ERR       MPC5744P_EDMA_NUM_CH

struct MPC5744PEDMAState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    MemoryRegion *dma_mr;
    AddressSpace dma_as;
    QEMUBH *bh;
    QEMUTimer timer;
    qemu_irq irq[MPC5744P_EDMA_NUM_CH];
    qemu_irq irq_err;
    qemu_irq ack[MPC5744P_EDMA_NUM_CH];

    uint32_t cr;
    uint32_t es;
    uint32_t erq;
    uint32_t eei;
    uint32_t intr;
    uint32_t err;
    uint32_t hreq;          /* levels of the "dma-req" inputs */
    uint8_t dchpri[MPC5744P_EDMA_NUM_CH];
    uint8_t dchmid[MPC5744P_EDMA_NUM_CH];
    /* The TCDs, as the big-endian bytes software sees */
    uint8_t tcd[MPC5744P_EDMA_NUM_CH][MPC5744P_EDMA_TCD_SIZE];

    /* Round-robin state: the last group and channel of each group served */
    uint8_t rr_group;
    uint8_t rr_ch[2];
    bool running;
};

#endif
