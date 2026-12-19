/*
 * MPC5744P System Memory Protection Unit (SMPU)
 *
 * e200 fork only; not an upstream QEMU file and never for upstream
 * (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md, Q10.
 * Reference: MPC5744PRM Rev. 6 chapter 20 and 7.4.3.4, 7.4.4.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_SMPU_H
#define HW_MISC_MPC5744P_SMPU_H

#include "hw/core/sysbus.h"
#include "system/memory.h"
#include "qom/object.h"

#define TYPE_MPC5744P_SMPU "mpc5744p-smpu"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PSMPUState, MPC5744P_SMPU)

#define TYPE_MPC5744P_SMPU_IOMMU_MEMORY_REGION "mpc5744p-smpu-iommu"

#define MPC5744P_SMPU_MMIO_SIZE 0x4000
#define MPC5744P_SMPU_NUM_RGD   16      /* 7.4.4; CESR1[NRGD] = 4 */
#define MPC5744P_SMPU_NUM_MASTERS 16

/* Logical master IDs (7.4.3.4), carried in MemTxAttrs.requester_id */
#define MPC5744P_MASTER_CORE    0
#define MPC5744P_MASTER_DMA     2
#define MPC5744P_MASTER_FLEXRAY 3
#define MPC5744P_MASTER_SIPI    4
#define MPC5744P_MASTER_ENET    5
#define MPC5744P_MASTER_NEXUS   8

/*
 * IOMMU indexes 0-15 are the logical master numbers; this one is for
 * transactions with unspecified attributes that are not the core's.
 * It is not used at present (see attrs_to_index) but is kept apart.
 */
#define MPC5744P_SMPU_IDX_UNCHECKED MPC5744P_SMPU_NUM_MASTERS

struct MPC5744PSMPUState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;              /* sysbus mmio 0: the registers */
    IOMMUMemoryRegion upstream;     /* sysbus mmio 1: the protected bus */
    MemoryRegion checked_io;        /* accesses that need a byte check */
    AddressSpace downstream_as;
    AddressSpace checked_as;

    MemoryRegion *downstream;

    uint16_t merr;                  /* CESR0[MERR], bit n = master n */
    uint16_t meovr;                 /* CESR1[MEOVR] */
    bool gvld;
    uint32_t ear[MPC5744P_SMPU_NUM_MASTERS];
    uint32_t edr[MPC5744P_SMPU_NUM_MASTERS];
    uint32_t rgd[MPC5744P_SMPU_NUM_RGD][4];
};

#endif
