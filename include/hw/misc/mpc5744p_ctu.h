/*
 * MPC5744P Cross Triggering Unit (CTU)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 * Reference: MPC5744PRM Rev. 6 chapter 41 and 7.8.6.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_CTU_H
#define HW_MISC_MPC5744P_CTU_H

#include "hw/core/sysbus.h"
#include "hw/core/clock.h"
#include "qom/object.h"

#define TYPE_MPC5744P_CTU "mpc5744p-ctu"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PCTUState, MPC5744P_CTU)

#define MPC5744P_CTU_MMIO_SIZE      0x4000
#define MPC5744P_CTU_NUM_INPUTS     16
#define MPC5744P_CTU_NUM_TRIG       8
#define MPC5744P_CTU_NUM_CMDS       24
#define MPC5744P_CTU_NUM_FIFOS      4
#define MPC5744P_CTU_FIFO_MAX       16
#define MPC5744P_CTU_NUM_ADC_CH     16

/*
 * Interrupt outputs, in sysbus IRQ order: MRS_I, T0_I-T7_I, FIFO0_I-
 * FIFO3_I, ADC_I, ERR_I (MPC5744PRM Table 7-16)
 */
#define MPC5744P_CTU_IRQ_MRS        0
#define MPC5744P_CTU_IRQ_T(n)       (1 + (n))
#define MPC5744P_CTU_IRQ_FIFO(n)    (9 + (n))
#define MPC5744P_CTU_IRQ_ADC        13
#define MPC5744P_CTU_IRQ_ERR        14
#define MPC5744P_CTU_NUM_IRQS       15

/*
 * GPIO lines:
 *   "input"       (in, 16) the TGS inputs of Table 7-26: PWM_REL,
 *                 PWM_ODD_0-3, PWM_EVEN_0-3, RPWM_0-3, ETIMER1_IN,
 *                 ETIMER2_IN, EXT_IN
 *   "adc-a", "adc-b" (out, 16 each) a pulse on line n asks ADC port A or
 *                 B for a conversion of channel n; the result comes back
 *                 through mpc5744p_ctu_adc_result()
 *   "etimer-trg"  (out, 4) ETIMER1_TRG-ETIMER4_TRG, pulses
 *   "ext-trg"     (out) the EXT_TRG pin
 *   "fifo-dma"    (out, 4) the FIFO DMA requests
 */
#define MPC5744P_CTU_INPUT          "input"
#define MPC5744P_CTU_ADC_A          "adc-a"
#define MPC5744P_CTU_ADC_B          "adc-b"
#define MPC5744P_CTU_ETIMER_TRG     "etimer-trg"
#define MPC5744P_CTU_EXT_TRG        "ext-trg"
#define MPC5744P_CTU_FIFO_DMA       "fifo-dma"

struct MPC5744PCTUState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq[MPC5744P_CTU_NUM_IRQS];
    qemu_irq adc_trig[2][MPC5744P_CTU_NUM_ADC_CH];
    qemu_irq etimer_trg[4];
    qemu_irq ext_trg;
    qemu_irq fifo_dma[MPC5744P_CTU_NUM_FIFOS];
    Clock *clk;
    QEMUTimer *timer;

    uint8_t instance;
    char *name;

    /* Double-buffered registers: what is used, and the buffer */
    uint32_t tgsisr, tgsisr_buf;
    uint16_t tgscr, tgscr_buf;
    uint16_t tcr[MPC5744P_CTU_NUM_TRIG], tcr_buf[MPC5744P_CTU_NUM_TRIG];
    uint16_t tgsccr, tgsccr_buf;
    uint16_t tgscrr, tgscrr_buf;
    uint32_t clcr[2], clcr_buf[2];
    uint32_t thcr[2], thcr_buf[2];
    uint16_t clr[MPC5744P_CTU_NUM_CMDS], clr_buf[MPC5744P_CTU_NUM_CMDS];

    uint16_t fdcr;
    uint32_t fcr;
    uint32_t fth;
    uint16_t fst_or;        /* the overrun flags; the rest is computed */
    uint32_t fifo[MPC5744P_CTU_NUM_FIFOS][MPC5744P_CTU_FIFO_MAX];
    uint8_t fifo_n[MPC5744P_CTU_NUM_FIFOS];
    uint16_t efr;
    uint16_t ifr;
    uint16_t ir;
    uint16_t cotr;
    uint16_t cr;            /* CTU_ODIS, DFE, FGRE, GRE */
    uint16_t dfr;
    uint16_t expar;
    uint16_t expbr;
    uint16_t cntrngr;
    uint32_t listcsr;

    /* Levels of the inputs, for edge detection */
    bool in[MPC5744P_CTU_NUM_INPUTS];
    /* When each trigger of this control cycle comes, INT64_MAX if not */
    int64_t trig_ns[MPC5744P_CTU_NUM_TRIG];
    /* When the TGS counter reaches TGSCCR and stops */
    int64_t stop_ns;
    /* Sequential mode: event signals seen since the MRS */
    uint8_t es_count;
    bool ext_level;
    /* The ADC command list: running, position, ports awaited, FIFO */
    bool list_active;
    uint8_t list_ptr;
    uint8_t list_wait;
    uint8_t list_fifo;
    /* Dual conversion: port B's result kept until port A's is stored */
    uint32_t list_held;
    bool list_has_held;
    bool adc_irq;           /* the last command issued had CIR set */
};

/* The result of the conversion a pulse on "adc-a" (0) or "adc-b" (1) asked */
void mpc5744p_ctu_adc_result(MPC5744PCTUState *s, int port, unsigned ch,
                             uint16_t data);

#endif
