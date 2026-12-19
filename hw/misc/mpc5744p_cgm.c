/*
 * MPC5744P Clock Generation Module (MC_CGM), IRCOSC, XOSC and PLLDIG
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU.
 *
 * Reference: reference/MPC5744PRM.pdf
 * Revision: Rev. 6, 06/2016
 * Section: 27.3 (MC_CGM), 29.3.1 (IRCOSC_CTL), 25.5 and 25.7.2
 * (PLLDIG), 28.3.1 (XOSC_CTL),
 * 13.4-13.5 (default clocks, PLL and XOSC reset values, PLL bring-up),
 * 59.4.3.13 (system clock switching)
 * Table: 13-1 (MOTC_CLK, SGEN_CLK and ADC_CLK come from auxiliary clock 0
 * dividers 0, 1 and 2), 13-4 and 13-5 (reset values)
 * Implementation notes:
 *   - Auxiliary clock 0: SELCTL picks IRCOSC, XOSC, PLL0 PHI or PLL1 PHI
 *     (27.3.13), and each divider gives source / (DIV + 1) while DE is
 *     set, no clock while it is clear. All three dividers reset with DE
 *     clear (27.3.15-27.3.17), so MOTC_CLK, SGEN_CLK and ADC_CLK are off
 *     until software turns them on. A source that is off gives no clock.
 *   - "If DE is set to 0 ..., any write access to the DIV field is
 *     ignored": a write that leaves DE clear keeps the old DIV; a write
 *     that sets DE loads DIV with it. Byte and half-word writes to a
 *     divider "will not be loaded"; they are dropped without an error.
 *   - The clock sources are switched by MC_ME (25.8, 59.4.3.7): MC_ME
 *     asks how long the sources of a mode take to start and switches
 *     them when its transition ends. XOSC is stable after XOSC_CTL[EOCV]
 *     x 512 crystal cycles, when I_OSC sets (28.3.1); a PLL locks 64
 *     cycles of its input clock after it is switched on (25.7.2). PLL0
 *     takes its reference from AC3 (IRCOSC or XOSC), PLL1 from AC4 (XOSC
 *     or PLL0 PHI1). A PLL whose reference is off or whose PREDIV, MFD or
 *     RFDPHI is outside the range of 25.5.3/25.5.6 never locks.
 *   - PHI = ref x MFD / (PREDIV x RFDPHI) and PHI1 = ref x MFD / (PREDIV
 *     x RFDPHI1) for PLL0 (Equations 1-2); PHI = ref x (MFD + FRCDIV /
 *     2^12 + 1 / 2^13) / (2 x RFDPHI) for PLL1 with PLL1FD[FDEN] set,
 *     ref x MFD / (2 x RFDPHI) without (Equation 3, 25.5.8). The divider
 *     registers take effect when the PLL is next switched on (25.5.3).
 *   - The system clock follows MC_ME_<mode>_MC[SYSCLK]; SC_SS reports it
 *     with SWTRG 001 after a switch by MC_ME, 100 after SAFE or a reset
 *     and 000 after power-on (27.3.11). System clock divider 0 gives
 *     PBRIDGEx_CLK; it resets to divide by 2 (13.4, 27.3.12). HALFSYS_CLK
 *     is the system clock divided by 2 (Table 13-1).
 *   - IRCOSC_CTL (29.3.1) keeps USER_TRIM and the reserved fields that
 *     "return the previously written value" (bits 7 and 19-23); bit 26
 *     is write-1-to-clear and reads 0 here. The step of a trim, dfTRIM,
 *     is in the Data Sheet and not the manual, so a trim leaves IRCOSC
 *     at 16 MHz and is logged as LOG_UNIMP.
 *   - Not modelled, and logged as LOG_UNIMP: frequency modulation
 *     (PLL1FM[MODEN]; the PLL runs at its nominal frequency), loss of
 *     lock and loss of clock (PLLnSR[LOLF] never sets), a divider change
 *     while the PLL runs (it waits for the next power-up), progressive
 *     clock switching (PCS_*), auxiliary clocks 1, 2, 5, 6, 10 and 11
 *     (stored, no clock output), and the XOSC monitor (XOSC_CTL[MON]).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/bitops.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qapi/visitor.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-clock.h"
#include "hw/misc/mpc5744p_cgm.h"
#include "migration/vmstate.h"
#include "trace.h"

/* Offsets from the MC_CGM base, as in 27.3 */
#define A_PCS_SDUR      0x700
#define A_SC_SS         0x7e4
#define A_SC_DC0        0x7e8
#define A_AC0_SC        0x800
#define A_AC0_SS        0x804
#define A_AC0_DC0       0x808
#define A_AC0_DC2       0x810
#define A_AC3_SC        0x860
#define A_AC3_SS        0x864
#define A_AC4_SC        0x880
#define A_AC4_SS        0x884

#define SC_DC0_RESET    0x80010000u
#define AC4_SC_RESET    0x01000000u
#define SELCTL(v)       extract32(v, 24, 3)
#define SELCTL_MASK     0x07000000u
#define AC3_SELCTL_MASK 0x01000000u
#define AC4_SELCTL_MASK 0x03000000u
#define DC_DE           BIT(31)

/* MC_CGM_SC_SS (27.3.11) */
#define SC_SS_SELSTAT_SHIFT 24
#define SWTRG_POR       0
#define SWTRG_ME        1
#define SWTRG_ME_FAIL   2
#define SWTRG_SAFE      4
#define SC_SS_SWTRG_SHIFT 17

/* XOSC_CTL (28.3.1, Table 13-5) */
#define XOSC_CTL_RESET  0x00300000u
#define XOSC_OSCBYP     BIT(31)
#define XOSC_OSCM       BIT(30)
#define XOSC_MON        BIT(29)
#define XOSC_EOCV(v)    extract32(v, 16, 8)
#define XOSC_M_OSC      BIT(15)
#define XOSC_RSVD_RW    0x00001f00u     /* bits 19-23: stored */
#define XOSC_I_OSC      BIT(7)
#define XOSC_RW_MASK    (XOSC_OSCM | XOSC_MON | 0x00ff0000u | XOSC_M_OSC | \
                         XOSC_RSVD_RW)

/* PLLDIG (25.5), as offsets from its base */
#define A_PLL0CR        0x00
#define A_PLL0SR        0x04
#define A_PLL0DV        0x08
#define A_PLL1CR        0x20
#define A_PLL1SR        0x24
#define A_PLL1DV        0x28
#define A_PLL1FM        0x2c
#define A_PLL1FD        0x30
#define PLLCR_CLKCFG_ON 0x00000300u
#define PLLCR_RW_MASK   0x000000feu     /* bits 24-30; LOLIE and LOCIE */
#define PLLSR_LOCK      BIT(2)
#define PLLSR_LOLF      BIT(3)
#define PLL0DV_MASK     0x783f707fu
#define PLL1DV_MASK     0x003f007fu
#define PLL1FM_MASK     0x7fff7fffu
#define PLL1FM_MODEN    BIT(30)
#define PLL1FD_MASK     0x40030fffu
#define PLL1FD_FDEN     BIT(30)
#define DV_RFDPHI1(v)   extract32(v, 27, 4)
#define DV_RFDPHI(v)    extract32(v, 16, 6)
#define DV_PREDIV(v)    extract32(v, 12, 3)
#define DV_MFD(v)       extract32(v, 0, 7)
#define FD_FRCDIV(v)    extract32(v, 0, 12)
#define PLL_LOCK_CYCLES 64

#define REG(a)          (((a) - MPC5744P_CGM_OFFSET) / 4)
#define PLL(a)          ((a) / 4)

/* DIV is bits 12-15 of DC0 and 11-15 of DC1 and DC2 (MSB-0) */
static const uint32_t cgm_div_mask[MPC5744P_CGM_AC0_NUM_DIV] = {
    0x000f0000, 0x001f0000, 0x001f0000,
};

static uint32_t cgm_merge(uint32_t old, hwaddr a, unsigned size,
                          uint64_t data)
{
    return deposit32(old, (4 - size - (a & 3)) * 8, size * 8, data);
}

static uint64_t cgm_xosc_hz(MPC5744PCGMState *s)
{
    return s->cur.xosc ? clock_get_hz(s->xosc) : 0;
}

/* PLL0 reference (AC3_SC, 27.3.21), if it would run under @cfg */
static uint64_t cgm_pll0_ref_hz(MPC5744PCGMState *s,
                                const MPC5744PClockConfig *cfg)
{
    if (mpc5744p_cgm_pll0_ref(s) == MPC5744P_PLL0_REF_XOSC) {
        return cfg->xosc ? clock_get_hz(s->xosc) : 0;
    }
    return clock_get_hz(s->ircosc);
}

/* PLL0 PHI and PHI1 for its divider register, 0 if reserved values */
static bool cgm_pll0_rates(MPC5744PCGMState *s, uint64_t ref,
                           uint64_t *phi, uint64_t *phi1)
{
    uint32_t dv = s->pll[PLL(A_PLL0DV)];
    unsigned prediv = DV_PREDIV(dv), mfd = DV_MFD(dv);
    unsigned rfdphi = DV_RFDPHI(dv), rfdphi1 = DV_RFDPHI1(dv);

    if (!ref || !prediv || mfd < 8 || !rfdphi) {
        return false;
    }
    *phi = ref * mfd / (prediv * rfdphi);
    /* RFDPHI1 below 4 is reserved: no PHI1, so no PLL1 reference */
    *phi1 = rfdphi1 >= 4 ? ref * mfd / (prediv * rfdphi1) : 0;
    return true;
}

static uint64_t cgm_pll1_ref_hz(MPC5744PCGMState *s,
                                const MPC5744PClockConfig *cfg,
                                uint64_t pll0_phi1)
{
    switch (mpc5744p_cgm_pll1_ref(s)) {
    case MPC5744P_PLL1_REF_XOSC:
        return cfg->xosc ? clock_get_hz(s->xosc) : 0;
    case MPC5744P_PLL1_REF_PLL0:
        return cfg->pll0 ? pll0_phi1 : 0;
    default:
        return 0;       /* 00 and 10 are reserved */
    }
}

static uint64_t cgm_pll1_rate(MPC5744PCGMState *s, uint64_t ref)
{
    uint32_t dv = s->pll[PLL(A_PLL1DV)];
    uint32_t fd = s->pll[PLL(A_PLL1FD)];
    unsigned mfd = DV_MFD(dv), rfdphi = DV_RFDPHI(dv);

    if (!ref || mfd < 16 || mfd > 34 || !rfdphi) {
        return 0;
    }
    if (fd & PLL1FD_FDEN) {
        /* (MFD + FRCDIV / 2^12 + 1 / 2^13) in units of 2^-13 */
        uint64_t m = mfd * 8192ULL + FD_FRCDIV(fd) * 2ULL + 1;

        return ref * m / (8192ULL * 2 * rfdphi);
    }
    return ref * mfd / (2ULL * rfdphi);
}

static uint64_t cgm_sysclk_hz(MPC5744PCGMState *s, unsigned sel)
{
    switch (sel) {
    case MPC5744P_SYSCLK_IRCOSC:
        return clock_get_hz(s->ircosc);
    case MPC5744P_SYSCLK_XOSC:
        return cgm_xosc_hz(s);
    case MPC5744P_SYSCLK_PLL0:
        return s->cur.pll0 ? s->pll0_phi_hz : 0;
    case MPC5744P_SYSCLK_PLL1:
        return s->cur.pll1 ? s->pll1_phi_hz : 0;
    default:
        return 0;
    }
}

static void cgm_update(MPC5744PCGMState *s)
{
    uint32_t sc = s->regs[REG(A_AC0_SC)];
    uint32_t dc0 = s->regs[REG(A_SC_DC0)];
    uint64_t sys = cgm_sysclk_hz(s, s->cur.sysclk);
    uint64_t src;
    int i;

    switch (SELCTL(sc)) {
    case 0:
        src = clock_get_hz(s->ircosc);
        break;
    case 1:
        src = cgm_xosc_hz(s);
        break;
    case 2:
        src = s->cur.pll0 ? s->pll0_phi_hz : 0;
        break;
    case 4:
        src = s->cur.pll1 ? s->pll1_phi_hz : 0;
        break;
    default:
        src = 0;        /* 3, 5-7 are reserved (27.3.13) */
        break;
    }
    for (i = 0; i < MPC5744P_CGM_AC0_NUM_DIV; i++) {
        uint32_t dc = s->regs[REG(A_AC0_DC0) + i];
        uint32_t div = extract32(dc, 16, 5) + 1;

        clock_update_hz(s->ac0[i], (dc & DC_DE) ? src / div : 0);
    }
    clock_update_hz(s->sys_clk, sys);
    clock_update_hz(s->halfsys_clk, sys / 2);
    clock_update_hz(s->xosc_clk, cgm_xosc_hz(s));
    clock_update_hz(s->pbridge_clk,
                    (dc0 & DC_DE) ? sys / (extract32(dc0, 16, 6) + 1) : 0);
    qemu_set_irq(s->xosc_irq, (s->xosc_ctl & XOSC_I_OSC) &&
                              (s->xosc_ctl & XOSC_M_OSC));
}

static void cgm_set_sc_ss(MPC5744PCGMState *s, unsigned sel, unsigned trg)
{
    s->regs[REG(A_SC_SS)] = (sel << SC_SS_SELSTAT_SHIFT) |
                            (trg << SC_SS_SWTRG_SHIFT);
    trace_mpc5744p_cgm_sysclk(sel, trg, cgm_sysclk_hz(s, sel));
}

unsigned mpc5744p_cgm_pll0_ref(MPC5744PCGMState *s)
{
    return SELCTL(s->regs[REG(A_AC3_SC)]);
}

unsigned mpc5744p_cgm_pll1_ref(MPC5744PCGMState *s)
{
    return SELCTL(s->regs[REG(A_AC4_SC)]);
}

static int64_t cgm_cycles_ns(uint64_t cycles, uint64_t hz)
{
    return muldiv64(cycles, NANOSECONDS_PER_SECOND, hz);
}

int64_t mpc5744p_cgm_startup_ns(MPC5744PCGMState *s,
                                const MPC5744PClockConfig *cfg)
{
    uint64_t ref, phi, phi1 = 0;
    int64_t ns = 0;

    if (cfg->xosc && !s->cur.xosc && !(s->xosc_ctl & XOSC_OSCBYP)) {
        uint64_t hz = clock_get_hz(s->xosc);

        if (!hz) {
            return -1;
        }
        ns += cgm_cycles_ns(XOSC_EOCV(s->xosc_ctl) * 512ULL, hz);
    }
    if (cfg->pll0) {
        ref = cgm_pll0_ref_hz(s, cfg);
        if (!cgm_pll0_rates(s, ref, &phi, &phi1)) {
            return -1;
        }
        if (!s->cur.pll0) {
            ns += cgm_cycles_ns(PLL_LOCK_CYCLES, ref);
        }
    }
    if (cfg->pll1) {
        ref = cgm_pll1_ref_hz(s, cfg, s->cur.pll0 ? s->pll0_phi1_hz : phi1);
        if (!cgm_pll1_rate(s, ref)) {
            return -1;
        }
        if (!s->cur.pll1) {
            ns += cgm_cycles_ns(PLL_LOCK_CYCLES, ref);
        }
    }
    return ns;
}

static void cgm_set_pll(MPC5744PCGMState *s, int n, bool on)
{
    hwaddr cr = n ? A_PLL1CR : A_PLL0CR;
    hwaddr sr = n ? A_PLL1SR : A_PLL0SR;

    if (on) {
        s->pll[PLL(cr)] |= PLLCR_CLKCFG_ON;
        s->pll[PLL(sr)] |= PLLSR_LOCK;
    } else {
        s->pll[PLL(cr)] &= ~PLLCR_CLKCFG_ON;
        s->pll[PLL(sr)] &= ~PLLSR_LOCK;
    }
}

void mpc5744p_cgm_set_config(MPC5744PCGMState *s,
                             const MPC5744PClockConfig *cfg)
{
    uint64_t ref;

    if (cfg->xosc && !s->cur.xosc) {
        s->xosc_ctl |= XOSC_I_OSC;
    }
    /* The dividers in force are those of the moment the PLL locks */
    if (cfg->pll0 && !s->cur.pll0) {
        ref = cgm_pll0_ref_hz(s, cfg);
        if (!cgm_pll0_rates(s, ref, &s->pll0_phi_hz, &s->pll0_phi1_hz)) {
            s->pll0_phi_hz = s->pll0_phi1_hz = 0;
        }
    }
    if (cfg->pll1 && !s->cur.pll1) {
        ref = cgm_pll1_ref_hz(s, cfg, s->pll0_phi1_hz);
        s->pll1_phi_hz = cgm_pll1_rate(s, ref);
        if (s->pll[PLL(A_PLL1FM)] & PLL1FM_MODEN) {
            qemu_log_mask(LOG_UNIMP, "mpc5744p-cgm: PLL1 frequency "
                          "modulation is not modelled; PLL1 PHI runs at "
                          "its nominal frequency\n");
        }
    }
    s->cur = *cfg;
    cgm_set_pll(s, 0, cfg->pll0);
    cgm_set_pll(s, 1, cfg->pll1);
    cgm_set_sc_ss(s, cfg->sysclk,
                  cgm_sysclk_hz(s, cfg->sysclk) ? SWTRG_ME : SWTRG_ME_FAIL);
    cgm_update(s);
}

void mpc5744p_cgm_safe(MPC5744PCGMState *s, const MPC5744PClockConfig *cfg)
{
    mpc5744p_cgm_set_config(s, cfg);
    cgm_set_sc_ss(s, cfg->sysclk, SWTRG_SAFE);
}

static void cgm_get_sys_clk_hz(Object *obj, Visitor *v, const char *name,
                               void *opaque, Error **errp)
{
    MPC5744PCGMState *s = MPC5744P_CGM(obj);
    uint64_t hz = clock_get_hz(s->sys_clk);

    visit_type_uint64(v, name, &hz, errp);
}

static MemTxResult cgm_read(void *opaque, hwaddr addr, uint64_t *data,
                            unsigned size, MemTxAttrs attrs)
{
    MPC5744PCGMState *s = opaque;
    hwaddr a = addr + MPC5744P_CGM_OFFSET;
    uint32_t val;

    switch (a & ~3) {
    case A_AC0_SS:
        val = s->regs[REG(A_AC0_SC)];
        break;
    case A_AC3_SS:
        val = s->regs[REG(A_AC3_SC)];
        break;
    case A_AC4_SS:
        val = s->regs[REG(A_AC4_SC)];
        break;
    default:
        val = s->regs[REG(a & ~3)];
        break;
    }
    *data = extract32(val, (4 - size - (a & 3)) * 8, size * 8);
    trace_mpc5744p_cgm_read(a, *data, size);
    return MEMTX_OK;
}

static MemTxResult cgm_write(void *opaque, hwaddr addr, uint64_t data,
                             unsigned size, MemTxAttrs attrs)
{
    MPC5744PCGMState *s = opaque;
    hwaddr a = addr + MPC5744P_CGM_OFFSET;
    uint32_t *reg = &s->regs[REG(a & ~3)];
    int i;

    trace_mpc5744p_cgm_write(a, data, size);
    switch (a & ~3) {
    case A_AC0_SC:
        *reg = cgm_merge(*reg, a, size, data) & SELCTL_MASK;
        break;
    case A_AC3_SC:
        /* Table 27 lists it read-only; 13.5.1.4 step 1a writes SELCTL */
        *reg = cgm_merge(*reg, a, size, data) & AC3_SELCTL_MASK;
        break;
    case A_AC4_SC:
        *reg = cgm_merge(*reg, a, size, data) & AC4_SELCTL_MASK;
        break;
    case A_SC_SS:
    case A_AC0_SS:
    case A_AC3_SS:
    case A_AC4_SS:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-cgm: write to read-only "
                      "register 0x%03" HWADDR_PRIx "\n", a & ~3);
        break;
    case A_SC_DC0:
        if (size == 4) {
            *reg = data & (DC_DE | 0x003f0000);
        }
        break;
    case A_AC0_DC0 ... A_AC0_DC2:
        i = ((a & ~3) - A_AC0_DC0) / 4;
        if (size != 4) {
            break;      /* "the value will not be loaded" (27.3.15) */
        }
        if (data & DC_DE) {
            *reg = DC_DE | (data & cgm_div_mask[i]);
        } else {
            *reg &= ~DC_DE;
        }
        break;
    default:
        *reg = cgm_merge(*reg, a, size, data);
        qemu_log_mask(LOG_UNIMP, "mpc5744p-cgm: register 0x%03" HWADDR_PRIx
                      " is stored but not modelled\n", a & ~3);
        break;
    }
    cgm_update(s);
    return MEMTX_OK;
}

static const MemoryRegionOps cgm_ops = {
    .read_with_attrs = cgm_read,
    .write_with_attrs = cgm_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

/* IRCOSC_CTL (29.3.1): USER_TRIM and the read-back reserved fields */
#define IRCOSC_RW_MASK      0x011F1F00
#define IRCOSC_USER_TRIM    0x001F0000

static uint64_t ircosc_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PCGMState *s = opaque;
    uint64_t val = 0;

    if (addr < 4) {
        val = extract32(s->ircosc_ctl, (4 - size - addr) * 8, size * 8);
    }
    trace_mpc5744p_cgm_read(MPC5744P_IRCOSC_OFFSET + addr, val, size);
    return val;
}

static void ircosc_write(void *opaque, hwaddr addr, uint64_t data,
                         unsigned size)
{
    MPC5744PCGMState *s = opaque;
    uint32_t val, mask, old = s->ircosc_ctl;

    trace_mpc5744p_cgm_write(MPC5744P_IRCOSC_OFFSET + addr, data, size);
    if (addr >= 4) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-cgm: IRCOSC offset 0x%02"
                      HWADDR_PRIx " is reserved\n", addr);
        return;
    }
    mask = cgm_merge(0, addr, size, ~0ULL) & IRCOSC_RW_MASK;
    val = cgm_merge(0, addr, size, data);
    s->ircosc_ctl = (s->ircosc_ctl & ~mask) | (val & mask);
    if ((old ^ s->ircosc_ctl) & IRCOSC_USER_TRIM) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p-cgm: IRCOSC_CTL[USER_TRIM] "
                      "does not change the modelled 16 MHz\n");
    }
}

static const MemoryRegionOps ircosc_ops = {
    .read = ircosc_read,
    .write = ircosc_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static uint64_t xosc_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PCGMState *s = opaque;
    uint64_t val = 0;

    if (addr < 4) {
        val = extract32(s->xosc_ctl, (4 - size - addr) * 8, size * 8);
    }
    trace_mpc5744p_cgm_read(MPC5744P_XOSC_OFFSET + addr, val, size);
    return val;
}

static void xosc_write(void *opaque, hwaddr addr, uint64_t data,
                       unsigned size)
{
    MPC5744PCGMState *s = opaque;
    uint32_t val, mask;

    trace_mpc5744p_cgm_write(MPC5744P_XOSC_OFFSET + addr, data, size);
    if (addr >= 4) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-cgm: XOSC offset 0x%02"
                      HWADDR_PRIx " is reserved\n", addr);
        return;
    }
    /* Only the bytes written take part */
    mask = cgm_merge(0, addr, size, ~0ULL);
    val = cgm_merge(0, addr, size, data) & mask;
    s->xosc_ctl = (s->xosc_ctl & ~(mask & XOSC_RW_MASK)) |
                  (val & XOSC_RW_MASK);
    s->xosc_ctl &= ~(val & XOSC_I_OSC);
    /* OSCBYP: "Software can only set this bit" */
    if (val & XOSC_OSCBYP) {
        s->xosc_ctl |= XOSC_OSCBYP;
    }
    if (val & XOSC_MON) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p-cgm: the XOSC clock monitor "
                      "is not modelled\n");
    }
    cgm_update(s);
}

static const MemoryRegionOps xosc_ops = {
    .read = xosc_read,
    .write = xosc_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static uint64_t plldig_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PCGMState *s = opaque;
    uint64_t val = extract32(s->pll[PLL(addr & ~3)],
                             (4 - size - (addr & 3)) * 8, size * 8);

    trace_mpc5744p_cgm_read(MPC5744P_PLLDIG_OFFSET + addr, val, size);
    return val;
}

static void plldig_write(void *opaque, hwaddr addr, uint64_t data,
                         unsigned size)
{
    MPC5744PCGMState *s = opaque;
    uint32_t *reg = &s->pll[PLL(addr & ~3)];
    uint32_t bytes = cgm_merge(0, addr, size, ~0ULL);
    uint32_t val = cgm_merge(0, addr, size, data);
    uint32_t mask;
    bool on;

    trace_mpc5744p_cgm_write(MPC5744P_PLLDIG_OFFSET + addr, data, size);
    switch (addr & ~3) {
    case A_PLL0CR:
    case A_PLL1CR:
        /* CLKCFG: "writes have no effect" (25.5.1) */
        mask = PLLCR_RW_MASK & bytes;
        *reg = (*reg & ~mask) | (val & mask);
        return;
    case A_PLL0SR:
    case A_PLL1SR:
        *reg &= ~(val & bytes & PLLSR_LOLF);
        return;
    case A_PLL0DV:
    case A_PLL1DV:
        mask = ((addr & ~3) == A_PLL0DV ? PLL0DV_MASK : PLL1DV_MASK) &
               bytes;
        on = (addr & ~3) == A_PLL0DV ? s->cur.pll0 : s->cur.pll1;
        if (on && (*reg & mask) != (val & mask)) {
            qemu_log_mask(LOG_UNIMP, "mpc5744p-cgm: PLL%d divider changed "
                          "while the PLL runs; loss of lock is not "
                          "modelled and the change waits for the next "
                          "power-up\n", (addr & ~3) == A_PLL0DV ? 0 : 1);
        }
        *reg = (*reg & ~mask) | (val & mask);
        return;
    case A_PLL1FM:
        mask = PLL1FM_MASK & bytes;
        *reg = (*reg & ~mask) | (val & mask);
        return;
    case A_PLL1FD:
        mask = PLL1FD_MASK & bytes;
        *reg = (*reg & ~mask) | (val & mask);
        return;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-cgm: PLLDIG offset 0x%02"
                      HWADDR_PRIx " is reserved\n", addr);
        return;
    }
}

static const MemoryRegionOps plldig_ops = {
    .read = plldig_read,
    .write = plldig_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void cgm_clock_update(void *opaque, ClockEvent event)
{
    cgm_update(opaque);
}

static void cgm_reset_hold(Object *obj, ResetType type)
{
    MPC5744PCGMState *s = MPC5744P_CGM(obj);

    memset(s->regs, 0, sizeof(s->regs));
    memset(s->pll, 0, sizeof(s->pll));
    s->regs[REG(A_SC_DC0)] = SC_DC0_RESET;
    s->regs[REG(A_AC4_SC)] = AC4_SC_RESET;
    s->xosc_ctl = XOSC_CTL_RESET;
    s->ircosc_ctl = 0;
    s->cur = (MPC5744PClockConfig) { .sysclk = MPC5744P_SYSCLK_IRCOSC };
    s->pll0_phi_hz = s->pll0_phi1_hz = s->pll1_phi_hz = 0;
    cgm_set_sc_ss(s, MPC5744P_SYSCLK_IRCOSC,
                  s->powered ? SWTRG_SAFE : SWTRG_POR);
    s->powered = true;
    cgm_update(s);
}

static void cgm_init(Object *obj)
{
    MPC5744PCGMState *s = MPC5744P_CGM(obj);
    DeviceState *dev = DEVICE(obj);

    memory_region_init_io(&s->mmio, obj, &cgm_ops, s, TYPE_MPC5744P_CGM,
                          MPC5744P_CGM_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    memory_region_init_io(&s->xosc_mmio, obj, &xosc_ops, s,
                          TYPE_MPC5744P_CGM ".xosc", MPC5744P_CGM_SUB_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->xosc_mmio);
    memory_region_init_io(&s->plldig_mmio, obj, &plldig_ops, s,
                          TYPE_MPC5744P_CGM ".plldig", MPC5744P_CGM_SUB_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->plldig_mmio);
    memory_region_init_io(&s->ircosc_mmio, obj, &ircosc_ops, s,
                          TYPE_MPC5744P_CGM ".ircosc", MPC5744P_CGM_SUB_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->ircosc_mmio);
    qdev_init_gpio_out_named(dev, &s->xosc_irq, "xosc-irq", 1);

    s->ircosc = qdev_init_clock_in(dev, "ircosc", cgm_clock_update, s,
                                   ClockUpdate);
    s->xosc = qdev_init_clock_in(dev, "xosc", cgm_clock_update, s,
                                 ClockUpdate);
    s->ac0[0] = qdev_init_clock_out(dev, "motc-clk");
    s->ac0[1] = qdev_init_clock_out(dev, "sgen-clk");
    s->ac0[2] = qdev_init_clock_out(dev, "adc-clk");
    s->sys_clk = qdev_init_clock_out(dev, "sys-clk");
    s->pbridge_clk = qdev_init_clock_out(dev, "pbridge-clk");
    s->halfsys_clk = qdev_init_clock_out(dev, "halfsys-clk");
    s->xosc_clk = qdev_init_clock_out(dev, "xosc-clk");
    object_property_add(obj, "sys-clk-hz", "uint64", NULL,
                        cgm_get_sys_clk_hz, NULL, NULL, NULL);
}

static int cgm_post_load(void *opaque, int version_id)
{
    cgm_update(opaque);
    return 0;
}

static const VMStateDescription vmstate_clock_config = {
    .name = "mpc5744p-clock-config",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(xosc, MPC5744PClockConfig),
        VMSTATE_BOOL(pll0, MPC5744PClockConfig),
        VMSTATE_BOOL(pll1, MPC5744PClockConfig),
        VMSTATE_UINT32(sysclk, MPC5744PClockConfig),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_cgm = {
    .name = TYPE_MPC5744P_CGM,
    .version_id = 3,
    .minimum_version_id = 3,
    .post_load = cgm_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(regs, MPC5744PCGMState,
                             MPC5744P_CGM_MMIO_SIZE / 4),
        VMSTATE_UINT32(xosc_ctl, MPC5744PCGMState),
        VMSTATE_UINT32(ircosc_ctl, MPC5744PCGMState),
        VMSTATE_UINT32_ARRAY(pll, MPC5744PCGMState,
                             MPC5744P_CGM_SUB_SIZE / 4),
        VMSTATE_STRUCT(cur, MPC5744PCGMState, 1, vmstate_clock_config,
                       MPC5744PClockConfig),
        VMSTATE_UINT64(pll0_phi_hz, MPC5744PCGMState),
        VMSTATE_UINT64(pll0_phi1_hz, MPC5744PCGMState),
        VMSTATE_UINT64(pll1_phi_hz, MPC5744PCGMState),
        VMSTATE_BOOL(powered, MPC5744PCGMState),
        VMSTATE_CLOCK(ircosc, MPC5744PCGMState),
        VMSTATE_CLOCK(xosc, MPC5744PCGMState),
        VMSTATE_END_OF_LIST()
    },
};

static void cgm_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "MPC5744P MC_CGM, XOSC and PLLDIG (e200 fork)";
    dc->vmsd = &vmstate_cgm;
    rc->phases.hold = cgm_reset_hold;
}

static const TypeInfo cgm_info = {
    .name          = TYPE_MPC5744P_CGM,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PCGMState),
    .instance_init = cgm_init,
    .class_init    = cgm_class_init,
};

static void cgm_register_types(void)
{
    type_register_static(&cgm_info);
}

type_init(cgm_register_types)
