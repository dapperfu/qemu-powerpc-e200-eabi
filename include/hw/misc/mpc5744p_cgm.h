/*
 * MPC5744P Clock Generation Module (MC_CGM), XOSC and PLLDIG
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 * Reference: MPC5744PRM Rev. 6 chapters 13, 25, 27 and 28.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_MPC5744P_CGM_H
#define HW_MISC_MPC5744P_CGM_H

#include "hw/core/sysbus.h"
#include "hw/core/clock.h"
#include "qom/object.h"

#define TYPE_MPC5744P_CGM "mpc5744p-cgm"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PCGMState, MPC5744P_CGM)

/*
 * Four MMIO regions in the 16 KB slot at 0xFFFB0000 (Table 5-1):
 *   0: the MC_CGM registers, 0x700-0x9FF (27.3)
 *   1: XOSC at 0x080 (28.3)
 *   2: PLLDIG at 0x100 (25.5)
 *   3: IRCOSC at 0x000 (29.3)
 */
#define MPC5744P_CGM_OFFSET     0x700
#define MPC5744P_CGM_MMIO_SIZE  0x300
#define MPC5744P_IRCOSC_OFFSET  0x000
#define MPC5744P_XOSC_OFFSET    0x080
#define MPC5744P_PLLDIG_OFFSET  0x100
#define MPC5744P_CGM_SUB_SIZE   0x40

/*
 * Clocks:
 *   "ircosc"      (in)  the 16 MHz IRCOSC
 *   "xosc"        (in)  the crystal on EXTAL/XTAL (40 MHz on the DEVKIT)
 *   "motc-clk"    (out) MOTC_CLK, auxiliary clock 0 divider 0 (Table 13-1)
 *   "sgen-clk"    (out) SGEN_CLK, divider 1
 *   "adc-clk"     (out) ADC_CLK, divider 2
 *   "sys-clk"     (out) the system clock that MC_ME selects
 *   "pbridge-clk" (out) system clock divider 0 (PBRIDGEx_CLK)
 *   "halfsys-clk" (out) HALFSYS_CLK, the system clock / 2 (Table 13-1)
 *   "xosc-clk"    (out) XOSC while MC_ME keeps it running, for CMU_0
 * GPIO out "xosc-irq": XOSC_CTL[I_OSC] & [M_OSC] (Table 7-16 vector 242).
 */
#define MPC5744P_CGM_AC0_NUM_DIV 3

/* System clock selections of MC_ME_<mode>_MC[SYSCLK] (59.3.11) */
#define MPC5744P_SYSCLK_IRCOSC  0x0
#define MPC5744P_SYSCLK_XOSC    0x1
#define MPC5744P_SYSCLK_PLL0    0x2
#define MPC5744P_SYSCLK_PLL1    0x4
#define MPC5744P_SYSCLK_OFF     0xF

/* What a mode configuration asks of the clock sources */
typedef struct MPC5744PClockConfig {
    bool xosc;
    bool pll0;
    bool pll1;
    unsigned sysclk;
} MPC5744PClockConfig;

struct MPC5744PCGMState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    MemoryRegion xosc_mmio;
    MemoryRegion plldig_mmio;
    MemoryRegion ircosc_mmio;
    Clock *ircosc;
    Clock *xosc;
    Clock *ac0[MPC5744P_CGM_AC0_NUM_DIV];
    Clock *sys_clk;
    Clock *pbridge_clk;
    Clock *halfsys_clk;
    Clock *xosc_clk;
    qemu_irq xosc_irq;

    uint32_t regs[MPC5744P_CGM_MMIO_SIZE / 4];
    uint32_t xosc_ctl;
    uint32_t ircosc_ctl;
    uint32_t pll[MPC5744P_CGM_SUB_SIZE / 4];
    /* The sources as the last mode transition left them */
    MPC5744PClockConfig cur;
    /* PLL outputs, fixed when each PLL locked (25.5.3, 25.5.6) */
    uint64_t pll0_phi_hz;
    uint64_t pll0_phi1_hz;
    uint64_t pll1_phi_hz;
    bool powered;           /* past the power-on reset */
};

/*
 * For MC_ME: the virtual time, in ns, until the sources of @cfg that are
 * off now are stable (XOSC_CTL[EOCV] x 512 crystal cycles, then 64
 * reference cycles for each PLL, 25.7.2 and 28.3.1), or -1 if one never
 * will (a PLL without its reference or with reserved divider values).
 */
int64_t mpc5744p_cgm_startup_ns(MPC5744PCGMState *s,
                                const MPC5744PClockConfig *cfg);

/* For MC_ME: the end of a mode transition switches the sources to @cfg */
void mpc5744p_cgm_set_config(MPC5744PCGMState *s,
                             const MPC5744PClockConfig *cfg);

/* For MC_ME: SAFE mode entry switches the system clock to IRCOSC */
void mpc5744p_cgm_safe(MPC5744PCGMState *s, const MPC5744PClockConfig *cfg);

/* The reference of PLL0 (AC3) and PLL1 (AC4), for 59.4.4 */
unsigned mpc5744p_cgm_pll0_ref(MPC5744PCGMState *s);
unsigned mpc5744p_cgm_pll1_ref(MPC5744PCGMState *s);
#define MPC5744P_PLL0_REF_IRCOSC    0
#define MPC5744P_PLL0_REF_XOSC      1
#define MPC5744P_PLL1_REF_XOSC      1
#define MPC5744P_PLL1_REF_PLL0      3

#endif
