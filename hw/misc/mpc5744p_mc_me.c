/*
 * MPC5744P Mode Entry Module (MC_ME)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q6.
 *
 * Reference: reference/MPC5744PRM.pdf, Rev. 6, 06/2016, chapter 59. Register
 * map of 59.3: GS 0x000, MCTL 0x004 (reset 0x3000A50F), ME 0x008
 * (0x0000801D), IS 0x00C, IM 0x010, IMTS 0x014, DMTS 0x018, the mode
 * configurations RESET_MC 0x020 to STOP0_MC 0x048, PS0-7 0x060, RUN_PC0-7
 * 0x080, LP_PC0-7 0x0A0, the byte-wide PCTLn at 0x0C0 + n, CS 0x1C0, the
 * 16-bit CCTL0 at 0x1C4 and CADDR0 at 0x1E0.
 *
 * Modelled:
 *   - a mode change is the write of MCTL with KEY 0x5AF0, then with KEY
 *     0xA50F and the same TARGET_MODE (59.4.1). The checks of 59.4.6.2 run
 *     in their order of priority: S_SEA, S_NMA and S_DMA whatever the key,
 *     then S_MRI against the modes of 59.4.2, S_MRIG while SAFE is being
 *     entered and S_MTI while another transition runs. SAFE and RESET
 *     requests, a request for the parent mode (an abort) and a request for
 *     the target itself are always accepted;
 *   - a transition takes the time its clock sources take to start (MC_CGM:
 *     XOSC_CTL[EOCV] and 64 PLL reference cycles). Until then GS[S_MTRANS]
 *     reads 1 and S_CURRENT_MODE the old mode; at the end the sources and
 *     the system clock switch, GS takes the new mode and its configuration
 *     (59.4.3.18), DMTS[PREVIOUS_MODE] the old one, IS[I_MTC] sets and PS0-7
 *     show the peripherals that RUN_PCn/LP_PCn and PCTLn make active. A
 *     transition whose PLL never locks (no reference, reserved dividers)
 *     never ends; software can abort it by requesting the parent mode, or
 *     SAFE or RESET (59.4.6.2);
 *   - the protection of the mode configurations (59.4.4): a write that
 *     breaks a rule is ignored and sets IS[I_ICONF];
 *   - RESET (0000) and destructive RESET (1111) go to MC_RGM as software
 *     reset events; the SAFE request of MC_RGM enters SAFE and sets
 *     IS[I_SAFE] (59.4.6.3), and IMTS[S_SEA] blocks other modes while it
 *     stays (59.4.2.3);
 *   - the interrupts of Table 7-16 (vectors 251-254) from IS and IM;
 *   - a write to CADDR0 during a transition sets IS[I_ICONF_CC].
 * Not modelled, and logged as LOG_UNIMP: HALT0 and STOP0 (the request is
 * ignored and the chip stays in its mode), TEST mode itself (entered, but
 * with nothing to test), progressive clock switching, flash and pad power
 * control, and the clock gating that PS0-7 report: the peripheral models
 * run whatever their status.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/bitops.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "qapi/error.h"
#include "hw/misc/mpc5744p_mc_me.h"
#include "migration/vmstate.h"
#include "system/runstate.h"
#include "trace.h"

#define A_GS        0x000
#define A_MCTL      0x004
#define A_ME        0x008
#define A_IS        0x00C
#define A_IM        0x010
#define A_IMTS      0x014
#define A_DMTS      0x018
#define A_MC        0x020       /* mode n at A_MC + 4 * n */
#define A_MC_END    0x04C
#define A_PS        0x060
#define A_PS_END    0x080
#define A_RUN_PC    0x080
#define A_LP_PC     0x0A0
#define A_PC_END    0x0C0
#define A_PCTL      0x0C0
#define A_PCTL_END  0x1C0
#define A_CS        0x1C0
#define A_CCTL0     0x1C4
#define A_CADDR0    0x1E0

/* GS (59.3.1) */
#define GS_MODE_SHIFT   28
#define GS_MTRANS       0x08000000u
#define GS_RSVD1        0x04000000u     /* "always has the value 1" */
/* The fields of GS that follow the mode configuration */
#define GS_MC_MASK      0x009300FFu

/* Mode configuration fields (59.3.11) */
#define MC_PDO          0x00800000u
#define MC_MVRON        0x00100000u
#define MC_FLAON(v)     extract32(v, 16, 2)
#define MC_PLL1ON       0x00000080u
#define MC_PLL0ON       0x00000040u
#define MC_XOSCON       0x00000020u
#define MC_IRCON        0x00000010u
#define MC_SYSCLK(v)    ((v) & 0xf)
#define MC_RW_MASK      0x709300FFu

#define MCTL_RESET      0x3000A50Fu
#define MCTL_KEY        0x5AF0
#define MCTL_INVKEY     0xA50F
#define ME_RESET        0x0000801Du
#define ME_ALWAYS       0x0000801Du     /* RESET_FUNC, SAFE, DRUN, RUN0, DEST */
#define ME_RW_MASK      0x000005E2u

/* IS and IM bits (59.3.4-59.3.5) */
#define IS_I_ICONF_CC   0x20
#define IS_I_ICONF_CU   0x10
#define IS_I_ICONF      0x08
#define IS_I_IMODE      0x04
#define IS_I_SAFE       0x02
#define IS_I_MTC        0x01
#define IS_MASK         0x3F

/* IMTS (59.3.6) */
#define IMTS_S_MRIG     0x20
#define IMTS_S_MTI      0x10
#define IMTS_S_MRI      0x08
#define IMTS_S_DMA      0x04
#define IMTS_S_NMA      0x02
#define IMTS_S_SEA      0x01

/* DMTS (59.3.7) */
#define DMTS_PREV_SHIFT 28
#define DMTS_SMR        0x00010000u
#define DMTS_SCSRC_SC   0x00000800u

#define CS_S_CORE0      0x00000001u
#define CCTL0_VALUE     0x00FE
#define CADDR_MASK      0xFFFFFFFCu

#define RUN_PC_MASK     0x000000FFu
#define LP_PC_MASK      0x00000500u
#define PCTL_MASK       0x7F
#define PCTL_RUN_CFG(v) ((v) & 7)
#define PCTL_LP_CFG(v)  (((v) >> 3) & 7)

/* Reset values of RESET_MC to STOP0_MC (59.3) */
static const uint32_t mc_reset[16] = {
    [MPC5744P_MODE_RESET]    = 0x00130010,
    [MPC5744P_MODE_TEST]     = 0x00130010,
    [MPC5744P_MODE_SAFE]     = 0x00930010,
    [MPC5744P_MODE_DRUN]     = 0x00130010,
    [MPC5744P_MODE_RUN0]     = 0x00130010,
    [MPC5744P_MODE_RUN0 + 1] = 0x00130010,
    [MPC5744P_MODE_RUN0 + 2] = 0x00130010,
    [MPC5744P_MODE_RUN3]     = 0x00130010,
    [MPC5744P_MODE_HALT0]    = 0x00120010,
    [MPC5744P_MODE_STOP0]    = 0x00110010,
};

/* The PCTLn of 59.3.27-59.3.57; no other peripheral has one */
static const uint8_t mc_me_pctls[] = {
    9, 11, 12, 30, 36, 38, 77, 78, 79, 91, 98, 99, 104, 107, 124, 126,
    137, 141, 144, 146, 204, 208, 209, 214, 235, 237, 239, 245, 247, 251,
    255,
};

static bool mc_me_mode_exists(unsigned mode)
{
    return mode <= MPC5744P_MODE_HALT0 || mode == MPC5744P_MODE_STOP0 ||
           mode == MPC5744P_MODE_RESET_DEST;
}

static bool mc_me_is_run(unsigned mode)
{
    return mode >= MPC5744P_MODE_RUN0 && mode <= MPC5744P_MODE_RUN3;
}

/* 59.4.2: the modes each mode may be left for by software */
static bool mc_me_valid_target(unsigned cur, unsigned target)
{
    switch (target) {
    case MPC5744P_MODE_RESET:
    case MPC5744P_MODE_RESET_DEST:
        return cur != MPC5744P_MODE_RESET;
    case MPC5744P_MODE_SAFE:
        return cur != MPC5744P_MODE_RESET;
    case MPC5744P_MODE_TEST:
        return cur == MPC5744P_MODE_DRUN || cur == MPC5744P_MODE_TEST;
    case MPC5744P_MODE_DRUN:
        return cur == MPC5744P_MODE_DRUN || cur == MPC5744P_MODE_SAFE ||
               cur == MPC5744P_MODE_TEST || mc_me_is_run(cur);
    case MPC5744P_MODE_HALT0:
    case MPC5744P_MODE_STOP0:
        return mc_me_is_run(cur);
    default:
        return cur == MPC5744P_MODE_DRUN || mc_me_is_run(cur);
    }
}

static void mc_me_update_irq(MPC5744PMCMEState *s)
{
    uint32_t pend = s->is & s->im;

    qemu_set_irq(s->irq[0], !!(pend & IS_I_SAFE));
    qemu_set_irq(s->irq[1], !!(pend & IS_I_MTC));
    qemu_set_irq(s->irq[2], !!(pend & IS_I_IMODE));
    qemu_set_irq(s->irq[3],
                 !!(pend & (IS_I_ICONF | IS_I_ICONF_CU | IS_I_ICONF_CC)));
}

static MPC5744PClockConfig mc_me_clocks(uint32_t mc)
{
    return (MPC5744PClockConfig) {
        .xosc = mc & MC_XOSCON,
        .pll0 = mc & MC_PLL0ON,
        .pll1 = mc & MC_PLL1ON,
        .sysclk = MC_SYSCLK(mc),
    };
}

static void mc_me_update_ps(MPC5744PMCMEState *s)
{
    unsigned mode = s->cur_mode;
    bool lp = mode == MPC5744P_MODE_HALT0 || mode == MPC5744P_MODE_STOP0;
    int i;

    memset(s->ps, 0, sizeof(s->ps));
    for (i = 0; i < ARRAY_SIZE(mc_me_pctls); i++) {
        unsigned n = mc_me_pctls[i];
        uint8_t pctl = s->pctl[n];
        uint32_t pc = lp ? s->lp_pc[PCTL_LP_CFG(pctl)]
                         : s->run_pc[PCTL_RUN_CFG(pctl)];

        if (pc & BIT(mode)) {
            s->ps[n / 32] |= BIT(n % 32);
        }
    }
}

static void mc_me_complete(MPC5744PMCMEState *s)
{
    unsigned mode = s->target_mode;
    MPC5744PClockConfig cfg = mc_me_clocks(s->mc[mode]);

    trace_mpc5744p_mc_me_enter(mode);
    if (mode == MPC5744P_MODE_SAFE && s->safe_req) {
        mpc5744p_cgm_safe(s->cgm, &cfg);
    } else {
        mpc5744p_cgm_set_config(s->cgm, &cfg);
    }
    s->prev_mode = s->cur_mode;
    s->cur_mode = mode;
    s->cur_mc = s->mc[mode];
    s->mtrans = false;
    s->is |= IS_I_MTC;
    if (mode == MPC5744P_MODE_TEST) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p-mc-me: TEST mode is entered "
                      "but has no effect\n");
    }
    mc_me_update_ps(s);
    mc_me_update_irq(s);
}

static void mc_me_timer(void *opaque)
{
    mc_me_complete(opaque);
}

/* Start a valid transition to @mode */
static void mc_me_start(MPC5744PMCMEState *s, unsigned mode)
{
    MPC5744PClockConfig cfg = mc_me_clocks(s->mc[mode]);
    int64_t ns;

    trace_mpc5744p_mc_me_request(s->cur_mode, mode);
    s->mctl = (mode << 28) | MCTL_INVKEY;
    if (mode == MPC5744P_MODE_RESET || mode == MPC5744P_MODE_RESET_DEST) {
        qemu_irq line = mode == MPC5744P_MODE_RESET ? s->reset_func
                                                    : s->reset_dest;

        /* Without MC_RGM, reset the machine directly (59.4.3.1) */
        if (line) {
            qemu_irq_pulse(line);
        } else {
            qemu_system_reset_request(SHUTDOWN_CAUSE_GUEST_RESET);
        }
        return;
    }
    if (mode == MPC5744P_MODE_HALT0 || mode == MPC5744P_MODE_STOP0) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p-mc-me: %s is not modelled; the "
                      "chip stays in mode %u\n",
                      mode == MPC5744P_MODE_HALT0 ? "HALT0" : "STOP0",
                      s->cur_mode);
        s->mctl = (s->cur_mode << 28) | MCTL_INVKEY;
        return;
    }
    timer_del(s->timer);
    if (!s->mtrans) {
        s->parent_mode = s->cur_mode;
    }
    s->target_mode = mode;
    s->mtrans = true;
    /* SAFE needs only IRCOSC, already running (59.4.3.18) */
    ns = mpc5744p_cgm_startup_ns(s->cgm, &cfg);
    if (ns < 0) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-mc-me: a clock source of "
                      "mode %u never becomes stable; the transition does "
                      "not end\n", mode);
        return;
    }
    if (ns == 0) {
        mc_me_complete(s);
        return;
    }
    timer_mod(s->timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + ns);
}

static void mc_me_invalid(MPC5744PMCMEState *s, uint32_t why)
{
    s->imts |= why;
    s->is |= IS_I_IMODE;
    mc_me_update_irq(s);
}

static void mc_me_write_mctl(MPC5744PMCMEState *s, uint32_t val)
{
    unsigned mode = val >> 28;
    uint16_t key = val & 0xffff;
    bool reset_or_safe = mode == MPC5744P_MODE_RESET ||
                         mode == MPC5744P_MODE_RESET_DEST ||
                         mode == MPC5744P_MODE_SAFE;

    if (key != MCTL_KEY && key != MCTL_INVKEY) {
        s->key_ok = false;
        return;     /* "Any write ... different from the keys is ignored" */
    }
    if (s->safe_req && s->cur_mode == MPC5744P_MODE_SAFE && !reset_or_safe) {
        s->key_ok = false;
        mc_me_invalid(s, IMTS_S_SEA);
        return;
    }
    if (!mc_me_mode_exists(mode)) {
        s->key_ok = false;
        mc_me_invalid(s, IMTS_S_NMA);
        return;
    }
    if (!(s->me & BIT(mode))) {
        s->key_ok = false;
        mc_me_invalid(s, IMTS_S_DMA);
        return;
    }
    if (key == MCTL_KEY) {
        s->mctl = (val & 0xf0000000u) | MCTL_INVKEY;
        s->key_ok = true;
        return;
    }
    if (!s->key_ok || mode != s->mctl >> 28) {
        s->key_ok = false;
        return;
    }
    s->key_ok = false;
    if (s->mtrans && !reset_or_safe && mode != s->target_mode &&
        mode != s->parent_mode) {
        mc_me_invalid(s, s->target_mode == MPC5744P_MODE_SAFE ?
                         IMTS_S_MRIG : IMTS_S_MTI);
        return;
    }
    if (!(s->mtrans && mode == s->parent_mode) &&
        !mc_me_valid_target(s->cur_mode, mode)) {
        mc_me_invalid(s, IMTS_S_MRI);
        return;
    }
    if (!s->mode_requested) {
        s->mode_requested = true;
        qemu_set_irq(s->mode_requested_irq, 1);
    }
    mc_me_start(s, mode);
}

/* 59.4.4: may @mode take the configuration @val? */
static bool mc_me_mc_valid(MPC5744PMCMEState *s, unsigned mode, uint32_t val)
{
    unsigned sysclk = MC_SYSCLK(val);
    unsigned ref0 = mpc5744p_cgm_pll0_ref(s->cgm);
    unsigned ref1 = mpc5744p_cgm_pll1_ref(s->cgm);

    switch (sysclk) {
    case MPC5744P_SYSCLK_IRCOSC:
        if (!(val & MC_IRCON)) {
            return false;
        }
        break;
    case MPC5744P_SYSCLK_XOSC:
        if (!(val & MC_XOSCON)) {
            return false;
        }
        break;
    case MPC5744P_SYSCLK_PLL0:
        if (!(val & MC_PLL0ON)) {
            return false;
        }
        break;
    case MPC5744P_SYSCLK_PLL1:
        if (!(val & MC_PLL1ON)) {
            return false;
        }
        break;
    case MPC5744P_SYSCLK_OFF:
        if (mode != MPC5744P_MODE_TEST) {
            return false;
        }
        break;
    default:
        return false;
    }
    if (val & MC_PLL0ON) {
        if (ref0 == MPC5744P_PLL0_REF_IRCOSC && !(val & MC_IRCON)) {
            return false;
        }
        if (ref0 == MPC5744P_PLL0_REF_XOSC && !(val & MC_XOSCON)) {
            return false;
        }
    }
    if (val & MC_PLL1ON) {
        if (ref1 == MPC5744P_PLL1_REF_XOSC && !(val & MC_XOSCON)) {
            return false;
        }
        if (ref1 == MPC5744P_PLL1_REF_PLL0 && !(val & MC_PLL0ON)) {
            return false;
        }
    }
    return MC_FLAON(val) != 0;
}

static uint32_t mc_me_gs(MPC5744PMCMEState *s)
{
    return (s->cur_mode << GS_MODE_SHIFT) | (s->mtrans ? GS_MTRANS : 0) |
           GS_RSVD1 | (s->cur_mc & GS_MC_MASK);
}

static uint32_t mc_me_read32(MPC5744PMCMEState *s, hwaddr addr)
{
    switch (addr) {
    case A_GS:
        return mc_me_gs(s);
    case A_MCTL:
        return (s->mctl & 0xf0000000u) | MCTL_INVKEY;
    case A_ME:
        return s->me;
    case A_IS:
        return s->is;
    case A_IM:
        return s->im;
    case A_IMTS:
        return s->imts;
    case A_DMTS:
        return (s->prev_mode << DMTS_PREV_SHIFT) |
               (s->safe_req ? DMTS_SMR : 0) |
               (s->mtrans ? DMTS_SCSRC_SC : 0);
    case A_CS:
        return CS_S_CORE0;
    case A_CCTL0:
        return CCTL0_VALUE << 16;
    case A_CADDR0:
        return s->caddr;
    }
    if (addr >= A_MC && addr < A_MC_END) {
        return s->mc[(addr - A_MC) / 4];
    }
    if (addr >= A_PS && addr < A_PS_END) {
        return s->ps[(addr - A_PS) / 4];
    }
    if (addr >= A_RUN_PC && addr < A_LP_PC) {
        return s->run_pc[(addr - A_RUN_PC) / 4];
    }
    if (addr >= A_LP_PC && addr < A_PC_END) {
        return s->lp_pc[(addr - A_LP_PC) / 4];
    }
    return 0;
}

static uint64_t mc_me_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PMCMEState *s = opaque;
    uint64_t val = 0;
    unsigned i;

    if (addr >= A_PCTL && addr < A_PCTL_END) {
        for (i = 0; i < size; i++) {
            val = (val << 8) | s->pctl[addr + i - A_PCTL];
        }
    } else {
        val = extract32(mc_me_read32(s, addr & ~3),
                        (4 - size - (addr & 3)) * 8, size * 8);
    }
    trace_mpc5744p_mc_me_read(addr, val, size);
    return val;
}

static void mc_me_write(void *opaque, hwaddr addr, uint64_t val,
                        unsigned size)
{
    MPC5744PMCMEState *s = opaque;
    unsigned i;

    trace_mpc5744p_mc_me_write(addr, val, size);
    if (addr >= A_PCTL && addr < A_PCTL_END) {
        for (i = 0; i < size; i++) {
            s->pctl[addr + i - A_PCTL] = (val >> (8 * (size - 1 - i))) &
                                         PCTL_MASK;
        }
        return;
    }
    if (size != 4) {
        /* MCTL and the MC registers take no byte or half-word write */
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-mc-me: %u byte write at "
                      "0x%" HWADDR_PRIx " ignored\n", size, addr);
        return;
    }
    switch (addr) {
    case A_MCTL:
        mc_me_write_mctl(s, val);
        return;
    case A_ME:
        s->me = (val & ME_RW_MASK) | ME_ALWAYS;
        return;
    case A_IS:
        s->is &= ~(val & IS_MASK);
        /* I_SAFE stays while the SAFE request does (59.4.6.3) */
        if (s->safe_req) {
            s->is |= IS_I_SAFE;
        }
        mc_me_update_irq(s);
        return;
    case A_IM:
        s->im = val & IS_MASK;
        mc_me_update_irq(s);
        return;
    case A_IMTS:
        s->imts &= ~val;
        return;
    case A_CADDR0:
        if (s->mtrans) {
            s->is |= IS_I_ICONF_CC;
            mc_me_update_irq(s);
            return;
        }
        s->caddr = val & CADDR_MASK;
        return;
    }
    if (addr >= A_MC && addr < A_MC_END) {
        unsigned mode = (addr - A_MC) / 4;

        if (mode == MPC5744P_MODE_RESET || !mc_me_mode_exists(mode)) {
            goto ro;
        }
        if (!mc_me_mc_valid(s, mode, val)) {
            s->is |= IS_I_ICONF;
            mc_me_update_irq(s);
            return;
        }
        s->mc[mode] = val & MC_RW_MASK;
        return;
    }
    if (addr >= A_RUN_PC && addr < A_LP_PC) {
        s->run_pc[(addr - A_RUN_PC) / 4] = val & RUN_PC_MASK;
        return;
    }
    if (addr >= A_LP_PC && addr < A_PC_END) {
        s->lp_pc[(addr - A_LP_PC) / 4] = val & LP_PC_MASK;
        return;
    }
ro:
    qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-mc-me: write to read-only or "
                  "reserved offset 0x%" HWADDR_PRIx "\n", addr);
}

static const MemoryRegionOps mc_me_ops = {
    .read = mc_me_read,
    .write = mc_me_write,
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

/* The hardware SAFE request of MC_RGM (59.4.2.3, 59.4.6.3) */
static void mc_me_safe_request(void *opaque, int n, int level)
{
    MPC5744PMCMEState *s = opaque;

    if (level && !s->safe_req) {
        s->safe_req = true;
        s->is |= IS_I_SAFE;
        s->mctl = (MPC5744P_MODE_SAFE << 28) | MCTL_INVKEY;
        mc_me_start(s, MPC5744P_MODE_SAFE);
        mc_me_update_irq(s);
    } else if (!level) {
        s->safe_req = false;
    }
}

static void mc_me_reset_hold(Object *obj, ResetType type)
{
    MPC5744PMCMEState *s = MPC5744P_MC_ME(obj);

    timer_del(s->timer);
    s->mctl = MCTL_RESET;
    s->me = ME_RESET;
    s->is = 0;
    s->im = 0;
    s->imts = 0;
    memcpy(s->mc, mc_reset, sizeof(s->mc));
    memset(s->run_pc, 0, sizeof(s->run_pc));
    memset(s->lp_pc, 0, sizeof(s->lp_pc));
    memset(s->pctl, 0, sizeof(s->pctl));
    s->caddr = 0;
    s->key_ok = false;
    s->safe_req = false;
    s->mode_requested = false;
    /* At the end of the reset sequence the chip is in DRUN (59.4.2.2) */
    s->prev_mode = MPC5744P_MODE_RESET;
    s->cur_mode = s->target_mode = s->parent_mode = MPC5744P_MODE_DRUN;
    s->cur_mc = s->mc[MPC5744P_MODE_DRUN];
    s->mtrans = false;
    mc_me_update_ps(s);
}

static void mc_me_reset_exit(Object *obj, ResetType type)
{
    MPC5744PMCMEState *s = MPC5744P_MC_ME(obj);

    mc_me_update_irq(s);
    qemu_set_irq(s->mode_requested_irq, 0);
}

static void mc_me_init(Object *obj)
{
    MPC5744PMCMEState *s = MPC5744P_MC_ME(obj);
    int i;

    memory_region_init_io(&s->mmio, obj, &mc_me_ops, s, TYPE_MPC5744P_MC_ME,
                          MPC5744P_MC_ME_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    for (i = 0; i < MPC5744P_MC_ME_NUM_IRQ; i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq[i]);
    }
    qdev_init_gpio_in_named(DEVICE(obj), mc_me_safe_request,
                            "safe-request", 1);
    qdev_init_gpio_out_named(DEVICE(obj), &s->reset_func, "reset-func", 1);
    qdev_init_gpio_out_named(DEVICE(obj), &s->reset_dest, "reset-dest", 1);
    qdev_init_gpio_out_named(DEVICE(obj), &s->mode_requested_irq,
                             "mode-requested", 1);
    s->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, mc_me_timer, s);
}

static void mc_me_realize(DeviceState *dev, Error **errp)
{
    MPC5744PMCMEState *s = MPC5744P_MC_ME(dev);

    if (!s->cgm) {
        error_setg(errp, "mpc5744p-mc-me: the 'cgm' link is not set");
    }
}

static const Property mc_me_properties[] = {
    DEFINE_PROP_LINK("cgm", MPC5744PMCMEState, cgm, TYPE_MPC5744P_CGM,
                     MPC5744PCGMState *),
};

static const VMStateDescription vmstate_mc_me = {
    .name = TYPE_MPC5744P_MC_ME,
    .version_id = 2,
    .minimum_version_id = 2,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(mctl, MPC5744PMCMEState),
        VMSTATE_UINT32(me, MPC5744PMCMEState),
        VMSTATE_UINT32(is, MPC5744PMCMEState),
        VMSTATE_UINT32(im, MPC5744PMCMEState),
        VMSTATE_UINT32(imts, MPC5744PMCMEState),
        VMSTATE_UINT32_ARRAY(mc, MPC5744PMCMEState, 16),
        VMSTATE_UINT32_ARRAY(run_pc, MPC5744PMCMEState, 8),
        VMSTATE_UINT32_ARRAY(lp_pc, MPC5744PMCMEState, 8),
        VMSTATE_UINT8_ARRAY(pctl, MPC5744PMCMEState,
                            MPC5744P_MC_ME_NUM_PCTL),
        VMSTATE_UINT32_ARRAY(ps, MPC5744PMCMEState, 8),
        VMSTATE_UINT32(caddr, MPC5744PMCMEState),
        VMSTATE_UINT32(cur_mc, MPC5744PMCMEState),
        VMSTATE_UINT32(cur_mode, MPC5744PMCMEState),
        VMSTATE_UINT32(prev_mode, MPC5744PMCMEState),
        VMSTATE_UINT32(target_mode, MPC5744PMCMEState),
        VMSTATE_UINT32(parent_mode, MPC5744PMCMEState),
        VMSTATE_BOOL(mtrans, MPC5744PMCMEState),
        VMSTATE_BOOL(key_ok, MPC5744PMCMEState),
        VMSTATE_BOOL(mode_requested, MPC5744PMCMEState),
        VMSTATE_BOOL(safe_req, MPC5744PMCMEState),
        VMSTATE_TIMER_PTR(timer, MPC5744PMCMEState),
        VMSTATE_END_OF_LIST()
    },
};

static void mc_me_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "MPC5744P mode entry module (e200 fork)";
    dc->realize = mc_me_realize;
    dc->vmsd = &vmstate_mc_me;
    device_class_set_props(dc, mc_me_properties);
    rc->phases.hold = mc_me_reset_hold;
    rc->phases.exit = mc_me_reset_exit;
}

static const TypeInfo mc_me_info = {
    .name          = TYPE_MPC5744P_MC_ME,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PMCMEState),
    .instance_init = mc_me_init,
    .class_init    = mc_me_class_init,
};

static void mc_me_register_types(void)
{
    type_register_static(&mc_me_info);
}

type_init(mc_me_register_types)
