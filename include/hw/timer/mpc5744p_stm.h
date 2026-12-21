/*
 * MPC5744P System Timer Module (STM)
 *
 * e200 fork only; not for upstream (docs/devel/code-provenance.rst).
 * Plan: plans/qemu-mpc5744p.md, Q7. Reference: MPC5744PRM Rev. 6
 * chapter 42.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_TIMER_MPC5744P_STM_H
#define HW_TIMER_MPC5744P_STM_H

#include "hw/core/sysbus.h"
#include "qemu/timer.h"
#include "hw/core/clock.h"
#include "qom/object.h"

#define TYPE_MPC5744P_STM "mpc5744p-stm"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PSTMState, MPC5744P_STM)

#define MPC5744P_STM_MMIO_SIZE      0x4000
#define MPC5744P_STM_NUM_CHANNELS   4

struct MPC5744PSTMState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    QEMUTimer *timer;
    qemu_irq irq[MPC5744P_STM_NUM_CHANNELS];
    uint32_t freq_hz;       /* property: the clock without "clk" */
    Clock *clk;
    uint64_t clk_hz;        /* the module clock in use */

    uint32_t cr;
    uint32_t cnt;           /* CNT at base_ns */
    int64_t base_ns;        /* virtual time of the last CNT snapshot */
    uint32_t ccr[MPC5744P_STM_NUM_CHANNELS];
    uint32_t cir[MPC5744P_STM_NUM_CHANNELS];
    uint32_t cmp[MPC5744P_STM_NUM_CHANNELS];
};

#endif
