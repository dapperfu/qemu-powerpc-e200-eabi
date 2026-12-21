/*
 * NXP S32R radar microcontrollers: system on chip
 *
 * e200 fork only; not an upstream QEMU file and never to be submitted
 * there (docs/devel/code-provenance.rst). Architecture record:
 * plans/e200/arch/spc56el-spc58-s32r.md.
 *
 * One SoC type per chip, all built from a table (S32RSoCInfo): the cores,
 * flash, mirrors, SRAM, each core's DMEM, the boot locations and the
 * peripheral slots. What is modelled:
 *
 *   - Flash and UTEST are ROM, erased (0xFF) until an image is loaded.
 *     The mirrored flash windows are read-only aliases of it.
 *   - SRAM and the DMEM of each core are RAM.
 *   - Boot, done at every reset once the ROM images are in place: the
 *     boot locations are searched lowest first for a reset configuration
 *     halfword (RCHW) with BOOT_ID 0x5A at offset 0; the boot core starts
 *     at the address at offset 4 and every other core stays halted. The
 *     "boot-core" property picks the boot core (an index into the chip's
 *     core table). Without a valid RCHW, with -kernel the boot core starts
 *     at the ELF entry point (an emulator convenience); otherwise every
 *     core stays halted, where the chip would run the BAM.
 *   - MC_ME (hw/misc/s32r_mc_me.c) starts, freezes and resumes the cores
 *     at each mode change, as its CCTLn and CADDRn say. The boot leaves
 *     it as the reset sequence would: the boot core running, the others
 *     off. Each core's request to the CPU is applied on that CPU's own
 *     thread. The SoC properties "coreN-running", "coreN-start" and
 *     "coreN-starts" say what MC_ME last did with core N.
 *   - Every other peripheral is an unimplemented-device slot. The S32R
 *     modules share names with those of the MPC5744P and MPC5748G, but
 *     their register layouts have not been checked against those models,
 *     so none of them is reused.
 *
 * Not modelled: the BAM and serial boot, DCF records, secure boot (CSE),
 * the overlay of flash with SRAM, ECC, and the cores' MPU (the CPU model
 * keeps its registers only).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/error-report.h"
#include "qemu/units.h"
#include "qapi/error.h"
#include "qapi/qapi-builtin-type-infos.h"
#include "qapi/visitor.h"
#include "cpu.h"
#include "hw/ppc/s32r_soc.h"
#include "hw/core/qdev-properties.h"
#include "hw/misc/unimp.h"
#include "system/cpus.h"
#include "system/address-spaces.h"
#include "system/memory.h"

#define S32R_DMEM_SIZE  (64 * KiB)

/*
 * RCHW: bit 7 VLE, bits 8-15 BOOT_ID; the start address is at offset 4.
 * Reference: S32R372RM Rev. 3.2 (2018-11), p. 2324 (PDF 2332), 54.5.5.2.
 */
#define RCHW_VLE        0x0100
#define RCHW_BOOT_ID    0x00FF
#define RCHW_BOOT_ID_OK 0x5A
#define RCHW_START      4

/*
 * MC_ME, at the same address on both chips.
 * Reference: S32R274RM Rev. 5.1 (2021-06), attachment
 *   S32R274_Memory_map_Rev15.xlsx, sheet "Peripheral_map" ("Mode Entry
 *   Module (MC_ME)"); S32R372RM Rev. 3.2 (2018-11), attachment
 *   S32R372_memory_map.xlsx, sheet "Peripheral Memory Map".
 */
#define S32R_MC_ME_BASE 0xFFFB8000

/*
 * S32R372: two e200z7260n3, Core_1 (z7a) and Core_2 (z7b), each with
 * 64 KB of DMEM. There is no Core_0 and no checker core.
 * Reference: S32R372RM Rev. 3.2 (2018-11), p. 275 (PDF 283), 13.1;
 *   p. 277 (PDF 285), Table 13-1; DMEM bases from the attachment
 *   S32R372_memory_map.xlsx, sheet "NVM-Overlay, RAM & Local Memory"
 *   ("D-MEM CPU"); MC_ME cores from p. 2448-2452 (PDF 2456-2460),
 *   57.3.49-57.3.52 (CCTL2/CADDR2 z7a, CCTL3/CADDR3 z7b).
 */
static const S32RCore s32r372_cores[] = {
    { "Core_1 (z7a)", POWERPC_CPU_TYPE_NAME("e200z7260n3"), 0x50810000, 2 },
    { "Core_2 (z7b)", POWERPC_CPU_TYPE_NAME("e200z7260n3"), 0x50820000, 3 },
};

/*
 * S32R372 flash. Only the blocks that exist are mapped; the rest of each
 * range is reserved.
 * Reference: S32R372RM Rev. 3.2 (2018-11), attachment
 *   S32R372_memory_map.xlsx, sheet "NVM-Overlay, RAM & Local Memory".
 */
static const S32RRegion s32r372_roms[] = {
    /* UTEST NVM block, 16 KB */
    { "utest", 0x00400000, 16 * KiB },
    /* EE emulation blocks 0 and 2, 16 KB each */
    { "data-flash", 0x00800000, 32 * KiB },
    /* CSE flash memory blocks 0 and 1, 16 KB each */
    { "cse-flash", 0x00A00000, 32 * KiB },
    /* Boot flash memory blocks 0-5: 2x 16 KB, 4x 64 KB */
    { "boot-flash", 0x00F98000, 288 * KiB },
    /* Code flash memory blocks 6-9, 256 KB each */
    { "code-flash", 0x01000000, 1 * MiB },
};

/*
 * Reference: S32R372RM Rev. 3.2 (2018-11), attachment
 *   S32R372_memory_map.xlsx, sheet "NVM-Overlay, RAM & Local Memory":
 *   0x08FA0000 "Mirrored from 00FA0000h-00FDFFFFh" and 0x09000000
 *   "Mirrored from 01000000h-010FFFFFh".
 */
static const S32RMirror s32r372_mirrors[] = {
    { "boot-flash-mirror", 0x08FA0000, 3, 0x8000, 256 * KiB },
    { "code-flash-mirror", 0x09000000, 4, 0, 1 * MiB },
};

/*
 * Boot locations 0-7, lowest first; the lowest valid one wins.
 * Reference: S32R372RM Rev. 3.2 (2018-11), attachment
 *   S32R372_memory_map.xlsx, sheet "NVM-Overlay, RAM & Local Memory"
 *   ("boot location 0" to "boot location 7"); p. 2324 (PDF 2332),
 *   54.5.5.2-54.5.5.3.
 */
static const hwaddr s32r372_boot_locations[] = {
    0x00F98000, 0x00F9C000, 0x00FA0000, 0x00FB0000,
    0x01000000, 0x01040000, 0x01080000, 0x010C0000,
};

/*
 * Modules marked present for the S32R372, 16 KB each.
 * Reference: S32R372RM Rev. 3.2 (2018-11), attachment
 *   S32R372_memory_map.xlsx, sheet "Peripheral Memory Map".
 */
static const S32RRegion s32r372_unimplemented[] = {
    { "pbridge_1", 0xF8000000, 16 * KiB },
    { "flexpwm_0", 0xFBC00000, 16 * KiB },
    { "ctu_0", 0xFBC10000, 16 * KiB },
    { "sar_adc_0", 0xFBE00000, 16 * KiB },
    { "i2c_1", 0xFBE68000, 16 * KiB },
    { "i2c_2", 0xFBE6C000, 16 * KiB },
    { "dspi_2", 0xFBE70000, 16 * KiB },
    { "flexcan_2", 0xFBEC0000, 16 * KiB },
    { "mipicsi2", 0xFBF08000, 16 * KiB },
    { "afe", 0xFBF0C000, 16 * KiB },
    { "fccu", 0xFBF58000, 16 * KiB },
    { "crc_1", 0xFBF64000, 16 * KiB },
    { "dmamux_1", 0xFBF6C000, 16 * KiB },
    { "cmus", 0xFBFB0000, 16 * KiB },
    { "pbridge_0", 0xFC000000, 16 * KiB },
    { "xbar_0", 0xFC004000, 16 * KiB },
    { "xbar_1", 0xFC008000, 16 * KiB },
    { "xbar_2", 0xFC00C000, 16 * KiB },
    { "smpu_0", 0xFC010000, 16 * KiB },
    { "smpu_1", 0xFC014000, 16 * KiB },
    { "xbic_1", 0xFC018000, 16 * KiB },
    { "xbic_0", 0xFC01C000, 16 * KiB },
    { "pramc", 0xFC020000, 16 * KiB },
    { "xbic_2", 0xFC024000, 16 * KiB },
    { "pcm", 0xFC028000, 16 * KiB },
    { "pflash", 0xFC030000, 16 * KiB },
    { "sema42", 0xFC03C000, 16 * KiB },
    { "intc_0", 0xFC040000, 16 * KiB },
    { "xbic_4", 0xFC044000, 16 * KiB },
    { "swt_1", 0xFC054000, 16 * KiB },
    { "swt_2", 0xFC058000, 16 * KiB },
    { "stm_1", 0xFC06C000, 16 * KiB },
    { "stm_2", 0xFC070000, 16 * KiB },
    { "cse", 0xFC074000, 16 * KiB },
    { "tdm", 0xFC078000, 16 * KiB },
    { "eim", 0xFC07C000, 16 * KiB },
    { "edma_0", 0xFC0A0000, 16 * KiB },
    { "dcl_ips_0", 0xFFC00000, 16 * KiB },
    { "dcl_ips_1", 0xFFC08000, 16 * KiB },
    { "mcb", 0xFFC0C000, 16 * KiB },
    { "dcl_ips_2", 0xFFC18000, 16 * KiB },
    { "etimer_1", 0xFFC24000, 16 * KiB },
    { "cte", 0xFFD0C000, 16 * KiB },
    { "spt", 0xFFD10000, 16 * KiB },
    { "sar_adc_1", 0xFFE04000, 16 * KiB },
    { "dspi_1", 0xFFE74000, 16 * KiB },
    { "linflexd_1", 0xFFE90000, 16 * KiB },
    { "flexcan_0", 0xFFEC0000, 16 * KiB },
    { "dts", 0xFFF38000, 16 * KiB },
    { "stcu2", 0xFFF44000, 16 * KiB },
    { "jtagm", 0xFFF48000, 16 * KiB },
    { "memu", 0xFFF50000, 16 * KiB },
    { "crc_0", 0xFFF64000, 16 * KiB },
    { "dmamux_0", 0xFFF6C000, 16 * KiB },
    { "pit_1", 0xFFF80000, 16 * KiB },
    { "pit_0", 0xFFF84000, 16 * KiB },
    { "wkpu", 0xFFF98000, 16 * KiB },
    { "mc_pcu_pmc", 0xFFFA0000, 16 * KiB },
    { "mc_rgm", 0xFFFA8000, 16 * KiB },
    { "mc_cgm", 0xFFFB0000, 16 * KiB },
    { "siul2", 0xFFFC0000, 16 * KiB },
    { "c55fmc", 0xFFFE0000, 16 * KiB },
    { "pass", 0xFFFF4000, 16 * KiB },
    { "sscm", 0xFFFF8000, 16 * KiB },
    { "bam", 0xFFFFC000, 16 * KiB },
};

/*
 * Reference: S32R372RM Rev. 3.2 (2018-11), attachment
 *   S32R372_memory_map.xlsx, sheet "NVM-Overlay, RAM & Local Memory":
 *   Internal SRAM 0x40000000-0x400FFFFF (the last 256 KB can be
 *   overlaid on flash; the overlay is not modelled).
 *
 * Boot core: no sentence of S32R372RM names it (record A-018-2). The run
 * mode fields of MC_ME_CCTL2, which controls Core_1, are "loaded from
 * flash during reset sequence", while CCTL3 for Core_2 resets to 0
 * (p. 2448-2450 (PDF 2456-2458), 57.3.49-57.3.50), so Core_1 is taken
 * as the boot core.
 */
static const S32RSoCInfo s32r372_info = {
    .name = "s32r372",
    .cores = s32r372_cores,
    .num_cores = ARRAY_SIZE(s32r372_cores),
    .boot_core = 0,
    .roms = s32r372_roms,
    .num_roms = ARRAY_SIZE(s32r372_roms),
    .mirrors = s32r372_mirrors,
    .num_mirrors = ARRAY_SIZE(s32r372_mirrors),
    .sram = { "sram", 0x40000000, 1 * MiB },
    .boot_locations = s32r372_boot_locations,
    .num_boot_locations = ARRAY_SIZE(s32r372_boot_locations),
    .unimplemented = s32r372_unimplemented,
    .num_unimplemented = ARRAY_SIZE(s32r372_unimplemented),
};

/*
 * S32R274: Main Core_0, an e200z4201n3 (z4a) in delayed lockstep with
 * the Checker Core_0s, and two e200z7260n3, Core_1 (z7a) and Core_2
 * (z7b). Each main core has 64 KB of DMEM. The checker has no bus and
 * runs no code of its own, so it is not a CPU here; nothing of the
 * lockstep is modelled.
 * Reference: S32R274RM Rev. 5.1 (2021-06), p. 337 (PDF 347), 14.1;
 *   p. 346 (PDF 356), 14.15; DMEM bases from the attachment
 *   S32R274_Memory_map_Rev15.xlsx, sheet "System_memory_map"
 *   ("D-MEM core_0/1/2"); MC_ME cores from p. 3508-3509 (PDF
 *   3518-3519), 67.3.55 (S_CORE1 z4a, S_CORE2 z7a, S_CORE3 z7b).
 */
static const S32RCore s32r274_cores[] = {
    { "Core_0 (z4a)", POWERPC_CPU_TYPE_NAME("e200z4201n3"), 0x50800000, 1 },
    { "Core_1 (z7a)", POWERPC_CPU_TYPE_NAME("e200z7260n3"), 0x50810000, 2 },
    { "Core_2 (z7b)", POWERPC_CPU_TYPE_NAME("e200z7260n3"), 0x50820000, 3 },
};

/*
 * S32R274 flash.
 * Reference: S32R274RM Rev. 5.1 (2021-06), attachment
 *   S32R274_Memory_map_Rev15.xlsx, sheet "System_memory_map".
 */
static const S32RRegion s32r274_roms[] = {
    /* UTest block, 16 KB */
    { "utest", 0x00400000, 16 * KiB },
    /* EEPROM blocks 0-3, 16 KB each */
    { "data-flash", 0x00800000, 64 * KiB },
    /* CSE2 flash blocks 0 and 1, 16 KB each */
    { "cse-flash", 0x00A00000, 32 * KiB },
    /* Flash blocks 0-7: 2x 16 KB, 6x 64 KB */
    { "boot-flash", 0x00F98000, 416 * KiB },
    /* Flash blocks 8-13, 256 KB each */
    { "code-flash", 0x01000000, 1536 * KiB },
};

/*
 * Reference: S32R274RM Rev. 5.1 (2021-06), attachment
 *   S32R274_Memory_map_Rev15.xlsx, sheet "System_memory_map":
 *   0x08F98000 "mirrored from 0x00F98000-0x00FFFFFF" and 0x09000000
 *   "mirrored from 0x01000000-0x0117FFFF".
 */
static const S32RMirror s32r274_mirrors[] = {
    { "boot-flash-mirror", 0x08F98000, 3, 0, 416 * KiB },
    { "code-flash-mirror", 0x09000000, 4, 0, 1536 * KiB },
};

/*
 * Boot locations 0-7, lowest first; the lowest valid one wins.
 * Reference: S32R274RM Rev. 5.1 (2021-06), attachment
 *   S32R274_Memory_map_Rev15.xlsx, sheet "System_memory_map" ("boot
 *   location 0" to "boot location 7"); p. 3373 (PDF 3383),
 *   64.5.5.1-64.5.5.2.
 */
static const hwaddr s32r274_boot_locations[] = {
    0x00F98000, 0x00F9C000, 0x00FA0000, 0x00FB0000,
    0x01000000, 0x01040000, 0x01080000, 0x010C0000,
};

/*
 * Modules of the S32R274 peripheral map, 16 KB each, without the
 * non-customer ATX slot.
 * Reference: S32R274RM Rev. 5.1 (2021-06), attachment
 *   S32R274_Memory_map_Rev15.xlsx, sheet "Peripheral_map".
 */
static const S32RRegion s32r274_unimplemented[] = {
    { "aips_0", 0xFC000000, 16 * KiB },
    { "xbar_0", 0xFC004000, 16 * KiB },
    { "xbar_1", 0xFC008000, 16 * KiB },
    { "pram_xbar", 0xFC00C000, 16 * KiB },
    { "smpu_0", 0xFC010000, 16 * KiB },
    { "smpu_1", 0xFC014000, 16 * KiB },
    { "xbic_1", 0xFC018000, 16 * KiB },
    { "xbic_0", 0xFC01C000, 16 * KiB },
    { "pram", 0xFC020000, 16 * KiB },
    { "xbic_2", 0xFC024000, 16 * KiB },
    { "pcm", 0xFC028000, 16 * KiB },
    { "pflash", 0xFC030000, 16 * KiB },
    { "xbic_3", 0xFC034000, 16 * KiB },
    { "sema42", 0xFC03C000, 16 * KiB },
    { "intc_0", 0xFC040000, 16 * KiB },
    { "xbic_4", 0xFC044000, 16 * KiB },
    { "swt_0", 0xFC050000, 16 * KiB },
    { "swt_1", 0xFC054000, 16 * KiB },
    { "swt_2", 0xFC058000, 16 * KiB },
    { "stm_0", 0xFC068000, 16 * KiB },
    { "stm_1", 0xFC06C000, 16 * KiB },
    { "stm_2", 0xFC070000, 16 * KiB },
    { "cse", 0xFC074000, 16 * KiB },
    { "tdm", 0xFC078000, 16 * KiB },
    { "eim", 0xFC07C000, 16 * KiB },
    { "edma", 0xFC0A0000, 16 * KiB },
    { "enet", 0xFC0B0000, 16 * KiB },
    { "dcl_ips_0", 0xFFC00000, 16 * KiB },
    { "dcl_ips_1", 0xFFC08000, 16 * KiB },
    { "mcb", 0xFFC0C000, 16 * KiB },
    { "dcl_ips_2", 0xFFC18000, 16 * KiB },
    { "etimer_1", 0xFFC24000, 16 * KiB },
    { "cte", 0xFFD0C000, 16 * KiB },
    { "spt", 0xFFD10000, 16 * KiB },
    { "sar_adc_1", 0xFFE04000, 16 * KiB },
    { "flexray_0", 0xFFE50000, 16 * KiB },
    { "dspi_1", 0xFFE74000, 16 * KiB },
    { "linflexd_1", 0xFFE90000, 16 * KiB },
    { "flexcan_0", 0xFFEC0000, 16 * KiB },
    { "flexcan_1", 0xFFEC4000, 16 * KiB },
    { "dts", 0xFFF38000, 16 * KiB },
    { "stcu2", 0xFFF44000, 16 * KiB },
    { "jtagm", 0xFFF48000, 16 * KiB },
    { "memu", 0xFFF50000, 16 * KiB },
    { "crc_0", 0xFFF64000, 16 * KiB },
    { "dmamux_0", 0xFFF6C000, 16 * KiB },
    { "pit_1", 0xFFF80000, 16 * KiB },
    { "pit_0", 0xFFF84000, 16 * KiB },
    { "wkpu", 0xFFF98000, 16 * KiB },
    { "mc_pcu_pmc", 0xFFFA0000, 16 * KiB },
    { "mc_rgm", 0xFFFA8000, 16 * KiB },
    { "mc_cgm", 0xFFFB0000, 16 * KiB },
    { "siul2", 0xFFFC0000, 16 * KiB },
    { "sipi_0", 0xFFFD0000, 16 * KiB },
    { "sipi_0_b", 0xFFFD4000, 16 * KiB },
    { "lfast_0", 0xFFFD8000, 16 * KiB },
    { "c55fmc", 0xFFFE0000, 16 * KiB },
    { "pass", 0xFFFF4000, 16 * KiB },
    { "sscm", 0xFFFF8000, 16 * KiB },
    { "bam", 0xFFFFC000, 16 * KiB },
    { "aips_1", 0xF8000000, 16 * KiB },
    { "flexpwm_0", 0xFBC00000, 16 * KiB },
    { "ctu_0", 0xFBC10000, 16 * KiB },
    { "etimer_2", 0xFBC28000, 16 * KiB },
    { "wgm_0", 0xFBC44000, 16 * KiB },
    { "sar_adc_0", 0xFBE00000, 16 * KiB },
    { "i2c_1", 0xFBE68000, 16 * KiB },
    { "i2c_2", 0xFBE6C000, 16 * KiB },
    { "dspi_2", 0xFBE70000, 16 * KiB },
    { "flexcan_2", 0xFBEC0000, 16 * KiB },
    { "csi", 0xFBF08000, 16 * KiB },
    { "afe", 0xFBF0C000, 16 * KiB },
    { "fccu", 0xFBF58000, 16 * KiB },
    { "crc_1", 0xFBF64000, 16 * KiB },
    { "dmamux_1", 0xFBF6C000, 16 * KiB },
    { "cgm_mapped", 0xFBFB0000, 16 * KiB },
};

/*
 * Reference: S32R274RM Rev. 5.1 (2021-06), attachment
 *   S32R274_Memory_map_Rev15.xlsx, sheet "System_memory_map": SRAM
 *   0x40000000-0x4017FFFF (the last 256 KB can be overlaid on flash;
 *   the overlay is not modelled).
 *
 * Boot core: the DCF client dcl_soc_conf_1 holds Default_core (0: Z4,
 * 1: Z7a), shown in SSCM_UOPS[BOOT_CORE]; its reset value 0x005F9801
 * selects the Z4, Core_0. boot-core=1 stands for a DCF record that
 * selects Core_1. Reference: p. 3363 (PDF 3373), Table 64-3; attachment
 * S32R274_UTest_Memory_Map_DCF_Rev11.xlsx, sheets "Reg Bit Description"
 * and "UTEST DCF Clients".
 */
static const S32RSoCInfo s32r274_info = {
    .name = "s32r274",
    .cores = s32r274_cores,
    .num_cores = ARRAY_SIZE(s32r274_cores),
    .boot_core = 0,
    .roms = s32r274_roms,
    .num_roms = ARRAY_SIZE(s32r274_roms),
    .mirrors = s32r274_mirrors,
    .num_mirrors = ARRAY_SIZE(s32r274_mirrors),
    .sram = { "sram", 0x40000000, 1536 * KiB },
    .boot_locations = s32r274_boot_locations,
    .num_boot_locations = ARRAY_SIZE(s32r274_boot_locations),
    .unimplemented = s32r274_unimplemented,
    .num_unimplemented = ARRAY_SIZE(s32r274_unimplemented),
};

static uint32_t s32r_ldl(hwaddr addr)
{
    return address_space_ldl_be(&address_space_memory, addr,
                                MEMTXATTRS_UNSPECIFIED, NULL);
}

static int s32r_core_of_mc_me(S32RSoCState *s, unsigned mc_me_index)
{
    const S32RSoCInfo *info = S32R_SOC_GET_CLASS(s)->info;
    int i;

    for (i = 0; i < info->num_cores; i++) {
        if (info->cores[i].mc_me_core == mc_me_index + 1) {
            return i;
        }
    }
    g_assert_not_reached();
}

static void s32r_core_apply(S32RSoCState *s, int core, bool run, bool start,
                            uint32_t addr)
{
    CPUState *cs = CPU(s->cpu[core]);

    if (start) {
        cpu_reset(cs);
        s->cpu[core]->env.nip = addr;
    }
    cs->halted = !run;
}

typedef struct {
    S32RSoCState *s;
    int core;
    bool run;
    bool start;
    uint32_t addr;
} S32RCoreWork;

static void s32r_core_work(CPUState *cs, run_on_cpu_data data)
{
    S32RCoreWork *w = data.host_ptr;

    s32r_core_apply(w->s, w->core, w->run, w->start, w->addr);
    g_free(w);
}

/* MC_ME's request for one core at the end of a mode change */
static void s32r_core_control(void *opaque, unsigned mc_me_index, bool run,
                              bool start, uint32_t addr)
{
    S32RSoCState *s = opaque;
    int core = s32r_core_of_mc_me(s, mc_me_index);
    S32RCoreWork *w;

    s->core_on[core] = run;
    if (start) {
        s->core_start[core] = addr;
        s->core_starts[core]++;
    }
    /* From a running core: the target core changes on its own thread */
    w = g_new(S32RCoreWork, 1);
    *w = (S32RCoreWork) { s, core, run, start, addr };
    async_run_on_cpu(CPU(s->cpu[core]), s32r_core_work,
                     RUN_ON_CPU_HOST_PTR(w));
}

static void s32r_soc_boot(S32RSoCState *s)
{
    const S32RSoCInfo *info = S32R_SOC_GET_CLASS(s)->info;
    const S32RCore *core = &info->cores[s->boot_core];
    CPUState *cs;
    uint32_t start = 0;
    bool vle = false;
    int i;

    s->booted = false;
    s->boot_address = 0;
    s->boot_vle = false;
    for (i = 0; i < info->num_cores; i++) {
        cpu_reset(CPU(s->cpu[i]));
        CPU(s->cpu[i])->halted = 1;
        s->core_on[i] = false;
        s->core_start[i] = 0;
        s->core_starts[i] = 0;
    }

    for (i = 0; i < info->num_boot_locations; i++) {
        hwaddr loc = info->boot_locations[i];
        uint16_t rchw = s32r_ldl(loc) >> 16;

        if ((rchw & RCHW_BOOT_ID) == RCHW_BOOT_ID_OK) {
            vle = rchw & RCHW_VLE;
            start = s32r_ldl(loc + RCHW_START);
            break;
        }
    }

    if (i < info->num_boot_locations) {
        if (!vle) {
            warn_report_once("%s: the boot location at 0x%" HWADDR_PRIx
                             " has RCHW[VLE] = 0, but %s executes VLE "
                             "code only", info->name,
                             info->boot_locations[i], core->name);
        }
    } else if (s->kernel_entry != S32R_NO_KERNEL_ENTRY) {
        start = s->kernel_entry;
        vle = true;
        warn_report_once("%s: no boot location holds a valid RCHW; "
                         "starting %s at the -kernel entry point "
                         "0x%08" PRIx32, info->name, core->name, start);
    } else {
        warn_report_once("%s: no boot location holds a valid RCHW: every "
                         "core stays halted (the BAM is not modelled)",
                         info->name);
        return;
    }

    cs = CPU(s->cpu[s->boot_core]);
    s->cpu[s->boot_core]->env.nip = start;
    cs->halted = 0;
    s->core_on[s->boot_core] = true;
    s->core_start[s->boot_core] = start;
    s->core_starts[s->boot_core] = 1;
    s32r_mc_me_boot(&s->mc_me, core->mc_me_core - 1, start);
    s->booted = true;
    s->boot_address = start;
    s->boot_vle = vle;
}

/*
 * The boot runs in the exit phase: by then every device has taken its
 * reset values and the ROM loader has filled the flash.
 */
static void s32r_soc_reset_exit(Object *obj, ResetType type)
{
    S32RSoCState *s = S32R_SOC(obj);

    if (s->cpu[0]) {
        s32r_soc_boot(s);
    }
}

static void s32r_get_core_running(Object *obj, Visitor *v, const char *name,
                                  void *opaque, Error **errp)
{
    bool on = S32R_SOC(obj)->core_on[(uintptr_t)opaque];

    visit_type_bool(v, name, &on, errp);
}

static void s32r_get_core_start(Object *obj, Visitor *v, const char *name,
                                void *opaque, Error **errp)
{
    uint32_t addr = S32R_SOC(obj)->core_start[(uintptr_t)opaque];

    visit_type_uint32(v, name, &addr, errp);
}

static void s32r_get_core_starts(Object *obj, Visitor *v, const char *name,
                                 void *opaque, Error **errp)
{
    uint32_t n = S32R_SOC(obj)->core_starts[(uintptr_t)opaque];

    visit_type_uint32(v, name, &n, errp);
}

static bool s32r_get_booted(Object *obj, Error **errp)
{
    return S32R_SOC(obj)->booted;
}

static bool s32r_get_boot_vle(Object *obj, Error **errp)
{
    return S32R_SOC(obj)->boot_vle;
}

static void s32r_get_boot_address(Object *obj, Visitor *v, const char *name,
                                  void *opaque, Error **errp)
{
    uint32_t addr = S32R_SOC(obj)->boot_address;

    visit_type_uint32(v, name, &addr, errp);
}

static void s32r_soc_init(Object *obj)
{
    S32RSoCState *s = S32R_SOC(obj);
    const S32RSoCInfo *info = S32R_SOC_GET_CLASS(obj)->info;

    s->kernel_entry = S32R_NO_KERNEL_ENTRY;
    s->boot_core = info->boot_core;
    object_initialize_child(obj, "mc_me", &s->mc_me, TYPE_S32R_MC_ME);
}

static bool s32r_soc_realize_cpus(S32RSoCState *s, Error **errp)
{
    const S32RSoCInfo *info = S32R_SOC_GET_CLASS(s)->info;
    Object *obj = OBJECT(s);
    int i;

    for (i = 0; i < info->num_cores; i++) {
        g_autofree char *name = g_strdup_printf("cpu%d", i);
        g_autofree char *run = g_strdup_printf("core%d-running", i);
        g_autofree char *start = g_strdup_printf("core%d-start", i);
        g_autofree char *starts = g_strdup_printf("core%d-starts", i);
        Object *cpuobj = object_new(info->cores[i].cpu_type);

        object_property_add_child(obj, name, cpuobj);
        object_unref(cpuobj);
        if (!qdev_realize(DEVICE(cpuobj), NULL, errp)) {
            return false;
        }
        s->cpu[i] = POWERPC_CPU(cpuobj);

        object_property_add(obj, run, "bool", &bool_type_info,
                            s32r_get_core_running, NULL, NULL,
                            (void *)(uintptr_t)i);
        object_property_set_description(obj, run,
            "Whether this core runs (read-only)");
        object_property_add(obj, start, "uint32", &uint32_type_info,
                            s32r_get_core_start, NULL, NULL,
                            (void *)(uintptr_t)i);
        object_property_set_description(obj, start,
            "Address this core last started at (read-only)");
        object_property_add(obj, starts, "uint32", &uint32_type_info,
                            s32r_get_core_starts, NULL, NULL,
                            (void *)(uintptr_t)i);
        object_property_set_description(obj, starts,
            "How often this core started since reset (read-only)");
    }
    return true;
}

static bool s32r_soc_init_rom(S32RSoCState *s, MemoryRegion *mr,
                              const S32RRegion *r, Error **errp)
{
    const S32RSoCInfo *info = S32R_SOC_GET_CLASS(s)->info;
    g_autofree char *name = g_strdup_printf("%s.%s", info->name, r->name);

    if (!memory_region_init_rom(mr, OBJECT(s), name, r->size, errp)) {
        return false;
    }
    /* Erased flash reads as all ones */
    memset(memory_region_get_ram_ptr(mr), 0xff, r->size);
    memory_region_add_subregion(get_system_memory(), r->base, mr);
    return true;
}

static void s32r_soc_realize(DeviceState *dev, Error **errp)
{
    S32RSoCState *s = S32R_SOC(dev);
    const S32RSoCInfo *info = S32R_SOC_GET_CLASS(s)->info;
    MemoryRegion *sysmem = get_system_memory();
    uint32_t mc_me_mask = 0;
    int i;

    if (s->boot_core >= info->num_cores) {
        error_setg(errp, "%s: boot-core must be below %d", info->name,
                   info->num_cores);
        return;
    }
    if (!s32r_soc_realize_cpus(s, errp)) {
        return;
    }

    for (i = 0; i < info->num_roms; i++) {
        if (!s32r_soc_init_rom(s, &s->rom[i], &info->roms[i], errp)) {
            return;
        }
    }
    for (i = 0; i < info->num_mirrors; i++) {
        const S32RMirror *m = &info->mirrors[i];
        g_autofree char *name = g_strdup_printf("%s.%s", info->name,
                                                m->name);

        memory_region_init_alias(&s->mirror[i], OBJECT(s), name,
                                 &s->rom[m->rom], m->offset, m->size);
        memory_region_add_subregion(sysmem, m->base, &s->mirror[i]);
    }

    if (!memory_region_init_ram(&s->sram, OBJECT(s), info->sram.name,
                                info->sram.size, errp)) {
        return;
    }
    memory_region_add_subregion(sysmem, info->sram.base, &s->sram);

    for (i = 0; i < info->num_cores; i++) {
        g_autofree char *name = g_strdup_printf("%s.dmem%d", info->name, i);

        if (!memory_region_init_ram(&s->dmem[i], OBJECT(s), name,
                                    S32R_DMEM_SIZE, errp)) {
            return;
        }
        memory_region_add_subregion(sysmem, info->cores[i].dmem_base,
                                    &s->dmem[i]);
    }

    for (i = 0; i < info->num_cores; i++) {
        mc_me_mask |= BIT(info->cores[i].mc_me_core - 1);
    }
    if (!object_property_set_uint(OBJECT(&s->mc_me), "core-mask",
                                  mc_me_mask, errp) ||
        !sysbus_realize(SYS_BUS_DEVICE(&s->mc_me), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->mc_me), 0, S32R_MC_ME_BASE);
    s32r_mc_me_set_core_control(&s->mc_me, s32r_core_control, s);

    for (i = 0; i < info->num_unimplemented; i++) {
        const S32RRegion *r = &info->unimplemented[i];
        g_autofree char *name = g_strdup_printf("%s.%s", info->name,
                                                r->name);

        create_unimplemented_device(name, r->base, r->size);
    }
}

static const Property s32r_soc_properties[] = {
    DEFINE_PROP_UINT32("boot-core", S32RSoCState, boot_core, 0),
};

static void s32r_soc_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);
    ResettableClass *rc = RESETTABLE_CLASS(oc);

    dc->realize = s32r_soc_realize;
    /* Owns the CPUs and the system memory map: one per machine */
    dc->user_creatable = false;
    rc->phases.exit = s32r_soc_reset_exit;
    device_class_set_props(dc, s32r_soc_properties);

    object_class_property_add_bool(oc, "booted", s32r_get_booted, NULL);
    object_class_property_set_description(oc, "booted",
        "Whether the last reset started the boot core (read-only)");
    object_class_property_add_bool(oc, "boot-vle", s32r_get_boot_vle, NULL);
    object_class_property_set_description(oc, "boot-vle",
        "RCHW[VLE] of the boot location used (read-only)");
    object_class_property_add(oc, "boot-address", "uint32", &uint32_type_info,
                              s32r_get_boot_address, NULL, NULL, NULL);
    object_class_property_set_description(oc, "boot-address",
        "Address the boot core started at (read-only)");
}

static void s32r_soc_chip_class_init(ObjectClass *oc, const void *data)
{
    DEVICE_CLASS(oc)->desc = "NXP S32R radar microcontroller (e200 fork)";
    S32R_SOC_CLASS(oc)->info = data;
}

static const TypeInfo s32r_soc_types[] = {
    {
        .name          = TYPE_S32R_SOC,
        .parent        = TYPE_SYS_BUS_DEVICE,
        .instance_size = sizeof(S32RSoCState),
        .instance_init = s32r_soc_init,
        .class_size    = sizeof(S32RSoCClass),
        .class_init    = s32r_soc_class_init,
        .abstract      = true,
    }, {
        .name          = TYPE_S32R372_SOC,
        .parent        = TYPE_S32R_SOC,
        .class_init    = s32r_soc_chip_class_init,
        .class_data    = &s32r372_info,
    }, {
        .name          = TYPE_S32R274_SOC,
        .parent        = TYPE_S32R_SOC,
        .class_init    = s32r_soc_chip_class_init,
        .class_data    = &s32r274_info,
    },
};

DEFINE_TYPES(s32r_soc_types)
