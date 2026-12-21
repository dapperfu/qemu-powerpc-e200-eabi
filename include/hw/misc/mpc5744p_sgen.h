/*
 * MPC5744P Sine Wave Generator (SGEN)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 * Reference: MPC5744PRM Rev. 6 chapter 38 and 7.8.3.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_SGEN_H
#define HW_MISC_MPC5744P_SGEN_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_MPC5744P_SGEN "mpc5744p-sgen"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PSGENState, MPC5744P_SGEN)

#define MPC5744P_SGEN_MMIO_SIZE     0x4000

/*
 * Sysbus IRQ 0 is sgen_error (Table 7-16). GPIO input "trigger" (2) is
 * SGEN_TRIG0/1, the phase alignment triggers.
 */
#define MPC5744P_SGEN_TRIGGER       "trigger"

struct MPC5744PSGENState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq;

    uint32_t ctrl;
    uint32_t stat;
    /* The IOFREQ in use: the last one loaded with CTRL[LDOS] */
    uint16_t iofreq;
};

#endif
