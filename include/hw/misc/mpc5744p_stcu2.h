/*
 * MPC5744P Self-Test Control Unit (STCU2)
 *
 * e200 fork only; not an upstream QEMU file and not for upstream
 * (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md, Q10.
 * Reference: MPC5744PRM Rev. 6 chapter 70 and Table 7-33.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_STCU2_H
#define HW_MISC_MPC5744P_STCU2_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_MPC5744P_STCU2 "mpc5744p-stcu2"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PSTCU2State, MPC5744P_STCU2)

#define MPC5744P_STCU2_MMIO_SIZE 0x4000

#define MPC5744P_STCU2_NUM_LBIST 4      /* Table 70-6 */
#define MPC5744P_STCU2_NUM_MBIST 27     /* Table 70-5 */

/*
 * Named GPIO output "ncf" towards the FCCU (Table 7-33): line 0 is
 * NCF[7] (BIST control signal fault, never raised here), line 1 NCF[8]
 * (critical fault, ERR_STAT[CFSF]), line 2 NCF[9] (non-critical fault,
 * ERR_STAT[NCFSF]).
 */
#define MPC5744P_STCU2_NCF_NAME     "ncf"
#define MPC5744P_STCU2_NUM_NCF      3
#define MPC5744P_STCU2_NCF_BASE     7

/*
 * Named GPIO output "functional-reset": pulsed when a shutdown self-test
 * ends, for the long functional reset the STCU2 asks of MC_RGM
 * (70.6.3.3).
 */
#define MPC5744P_STCU2_RESET_NAME   "functional-reset"

struct MPC5744PSTCU2State {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq ncf[MPC5744P_STCU2_NUM_NCF];
    qemu_irq functional_reset;

    /* Key state (70.3.2) */
    bool unlocked;
    bool key1;

    /* Configuration (70.3) */
    uint32_t runsw;
    uint32_t cfg;
    uint32_t wdg;
    uint32_t lbrmsw;
    uint32_t lb_ctrl[MPC5744P_STCU2_NUM_LBIST];
    uint32_t lb_pcs[MPC5744P_STCU2_NUM_LBIST];
    uint32_t lb_misrel[MPC5744P_STCU2_NUM_LBIST];
    uint32_t lb_misreh[MPC5744P_STCU2_NUM_LBIST];
    uint32_t mb_ctrl[MPC5744P_STCU2_NUM_MBIST];

    /* Status (70.5) */
    uint32_t err_stat;
    uint32_t lbs;
    uint32_t lbe;
    uint32_t lbssw;
    uint32_t lbesw;
    uint32_t mbsl;
    uint32_t mbel;
    uint32_t mbslsw;
    uint32_t mbelsw;
};

#endif
