/*
 * MPC5744P Crossbar Integrity Checker (XBIC)
 *
 * e200 fork only; not an upstream QEMU file and never for upstream
 * (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md, Q10.
 * Reference: MPC5744PRM Rev. 6 chapter 18, Addendum Rev. 2 2.4.1.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_XBIC_H
#define HW_MISC_MPC5744P_XBIC_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_MPC5744P_XBIC "mpc5744p-xbic"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PXBICState, MPC5744P_XBIC)

#define MPC5744P_XBIC_MMIO_SIZE 0x4000

struct MPC5744PXBICState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq ncf;               /* named GPIO out "ncf", toward the FCCU */

    uint32_t mcr;
    uint32_t eir;
    uint32_t esr;
    uint32_t ear;
};

#endif
