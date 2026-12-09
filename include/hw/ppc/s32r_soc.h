/*
 * NXP S32R radar microcontrollers: system on chip
 *
 * e200 fork only; not an upstream QEMU file and never to be submitted
 * there (docs/devel/code-provenance.rst). Architecture record:
 * plans/e200/arch/spc56el-spc58-s32r.md.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_PPC_S32R_SOC_H
#define HW_PPC_S32R_SOC_H

#include "hw/core/sysbus.h"
#include "hw/misc/s32r_mc_me.h"
#include "target/ppc/cpu-qom.h"
#include "qom/object.h"

#define TYPE_S32R_SOC "s32r-soc"
OBJECT_DECLARE_TYPE(S32RSoCState, S32RSoCClass, S32R_SOC)

#define TYPE_S32R274_SOC "s32r274-soc"
#define TYPE_S32R372_SOC "s32r372-soc"

#define S32R_MAX_CORES          3
#define S32R_MAX_ROMS           6
#define S32R_MAX_MIRRORS        2
#define S32R_NO_KERNEL_ENTRY    UINT64_MAX

typedef struct S32RRegion {
    const char *name;
    hwaddr base;
    uint64_t size;
} S32RRegion;

/* A read-only window onto part of a flash region */
typedef struct S32RMirror {
    const char *name;
    hwaddr base;
    int rom;            /* index into S32RSoCInfo.roms */
    hwaddr offset;      /* offset within that region */
    uint64_t size;
} S32RMirror;

typedef struct S32RCore {
    const char *name;   /* manual name, for messages */
    const char *cpu_type;
    hwaddr dmem_base;   /* local data memory, S32R_DMEM_SIZE */
    int mc_me_core;     /* MC_ME core number, CCTLn and CADDRn */
} S32RCore;

typedef struct S32RSoCInfo {
    const char *name;
    const S32RCore *cores;
    int num_cores;
    /* Index into cores of the core the boot starts by default */
    int boot_core;
    const S32RRegion *roms;     /* flash and UTEST, erased (0xFF) */
    int num_roms;
    const S32RMirror *mirrors;
    int num_mirrors;
    S32RRegion sram;
    const hwaddr *boot_locations;   /* in search order */
    int num_boot_locations;
    const S32RRegion *unimplemented;
    int num_unimplemented;
} S32RSoCInfo;

struct S32RSoCClass {
    SysBusDeviceClass parent_class;

    const S32RSoCInfo *info;
};

struct S32RSoCState {
    SysBusDevice parent_obj;

    /* Properties */
    uint32_t boot_core;

    /*
     * Start address of the boot core when no boot location holds a valid
     * RCHW, set by the machine from -kernel (S32R_NO_KERNEL_ENTRY when
     * none).
     */
    uint64_t kernel_entry;

    S32RMCMEState mc_me;

    PowerPCCPU *cpu[S32R_MAX_CORES];
    MemoryRegion rom[S32R_MAX_ROMS];
    MemoryRegion mirror[S32R_MAX_MIRRORS];
    MemoryRegion sram;
    MemoryRegion dmem[S32R_MAX_CORES];

    /* What the last boot did, read through QOM */
    bool booted;
    uint32_t boot_address;
    bool boot_vle;

    /* What MC_ME last did with each core, read through QOM */
    bool core_on[S32R_MAX_CORES];
    uint32_t core_start[S32R_MAX_CORES];
    uint32_t core_starts[S32R_MAX_CORES];
};

#endif
