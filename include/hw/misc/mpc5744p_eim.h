/*
 * MPC5744P Error Injection Module (EIM)
 *
 * e200 fork only; not an upstream QEMU file and not for upstream
 * (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md, Q10.
 * Reference: MPC5744PRM Rev. 6 chapter 24 and 7.4.9.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_EIM_H
#define HW_MISC_MPC5744P_EIM_H

#include "hw/core/sysbus.h"
#include "hw/misc/mpc5744p_memu.h"
#include "qom/object.h"

#define TYPE_MPC5744P_EIM "mpc5744p-eim"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PEIMState, MPC5744P_EIM)

#define MPC5744P_EIM_MMIO_SIZE 0x4000

struct MPC5744PEIMState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;

    /* Link property "memu": where the injected errors are reported */
    MPC5744PMEMUState *memu;

    uint32_t eimcr;
    uint32_t eichen;
    uint32_t word[3];
};

#endif
