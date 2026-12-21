/*
 * MPC5744P Enhanced Motor Control Timer (eTimer)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 * Reference: MPC5744PRM Rev. 6 chapter 39 and 7.8.4.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_TIMER_MPC5744P_ETIMER_H
#define HW_TIMER_MPC5744P_ETIMER_H

#include "hw/core/sysbus.h"
#include "hw/core/clock.h"
#include "qom/object.h"

#define TYPE_MPC5744P_ETIMER "mpc5744p-etimer"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PETimerState, MPC5744P_ETIMER)

#define MPC5744P_ETIMER_MMIO_SIZE   0x4000
#define MPC5744P_ETIMER_NUM_CH      6
#define MPC5744P_ETIMER_NUM_AUX     5
#define MPC5744P_ETIMER_FIFO_DEPTH  2

/*
 * Interrupt outputs, in sysbus IRQ order: TC0IR-TC5IR, WTIF (eTimer_0
 * only) and RCF (MPC5744PRM Table 7-16)
 */
#define MPC5744P_ETIMER_IRQ_TC(n)   (n)
#define MPC5744P_ETIMER_IRQ_WTIF    6
#define MPC5744P_ETIMER_IRQ_RCF     7
#define MPC5744P_ETIMER_NUM_IRQS    8

/*
 * GPIO lines:
 *   "etc"     (out, one for each channel) the level of the ETCn pin: OFLAG
 *             through OPS while CTRL2[OEN] = 1, MPC57XX_SIUL2_MODULE_HIZ
 *             otherwise
 *   "oflag"   (out, one for each channel) the output signal TOn (OFLAG
 *             through OPS), whatever OEN is: what the CTU and FlexPWM see
 *   "etc-in"  (in, one for each channel) the level on the ETCn pin
 *   "aux"     (in, AUX_0-4) the auxiliary inputs
 */
#define MPC5744P_ETIMER_ETC         "etc"
#define MPC5744P_ETIMER_OFLAG       "oflag"
#define MPC5744P_ETIMER_ETC_IN      "etc-in"
#define MPC5744P_ETIMER_AUX         "aux"

typedef struct MPC5744PETimerChannel {
    uint16_t comp1;
    uint16_t comp2;
    uint16_t load;
    uint16_t hold;
    uint16_t cntr;
    uint16_t ctrl1;
    uint16_t ctrl2;
    uint16_t ctrl3;
    uint16_t sts;
    uint16_t intdma;
    uint16_t cmpld1;
    uint16_t cmpld2;
    uint16_t ccctrl;
    uint16_t filt;
    /* The capture FIFOs: oldest word first */
    uint16_t capt1[MPC5744P_ETIMER_FIFO_DEPTH];
    uint16_t capt2[MPC5744P_ETIMER_FIFO_DEPTH];
    uint8_t capt1_n;
    uint8_t capt2_n;
    /* Capture circuit 2 is armed next (both circuits on, ping-pong) */
    bool capt2_next;

    /* OFLAG before OPS */
    bool oflag;
    /* Levels of the primary and secondary sources at the last look */
    bool pri;
    bool sec;
    /* CNTMODE 110: a secondary edge started the count */
    bool trig_run;

    /*
     * Counting from a prescaled bus clock: virtual time of count 0, the
     * clock period in half bus cycles, and the counts already made
     */
    int64_t base_ns;
    uint32_t div2;
    uint64_t ticks;
} MPC5744PETimerChannel;

struct MPC5744PETimerState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq[MPC5744P_ETIMER_NUM_IRQS];
    qemu_irq etc[MPC5744P_ETIMER_NUM_CH];
    qemu_irq oflag_out[MPC5744P_ETIMER_NUM_CH];
    Clock *clk;
    QEMUTimer *timer;

    /* Property: the instance number, for log messages */
    uint8_t instance;
    char *name;

    MPC5744PETimerChannel ch[MPC5744P_ETIMER_NUM_CH];
    uint16_t wdtol;
    uint16_t wdtoh;
    uint16_t enbl;
    uint16_t dreq[4];

    bool etc_in[MPC5744P_ETIMER_NUM_CH];
    bool aux_in[MPC5744P_ETIMER_NUM_AUX];
    /* Level last driven on "oflag" and "etc", to send only changes */
    uint8_t out_level[MPC5744P_ETIMER_NUM_CH];
    uint8_t pin_level[MPC5744P_ETIMER_NUM_CH];
    /* Inside an input evaluation: a nested change is looked at later */
    bool in_inputs;
    bool inputs_again;
};

#endif
