/*
 * MPC5744P Fault Collection and Control Unit (FCCU)
 *
 * e200 fork only; not for upstream (docs/devel/code-provenance.rst).
 * Plan: plans/qemu-mpc5744p.md, Q10. Reference: MPC5744P RM Addendum
 * Rev. 2 chapter 3 and 2.4.12-2.4.14; MPC5744PRM Rev. 6 7.12.3.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_FCCU_H
#define HW_MISC_MPC5744P_FCCU_H

#include "hw/core/sysbus.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define TYPE_MPC5744P_FCCU "mpc5744p-fccu"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PFCCUState, MPC5744P_FCCU)

#define MPC5744P_FCCU_MMIO_SIZE 0x4000

/* NCF[0..74] (Addendum Table 2-22) */
#define MPC5744P_FCCU_NUM_NCF   75
#define MPC5744P_FCCU_NCF_WORDS 3
#define MPC5744P_FCCU_NCFS_WORDS 5

/* CLKSAFE: IRCOSC, taken here as exactly 16 MHz */
#define MPC5744P_FCCU_CLK_HZ    16000000

/* sysbus IRQ outputs */
#define MPC5744P_FCCU_IRQ_ALARM  0
#define MPC5744P_FCCU_IRQ_CFG_TO 1
#define MPC5744P_FCCU_IRQ_NMI    2

/* "reset-req" GPIO outputs: one pulse per FAULT state reaction */
#define MPC5744P_FCCU_RESET_SHORT 0
#define MPC5744P_FCCU_RESET_LONG  1

enum {
    MPC5744P_FCCU_NORMAL = 0,
    MPC5744P_FCCU_CONFIG = 1,
    MPC5744P_FCCU_ALARM = 2,
    MPC5744P_FCCU_FAULT = 3,
};

struct MPC5744PFCCUState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq[3];
    qemu_irq reset_req[2];
    qemu_irq eout[2];

    QEMUTimer *alarm_timer;
    QEMUTimer *cfg_timer;
    QEMUTimer *eout_timer;
    QEMUTimer *tmin_timer;

    uint32_t num_ncf;

    /* Input levels: not cleared by device reset (a plant fault persists) */
    uint32_t ncf_level[MPC5744P_FCCU_NCF_WORDS];

    uint32_t state;
    uint32_t ctrl;
    uint32_t ctrlk;
    bool ncfk_armed;
    uint32_t cfg;
    uint32_t ncf_cfg[MPC5744P_FCCU_NCF_WORDS];
    uint32_t ncfs_cfg[MPC5744P_FCCU_NCFS_WORDS];
    uint32_t ncf_s[MPC5744P_FCCU_NCF_WORDS];
    uint32_t ncf_fake[MPC5744P_FCCU_NCF_WORDS];
    uint32_t ncf_e[MPC5744P_FCCU_NCF_WORDS];
    uint32_t ncf_toe[MPC5744P_FCCU_NCF_WORDS];
    uint32_t ncf_to;
    uint32_t cfg_to;
    uint32_t einout;
    uint32_t stat;
    uint32_t n2af;
    uint32_t a2ff;
    uint32_t n2ff;
    uint32_t f2a;
    uint32_t irq_stat;
    uint32_t irq_en;
    uint32_t xtmr;
    uint32_t delta_t;
    uint32_t irq_alarm_en[MPC5744P_FCCU_NCF_WORDS];
    uint32_t nmi_en[MPC5744P_FCCU_NCF_WORDS];
    uint32_t eout_sig_en[MPC5744P_FCCU_NCF_WORDS];

    bool trans_unlocked;
    bool trans_unlock_req;
    bool perm_locked;
    bool perm_lock_req;

    bool alarm_expired;
    int64_t alarm_remaining_ns;
    bool eout_faulty;
    bool eout_fault_seen;
    bool tmin_running;
    bool eout_phase;
    bool eout_level[2];
};

/* Drive NCF input @n (0 .. MPC5744P_FCCU_NUM_NCF - 1); level-sensitive */
void mpc5744p_fccu_set_ncf(MPC5744PFCCUState *s, unsigned n, bool level);

#endif
