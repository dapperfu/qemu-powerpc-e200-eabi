/*
 * MPC5744P Fault Collection and Control Unit (FCCU)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU. Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * Reference: MPC5744P RM Addendum Rev. 2 chapter 3 (the FCCU chapter,
 * chapter 69 of MPC5744PRM Rev. 6) and the chip-specific values of
 * Addendum 2.4.12-2.4.14. Registers (Addendum 3.8; 32-bit accesses
 * modelled, narrower writes reach the register zero-extended):
 *   0x000 CTRL           R/W  OPR/OPS operations, DEBUG, filter (3.8.1)
 *   0x004 CTRLK          W    operation keys OP1/OP2/OP31 (3.8.2)
 *   0x008 CFG            R/W* EOUT protocol (3.8.3), reset 0x3F (2.4.14)
 *   0x01C NCF_CFG0..2    R/W* HW/SW recoverable (3.8.4)
 *   0x04C NCFS_CFG0..4   R/W* reset reaction per channel (3.8.5)
 *   0x080 NCF_S0..2      R/W  status, w1c after NCFK (3.8.6)
 *   0x090 NCFK           W    status clear key 0xAB3498FE (3.8.7)
 *   0x094 NCF_E0..2      R/W* enable (3.8.8)
 *   0x0A4 NCF_TOE0..2    R/W* alarm (timeout) enable (3.8.9)
 *   0x0B4 NCF_TO         R/W* alarm timeout in CLKSAFE periods (3.8.10)
 *   0x0B8 CFG_TO         R/W  configuration watchdog, not in CONFIG (3.8.11)
 *   0x0BC EINOUT         R/W  EOUT test levels, EIN (3.8.12)
 *   0x0C0 STAT           R    state snapshot taken by OP3 (3.8.13)
 *   0x0C4 N2AF_STATUS    R    freeze status (3.8.14-3.8.17)
 *   0x0C8 A2FF_STATUS
 *   0x0CC N2FF_STATUS
 *   0x0D0 F2A_STATUS
 *   0x0DC NCFF           W    fake fault injection (3.8.18)
 *   0x0E0 IRQ_STAT       R/W  CFG_TO_STAT w1c, ALRM_STAT, NMI_STAT (3.8.19)
 *   0x0E4 IRQ_EN         R/W  CFG_TO_IEN (3.8.20)
 *   0x0E8 XTMR           R    timer value taken by OP17/OP19 (3.8.21)
 *   0x0EC MCS            R    reads zero; MC_ME mode capture not modelled
 *   0x0F0 TRANS_LOCK     W    0xBC unlocks, supervisor only (3.8.23)
 *   0x0F4 PERMNT_LOCK    W    0xFF locks until reset (3.8.24)
 *   0x0F8 DELTA_T        R/W* bistable T_min = 250 us + DELTA_T us (3.8.25)
 *   0x0FC IRQ_ALARM_EN0..2 R/W* (3.8.26)
 *   0x10C NMI_EN0..2     R/W* (3.8.27)
 *   0x11C EOUT_SIG_EN0..2 R/W* (3.8.28)
 * R/W* registers are configuration registers: writable only in CONFIG
 * state (transfer error otherwise), reset to their reset values by a
 * configuration-state timeout (3.8.29).
 *
 * CLKSAFE is IRCOSC, taken as exactly 16 MHz. The NCF glitch filter,
 * Debug mode, the slow EOUT switching mode (transitions are immediate)
 * and FOSU are not modelled.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/bitops.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "hw/misc/mpc5744p_fccu.h"
#include "migration/vmstate.h"

#define A_CTRL          0x000
#define A_CTRLK         0x004
#define A_CFG           0x008
#define A_NCF_CFG0      0x01C
#define A_NCFS_CFG0     0x04C
#define A_NCF_S0        0x080
#define A_NCFK          0x090
#define A_NCF_E0        0x094
#define A_NCF_TOE0      0x0A4
#define A_NCF_TO        0x0B4
#define A_CFG_TO        0x0B8
#define A_EINOUT        0x0BC
#define A_STAT          0x0C0
#define A_N2AF          0x0C4
#define A_A2FF          0x0C8
#define A_N2FF          0x0CC
#define A_F2A           0x0D0
#define A_NCFF          0x0DC
#define A_IRQ_STAT      0x0E0
#define A_IRQ_EN        0x0E4
#define A_XTMR          0x0E8
#define A_MCS           0x0EC
#define A_TRANS_LOCK    0x0F0
#define A_PERMNT_LOCK   0x0F4
#define A_DELTA_T       0x0F8
#define A_IRQ_ALARM_EN0 0x0FC
#define A_NMI_EN0       0x10C
#define A_EOUT_SIG_EN0  0x11C

/* CTRL (3.8.1) */
#define CTRL_FILTER_MASK 0xE0000000u
#define CTRL_DEBUG      (1u << 9)
#define CTRL_OPS_SHIFT  6
#define CTRL_OPS_MASK   (3u << CTRL_OPS_SHIFT)
#define CTRL_OPR_MASK   0x1Fu
#define OPS_IDLE        0
#define OPS_ABORTED     2
#define OPS_SUCCESS     3

#define KEY_OP1         0x913756AFu
#define KEY_OP2         0x825A132Bu
#define KEY_OP31        0x29AF8752u
#define KEY_NCFK        0xAB3498FEu
#define KEY_TRANS_UNLOCK 0xBC
#define KEY_PERMNT_LOCK  0xFF

/* CFG (3.8.3) */
#define CFG_SET_AFTER_RESET (1u << 24)
#define CFG_SET_CLEAR_SHIFT 22
#define CFG_FOPE        (1u << 15)
#define CFG_SM          (1u << 10)
#define CFG_PS          (1u << 9)
#define CFG_FOM_SHIFT   6
#define CFG_FOP_MASK    0x3Fu
#define CFG_WMASK       0x01C087FFu
#define CFG_NVM_MASK    0x0070FFFFu     /* bits with an NVMCFG source */
#define CFG_RESET       0x0000003Fu     /* N values, 2.4.14 */
#define CFG_TIMEOUT     0x00000008u     /* C values, 2.4.14 */

#define FOM_DUAL_RAIL   0
#define FOM_TIME_SWITCH 1
#define FOM_BISTABLE    2
#define FOM_TEST0       5
#define FOM_TEST1       6
#define FOM_TEST2       7

#define EINOUT_EIN1     (1u << 5)
#define EINOUT_EIN0     (1u << 4)
#define EINOUT_EOUT1    (1u << 1)
#define EINOUT_EOUT0    (1u << 0)

#define STAT_RESET      0x00000010u
#define STAT_ESTAT      (1u << 3)

#define IRQ_STAT_NMI    (1u << 2)
#define IRQ_STAT_ALRM   (1u << 1)
#define IRQ_STAT_CFG_TO (1u << 0)

#define FREEZE_SRC_ONE  (2u << 8)
#define FREEZE_SRC_MANY (3u << 8)

#define CFG_TO_RESET    6
#define NCF_TO_RESET    0x0000FFFFu
#define XTMR_CFG_IDLE   0x0001FFFFu

/* Valid channel bits of the 32-bit-per-word NCF registers */
static const uint32_t ncf_mask[MPC5744P_FCCU_NCF_WORDS] = {
    0xFFFFFFFFu, 0xFFFFFFFFu, 0x000007FFu,
};

/* Chip-specific reset values (Addendum 2.4.13) */
static const uint32_t ncf_cfg_reset[MPC5744P_FCCU_NCF_WORDS] = {
    0xFFFFFFFFu, 0xFF7FFFFFu, 0x000007FFu,
};
static const uint32_t ncf_e_reset[MPC5744P_FCCU_NCF_WORDS] = {
    0xFFFFFFFFu, 0x0778003Fu, 0x00000720u,
};
static const uint32_t ncf_toe_reset[MPC5744P_FCCU_NCF_WORDS] = {
    0xFFFFFFFFu, 0xFF7FFFFFu, 0x000007FFu,
};

static void fccu_evaluate(MPC5744PFCCUState *s);

static int64_t fccu_ticks_to_ns(uint64_t ticks)
{
    return muldiv64(ticks, NANOSECONDS_PER_SECOND, MPC5744P_FCCU_CLK_HZ);
}

static uint64_t fccu_ns_to_ticks(int64_t ns)
{
    return muldiv64(MAX(ns, 0), MPC5744P_FCCU_CLK_HZ, NANOSECONDS_PER_SECOND);
}

static bool bits_any(const uint32_t *v)
{
    return v[0] || v[1] || v[2];
}

/* Freeze-status code: channel + 1 for one channel, 0xFF for several */
static uint32_t freeze_code(const uint32_t *v)
{
    int n = ctpop32(v[0]) + ctpop32(v[1]) + ctpop32(v[2]);
    int i;

    if (n != 1) {
        return n ? 0xFF : 0;
    }
    for (i = 0; i < MPC5744P_FCCU_NCF_WORDS; i++) {
        if (v[i]) {
            return i * 32 + ctz32(v[i]) + 1;
        }
    }
    return 0;
}

static unsigned fccu_fom(MPC5744PFCCUState *s)
{
    return extract32(s->cfg, CFG_FOM_SHIFT, 3);
}

static unsigned fccu_set_clear(MPC5744PFCCUState *s)
{
    return extract32(s->cfg, CFG_SET_CLEAR_SHIFT, 2);
}

/* EOUT semiperiod: ({FOPE, FOP} + 1) * 2048 CLKSAFE periods (3.8.3) */
static int64_t fccu_eout_semiperiod_ns(MPC5744PFCCUState *s)
{
    unsigned p = (s->cfg & CFG_FOP_MASK) | (s->cfg & CFG_FOPE ? 0x40 : 0);

    return fccu_ticks_to_ns((uint64_t)(p + 1) * 2048);
}

static bool fccu_eout_toggles(MPC5744PFCCUState *s)
{
    unsigned fom = fccu_fom(s);

    if (!(s->cfg & CFG_SET_AFTER_RESET) || fccu_set_clear(s) == 1) {
        return false;
    }
    if (fccu_set_clear(s) == 3 && !s->eout_fault_seen) {
        return false;
    }
    if (fom == FOM_DUAL_RAIL) {
        return true;
    }
    return fom == FOM_TIME_SWITCH && !s->eout_faulty;
}

/*
 * EOUT[1:0] levels (3.7.8). Inactive EOUT pads are high impedance; they
 * are driven low here.
 */
static void fccu_update_eout(MPC5744PFCCUState *s)
{
    bool e0 = false, e1 = false;
    bool ps = s->cfg & CFG_PS;
    int i;

    if (!(s->cfg & CFG_SET_AFTER_RESET)) {
        /* high impedance */
    } else if (fccu_set_clear(s) == 1) {
        /* always low */
    } else if (fccu_set_clear(s) == 3 && !s->eout_fault_seen) {
        e0 = e1 = true;
    } else {
        switch (fccu_fom(s)) {
        case FOM_TIME_SWITCH:
            if (s->eout_faulty) {
                e0 = ps;
                e1 = !ps;
            } else {
                e0 = s->eout_phase;
                e1 = !s->eout_phase;
            }
            break;
        case FOM_BISTABLE:
            /* faulty 10, non-faulty 01 (EOUT[1:0]); PS inverts */
            e0 = s->eout_faulty == ps;
            e1 = !e0;
            break;
        case FOM_TEST0:
            e1 = s->einout & EINOUT_EOUT1;
            break;
        case FOM_TEST1:
            e1 = s->einout & EINOUT_EOUT1;
            e0 = s->einout & EINOUT_EOUT0;
            break;
        case FOM_TEST2:
            e0 = s->einout & EINOUT_EOUT0;
            break;
        default:
            /* Dual-rail: non-faulty 10/01, faulty 00/11, toggling */
            e0 = s->eout_phase;
            e1 = s->eout_faulty ? s->eout_phase : !s->eout_phase;
            break;
        }
    }

    if (fccu_eout_toggles(s)) {
        if (!timer_pending(s->eout_timer)) {
            timer_mod(s->eout_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                      fccu_eout_semiperiod_ns(s));
        }
    } else {
        timer_del(s->eout_timer);
    }

    for (i = 0; i < 2; i++) {
        bool l = i ? e1 : e0;

        if (l != s->eout_level[i]) {
            s->eout_level[i] = l;
            qemu_set_irq(s->eout[i], l);
        }
    }
}

static void fccu_eout_tick(void *opaque)
{
    MPC5744PFCCUState *s = opaque;

    s->eout_phase = !s->eout_phase;
    fccu_update_eout(s);
}

static void fccu_tmin_expired(void *opaque)
{
    MPC5744PFCCUState *s = opaque;

    s->tmin_running = false;
    if (s->state == MPC5744P_FCCU_NORMAL) {
        s->eout_faulty = false;
    }
    fccu_update_eout(s);
}

static void fccu_update_irq(MPC5744PFCCUState *s)
{
    uint32_t alarm = 0, nmi = 0;
    int i;

    for (i = 0; i < MPC5744P_FCCU_NCF_WORDS; i++) {
        uint32_t active = s->ncf_s[i] & (s->ncf_e[i] | s->ncf_fake[i]);

        alarm |= active & s->irq_alarm_en[i];
        nmi |= active & s->nmi_en[i];
    }
    s->irq_stat &= IRQ_STAT_CFG_TO;
    if (alarm && (s->state == MPC5744P_FCCU_ALARM ||
                  s->state == MPC5744P_FCCU_FAULT)) {
        s->irq_stat |= IRQ_STAT_ALRM;
    }
    if (nmi && s->state == MPC5744P_FCCU_FAULT) {
        s->irq_stat |= IRQ_STAT_NMI;
    }
    qemu_set_irq(s->irq[MPC5744P_FCCU_IRQ_ALARM],
                 !!(s->irq_stat & IRQ_STAT_ALRM));
    qemu_set_irq(s->irq[MPC5744P_FCCU_IRQ_CFG_TO],
                 (s->irq_stat & IRQ_STAT_CFG_TO) && (s->irq_en & 1));
    qemu_set_irq(s->irq[MPC5744P_FCCU_IRQ_NMI],
                 !!(s->irq_stat & IRQ_STAT_NMI));
}

/* Recompute the latched status of hardware-recoverable channels */
static void fccu_hw_recover(MPC5744PFCCUState *s)
{
    int i;

    for (i = 0; i < MPC5744P_FCCU_NCF_WORDS; i++) {
        uint32_t hw = ~s->ncf_cfg[i] & ncf_mask[i];
        uint32_t in = s->ncf_level[i] | s->ncf_fake[i];

        s->ncf_s[i] = (s->ncf_s[i] & ~hw) | (in & hw);
    }
}

static void fccu_enter_fault(MPC5744PFCCUState *s, const uint32_t *cause)
{
    bool reset_short = false, reset_long = false, eout = false;
    int n;

    for (n = 0; n < MPC5744P_FCCU_NUM_NCF; n++) {
        unsigned r;

        if (!(cause[n / 32] & BIT(n % 32))) {
            continue;
        }
        r = extract32(s->ncfs_cfg[n / 16], (n % 16) * 2, 2);
        reset_short |= r == 1;
        reset_long |= r == 2;
        eout |= s->eout_sig_en[n / 32] & BIT(n % 32);
    }

    s->state = MPC5744P_FCCU_FAULT;
    s->eout_fault_seen = true;

    /* Start (or restart) the fault-output timer (3.7.8.3) */
    if (fccu_set_clear(s) != 1 &&
        (fccu_fom(s) != FOM_BISTABLE || eout)) {
        s->eout_faulty = true;
        if (fccu_fom(s) == FOM_BISTABLE) {
            s->tmin_running = true;
            timer_mod(s->tmin_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                      SCALE_US * (250 + (int64_t)s->delta_t));
        }
    }

    /* The worst reaction wins: a long reset over a short one */
    if (reset_long) {
        qemu_irq_pulse(s->reset_req[MPC5744P_FCCU_RESET_LONG]);
    } else if (reset_short) {
        qemu_irq_pulse(s->reset_req[MPC5744P_FCCU_RESET_SHORT]);
    }
}

static void fccu_alarm_stop(MPC5744PFCCUState *s)
{
    if (timer_pending(s->alarm_timer)) {
        s->alarm_remaining_ns = timer_expire_time_ns(s->alarm_timer) -
                                qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        timer_del(s->alarm_timer);
    }
}

static void fccu_alarm_start(MPC5744PFCCUState *s, int64_t ns)
{
    s->alarm_remaining_ns = ns;
    timer_mod(s->alarm_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + ns);
}

/* The state machine of 3.7.2-3.7.3, run whenever its inputs change */
static void fccu_evaluate(MPC5744PFCCUState *s)
{
    uint32_t active[MPC5744P_FCCU_NCF_WORDS];
    uint32_t fault[MPC5744P_FCCU_NCF_WORDS];
    uint32_t alarm[MPC5744P_FCCU_NCF_WORDS];
    int i;

    if (s->state == MPC5744P_FCCU_CONFIG) {
        fccu_update_irq(s);
        fccu_update_eout(s);
        return;
    }

    for (i = 0; i < MPC5744P_FCCU_NCF_WORDS; i++) {
        /* A fake fault cannot be masked (3.8.18) */
        active[i] = s->ncf_s[i] & (s->ncf_e[i] | s->ncf_fake[i]);
        fault[i] = active[i] & ~s->ncf_toe[i];
        alarm[i] = active[i] & s->ncf_toe[i];
    }

    switch (s->state) {
    case MPC5744P_FCCU_NORMAL:
        if (bits_any(fault)) {
            s->n2ff = freeze_code(fault) |
                      (freeze_code(fault) == 0xFF ? FREEZE_SRC_MANY
                                                  : FREEZE_SRC_ONE);
            s->alarm_expired = false;
            s->alarm_remaining_ns = fccu_ticks_to_ns(s->ncf_to);
            fccu_enter_fault(s, fault);
        } else if (bits_any(alarm)) {
            s->n2af = freeze_code(alarm);
            s->state = MPC5744P_FCCU_ALARM;
            s->alarm_expired = false;
            fccu_alarm_start(s, fccu_ticks_to_ns(s->ncf_to));
        }
        break;
    case MPC5744P_FCCU_ALARM:
        if (bits_any(fault)) {
            /* The NCF timer stops until FAULT is recovered (3.7.3) */
            fccu_alarm_stop(s);
            fccu_enter_fault(s, fault);
        } else if (!bits_any(alarm)) {
            timer_del(s->alarm_timer);
            s->state = MPC5744P_FCCU_NORMAL;
        }
        break;
    case MPC5744P_FCCU_FAULT:
        if (bits_any(fault)) {
            break;
        }
        if (!bits_any(alarm)) {
            s->state = MPC5744P_FCCU_NORMAL;
            s->alarm_expired = false;
            timer_del(s->alarm_timer);
        } else if (!s->alarm_expired) {
            /* Pending alarm faults, timeout not elapsed: back to ALARM */
            s->f2a = freeze_code(alarm);
            s->state = MPC5744P_FCCU_ALARM;
            fccu_alarm_start(s, s->alarm_remaining_ns);
        }
        break;
    }

    if (s->state == MPC5744P_FCCU_NORMAL) {
        if (s->trans_unlock_req != s->trans_unlocked) {
            s->trans_unlocked = s->trans_unlock_req;
        }
        s->perm_locked |= s->perm_lock_req;
        if (!s->tmin_running) {
            s->eout_faulty = false;
        }
    }
    fccu_update_irq(s);
    fccu_update_eout(s);
}

static void fccu_alarm_expired(void *opaque)
{
    MPC5744PFCCUState *s = opaque;
    uint32_t alarm[MPC5744P_FCCU_NCF_WORDS];
    int i;

    if (s->state != MPC5744P_FCCU_ALARM) {
        return;
    }
    for (i = 0; i < MPC5744P_FCCU_NCF_WORDS; i++) {
        alarm[i] = s->ncf_s[i] & (s->ncf_e[i] | s->ncf_fake[i]) &
                   s->ncf_toe[i];
    }
    s->alarm_expired = true;
    s->alarm_remaining_ns = 0;
    s->a2ff = freeze_code(alarm) |
              (freeze_code(alarm) == 0xFF ? FREEZE_SRC_MANY : FREEZE_SRC_ONE);
    fccu_enter_fault(s, alarm);
    fccu_update_irq(s);
    fccu_update_eout(s);
}

static void fccu_reset_config_regs(MPC5744PFCCUState *s)
{
    memcpy(s->ncf_cfg, ncf_cfg_reset, sizeof(s->ncf_cfg));
    memset(s->ncfs_cfg, 0, sizeof(s->ncfs_cfg));
    memcpy(s->ncf_e, ncf_e_reset, sizeof(s->ncf_e));
    memcpy(s->ncf_toe, ncf_toe_reset, sizeof(s->ncf_toe));
    s->ncf_to = NCF_TO_RESET;
    s->delta_t = 0;
    memset(s->irq_alarm_en, 0, sizeof(s->irq_alarm_en));
    memset(s->nmi_en, 0, sizeof(s->nmi_en));
    memset(s->eout_sig_en, 0, sizeof(s->eout_sig_en));
}

static void fccu_leave_config(MPC5744PFCCUState *s)
{
    timer_del(s->cfg_timer);
    s->state = MPC5744P_FCCU_NORMAL;
    fccu_hw_recover(s);
    fccu_evaluate(s);
}

/* Configuration-state timeout, the OP14 operation (3.8.11, 3.8.29) */
static void fccu_cfg_timeout(void *opaque)
{
    MPC5744PFCCUState *s = opaque;

    if (s->state != MPC5744P_FCCU_CONFIG) {
        return;
    }
    fccu_reset_config_regs(s);
    s->cfg = CFG_TIMEOUT;
    s->cfg_to = CFG_TO_RESET;
    s->einout &= ~(EINOUT_EOUT1 | EINOUT_EOUT0);
    s->irq_stat |= IRQ_STAT_CFG_TO;
    fccu_leave_config(s);
}

static void fccu_set_ops(MPC5744PFCCUState *s, unsigned ops)
{
    s->ctrl = deposit32(s->ctrl, CTRL_OPS_SHIFT, 2, ops) & ~CTRL_OPR_MASK;
}

static uint32_t fccu_stat_now(MPC5744PFCCUState *s)
{
    uint32_t v = s->state;

    if (s->state == MPC5744P_FCCU_FAULT) {
        v |= STAT_ESTAT;
    }
    if (s->cfg & CFG_SET_AFTER_RESET) {
        v |= (s->eout_level[1] << 5) | (s->eout_level[0] << 4);
    }
    return v;
}

static void fccu_run_op(MPC5744PFCCUState *s, unsigned op, uint32_t key)
{
    unsigned ops = OPS_SUCCESS;

    switch (op) {
    case 0:
        return;
    case 1:
        if (key != KEY_OP1 || s->state != MPC5744P_FCCU_NORMAL ||
            !s->trans_unlocked || s->perm_locked) {
            ops = OPS_ABORTED;
            break;
        }
        s->state = MPC5744P_FCCU_CONFIG;
        timer_mod(s->cfg_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                  fccu_ticks_to_ns(1ull << (s->cfg_to + 10)));
        fccu_evaluate(s);
        break;
    case 2:
        if (key != KEY_OP2) {
            ops = OPS_ABORTED;
            break;
        }
        if (s->state == MPC5744P_FCCU_CONFIG) {
            fccu_leave_config(s);
        }
        break;
    case 3:
        s->stat = fccu_stat_now(s);
        break;
    case 4: case 5: case 6: case 7: case 10:
        /* The freeze and NCF_S registers are kept current */
        break;
    case 13:
        s->n2af = s->a2ff = s->n2ff = s->f2a = 0;
        break;
    case 15:
        ops = OPS_IDLE;
        break;
    case 17:
        switch (s->state) {
        case MPC5744P_FCCU_NORMAL:
            s->xtmr = s->ncf_to;
            break;
        case MPC5744P_FCCU_ALARM:
            s->xtmr = fccu_ns_to_ticks(timer_expire_time_ns(s->alarm_timer) -
                                       qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL));
            break;
        default:
            s->xtmr = 0;
            break;
        }
        break;
    case 19:
        if (s->state == MPC5744P_FCCU_CONFIG) {
            s->xtmr = fccu_ns_to_ticks(timer_expire_time_ns(s->cfg_timer) -
                                       qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL));
        } else {
            s->xtmr = XTMR_CFG_IDLE;
        }
        break;
    case 31:
        if (key != KEY_OP31) {
            ops = OPS_ABORTED;
            break;
        }
        s->cfg = (s->cfg & ~CFG_NVM_MASK) | CFG_RESET;
        fccu_update_eout(s);
        break;
    default:
        /* OP12/OP14 are FCCU-internal; reserved and forbidden codes */
        qemu_log_mask(LOG_GUEST_ERROR, "%s: OPR %u not runnable\n",
                      TYPE_MPC5744P_FCCU, op);
        ops = OPS_ABORTED;
        break;
    }
    fccu_set_ops(s, ops);
}

static bool fccu_is_config_reg(hwaddr off)
{
    return off == A_CFG ||
           (off >= A_NCF_CFG0 && off < A_NCF_CFG0 + 12) ||
           (off >= A_NCFS_CFG0 && off < A_NCFS_CFG0 + 20) ||
           (off >= A_NCF_E0 && off < A_NCF_E0 + 12) ||
           (off >= A_NCF_TOE0 && off < A_NCF_TOE0 + 12) ||
           off == A_NCF_TO || off == A_DELTA_T ||
           (off >= A_IRQ_ALARM_EN0 && off < A_IRQ_ALARM_EN0 + 12) ||
           (off >= A_NMI_EN0 && off < A_NMI_EN0 + 12) ||
           (off >= A_EOUT_SIG_EN0 && off < A_EOUT_SIG_EN0 + 12);
}

static MemTxResult fccu_read(void *opaque, hwaddr off, uint64_t *data,
                             unsigned size, MemTxAttrs attrs)
{
    MPC5744PFCCUState *s = opaque;
    uint32_t v = 0;

    switch (off) {
    case A_CTRL:
        v = s->ctrl;
        break;
    case A_CFG:
        v = s->cfg;
        break;
    case A_NCF_TO:
        v = s->ncf_to;
        break;
    case A_CFG_TO:
        v = s->cfg_to;
        break;
    case A_EINOUT:
        v = s->einout & (EINOUT_EOUT1 | EINOUT_EOUT0);
        if (s->cfg & CFG_SET_AFTER_RESET) {
            v |= (s->eout_level[1] ? EINOUT_EIN1 : 0) |
                 (s->eout_level[0] ? EINOUT_EIN0 : 0);
        }
        break;
    case A_STAT:
        v = s->stat;
        break;
    case A_N2AF:
        v = s->n2af;
        break;
    case A_A2FF:
        v = s->a2ff;
        break;
    case A_N2FF:
        v = s->n2ff;
        break;
    case A_F2A:
        v = s->f2a;
        break;
    case A_IRQ_STAT:
        v = s->irq_stat;
        break;
    case A_IRQ_EN:
        v = s->irq_en;
        break;
    case A_XTMR:
        v = s->xtmr;
        break;
    case A_DELTA_T:
        v = s->delta_t;
        break;
    case A_CTRLK:
    case A_NCFK:
    case A_NCFF:
    case A_TRANS_LOCK:
    case A_PERMNT_LOCK:
        break;
    case A_MCS:
        qemu_log_mask(LOG_UNIMP, "%s: MCS (MC_ME mode capture) reads 0\n",
                      TYPE_MPC5744P_FCCU);
        break;
    default:
        if (off >= A_NCF_CFG0 && off < A_NCF_CFG0 + 12) {
            v = s->ncf_cfg[(off - A_NCF_CFG0) / 4];
        } else if (off >= A_NCFS_CFG0 && off < A_NCFS_CFG0 + 20) {
            v = s->ncfs_cfg[(off - A_NCFS_CFG0) / 4];
        } else if (off >= A_NCF_S0 && off < A_NCF_S0 + 12) {
            v = s->ncf_s[(off - A_NCF_S0) / 4];
        } else if (off >= A_NCF_E0 && off < A_NCF_E0 + 12) {
            v = s->ncf_e[(off - A_NCF_E0) / 4];
        } else if (off >= A_NCF_TOE0 && off < A_NCF_TOE0 + 12) {
            v = s->ncf_toe[(off - A_NCF_TOE0) / 4];
        } else if (off >= A_IRQ_ALARM_EN0 && off < A_IRQ_ALARM_EN0 + 12) {
            v = s->irq_alarm_en[(off - A_IRQ_ALARM_EN0) / 4];
        } else if (off >= A_NMI_EN0 && off < A_NMI_EN0 + 12) {
            v = s->nmi_en[(off - A_NMI_EN0) / 4];
        } else if (off >= A_EOUT_SIG_EN0 && off < A_EOUT_SIG_EN0 + 12) {
            v = s->eout_sig_en[(off - A_EOUT_SIG_EN0) / 4];
        } else {
            qemu_log_mask(LOG_GUEST_ERROR, "%s: read of reserved 0x%03"
                          HWADDR_PRIx "\n", TYPE_MPC5744P_FCCU, off);
        }
        break;
    }
    *data = v;
    return MEMTX_OK;
}

static MemTxResult fccu_write(void *opaque, hwaddr off, uint64_t data,
                              unsigned size, MemTxAttrs attrs)
{
    MPC5744PFCCUState *s = opaque;
    uint32_t v = data;
    uint32_t key = s->ctrlk;
    bool ncfk = s->ncfk_armed;
    unsigned w, n;

    /* A key unlocks only the access that immediately follows it */
    s->ctrlk = 0;
    s->ncfk_armed = false;

    if (fccu_is_config_reg(off) && s->state != MPC5744P_FCCU_CONFIG) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: write to configuration register "
                      "0x%03" HWADDR_PRIx " outside CONFIG state\n",
                      TYPE_MPC5744P_FCCU, off);
        return MEMTX_ERROR;
    }

    switch (off) {
    case A_CTRL:
        s->ctrl = (s->ctrl & CTRL_OPS_MASK) |
                  (v & (CTRL_FILTER_MASK | CTRL_DEBUG));
        if (v & CTRL_DEBUG) {
            qemu_log_mask(LOG_UNIMP, "%s: Debug mode not modelled\n",
                          TYPE_MPC5744P_FCCU);
        }
        fccu_run_op(s, v & CTRL_OPR_MASK, key);
        return MEMTX_OK;
    case A_CTRLK:
        s->ctrlk = v;
        return MEMTX_OK;
    case A_CFG:
        v &= CFG_WMASK;
        /* SET_CLEAR = 11 is ignored while the EOUT timer runs */
        if (extract32(v, CFG_SET_CLEAR_SHIFT, 2) == 3 && s->eout_faulty) {
            v = deposit32(v, CFG_SET_CLEAR_SHIFT, 2, fccu_set_clear(s));
        }
        if (extract32(v, CFG_SET_CLEAR_SHIFT, 2) == 3 &&
            fccu_set_clear(s) != 3) {
            s->eout_fault_seen = false;
        }
        switch (extract32(v, CFG_FOM_SHIFT, 3)) {
        case 3: case 4:
            qemu_log_mask(LOG_GUEST_ERROR, "%s: reserved CFG[FOM]\n",
                          TYPE_MPC5744P_FCCU);
            break;
        }
        s->cfg = v;
        fccu_update_eout(s);
        return MEMTX_OK;
    case A_NCFK:
        s->ncfk_armed = v == KEY_NCFK;
        return MEMTX_OK;
    case A_NCF_TO:
        s->ncf_to = v;
        return MEMTX_OK;
    case A_CFG_TO:
        if (s->state == MPC5744P_FCCU_CONFIG) {
            qemu_log_mask(LOG_GUEST_ERROR, "%s: CFG_TO write in CONFIG\n",
                          TYPE_MPC5744P_FCCU);
            return MEMTX_ERROR;
        }
        s->cfg_to = v & 7;
        return MEMTX_OK;
    case A_EINOUT:
        s->einout = v & (EINOUT_EOUT1 | EINOUT_EOUT0);
        fccu_update_eout(s);
        return MEMTX_OK;
    case A_NCFF:
        n = v & 0x7F;
        if (n >= MPC5744P_FCCU_NUM_NCF) {
            qemu_log_mask(LOG_GUEST_ERROR, "%s: NCFF code %u has no NCF\n",
                          TYPE_MPC5744P_FCCU, n);
            return MEMTX_OK;
        }
        s->ncf_fake[n / 32] |= BIT(n % 32);
        s->ncf_s[n / 32] |= BIT(n % 32);
        fccu_evaluate(s);
        return MEMTX_OK;
    case A_IRQ_STAT:
        s->irq_stat &= ~(v & IRQ_STAT_CFG_TO);
        fccu_update_irq(s);
        return MEMTX_OK;
    case A_IRQ_EN:
        s->irq_en = v & 1;
        fccu_update_irq(s);
        return MEMTX_OK;
    case A_TRANS_LOCK:
    case A_PERMNT_LOCK:
        if (attrs.user) {
            qemu_log_mask(LOG_GUEST_ERROR, "%s: lock write in user mode\n",
                          TYPE_MPC5744P_FCCU);
            return MEMTX_ERROR;
        }
        if (off == A_TRANS_LOCK) {
            s->trans_unlock_req = (v & 0x1FF) == KEY_TRANS_UNLOCK;
        } else if ((v & 0x1FF) == KEY_PERMNT_LOCK) {
            s->perm_lock_req = true;
        }
        /* Effective once FCCU is in NORMAL state (3.8.23, 3.8.24) */
        if (s->state == MPC5744P_FCCU_NORMAL) {
            s->trans_unlocked = s->trans_unlock_req;
            s->perm_locked |= s->perm_lock_req;
        }
        return MEMTX_OK;
    case A_DELTA_T:
        s->delta_t = v & 0x3FFF;
        return MEMTX_OK;
    case A_STAT: case A_N2AF: case A_A2FF: case A_N2FF: case A_F2A:
    case A_XTMR: case A_MCS:
        qemu_log_mask(LOG_GUEST_ERROR, "%s: write to read-only 0x%03"
                      HWADDR_PRIx "\n", TYPE_MPC5744P_FCCU, off);
        return MEMTX_OK;
    }

    if (off >= A_NCF_S0 && off < A_NCF_S0 + 12) {
        w = (off - A_NCF_S0) / 4;
        /* Writing NCF_S starts OP12; it needs the NCFK key (3.8.6) */
        if (!ncfk) {
            fccu_set_ops(s, OPS_ABORTED);
            return MEMTX_OK;
        }
        v &= ncf_mask[w];
        s->ncf_fake[w] &= ~v;
        s->ncf_s[w] &= ~(v & s->ncf_cfg[w]);
        fccu_hw_recover(s);
        fccu_set_ops(s, OPS_SUCCESS);
        fccu_evaluate(s);
    } else if (off >= A_NCF_CFG0 && off < A_NCF_CFG0 + 12) {
        w = (off - A_NCF_CFG0) / 4;
        s->ncf_cfg[w] = v & ncf_mask[w];
    } else if (off >= A_NCFS_CFG0 && off < A_NCFS_CFG0 + 20) {
        w = (off - A_NCFS_CFG0) / 4;
        s->ncfs_cfg[w] = w == 4 ? v & 0x003FFFFF : v;
    } else if (off >= A_NCF_E0 && off < A_NCF_E0 + 12) {
        w = (off - A_NCF_E0) / 4;
        s->ncf_e[w] = v & ncf_mask[w];
    } else if (off >= A_NCF_TOE0 && off < A_NCF_TOE0 + 12) {
        w = (off - A_NCF_TOE0) / 4;
        s->ncf_toe[w] = v & ncf_mask[w];
    } else if (off >= A_IRQ_ALARM_EN0 && off < A_IRQ_ALARM_EN0 + 12) {
        w = (off - A_IRQ_ALARM_EN0) / 4;
        s->irq_alarm_en[w] = v & ncf_mask[w];
    } else if (off >= A_NMI_EN0 && off < A_NMI_EN0 + 12) {
        w = (off - A_NMI_EN0) / 4;
        s->nmi_en[w] = v & ncf_mask[w];
    } else if (off >= A_EOUT_SIG_EN0 && off < A_EOUT_SIG_EN0 + 12) {
        w = (off - A_EOUT_SIG_EN0) / 4;
        s->eout_sig_en[w] = v & ncf_mask[w];
    } else {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: write to reserved 0x%03"
                      HWADDR_PRIx "\n", TYPE_MPC5744P_FCCU, off);
    }
    return MEMTX_OK;
}

static const MemoryRegionOps fccu_ops = {
    .read_with_attrs = fccu_read,
    .write_with_attrs = fccu_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .impl = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

void mpc5744p_fccu_set_ncf(MPC5744PFCCUState *s, unsigned n, bool level)
{
    uint32_t bit = BIT(n % 32);
    unsigned w = n / 32;
    bool was;

    if (n >= MPC5744P_FCCU_NUM_NCF) {
        return;
    }
    was = (s->ncf_level[w] | s->ncf_fake[w]) & bit;
    if (level) {
        s->ncf_level[w] |= bit;
    } else {
        s->ncf_level[w] &= ~bit;
    }
    /* Latched on assertion, also in CONFIG state (3.8.6) */
    if (level && !was) {
        s->ncf_s[w] |= bit;
    }
    fccu_hw_recover(s);
    fccu_evaluate(s);
}

static void fccu_ncf_in(void *opaque, int n, int level)
{
    mpc5744p_fccu_set_ncf(opaque, n, level);
}

static void fccu_reset_enter(Object *obj, ResetType type)
{
    MPC5744PFCCUState *s = MPC5744P_FCCU(obj);
    int i;

    timer_del(s->alarm_timer);
    timer_del(s->cfg_timer);
    timer_del(s->eout_timer);
    timer_del(s->tmin_timer);

    s->state = MPC5744P_FCCU_NORMAL;
    s->ctrl = OPS_SUCCESS << CTRL_OPS_SHIFT;
    s->ctrlk = 0;
    s->ncfk_armed = false;
    s->cfg = CFG_RESET;
    fccu_reset_config_regs(s);
    s->cfg_to = CFG_TO_RESET;
    s->einout = 0;
    s->stat = STAT_RESET;
    s->n2af = s->a2ff = s->n2ff = s->f2a = 0;
    s->irq_stat = 0;
    s->irq_en = 0;
    s->xtmr = 0;
    memset(s->ncf_fake, 0, sizeof(s->ncf_fake));

    /*
     * ncf_level is not cleared: a fault input still asserted when FCCU
     * leaves reset is latched again, as the hardware samples it.
     */
    for (i = 0; i < MPC5744P_FCCU_NCF_WORDS; i++) {
        s->ncf_s[i] = s->ncf_level[i] & ncf_mask[i];
    }

    /* Transient lock locked, permanent lock unlocked after reset */
    s->trans_unlocked = s->trans_unlock_req = false;
    s->perm_locked = s->perm_lock_req = false;

    s->alarm_expired = false;
    s->alarm_remaining_ns = 0;
    s->eout_faulty = false;
    s->eout_fault_seen = false;
    s->tmin_running = false;
    s->eout_phase = false;
}

static void fccu_reset_hold(Object *obj, ResetType type)
{
    MPC5744PFCCUState *s = MPC5744P_FCCU(obj);

    s->eout_level[0] = s->eout_level[1] = false;
    qemu_set_irq(s->eout[0], 0);
    qemu_set_irq(s->eout[1], 0);
    fccu_evaluate(s);
}

static void fccu_init(Object *obj)
{
    MPC5744PFCCUState *s = MPC5744P_FCCU(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);
    int i;

    memory_region_init_io(&s->mmio, obj, &fccu_ops, s, TYPE_MPC5744P_FCCU,
                          MPC5744P_FCCU_MMIO_SIZE);
    sysbus_init_mmio(sbd, &s->mmio);
    for (i = 0; i < ARRAY_SIZE(s->irq); i++) {
        sysbus_init_irq(sbd, &s->irq[i]);
    }
    qdev_init_gpio_in_named(DEVICE(obj), fccu_ncf_in, "ncf",
                            MPC5744P_FCCU_NUM_NCF);
    qdev_init_gpio_out_named(DEVICE(obj), s->reset_req, "reset-req", 2);
    qdev_init_gpio_out_named(DEVICE(obj), s->eout, "eout", 2);

    s->alarm_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, fccu_alarm_expired, s);
    s->cfg_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, fccu_cfg_timeout, s);
    s->eout_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, fccu_eout_tick, s);
    s->tmin_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, fccu_tmin_expired, s);
}

static void fccu_finalize(Object *obj)
{
    MPC5744PFCCUState *s = MPC5744P_FCCU(obj);

    timer_free(s->alarm_timer);
    timer_free(s->cfg_timer);
    timer_free(s->eout_timer);
    timer_free(s->tmin_timer);
}

static void fccu_realize(DeviceState *dev, Error **errp)
{
    MPC5744PFCCUState *s = MPC5744P_FCCU(dev);

    if (s->num_ncf != MPC5744P_FCCU_NUM_NCF) {
        error_setg(errp, "%s: num-ncf is fixed at %u", TYPE_MPC5744P_FCCU,
                   MPC5744P_FCCU_NUM_NCF);
    }
}

static const Property fccu_properties[] = {
    DEFINE_PROP_UINT32("num-ncf", MPC5744PFCCUState, num_ncf,
                       MPC5744P_FCCU_NUM_NCF),
};

static const VMStateDescription vmstate_fccu = {
    .name = TYPE_MPC5744P_FCCU,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_TIMER_PTR(alarm_timer, MPC5744PFCCUState),
        VMSTATE_TIMER_PTR(cfg_timer, MPC5744PFCCUState),
        VMSTATE_TIMER_PTR(eout_timer, MPC5744PFCCUState),
        VMSTATE_TIMER_PTR(tmin_timer, MPC5744PFCCUState),
        VMSTATE_UINT32_ARRAY(ncf_level, MPC5744PFCCUState, 3),
        VMSTATE_UINT32(state, MPC5744PFCCUState),
        VMSTATE_UINT32(ctrl, MPC5744PFCCUState),
        VMSTATE_UINT32(ctrlk, MPC5744PFCCUState),
        VMSTATE_BOOL(ncfk_armed, MPC5744PFCCUState),
        VMSTATE_UINT32(cfg, MPC5744PFCCUState),
        VMSTATE_UINT32_ARRAY(ncf_cfg, MPC5744PFCCUState, 3),
        VMSTATE_UINT32_ARRAY(ncfs_cfg, MPC5744PFCCUState, 5),
        VMSTATE_UINT32_ARRAY(ncf_s, MPC5744PFCCUState, 3),
        VMSTATE_UINT32_ARRAY(ncf_fake, MPC5744PFCCUState, 3),
        VMSTATE_UINT32_ARRAY(ncf_e, MPC5744PFCCUState, 3),
        VMSTATE_UINT32_ARRAY(ncf_toe, MPC5744PFCCUState, 3),
        VMSTATE_UINT32(ncf_to, MPC5744PFCCUState),
        VMSTATE_UINT32(cfg_to, MPC5744PFCCUState),
        VMSTATE_UINT32(einout, MPC5744PFCCUState),
        VMSTATE_UINT32(stat, MPC5744PFCCUState),
        VMSTATE_UINT32(n2af, MPC5744PFCCUState),
        VMSTATE_UINT32(a2ff, MPC5744PFCCUState),
        VMSTATE_UINT32(n2ff, MPC5744PFCCUState),
        VMSTATE_UINT32(f2a, MPC5744PFCCUState),
        VMSTATE_UINT32(irq_stat, MPC5744PFCCUState),
        VMSTATE_UINT32(irq_en, MPC5744PFCCUState),
        VMSTATE_UINT32(xtmr, MPC5744PFCCUState),
        VMSTATE_UINT32(delta_t, MPC5744PFCCUState),
        VMSTATE_UINT32_ARRAY(irq_alarm_en, MPC5744PFCCUState, 3),
        VMSTATE_UINT32_ARRAY(nmi_en, MPC5744PFCCUState, 3),
        VMSTATE_UINT32_ARRAY(eout_sig_en, MPC5744PFCCUState, 3),
        VMSTATE_BOOL(trans_unlocked, MPC5744PFCCUState),
        VMSTATE_BOOL(trans_unlock_req, MPC5744PFCCUState),
        VMSTATE_BOOL(perm_locked, MPC5744PFCCUState),
        VMSTATE_BOOL(perm_lock_req, MPC5744PFCCUState),
        VMSTATE_BOOL(alarm_expired, MPC5744PFCCUState),
        VMSTATE_INT64(alarm_remaining_ns, MPC5744PFCCUState),
        VMSTATE_BOOL(eout_faulty, MPC5744PFCCUState),
        VMSTATE_BOOL(eout_fault_seen, MPC5744PFCCUState),
        VMSTATE_BOOL(tmin_running, MPC5744PFCCUState),
        VMSTATE_BOOL(eout_phase, MPC5744PFCCUState),
        VMSTATE_BOOL_ARRAY(eout_level, MPC5744PFCCUState, 2),
        VMSTATE_END_OF_LIST()
    },
};

static void fccu_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "MPC5744P fault collection and control unit (e200 fork)";
    dc->realize = fccu_realize;
    dc->vmsd = &vmstate_fccu;
    device_class_set_props(dc, fccu_properties);
    rc->phases.enter = fccu_reset_enter;
    rc->phases.hold = fccu_reset_hold;
}

static const TypeInfo fccu_info = {
    .name          = TYPE_MPC5744P_FCCU,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PFCCUState),
    .instance_init = fccu_init,
    .instance_finalize = fccu_finalize,
    .class_init    = fccu_class_init,
};

static void fccu_register_types(void)
{
    type_register_static(&fccu_info);
}

type_init(fccu_register_types)
