/*
 * MPC5744P platform configuration registers: PFLASH, PRAMC, PCM,
 * PBRIDGE_0/1 and XBAR
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 * Reference: MPC5744PRM Rev. 6 chapters 7, 17, 19, 30 and 31.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_PLATFORM_H
#define HW_MISC_MPC5744P_PLATFORM_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_MPC5744P_PLATFORM_REGS "mpc5744p-platform-regs"
OBJECT_DECLARE_TYPE(MPC5744PPlatformState, MPC5744PPlatformClass,
                    MPC5744P_PLATFORM_REGS)

#define TYPE_MPC5744P_PFLASH_REGS   "mpc5744p-pflash-regs"
#define TYPE_MPC5744P_PRAMC         "mpc5744p-pramc"
#define TYPE_MPC5744P_PCM           "mpc5744p-pcm"
#define TYPE_MPC5744P_PBRIDGE_A     "mpc5744p-pbridge-a"
#define TYPE_MPC5744P_PBRIDGE_B     "mpc5744p-pbridge-b"
#define TYPE_MPC5744P_XBAR          "mpc5744p-xbar"

/* Each module fills one 16 KB slot of Table 5-1 */
#define MPC5744P_PLATFORM_MMIO_SIZE 0x4000
/* The highest register offset of any of them is below this */
#define MPC5744P_PLATFORM_REGS_SIZE 0x800

struct MPC5744PPlatformState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    uint32_t regs[MPC5744P_PLATFORM_REGS_SIZE / 4];
};

#endif
