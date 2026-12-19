/*
 * MPC5744P Cyclic Redundancy Check unit (CRC_0)
 *
 * e200 fork only; not for upstream (docs/devel/code-provenance.rst).
 * Plan: plans/qemu-mpc5744p.md, Q10. Reference: MPC5744PRM Rev. 6
 * chapter 67.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_CRC_H
#define HW_MISC_MPC5744P_CRC_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_MPC5744P_CRC "mpc5744p-crc"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PCRCState, MPC5744P_CRC)

#define MPC5744P_CRC_MMIO_SIZE  0x4000
#define MPC5744P_CRC_CONTEXTS   3       /* 67.2 */

struct MPC5744PCRCState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;

    /* Per context: CRC_CFGn, CRC_INPn, CRC_CSTATn (67.5.1-67.5.3) */
    uint32_t cfg[MPC5744P_CRC_CONTEXTS];
    uint32_t inp[MPC5744P_CRC_CONTEXTS];
    uint32_t cstat[MPC5744P_CRC_CONTEXTS];
};

#endif
