/*
 * MPC5744P Enhanced Motor Control Timer (eTimer)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU.
 *
 * Reference: reference/MPC5744PRM.pdf
 * Revision: Rev. 6, 06/2016
 * Section: chapter 39 (registers 39.3, functional description 39.4),
 * 7.8.4, Figure 7-6, Table 7-16 (interrupt vectors)
 *
 * Modelled, for each of the six 16-bit channels:
 *   - the counting modes of CTRL1[CNTMODE] (39.4.2): count, edge count,
 *     gated count, quadrature, signed count, triggered count and cascade;
 *     the primary source a prescaled MOTC_CLK ("clk"), an ETC pin, an
 *     auxiliary input or another channel's output; PIPS, SIPS, DIR, ONCE
 *     (which clears CNTMODE when the count ends) and LENGTH;
 *   - COMP1/COMP2 with CCCTRL[CMPMODE], the compare load registers
 *     CMPLD1/CMPLD2 with CLC1/CLC2, including the loads of CNTR;
 *   - the compare flags and OFLAG changing on the count that leaves the
 *     compare value (39.4.2.16), every OUTMODE but 1111, OPS, OEN, FORCE
 *     and VAL;
 *   - master mode: MSTR broadcasts a compare, COFRC and COINIT act on it;
 *   - input capture (39.4.3.3): CPT1MODE/CPT2MODE, the two-word FIFOs
 *     CAPT1/CAPT2 with C1FCNT/C2FCNT and CFWM, ARM and ONESHOT, ROC;
 *   - STS with IEHF/IELF, TOF, TCF/TCF1/TCF2, ICF1/ICF2, the INTDMA
 *     enables and the TCnIR interrupts; HOLD on a read of any CNTR; ENBL.
 * The counter is not stepped: the model computes when the next count that
 * matters happens and arms a timer for it, so OFLAG edges reach the ETC
 * pads (through the SIUL2) at their virtual time.
 *
 * Not modelled, each logged as LOG_UNIMP when software turns it on: the
 * watchdog (WDTOL/WDTOH, WDF), redundant channel checking (RDNT, RCF),
 * OUTMODE 1111 (gated clock output), DMA (INTDMA DE bits, DREQn). The
 * input filter (FILT) keeps its value but adds no latency, and DBGEN and
 * STPEN have no effect: there is no debug or stop mode.
 *
 * Open items, where chapter 39 does not settle the behaviour:
 *   - a capture into a full FIFO is dropped;
 *   - ICF1/ICF2 are set when the FIFO holds more words than CFWM (the
 *     STS text); the CCCTRL text says "equal to or greater";
 *   - OUTMODE 0101 and 0110 clear OFLAG on a rising secondary edge (after
 *     SIPS); "secondary source input edge" does not say which;
 *   - OUTMODE 0100 picks COMP1 while OFLAG is 0 and COMP2 while it is 1
 *     (39.4.2.13), whatever CMPMODE says.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/bitops.h"
#include "qemu/host-utils.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qapi/error.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-clock.h"
#include "hw/core/qdev-properties.h"
#include "hw/gpio/mpc57xx_siul2.h"
#include "hw/timer/mpc5744p_etimer.h"
#include "migration/vmstate.h"

/* Channel registers (39.3), 0x20 apart */
#define CH_STRIDE       0x20
#define A_COMP1         0x00
#define A_COMP2         0x02
#define A_CAPT1         0x04
#define A_CAPT2         0x06
#define A_LOAD          0x08
#define A_HOLD          0x0a
#define A_CNTR          0x0c
#define A_CTRL1         0x0e
#define A_CTRL2         0x10
#define A_CTRL3         0x12
#define A_STS           0x14
#define A_INTDMA        0x16
#define A_CMPLD1        0x18
#define A_CMPLD2        0x1a
#define A_CCCTRL        0x1c
#define A_FILT          0x1e
/* Module registers */
#define A_WDTOL         0x100
#define A_WDTOH         0x102
#define A_ENBL          0x10c
#define A_DREQ0         0x110
#define A_DREQ3         0x116

#define CTRL1_CNTMODE(v)    (((v) >> 13) & 7)
#define CTRL1_CNTMODE_MASK  0xe000
#define CTRL1_PRISRC(v)     (((v) >> 8) & 0x1f)
#define CTRL1_ONCE          0x0080
#define CTRL1_LENGTH        0x0040
#define CTRL1_DIR           0x0020
#define CTRL1_SECSRC(v)     ((v) & 0x1f)

#define CTRL2_OEN           0x8000
#define CTRL2_RDNT          0x4000
#define CTRL2_INPUT         0x2000
#define CTRL2_VAL           0x1000
#define CTRL2_FORCE         0x0800
#define CTRL2_COFRC         0x0400
#define CTRL2_COINIT(v)     (((v) >> 8) & 3)
#define CTRL2_SIPS          0x0080
#define CTRL2_PIPS          0x0040
#define CTRL2_OPS           0x0020
#define CTRL2_MSTR          0x0010
#define CTRL2_OUTMODE(v)    ((v) & 0xf)
#define CTRL2_WMASK         0xdfff  /* INPUT reads the input */

#define CTRL3_WMASK         0xe003  /* STPEN, ROC, DBGEN */
#define CTRL3_ROC(v)        (((v) >> 13) & 3)
#define CTRL3_RESERVED      0x0f00  /* reads 1111 */

#define STS_WDF             0x0200
#define STS_RCF             0x0100
#define STS_ICF2            0x0080
#define STS_ICF1            0x0040
#define STS_IEHF            0x0020
#define STS_IELF            0x0010
#define STS_TOF             0x0008
#define STS_TCF2            0x0004
#define STS_TCF1            0x0002
#define STS_TCF             0x0001
#define STS_MASK            0x03ff
#define STS_CHANNEL         0x00ff  /* the flags of TCnIR */

#define INTDMA_DE           0xf000
#define INTDMA_MASK         0xf3ff

#define CCCTRL_CLC2(v)      (((v) >> 13) & 7)
#define CCCTRL_CLC1(v)      (((v) >> 10) & 7)
#define CCCTRL_CMPMODE(v)   (((v) >> 8) & 3)
#define CCCTRL_CPT2MODE(v)  (((v) >> 6) & 3)
#define CCCTRL_CPT1MODE(v)  (((v) >> 4) & 3)
#define CCCTRL_CFWM(v)      (((v) >> 2) & 3)
#define CCCTRL_ONESHOT      0x0002
#define CCCTRL_ARM          0x0001

#define FILT_MASK           0x07ff
#define ENBL_MASK           0x003f

/* CTRL1[CNTMODE] */
enum {
    MODE_STOP,
    MODE_COUNT,
    MODE_EDGE,
    MODE_GATED,
    MODE_QUAD,
    MODE_SIGNED,
    MODE_TRIGGERED,
    MODE_CASCADE,
};

/* CTRL1[PRISRC], [SECSRC] */
#define SRC_PIN(n)          (n)
#define SRC_AUX(n)          (8 + (n))
#define SRC_OUT(n)          (16 + (n))
#define SRC_CLK             0x18

/* The loop limit when outputs feed inputs back within the module */
#define SETTLE_MAX          16

static bool et_out_level(MPC5744PETimerState *s, int n)
{
    MPC5744PETimerChannel *c = &s->ch[n];

    return c->oflag ^ !!(c->ctrl2 & CTRL2_OPS);
}

/* The level of a source (Table in 39.3.8) before PIPS or SIPS */
static bool et_src_level(MPC5744PETimerState *s, unsigned src)
{
    if (src < MPC5744P_ETIMER_NUM_CH) {
        /* A pin a channel drives shows that channel's output */
        if (s->ch[src].ctrl2 & CTRL2_OEN) {
            return et_out_level(s, src);
        }
        return s->etc_in[src];
    }
    if (src >= SRC_AUX(0) && src < SRC_AUX(MPC5744P_ETIMER_NUM_AUX)) {
        return s->aux_in[src - SRC_AUX(0)];
    }
    if (src >= SRC_OUT(0) && src < SRC_OUT(MPC5744P_ETIMER_NUM_CH)) {
        return et_out_level(s, src - SRC_OUT(0));
    }
    return false;
}

static bool et_pri_level(MPC5744PETimerState *s, int n)
{
    MPC5744PETimerChannel *c = &s->ch[n];
    unsigned src = CTRL1_PRISRC(c->ctrl1);

    if (src >= SRC_CLK || src == SRC_OUT(n)) {
        return false;
    }
    return et_src_level(s, src) ^ !!(c->ctrl2 & CTRL2_PIPS);
}

static bool et_sec_level(MPC5744PETimerState *s, int n)
{
    MPC5744PETimerChannel *c = &s->ch[n];

    return et_src_level(s, CTRL1_SECSRC(c->ctrl1)) ^
           !!(c->ctrl2 & CTRL2_SIPS);
}

/* The channel counts: enabled, in a counting mode, triggered if need be */
static bool et_active(MPC5744PETimerState *s, int n)
{
    MPC5744PETimerChannel *c = &s->ch[n];
    unsigned mode = CTRL1_CNTMODE(c->ctrl1);

    if (!(s->enbl & BIT(n)) || mode == MODE_STOP) {
        return false;
    }
    if (CTRL1_PRISRC(c->ctrl1) == SRC_OUT(n)) {
        return false;   /* its own output: "the result is no counting" */
    }
    return mode != MODE_TRIGGERED || c->trig_run;
}

/* Counting direction when the count does not come from a quadrature */
static bool et_down(MPC5744PETimerState *s, int n)
{
    MPC5744PETimerChannel *c = &s->ch[n];
    bool down = c->ctrl1 & CTRL1_DIR;

    if (CTRL1_CNTMODE(c->ctrl1) == MODE_SIGNED) {
        down ^= c->sec;     /* secondary 1 = minus */
    }
    return down;
}

/*
 * The clock period in half bus cycles when the channel counts a prescaled
 * MOTC_CLK at this moment, 0 when it does not
 */
static uint32_t et_clock_div2(MPC5744PETimerState *s, int n)
{
    MPC5744PETimerChannel *c = &s->ch[n];
    unsigned src = CTRL1_PRISRC(c->ctrl1);
    uint32_t pre;

    if (src < SRC_CLK || !et_active(s, n) || !clock_get_hz(s->clk)) {
        return 0;
    }
    pre = 1u << (src - SRC_CLK);
    switch (CTRL1_CNTMODE(c->ctrl1)) {
    case MODE_COUNT:
    case MODE_SIGNED:
    case MODE_TRIGGERED:
        return 2 * pre;
    case MODE_EDGE:
        /* Both edges of the prescaled clock (not valid for divide by 1) */
        return pre;
    case MODE_GATED:
        return c->sec ? 2 * pre : 0;
    default:
        return 0;   /* quadrature and cascade count events, not a clock */
    }
}

/* The comparators in use: bit 0 COMP1, bit 1 COMP2 */
static unsigned et_comps(MPC5744PETimerChannel *c, bool down)
{
    unsigned cmpmode = CCCTRL_CMPMODE(c->ccctrl);
    unsigned m = 0;

    if (CTRL2_OUTMODE(c->ctrl2) == 4) {
        return c->oflag ? 2 : 1;
    }
    if ((cmpmode & 1) == down) {
        m |= 1;
    }
    if (((cmpmode >> 1) & 1) == down) {
        m |= 2;
    }
    return m;
}

/* Counts until the next one that matters: a compare or a roll-over */
static uint32_t et_distance(MPC5744PETimerChannel *c, bool down)
{
    unsigned comps = et_comps(c, down);
    uint32_t d = down ? c->cntr + 1u : 0x10000u - c->cntr;

    if (comps & 1) {
        d = MIN(d, (uint16_t)(down ? c->cntr - c->comp1
                                   : c->comp1 - c->cntr) + 1u);
    }
    if (comps & 2) {
        d = MIN(d, (uint16_t)(down ? c->cntr - c->comp2
                                   : c->comp2 - c->cntr) + 1u);
    }
    return d;
}

static void et_step(MPC5744PETimerState *s, int n, bool down, int depth);

/* A compare event of channel @n (39.4.2.13-16) */
static void et_compare(MPC5744PETimerState *s, int n, bool m1, bool m2,
                       bool down, int depth)
{
    MPC5744PETimerChannel *c = &s->ch[n];
    unsigned clc1 = CCCTRL_CLC1(c->ccctrl);
    unsigned clc2 = CCCTRL_CLC2(c->ccctrl);
    uint16_t cmpld1 = c->cmpld1, cmpld2 = c->cmpld2;
    bool on1, on2, load_cntr = false;
    uint16_t cntr_val = 0;
    int m;

    c->sts |= STS_TCF | (m1 ? STS_TCF1 : 0) | (m2 ? STS_TCF2 : 0);

    switch (CTRL2_OUTMODE(c->ctrl2)) {
    case 1:
        c->oflag = false;
        break;
    case 2:
    case 7:
        c->oflag = true;
        break;
    case 3:
    case 4:
        c->oflag = !c->oflag;
        break;
    case 5:
        c->oflag |= m1;
        break;
    case 6:
        c->oflag |= m2;
        break;
    case 8:
        if (m1) {
            c->oflag = true;
        }
        if (m2) {
            c->oflag = false;
        }
        break;
    }

    /*
     * Compare loads: bit 0 of CLCx picks the compare that loads (COMP1,
     * COMP2), bit 2 the source (CMPLD1, CMPLD2), 11x loads CNTR instead
     */
    on1 = (clc1 >= 2) && ((clc1 & 1) ? m2 : m1);
    on2 = (clc2 >= 2) && ((clc2 & 1) ? m2 : m1);
    if (on2) {
        if (clc2 >= 6) {
            load_cntr = true;
            cntr_val = cmpld2;
        } else {
            c->comp2 = (clc2 & 4) ? cmpld2 : cmpld1;
        }
    }
    if (on1) {
        if (clc1 >= 6) {
            load_cntr = true;       /* CMPLD1 has priority */
            cntr_val = cmpld1;
        } else {
            c->comp1 = (clc1 & 4) ? cmpld2 : cmpld1;
        }
    }

    if (load_cntr) {
        c->cntr = cntr_val;
    } else if (c->ctrl1 & CTRL1_LENGTH) {
        c->cntr = c->load;
    } else if (down) {
        if (c->cntr-- == 0) {
            c->sts |= STS_TOF;
        }
    } else {
        if (++c->cntr == 0) {
            c->sts |= STS_TOF;
        }
    }

    if (c->ctrl1 & CTRL1_ONCE) {
        /* OUTMODE 0100 goes on from COMP1 to COMP2, then stops */
        if (CTRL2_OUTMODE(c->ctrl2) != 4 || m2) {
            c->ctrl1 &= ~CTRL1_CNTMODE_MASK;
        }
    }
    c->trig_run = false;

    /* Master mode: the other channels see the compare (39.4.3.4) */
    if (c->ctrl2 & CTRL2_MSTR) {
        for (m = 0; m < MPC5744P_ETIMER_NUM_CH; m++) {
            MPC5744PETimerChannel *o = &s->ch[m];

            if (m == n) {
                continue;
            }
            if (o->ctrl2 & CTRL2_COFRC) {
                o->oflag = o->ctrl2 & CTRL2_VAL;
            }
            switch (CTRL2_COINIT(o->ctrl2)) {
            case 1:
                o->cntr = o->load;
                break;
            case 2:
                o->cntr = et_down(s, m) ? o->cmpld2 : o->cmpld1;
                break;
            }
        }
    }

    /* Cascade: a channel counting this one's compares (39.4.2.9) */
    for (m = 0; depth < 2 && m < MPC5744P_ETIMER_NUM_CH; m++) {
        MPC5744PETimerChannel *o = &s->ch[m];

        if (m != n && CTRL1_CNTMODE(o->ctrl1) == MODE_CASCADE &&
            CTRL1_PRISRC(o->ctrl1) == SRC_OUT(n) && et_active(s, m)) {
            et_step(s, m, down ^ !!(o->ctrl1 & CTRL1_DIR), depth + 1);
        }
    }
}

/* One count of channel @n */
static void et_step(MPC5744PETimerState *s, int n, bool down, int depth)
{
    MPC5744PETimerChannel *c = &s->ch[n];
    unsigned comps = et_comps(c, down);
    bool m1 = (comps & 1) && c->cntr == c->comp1;
    bool m2 = (comps & 2) && c->cntr == c->comp2;

    if (m1 || m2) {
        et_compare(s, n, m1, m2, down, depth);
        return;
    }
    if (down ? c->cntr == 0 : c->cntr == 0xffff) {
        c->sts |= STS_TOF;
        if (CTRL2_OUTMODE(c->ctrl2) == 7) {
            c->oflag = false;
        }
    }
    c->cntr += down ? -1 : 1;
}

/*
 * True if the next count of channel @n changes nothing at all. With
 * LENGTH set and a compare value equal to the value the counter is
 * reinitialised with (COMP2 = LOAD = 0 is the usual one), every count is
 * a compare that reloads the same value: once the flags are set, the
 * channel stays as it is until software writes to it. Such a count is
 * not an event, or the timer would fire on every count of the clock.
 */
static bool et_idle_count(MPC5744PETimerState *s, int n, bool down)
{
    MPC5744PETimerChannel *c = &s->ch[n], old;
    bool same;
    int m;

    if (et_distance(c, down) != 1 || (c->ctrl2 & CTRL2_MSTR)) {
        return false;
    }
    for (m = 0; m < MPC5744P_ETIMER_NUM_CH; m++) {
        if (m != n && CTRL1_CNTMODE(s->ch[m].ctrl1) == MODE_CASCADE &&
            CTRL1_PRISRC(s->ch[m].ctrl1) == SRC_OUT(n)) {
            return false;
        }
    }
    memcpy(&old, c, sizeof(old));
    et_step(s, n, down, 0);
    same = !memcmp(&old, c, sizeof(old));
    memcpy(c, &old, sizeof(old));
    return same;
}

/* @k counts of channel @n in one direction, stopping if counting ends */
static void et_count(MPC5744PETimerState *s, int n, uint64_t k)
{
    MPC5744PETimerChannel *c = &s->ch[n];
    bool down = et_down(s, n);

    while (k > 0 && et_active(s, n)) {
        uint32_t d = et_distance(c, down);

        if (d == 1 && et_idle_count(s, n, down)) {
            return;
        }
        if (k < d) {
            c->cntr += down ? -(uint16_t)k : (uint16_t)k;
            return;
        }
        c->cntr += down ? -(uint16_t)(d - 1) : (uint16_t)(d - 1);
        k -= d;
        et_step(s, n, down, 0);
    }
}

/* Counts of the channel's clock made from its base time to @t */
static uint64_t et_ticks_at(MPC5744PETimerState *s, MPC5744PETimerChannel *c,
                            int64_t t)
{
    if (t <= c->base_ns) {
        return 0;
    }
    return muldiv64(t - c->base_ns, clock_get_hz(s->clk), 500000000) /
           c->div2;
}

/* When the clock-driven channel @n makes its next count that matters */
static int64_t et_next_ns(MPC5744PETimerState *s, int n)
{
    MPC5744PETimerChannel *c = &s->ch[n];
    uint64_t tick, half;
    int64_t t;

    if (!c->div2 || et_idle_count(s, n, et_down(s, n))) {
        return INT64_MAX;
    }
    tick = c->ticks + et_distance(c, et_down(s, n));
    half = tick * c->div2;
    t = c->base_ns + muldiv64(half, 500000000, clock_get_hz(s->clk));
    while (et_ticks_at(s, c, t) < tick) {
        t++;
    }
    return t;
}

/* Bring the clock-driven channel @n up to @t */
static void et_catch_up(MPC5744PETimerState *s, int n, int64_t t)
{
    MPC5744PETimerChannel *c = &s->ch[n];
    uint64_t target;

    if (!c->div2) {
        return;
    }
    target = et_ticks_at(s, c, t);
    if (target > c->ticks) {
        uint64_t k = target - c->ticks;

        c->ticks = target;
        et_count(s, n, k);
    }
}

/*
 * Restart the count of time of each channel whose clock started, stopped
 * or changed rate; @force restarts every one (a new MOTC_CLK frequency)
 */
static void et_rebase(MPC5744PETimerState *s, int64_t now, bool force)
{
    int n;

    for (n = 0; n < MPC5744P_ETIMER_NUM_CH; n++) {
        MPC5744PETimerChannel *c = &s->ch[n];
        uint32_t div2 = et_clock_div2(s, n);

        if (force || div2 != c->div2) {
            c->div2 = div2;
            c->base_ns = now;
            c->ticks = 0;
        }
    }
}

/* Drive OFLAG to the "oflag" and "etc" lines; true if any level changed */
static bool et_outputs(MPC5744PETimerState *s)
{
    bool changed = false;
    int n;

    for (n = 0; n < MPC5744P_ETIMER_NUM_CH; n++) {
        MPC5744PETimerChannel *c = &s->ch[n];
        uint8_t level, pin;

        switch (CTRL2_OUTMODE(c->ctrl2)) {
        case 9:
            c->oflag = et_active(s, n);
            break;
        case 10:
            c->oflag = et_active(s, n) && !et_down(s, n);
            break;
        }
        level = et_out_level(s, n);
        pin = (c->ctrl2 & CTRL2_OEN) ? level : MPC57XX_SIUL2_MODULE_HIZ;
        if (level != s->out_level[n]) {
            s->out_level[n] = level;
            qemu_set_irq(s->oflag_out[n], level);
            changed = true;
        }
        if (pin != s->pin_level[n]) {
            s->pin_level[n] = pin;
            qemu_set_irq(s->etc[n], pin);
            changed = true;
        }
    }
    return changed;
}

/* A capture of channel @n on a secondary edge (39.4.3.3) */
static void et_capture(MPC5744PETimerState *s, int n, bool rising)
{
    MPC5744PETimerChannel *c = &s->ch[n];
    unsigned m1 = CCCTRL_CPT1MODE(c->ccctrl);
    unsigned m2 = CCCTRL_CPT2MODE(c->ccctrl);
    unsigned cfwm = CCCTRL_CFWM(c->ccctrl);
    bool second, both = m1 && m2;
    unsigned mode;

    if (!(c->ccctrl & CCCTRL_ARM) || (!m1 && !m2)) {
        return;
    }
    second = both ? c->capt2_next : !m1;
    mode = second ? m2 : m1;
    /* 01 falling, 10 rising, 11 both */
    if (!(mode & (rising ? 2 : 1))) {
        return;
    }
    if (second) {
        if (c->capt2_n < MPC5744P_ETIMER_FIFO_DEPTH) {
            c->capt2[c->capt2_n++] = c->cntr;
        }
        if (c->capt2_n > cfwm) {
            c->sts |= STS_ICF2;
        }
    } else {
        if (c->capt1_n < MPC5744P_ETIMER_FIFO_DEPTH) {
            c->capt1[c->capt1_n++] = c->cntr;
        }
        if (c->capt1_n > cfwm) {
            c->sts |= STS_ICF1;
        }
    }
    if (CTRL3_ROC(c->ctrl3) & (second ? 2 : 1)) {
        c->cntr = c->load;
    }
    if (both) {
        c->capt2_next = !second;
    }
    if ((c->ccctrl & CCCTRL_ONESHOT) && (!both || second)) {
        c->ccctrl &= ~CCCTRL_ARM;
    }
}

static void et_quad_step(MPC5744PETimerState *s, int n, bool up)
{
    MPC5744PETimerChannel *c = &s->ch[n];

    et_step(s, n, !up ^ !!(c->ctrl1 & CTRL1_DIR), 0);
}

/* An edge of the secondary source of channel @n, after SIPS */
static void et_sec_edge(MPC5744PETimerState *s, int n, bool rising)
{
    MPC5744PETimerChannel *c = &s->ch[n];
    unsigned mode = CTRL1_CNTMODE(c->ctrl1);

    /* Stop mode also disables the input transition interrupts */
    if (!(s->enbl & BIT(n)) || mode == MODE_STOP) {
        return;
    }
    c->sts |= rising ? STS_IEHF : STS_IELF;
    et_capture(s, n, rising);
    if (rising) {
        switch (CTRL2_OUTMODE(c->ctrl2)) {
        case 5:
        case 6:
            c->oflag = false;
            break;
        }
    }
    switch (mode) {
    case MODE_TRIGGERED:
        if (rising) {
            c->trig_run = !c->trig_run;
        }
        break;
    case MODE_QUAD:
        if (et_active(s, n)) {
            et_quad_step(s, n, c->pri == c->sec);
        }
        break;
    }
}

/* An edge of the primary source of channel @n, after PIPS */
static void et_pri_edge(MPC5744PETimerState *s, int n, bool rising)
{
    MPC5744PETimerChannel *c = &s->ch[n];

    if (!et_active(s, n) || CTRL1_PRISRC(c->ctrl1) >= SRC_CLK) {
        return;
    }
    switch (CTRL1_CNTMODE(c->ctrl1)) {
    case MODE_COUNT:
    case MODE_SIGNED:
    case MODE_TRIGGERED:
        if (rising) {
            et_step(s, n, et_down(s, n), 0);
        }
        break;
    case MODE_EDGE:
        et_step(s, n, et_down(s, n), 0);
        break;
    case MODE_GATED:
        if (rising && c->sec) {
            et_step(s, n, et_down(s, n), 0);
        }
        break;
    case MODE_QUAD:
        et_quad_step(s, n, c->pri != c->sec);
        break;
    }
}

/* Look for edges on every channel's sources; true if there were any */
static bool et_inputs(MPC5744PETimerState *s)
{
    bool any = false;
    int n;

    for (n = 0; n < MPC5744P_ETIMER_NUM_CH; n++) {
        MPC5744PETimerChannel *c = &s->ch[n];
        bool pri = et_pri_level(s, n);
        bool sec = et_sec_level(s, n);
        bool pe = pri != c->pri, se = sec != c->sec;

        c->pri = pri;
        c->sec = sec;
        if (se) {
            et_sec_edge(s, n, sec);
        }
        if (pe) {
            et_pri_edge(s, n, pri);
        }
        any |= pe || se;
    }
    return any;
}

/* Pass output changes to the inputs that watch them until nothing moves */
static void et_settle(MPC5744PETimerState *s, int64_t now)
{
    int i;

    for (i = 0; i < SETTLE_MAX; i++) {
        bool changed = et_outputs(s);

        if (!et_inputs(s) && !changed) {
            break;
        }
    }
    et_rebase(s, now, false);
}

/* Run the clock-driven channels to @now, event by event */
static void et_sync(MPC5744PETimerState *s, int64_t now)
{
    int n;

    for (;;) {
        int64_t t = INT64_MAX;

        for (n = 0; n < MPC5744P_ETIMER_NUM_CH; n++) {
            t = MIN(t, et_next_ns(s, n));
        }
        if (t > now) {
            break;
        }
        for (n = 0; n < MPC5744P_ETIMER_NUM_CH; n++) {
            et_catch_up(s, n, t);
        }
        et_settle(s, t);
    }
    for (n = 0; n < MPC5744P_ETIMER_NUM_CH; n++) {
        et_catch_up(s, n, now);
    }
}

static void et_update_irq(MPC5744PETimerState *s)
{
    bool rcf = false;
    int n;

    for (n = 0; n < MPC5744P_ETIMER_NUM_CH; n++) {
        MPC5744PETimerChannel *c = &s->ch[n];

        qemu_set_irq(s->irq[MPC5744P_ETIMER_IRQ_TC(n)],
                     !!(c->sts & c->intdma & STS_CHANNEL));
        if (!(n & 1)) {
            rcf |= c->sts & c->intdma & STS_RCF;
        }
    }
    qemu_set_irq(s->irq[MPC5744P_ETIMER_IRQ_WTIF],
                 !!(s->ch[0].sts & s->ch[0].intdma & STS_WDF));
    qemu_set_irq(s->irq[MPC5744P_ETIMER_IRQ_RCF], rcf);
}

static void et_schedule(MPC5744PETimerState *s)
{
    int64_t t = INT64_MAX;
    int n;

    for (n = 0; n < MPC5744P_ETIMER_NUM_CH; n++) {
        t = MIN(t, et_next_ns(s, n));
    }
    if (t == INT64_MAX) {
        timer_del(s->timer);
    } else {
        timer_mod(s->timer, t);
    }
}

/* After a change: outputs, inputs, interrupts and the next event */
static void et_update(MPC5744PETimerState *s, int64_t now)
{
    et_settle(s, now);
    et_update_irq(s);
    et_schedule(s);
}

static void et_timer(void *opaque)
{
    MPC5744PETimerState *s = opaque;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    et_sync(s, now);
    et_update(s, now);
}

static uint16_t et_fifo_pop(uint16_t *fifo, uint8_t *count)
{
    uint16_t v = fifo[0];

    if (*count) {
        memmove(fifo, fifo + 1, (MPC5744P_ETIMER_FIFO_DEPTH - 1) * 2);
        (*count)--;
    }
    return v;
}

static uint16_t et_ch_read(MPC5744PETimerState *s, int n, hwaddr reg)
{
    MPC5744PETimerChannel *c = &s->ch[n];
    int m;

    switch (reg) {
    case A_COMP1:
        return c->comp1;
    case A_COMP2:
        return c->comp2;
    case A_CAPT1:
        return et_fifo_pop(c->capt1, &c->capt1_n);
    case A_CAPT2:
        return et_fifo_pop(c->capt2, &c->capt2_n);
    case A_LOAD:
        return c->load;
    case A_HOLD:
        return c->hold;
    case A_CNTR:
        /* A read of any counter latches every counter (39.3.6) */
        for (m = 0; m < MPC5744P_ETIMER_NUM_CH; m++) {
            s->ch[m].hold = s->ch[m].cntr;
        }
        return c->cntr;
    case A_CTRL1:
        return c->ctrl1;
    case A_CTRL2:
        return (c->ctrl2 & ~(CTRL2_FORCE | CTRL2_INPUT)) |
               (c->sec ? CTRL2_INPUT : 0);
    case A_CTRL3:
        return (c->ctrl3 & CTRL3_WMASK) | CTRL3_RESERVED |
               (c->capt2_n << 5) | (c->capt1_n << 2);
    case A_STS:
        return c->sts;
    case A_INTDMA:
        return c->intdma;
    case A_CMPLD1:
        return c->cmpld1;
    case A_CMPLD2:
        return c->cmpld2;
    case A_CCCTRL:
        return c->ccctrl;
    case A_FILT:
        return c->filt;
    }
    g_assert_not_reached();
}

static uint16_t et_read16(MPC5744PETimerState *s, hwaddr addr)
{
    if (addr < MPC5744P_ETIMER_NUM_CH * CH_STRIDE) {
        return et_ch_read(s, addr / CH_STRIDE, addr % CH_STRIDE);
    }
    switch (addr) {
    case A_WDTOL:
        return s->wdtol;
    case A_WDTOH:
        return s->wdtoh;
    case A_ENBL:
        return s->enbl;
    case A_DREQ0 ... A_DREQ3:
        return s->dreq[(addr - A_DREQ0) / 2];
    }
    qemu_log_mask(LOG_GUEST_ERROR, "%s: read of reserved offset 0x%"
                  HWADDR_PRIx "\n", s->name, addr);
    return 0;
}

static void et_ch_write(MPC5744PETimerState *s, int n, hwaddr reg,
                        uint16_t val)
{
    MPC5744PETimerChannel *c = &s->ch[n];

    switch (reg) {
    case A_COMP1:
        c->comp1 = val;
        break;
    case A_COMP2:
        c->comp2 = val;
        break;
    case A_LOAD:
        c->load = val;
        break;
    case A_CNTR:
        c->cntr = val;
        break;
    case A_CTRL1:
        if (CTRL1_CNTMODE(val) != CTRL1_CNTMODE(c->ctrl1)) {
            c->trig_run = false;
        }
        c->ctrl1 = val;
        break;
    case A_CTRL2:
        c->ctrl2 = val & CTRL2_WMASK & ~CTRL2_FORCE;
        if (val & CTRL2_FORCE) {
            c->oflag = val & CTRL2_VAL;
        }
        if (val & CTRL2_RDNT) {
            qemu_log_mask(LOG_UNIMP, "%s: channel %d: redundant channel "
                          "checking is not modelled\n", s->name, n);
        }
        if (CTRL2_OUTMODE(val) == 0xf) {
            qemu_log_mask(LOG_UNIMP, "%s: channel %d: the gated clock "
                          "output (OUTMODE 1111) is not modelled\n",
                          s->name, n);
        } else if (CTRL2_OUTMODE(val) >= 0xb) {
            qemu_log_mask(LOG_GUEST_ERROR, "%s: channel %d: reserved "
                          "OUTMODE %d\n", s->name, n, CTRL2_OUTMODE(val));
        }
        break;
    case A_CTRL3:
        c->ctrl3 = val & CTRL3_WMASK;
        break;
    case A_STS:
        c->sts &= ~(val & STS_MASK);
        break;
    case A_INTDMA:
        c->intdma = val & INTDMA_MASK;
        if (val & INTDMA_DE) {
            qemu_log_mask(LOG_UNIMP, "%s: channel %d: DMA requests are not "
                          "modelled\n", s->name, n);
        }
        break;
    case A_CMPLD1:
        c->cmpld1 = val;
        break;
    case A_CMPLD2:
        c->cmpld2 = val;
        break;
    case A_CCCTRL:
        if ((val & CCCTRL_ARM) && !(c->ccctrl & CCCTRL_ARM)) {
            c->capt2_next = false;  /* circuit 1 is armed first */
        }
        c->ccctrl = val;
        break;
    case A_FILT:
        c->filt = val & FILT_MASK;
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "%s: channel %d: write to read-only "
                      "offset 0x%" HWADDR_PRIx "\n", s->name, n, reg);
        break;
    }
}

static void et_write16(MPC5744PETimerState *s, hwaddr addr, uint16_t val)
{
    if (addr < MPC5744P_ETIMER_NUM_CH * CH_STRIDE) {
        et_ch_write(s, addr / CH_STRIDE, addr % CH_STRIDE, val);
        return;
    }
    switch (addr) {
    case A_WDTOL:
    case A_WDTOH:
        if (addr == A_WDTOL) {
            s->wdtol = val;
        } else {
            s->wdtoh = val;
        }
        if (val) {
            qemu_log_mask(LOG_UNIMP, "%s: the watchdog is not modelled\n",
                          s->name);
        }
        break;
    case A_ENBL:
        s->enbl = val & ENBL_MASK;
        break;
    case A_DREQ0 ... A_DREQ3:
        s->dreq[(addr - A_DREQ0) / 2] = val;
        if (val) {
            qemu_log_mask(LOG_UNIMP, "%s: DMA requests are not modelled\n",
                          s->name);
        }
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "%s: write to reserved offset 0x%"
                      HWADDR_PRIx "\n", s->name, addr);
        break;
    }
}

static MemTxResult et_read(void *opaque, hwaddr addr, uint64_t *data,
                           unsigned size, MemTxAttrs attrs)
{
    MPC5744PETimerState *s = opaque;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    et_sync(s, now);
    *data = et_read16(s, addr);
    et_update(s, now);
    return MEMTX_OK;
}

static MemTxResult et_write(void *opaque, hwaddr addr, uint64_t data,
                            unsigned size, MemTxAttrs attrs)
{
    MPC5744PETimerState *s = opaque;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    et_sync(s, now);
    et_write16(s, addr, data);
    et_update(s, now);
    return MEMTX_OK;
}

static const MemoryRegionOps et_ops = {
    .read_with_attrs = et_read,
    .write_with_attrs = et_write,
    .endianness = DEVICE_BIG_ENDIAN,
    /* The registers are not byte accessible (39.3) */
    .valid.min_access_size = 2,
    .valid.max_access_size = 4,
    .impl.min_access_size = 2,
    .impl.max_access_size = 2,
};

static void et_input_change(MPC5744PETimerState *s)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    et_sync(s, now);
    et_update(s, now);
}

static void et_etc_in(void *opaque, int n, int level)
{
    MPC5744PETimerState *s = opaque;

    s->etc_in[n] = level == 1;
    et_input_change(s);
}

static void et_aux_in(void *opaque, int n, int level)
{
    MPC5744PETimerState *s = opaque;

    s->aux_in[n] = level == 1;
    et_input_change(s);
}

static void et_clock_update(void *opaque, ClockEvent event)
{
    MPC5744PETimerState *s = opaque;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    if (event == ClockPreUpdate) {
        et_sync(s, now);
        return;
    }
    et_rebase(s, now, true);
    et_update(s, now);
}

static void et_reset_enter(Object *obj, ResetType type)
{
    MPC5744PETimerState *s = MPC5744P_ETIMER(obj);
    int n;

    memset(s->ch, 0, sizeof(s->ch));
    s->wdtol = 0;
    s->wdtoh = 0;
    s->enbl = ENBL_MASK;
    memset(s->dreq, 0, sizeof(s->dreq));
    for (n = 0; n < MPC5744P_ETIMER_NUM_CH; n++) {
        s->ch[n].base_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    }
    timer_del(s->timer);
}

static void et_reset_hold(Object *obj, ResetType type)
{
    MPC5744PETimerState *s = MPC5744P_ETIMER(obj);
    int n;

    /* OFLAG cleared, the pins not driven (39.5) */
    for (n = 0; n < MPC5744P_ETIMER_NUM_CH; n++) {
        s->out_level[n] = 0;
        s->pin_level[n] = MPC57XX_SIUL2_MODULE_HIZ;
        qemu_set_irq(s->oflag_out[n], 0);
        qemu_set_irq(s->etc[n], MPC57XX_SIUL2_MODULE_HIZ);
    }
    for (n = 0; n < MPC5744P_ETIMER_NUM_CH; n++) {
        s->ch[n].pri = et_pri_level(s, n);
        s->ch[n].sec = et_sec_level(s, n);
    }
    et_update_irq(s);
}

static void et_init(Object *obj)
{
    MPC5744PETimerState *s = MPC5744P_ETIMER(obj);
    DeviceState *dev = DEVICE(obj);
    int i;

    memory_region_init_io(&s->mmio, obj, &et_ops, s, TYPE_MPC5744P_ETIMER,
                          MPC5744P_ETIMER_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    for (i = 0; i < MPC5744P_ETIMER_NUM_IRQS; i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq[i]);
    }
    qdev_init_gpio_out_named(dev, s->etc, MPC5744P_ETIMER_ETC,
                             MPC5744P_ETIMER_NUM_CH);
    qdev_init_gpio_out_named(dev, s->oflag_out, MPC5744P_ETIMER_OFLAG,
                             MPC5744P_ETIMER_NUM_CH);
    qdev_init_gpio_in_named(dev, et_etc_in, MPC5744P_ETIMER_ETC_IN,
                            MPC5744P_ETIMER_NUM_CH);
    qdev_init_gpio_in_named(dev, et_aux_in, MPC5744P_ETIMER_AUX,
                            MPC5744P_ETIMER_NUM_AUX);
    s->clk = qdev_init_clock_in(dev, "clk", et_clock_update, s,
                                ClockPreUpdate | ClockUpdate);
    s->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, et_timer, s);
}

static void et_realize(DeviceState *dev, Error **errp)
{
    MPC5744PETimerState *s = MPC5744P_ETIMER(dev);

    s->name = g_strdup_printf("mpc5744p-etimer_%d", s->instance);
}

static void et_unrealize(DeviceState *dev)
{
    MPC5744PETimerState *s = MPC5744P_ETIMER(dev);

    g_free(s->name);
}

static const VMStateDescription vmstate_et_ch = {
    .name = "mpc5744p-etimer-channel",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(comp1, MPC5744PETimerChannel),
        VMSTATE_UINT16(comp2, MPC5744PETimerChannel),
        VMSTATE_UINT16(load, MPC5744PETimerChannel),
        VMSTATE_UINT16(hold, MPC5744PETimerChannel),
        VMSTATE_UINT16(cntr, MPC5744PETimerChannel),
        VMSTATE_UINT16(ctrl1, MPC5744PETimerChannel),
        VMSTATE_UINT16(ctrl2, MPC5744PETimerChannel),
        VMSTATE_UINT16(ctrl3, MPC5744PETimerChannel),
        VMSTATE_UINT16(sts, MPC5744PETimerChannel),
        VMSTATE_UINT16(intdma, MPC5744PETimerChannel),
        VMSTATE_UINT16(cmpld1, MPC5744PETimerChannel),
        VMSTATE_UINT16(cmpld2, MPC5744PETimerChannel),
        VMSTATE_UINT16(ccctrl, MPC5744PETimerChannel),
        VMSTATE_UINT16(filt, MPC5744PETimerChannel),
        VMSTATE_UINT16_ARRAY(capt1, MPC5744PETimerChannel,
                             MPC5744P_ETIMER_FIFO_DEPTH),
        VMSTATE_UINT16_ARRAY(capt2, MPC5744PETimerChannel,
                             MPC5744P_ETIMER_FIFO_DEPTH),
        VMSTATE_UINT8(capt1_n, MPC5744PETimerChannel),
        VMSTATE_UINT8(capt2_n, MPC5744PETimerChannel),
        VMSTATE_BOOL(capt2_next, MPC5744PETimerChannel),
        VMSTATE_BOOL(oflag, MPC5744PETimerChannel),
        VMSTATE_BOOL(pri, MPC5744PETimerChannel),
        VMSTATE_BOOL(sec, MPC5744PETimerChannel),
        VMSTATE_BOOL(trig_run, MPC5744PETimerChannel),
        VMSTATE_INT64(base_ns, MPC5744PETimerChannel),
        VMSTATE_UINT32(div2, MPC5744PETimerChannel),
        VMSTATE_UINT64(ticks, MPC5744PETimerChannel),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_et = {
    .name = TYPE_MPC5744P_ETIMER,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_STRUCT_ARRAY(ch, MPC5744PETimerState, MPC5744P_ETIMER_NUM_CH,
                             1, vmstate_et_ch, MPC5744PETimerChannel),
        VMSTATE_UINT16(wdtol, MPC5744PETimerState),
        VMSTATE_UINT16(wdtoh, MPC5744PETimerState),
        VMSTATE_UINT16(enbl, MPC5744PETimerState),
        VMSTATE_UINT16_ARRAY(dreq, MPC5744PETimerState, 4),
        VMSTATE_BOOL_ARRAY(etc_in, MPC5744PETimerState,
                           MPC5744P_ETIMER_NUM_CH),
        VMSTATE_BOOL_ARRAY(aux_in, MPC5744PETimerState,
                           MPC5744P_ETIMER_NUM_AUX),
        VMSTATE_UINT8_ARRAY(out_level, MPC5744PETimerState,
                            MPC5744P_ETIMER_NUM_CH),
        VMSTATE_UINT8_ARRAY(pin_level, MPC5744PETimerState,
                            MPC5744P_ETIMER_NUM_CH),
        VMSTATE_TIMER_PTR(timer, MPC5744PETimerState),
        VMSTATE_CLOCK(clk, MPC5744PETimerState),
        VMSTATE_END_OF_LIST()
    }
};

static const Property et_properties[] = {
    DEFINE_PROP_UINT8("instance", MPC5744PETimerState, instance, 0),
};

static void et_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "MPC5744P eTimer (e200 fork)";
    dc->realize = et_realize;
    dc->unrealize = et_unrealize;
    dc->vmsd = &vmstate_et;
    rc->phases.enter = et_reset_enter;
    rc->phases.hold = et_reset_hold;
    device_class_set_props(dc, et_properties);
}

static const TypeInfo et_info = {
    .name          = TYPE_MPC5744P_ETIMER,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PETimerState),
    .instance_init = et_init,
    .class_init    = et_class_init,
};

static void et_register_types(void)
{
    type_register_static(&et_info);
}

type_init(et_register_types)
