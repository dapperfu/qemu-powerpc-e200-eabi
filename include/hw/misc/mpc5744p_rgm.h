/*
 * MPC5744P Reset Generation Module (MC_RGM)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 * Reference: MPC5744PRM Rev. 6 chapter 54.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_RGM_H
#define HW_MISC_MPC5744P_RGM_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_MPC5744P_RGM "mpc5744p-rgm"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PRGMState, MPC5744P_RGM)

#define MPC5744P_RGM_MMIO_SIZE  0x4000

/*
 * GPIO in "event", one line per reset source (rising edge):
 *   MPC5744P_RGM_EV_SOFT_FUNC  MC_ME TARGET_MODE 0000
 *   MPC5744P_RGM_EV_SOFT_DEST  MC_ME TARGET_MODE 1111
 *   MPC5744P_RGM_EV_FCCU_SOFT  FCCU short functional reset reaction
 *   MPC5744P_RGM_EV_FCCU_HARD  FCCU long functional reset reaction
 *   MPC5744P_RGM_EV_SWT        an SWT reset request (NCF[14]), which the
 *                              chip passes through the FCCU
 * GPIO out "safe-request" to MC_ME; sysbus IRQ 0 is the alternate event
 * interrupt (Table 7-16 vector 255).
 */
enum {
    MPC5744P_RGM_EV_SOFT_FUNC,
    MPC5744P_RGM_EV_SOFT_DEST,
    MPC5744P_RGM_EV_FCCU_SOFT,
    MPC5744P_RGM_EV_FCCU_HARD,
    MPC5744P_RGM_EV_SWT,
    MPC5744P_RGM_NUM_EV,
};

struct MPC5744PRGMState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq;
    qemu_irq safe_request;

    uint32_t des;
    uint32_t derd;
    uint32_t fes;
    uint32_t ferd;
    uint32_t fear;
    uint32_t fbre;
    uint32_t fess;
    uint8_t fret;
    uint8_t dret;
    uint8_t derd_written;       /* bytes written since power-on */
    uint8_t ferd_written;
    uint32_t func_count;        /* 'functional' resets towards FRET */
    bool powered;
    bool event_seen;            /* a reset source fired since the reset */
    bool dest_pending;          /* the coming reset is 'destructive' */
};

#endif
