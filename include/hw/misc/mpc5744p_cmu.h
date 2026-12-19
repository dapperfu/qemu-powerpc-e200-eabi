/*
 * MPC5744P Clock Monitor Unit (CMU)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 * Reference: MPC5744PRM Rev. 6 chapter 26 and 13.7.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_CMU_H
#define HW_MISC_MPC5744P_CMU_H

#include "hw/core/sysbus.h"
#include "hw/core/clock.h"
#include "qom/object.h"

#define TYPE_MPC5744P_CMU "mpc5744p-cmu"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PCMUState, MPC5744P_CMU)

#define MPC5744P_CMU_MMIO_SIZE  0x40

/*
 * Property "index": 0 for CMU_0, which alone has the frequency meter
 * and the XOSC supervisor (Table 13-7).
 * Clocks in: "ircosc" (CLKMT0_RMN, the reference), "xosc" (CLKMN0_RMT,
 * CMU_0 only; no clock while XOSC is off) and "mon" (CLKMN1, the
 * monitored clock; no clock while it is off).
 * GPIO out "fhh", "fll" and "olr": the events to the FCCU.
 */
struct MPC5744PCMUState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    Clock *ircosc;
    Clock *xosc;
    Clock *mon;
    qemu_irq fhh;
    qemu_irq fll;
    qemu_irq olr;
    uint32_t index;

    uint32_t csr;
    uint32_t fdr;
    uint32_t hfrefr;
    uint32_t lfrefr;
    uint32_t isr;
    uint32_t mdr;
};

#endif
