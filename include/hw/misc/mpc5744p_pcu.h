/*
 * MPC5744P Power Control Unit (MC_PCU) and Power Management Controller
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 * Reference: MPC5744PRM Rev. 6 chapters 57 and 58.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_PCU_H
#define HW_MISC_MPC5744P_PCU_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_MPC5744P_PCU "mpc5744p-pcu"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PPCUState, MPC5744P_PCU)

/* MC_PCU at +0, PMC at +0x400 of the 16 KB slot at 0xFFFA0000 */
#define MPC5744P_PCU_MMIO_SIZE  0x4000
#define MPC5744P_PMC_OFFSET     0x400
#define MPC5744P_PMC_SIZE       0x400

struct MPC5744PPCUState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    uint32_t pmc[MPC5744P_PMC_SIZE / 4];
};

#endif
