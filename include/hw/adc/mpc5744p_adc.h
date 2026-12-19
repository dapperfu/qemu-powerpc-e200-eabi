/*
 * MPC5744P Analog-to-Digital Converter (ADC)
 *
 * e200 fork only; not for upstream (docs/devel/code-provenance.rst).
 * Reference: MPC5744PRM Rev. 6 chapter 36.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_ADC_MPC5744P_ADC_H
#define HW_ADC_MPC5744P_ADC_H

#include "hw/core/sysbus.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define TYPE_MPC5744P_ADC "mpc5744p-adc"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PADCState, MPC5744P_ADC)

/* Where the result of a CTU-triggered conversion goes: the CTU's FIFOs */
typedef void (*MPC5744PADCCTUSink)(void *opaque, unsigned ch, uint16_t data);

#define MPC5744P_ADC_MMIO_SIZE      0x4000
#define MPC5744P_ADC_NUM_REGS       (0x400 / 4)
#define MPC5744P_ADC_NUM_CHANNELS   16

struct MPC5744PADCState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq;                   /* ADC_EOC */
    qemu_irq irq_er;                /* ADC_ER */
    qemu_irq irq_wd;                /* ADC_WD */
    qemu_irq dma_req;               /* GPIO out "dma-req" */
    QEMUTimer timer;

    /* Property: the bus clock, which MCR[ADCLKSEL] halves or not */
    uint32_t freq_hz;

    uint32_t regs[MPC5744P_ADC_NUM_REGS];
    /* VALID, OVERW, RESULT and the right-aligned result of each channel */
    uint32_t cdr[MPC5744P_ADC_NUM_CHANNELS];
    /* The analog inputs as 12-bit results: QOM properties "input[n]" */
    uint16_t input[MPC5744P_ADC_NUM_CHANNELS];

    /* The normal and the injected chain: running, channels, position */
    bool n_active;
    bool j_active;
    uint16_t n_mask;
    uint16_t j_mask;
    uint8_t n_ch;
    uint8_t j_ch;
    /* When the conversion under way ends, in virtual time */
    int64_t conv_end;
    bool calibrated;
    /* A CTU-triggered conversion: pending, its channel, when it ends */
    bool ctu_active;
    uint8_t ctu_ch;
    int64_t ctu_end;
    /* Levels of the GPIO trigger inputs, for edge detection */
    bool trig_level;
    bool jtrig_level;
    /* The channel whose result the DMA request is for */
    uint8_t dma_ch;
    bool dma_pending;
    /* The CTU that triggers this ADC, told each CTU result */
    MPC5744PADCCTUSink ctu_sink;
    void *ctu_opaque;
};

void mpc5744p_adc_set_ctu_sink(MPC5744PADCState *s, MPC5744PADCCTUSink fn,
                               void *opaque);

#endif
