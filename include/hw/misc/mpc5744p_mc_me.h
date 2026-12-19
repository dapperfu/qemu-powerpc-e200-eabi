/*
 * MPC5744P Mode Entry Module (MC_ME)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 * Reference: MPC5744PRM Rev. 6 chapter 59.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_MC_ME_H
#define HW_MISC_MPC5744P_MC_ME_H

#include "hw/core/sysbus.h"
#include "hw/misc/mpc5744p_cgm.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define TYPE_MPC5744P_MC_ME "mpc5744p-mc-me"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PMCMEState, MPC5744P_MC_ME)

#define MPC5744P_MC_ME_MMIO_SIZE    0x4000

/* Chip modes (59.3.1, S_CURRENT_MODE) */
#define MPC5744P_MODE_RESET         0x0
#define MPC5744P_MODE_TEST          0x1
#define MPC5744P_MODE_SAFE          0x2
#define MPC5744P_MODE_DRUN          0x3
#define MPC5744P_MODE_RUN0          0x4
#define MPC5744P_MODE_RUN3          0x7
#define MPC5744P_MODE_HALT0         0x8
#define MPC5744P_MODE_STOP0         0xA
#define MPC5744P_MODE_RESET_DEST    0xF

/* The peripheral control registers PCTL0-255 at 0x0C0 */
#define MPC5744P_MC_ME_NUM_PCTL     256

/*
 * Interrupt outputs (sysbus IRQs, Table 7-16 vectors 251-254):
 *   0 SAFE mode, 1 mode transition complete, 2 invalid mode,
 *   3 invalid mode configuration
 * GPIO in "safe-request": the hardware SAFE request of MC_RGM (level)
 * GPIO out "reset-func", "reset-dest": a software reset request to
 * MC_RGM (pulses), from MCTL TARGET_MODE 0000 and 1111
 * GPIO out "mode-requested": high once software has requested a mode
 * change since the reset; until then the FCCU's NMIOUT is masked
 * (MPC5744PRM Addendum 3.7.5)
 */
#define MPC5744P_MC_ME_NUM_IRQ      4

struct MPC5744PMCMEState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq[MPC5744P_MC_ME_NUM_IRQ];
    qemu_irq reset_func;
    qemu_irq reset_dest;
    qemu_irq mode_requested_irq;
    QEMUTimer *timer;
    MPC5744PCGMState *cgm;

    uint32_t mctl;
    uint32_t me;
    uint32_t is;
    uint32_t im;
    uint32_t imts;
    uint32_t mc[16];            /* mode configurations, by mode */
    uint32_t run_pc[8];
    uint32_t lp_pc[8];
    uint8_t pctl[MPC5744P_MC_ME_NUM_PCTL];
    uint32_t ps[8];             /* peripheral status of the mode */
    uint32_t caddr;
    uint32_t cur_mc;            /* configuration in force */
    uint32_t cur_mode;
    uint32_t prev_mode;
    uint32_t target_mode;
    uint32_t parent_mode;
    bool mtrans;
    bool key_ok;                /* the first MCTL write had KEY 0x5AF0 */
    bool mode_requested;        /* a software request since the reset */
    bool safe_req;
};

#endif
