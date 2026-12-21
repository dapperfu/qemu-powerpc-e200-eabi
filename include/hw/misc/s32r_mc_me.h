/*
 * NXP S32R274/S32R372 Mode Entry Module (MC_ME)
 *
 * e200 fork only; not an upstream QEMU file and never to be submitted
 * there (docs/devel/code-provenance.rst).
 *
 * Reference: S32R274RM Rev. 5.1 (2021-06), chapter 67; S32R372RM
 * Rev. 3.2 (2018-11), chapter 57.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_S32R_MC_ME_H
#define HW_MISC_S32R_MC_ME_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_S32R_MC_ME "s32r-mc-me"
OBJECT_DECLARE_SIMPLE_TYPE(S32RMCMEState, S32R_MC_ME)

#define S32R_MC_ME_MMIO_SIZE    0x4000

/*
 * MC_ME cores 1-3 (CS, CCTLn, CADDRn): z4a, z7a and z7b on the S32R274;
 * the S32R372 has only cores 2 and 3. Index n - 1 below.
 */
#define S32R_MC_ME_NUM_CORES    3

/* Chip modes (GS[S_CURRENT_MODE], MCTL[TARGET_MODE]) */
#define S32R_MODE_RESET         0x0
#define S32R_MODE_TEST          0x1
#define S32R_MODE_SAFE          0x2
#define S32R_MODE_DRUN          0x3
#define S32R_MODE_RUN0          0x4
#define S32R_MODE_RUN3          0x7
#define S32R_MODE_HALT0         0x8
#define S32R_MODE_STOP0         0xA
#define S32R_MODE_RESET_DEST    0xF

#define S32R_MC_ME_CADDR_RMC    0x00000001u
#define S32R_MC_ME_CADDR_ADDR   0xFFFFFFFCu

/*
 * Called at the end of a mode transition for each core whose state
 * changes. @core is the MC_ME core number minus 1. @run says whether
 * the core runs in the new mode. With @start the core is reset and
 * starts at @addr; without it a core that runs resumes where it was
 * frozen.
 */
typedef void S32RCoreControl(void *opaque, unsigned core, bool run,
                             bool start, uint32_t addr);

struct S32RMCMEState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;

    S32RCoreControl *core_ctl;
    void *core_ctl_opaque;

    /* Properties */
    uint32_t core_mask;     /* bit n - 1: MC_ME core n exists */
    uint32_t bam_addr;

    uint32_t gs;
    uint32_t mctl;
    uint32_t me;
    uint32_t is;
    uint32_t im;
    uint32_t imts;
    uint32_t mc[16];        /* mode configurations, by mode number */
    uint32_t run_pc[8];
    uint32_t lp_pc[8];
    uint8_t pctl[256];
    uint32_t cs;
    uint16_t cctl[S32R_MC_ME_NUM_CORES];
    uint32_t caddr[S32R_MC_ME_NUM_CORES];
    bool started[S32R_MC_ME_NUM_CORES];     /* ran since reset */
    bool key_ok;            /* the last MCTL write had KEY 0x5AF0 */
};

void s32r_mc_me_set_core_control(S32RMCMEState *s, S32RCoreControl *cb,
                                 void *opaque);

/*
 * The state the reset sequence leaves for the boot core: it runs, and
 * CCTLn and CADDRn hold what the reset sequence loads from flash.
 * @core is the MC_ME core number minus 1.
 */
void s32r_mc_me_boot(S32RMCMEState *s, unsigned core, uint32_t addr);

#endif
