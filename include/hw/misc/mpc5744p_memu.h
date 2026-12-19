/*
 * MPC5744P Memory Error Management Unit (MEMU)
 *
 * e200 fork only; not an upstream QEMU file and not for upstream
 * (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md, Q10.
 * Reference: MPC5744PRM Rev. 6 chapter 68, 7.12.2 and Table 7-33.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_MEMU_H
#define HW_MISC_MPC5744P_MEMU_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_MPC5744P_MEMU "mpc5744p-memu"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PMEMUState, MPC5744P_MEMU)

#define MPC5744P_MEMU_MMIO_SIZE 0x4000

/* The three reporting blocks (68.1) */
typedef enum MPC5744PMEMUSource {
    MPC5744P_MEMU_SYS_RAM = 0,
    MPC5744P_MEMU_PERIPH_RAM = 1,
    MPC5744P_MEMU_FLASH = 2,
    MPC5744P_MEMU_NUM_SOURCES
} MPC5744PMEMUSource;

/* Correctable reporting table sizes (68.6.5, 68.6.10, 68.6.15) */
#define MPC5744P_MEMU_SYS_RAM_CE    10
#define MPC5744P_MEMU_PERIPH_RAM_CE 2
#define MPC5744P_MEMU_FLASH_CE      20
#define MPC5744P_MEMU_MAX_CE        20
#define MPC5744P_MEMU_MAX_OFLW      3

/*
 * Named GPIO output "ncf", one line per FCCU non-critical fault input
 * (Table 7-33): line 3 * src + kind drives NCF[15 + 3 * src + kind],
 * kind 0 correctable, 1 uncorrectable, 2 overflow (CEO | UCO | EBO).
 */
#define MPC5744P_MEMU_NCF_NAME      "ncf"
#define MPC5744P_MEMU_NUM_NCF       9
#define MPC5744P_MEMU_NCF_BASE      15

struct MPC5744PMEMUState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq ncf[MPC5744P_MEMU_NUM_NCF];

    uint32_t err_flag;
    uint32_t debug;
    uint32_t ce_sts[MPC5744P_MEMU_NUM_SOURCES][MPC5744P_MEMU_MAX_CE];
    uint32_t ce_addr[MPC5744P_MEMU_NUM_SOURCES][MPC5744P_MEMU_MAX_CE];
    uint32_t uce_sts[MPC5744P_MEMU_NUM_SOURCES];
    uint32_t uce_addr[MPC5744P_MEMU_NUM_SOURCES];
    uint32_t oflw[MPC5744P_MEMU_NUM_SOURCES][MPC5744P_MEMU_MAX_OFLW];
};

/*
 * Report one ECC error to the MEMU as an error source of block @src
 * would: the error is entered in the correctable or uncorrectable
 * reporting table unless an identical valid entry exists, or flagged as
 * an overflow if the table is full (68.4, Figure 68-3). @syndrome is the
 * bad bit (BAD_BIT) of a correctable entry; ECC errors pass 0xFF.
 */
void mpc5744p_memu_report(MPC5744PMEMUState *s, MPC5744PMEMUSource src,
                          bool uncorrectable, uint32_t addr,
                          uint32_t syndrome);

#endif
