/*
 * MPC5744P Wakeup Unit (WKPU)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 * Reference: MPC5744PRM Rev. 6 chapter 72 and 7.14.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_WKPU_H
#define HW_MISC_MPC5744P_WKPU_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_MPC5744P_WKPU "mpc5744p-wkpu"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PWKPUState, MPC5744P_WKPU)

#define MPC5744P_WKPU_MMIO_SIZE 0x4000

/*
 * GPIO in "nmi-pad": the level of the NMI pad.
 * GPIO out "nmi", "critical", "machine-check": the request NCR[NDSS0]
 * sends to the core; "wakeup": the system wakeup request.
 */
struct MPC5744PWKPUState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq nmi;
    qemu_irq critical;
    qemu_irq mck;
    qemu_irq wakeup;

    uint32_t nsr;
    uint32_t ncr;
    bool pad;
};

#endif
