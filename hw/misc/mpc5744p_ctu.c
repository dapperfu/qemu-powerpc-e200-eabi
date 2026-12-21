/*
 * MPC5744P Cross Triggering Unit (CTU)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU.
 *
 * Reference: reference/MPC5744PRM.pdf
 * Revision: Rev. 6, 06/2016
 * Section: chapter 41 (registers 41.5, functional description 41.6,
 * interrupts 41.7), 7.8.6 (Figure 7-6, Table 7-26), Table 7-16
 *
 * Modelled:
 *   - the TGS (41.6.1-41.6.4): edge selection of the 16 inputs in
 *     TGSISR (reloaded by CR[TGSISR_RE]); triggered mode, where any
 *     selected edge is a master reload (MRS) and starts the TGS counter
 *     from TGSCRR, each TnCR giving trigger n when the counter reaches it
 *     before it stops at TGSCCR; sequential mode, where MRS_SM picks the
 *     MRS and each selected edge (ES) reloads the counter and gives the
 *     next trigger; the prescaler PRES on MOTC_CLK ("clk");
 *   - the double-buffered registers TGSCR, TnCR, TGSCCR, TGSCRR, CLCR1/2,
 *     THCR1/2 and the command list, loaded at an MRS with CR[GRE], and
 *     FGRE, CGRE, MRS_RE (41.6.10); software MRS and triggers (CR);
 *   - the scheduler (41.6.5-41.6.9): THCR1/2 route each trigger to the ADC
 *     command list, ETIMER1-4_TRG and EXT_TRG (pulse or toggle, ET_TM);
 *     command lists from CLCRx in single (CLR_A) and dual (CLR_B)
 *     conversion mode, ended by the LC bit of the next command; the
 *     results in FIFO0-3 (16, 16, 4 and 4 words) read right aligned (FRn)
 *     or signed left aligned (FLn), with FST, FCR, FTH and FDCR;
 *   - EFR (ADC_OE, MRS_O, SM_TO, TGS_OSM, MRS_RE, ERRCMP, ICE), IFR, IR
 *     and the 15 interrupt lines; CTU_ODIS; CTU_ADC_R.
 * Out of reset the counter has reached TGSCCR = 0 and every trigger
 * compare at once, so EFR[ERRCMP] and IFR[T0_I-T7_I] read 1 (notes in
 * 41.5.19, 41.5.20).
 *
 * Not modelled, each logged as LOG_UNIMP when software turns it on:
 * self-test commands (CLR_C), parallel list mode (LISTCSR[PAR_LIST]: the
 * lists run as a stream), the conversion time check (SAF_CNT_A/B_EN), the
 * register reload DMA (MRS_DMAE, DMA_DE). The digital filter (DFR) and the
 * on/guard time (COTR) keep their values and add no delay.
 *
 * Open items:
 *   - CR[TGSISR_RE] loads TGSISR at once; the manual says only that MRS
 *     has priority over it;
 *   - the ETIMERx_TRG outputs are not connected: Figure 7-6 does not say
 *     which eTimer inputs they reach;
 *   - an ADC that ignores the request (MCR[CTUEN] = 0) leaves the list
 *     waiting until CTU_ADC_R.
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
#include "hw/core/irq.h"
#include "hw/core/qdev-clock.h"
#include "hw/core/qdev-properties.h"
#include "hw/misc/mpc5744p_ctu.h"
#include "migration/vmstate.h"

#define A_TGSISR        0x00
#define A_TGSCR         0x04
#define A_TCR0          0x06
#define A_TCR7          0x14
#define A_TGSCCR        0x16
#define A_TGSCRR        0x18
#define A_CLCR1         0x1c
#define A_CLCR2         0x20
#define A_THCR1         0x24
#define A_THCR2         0x28
#define A_CLR1          0x2c
#define A_CLR24         0x5a
#define A_FDCR          0x6c
#define A_FCR           0x70
#define A_FTH           0x74
#define A_FST           0x7c
#define A_FR0           0x80
#define A_FR3           0x8c
#define A_FL0           0xa0
#define A_FL3           0xac
#define A_EFR           0xc0
#define A_IFR           0xc2
#define A_IR            0xc4
#define A_COTR          0xc6
#define A_CR            0xc8
#define A_DFR           0xca
#define A_EXPAR         0xcc
#define A_EXPBR         0xce
#define A_CNTRNGR       0xd0
#define A_LISTCSR       0xd4

#define TGSCR_TGS_M         0x0001
#define TGSCR_MRS_SM(v)     (((v) >> 1) & 0x1f)
#define TGSCR_PRES(v)       (((v) >> 6) & 3)
#define TGSCR_ET_TM         0x0100
#define TGSCR_MASK          0x01ff

/* THCR: one byte for each trigger */
#define THCR_ADCE           0x01
#define THCR_T1E            0x02    /* T2E, T3E, T4E above it */
#define THCR_ETE            0x20
#define THCR_E              0x40
#define THCR_MASK           0x7f7f7f7fu
#define CLCR_MASK           0x1f1f1f1fu

/* CLR_A/CLR_B/CLR_C */
#define CLR_CIR             0x8000
#define CLR_LC              0x4000
#define CLR_CMS             0x2000
#define CLR_FIFO(v)         (((v) >> 10) & 7)
#define CLR_ST0             0x0200
#define CLR_SU              0x0020
#define CLR_CH_A(v)         ((v) & 0xf)
#define CLR_CH_B(v)         (((v) >> 5) & 0xf)

#define FDCR_MASK           0x0f0f  /* bits 11:8 reset to 1, w1c */
#define FDCR_RESET          0x0f00

#define EFR_LIST_BE         0x2000
#define EFR_CS              0x1000
#define EFR_ET_OE           0x0800
#define EFR_ERRCMP          0x0400
#define EFR_ADC_OE          0x0020
#define EFR_TGS_OSM         0x0010
#define EFR_MRS_O           0x0008
#define EFR_ICE             0x0004
#define EFR_SM_TO           0x0002
#define EFR_MRS_RE          0x0001
#define EFR_MASK            0x3fff

#define IFR_ADC_I           0x0200
#define IFR_T_I(n)          (0x0002 << (n))
#define IFR_MRS_I           0x0001
#define IFR_MASK            0x0fff

#define IR_T_IE(n)          (0x0100 << (n))
#define IR_SAF_CNT          0x0030
#define IR_DMA              0x000c
#define IR_MRS_IE           0x0002
#define IR_IEE              0x0001
#define IR_MASK             0xff3f

#define CR_T_SG(n)          (0x0100 << (n))
#define CR_ADC_R            0x0080
#define CR_ODIS             0x0040
#define CR_DFE              0x0020
#define CR_CGRE             0x0010
#define CR_FGRE             0x0008
#define CR_MRS_SG           0x0004
#define CR_GRE              0x0002
#define CR_TGSISR_RE        0x0001

#define LISTCSR_PAR_LIST    0x00000001u

/* FRn/FLn */
#define FR_PORT_A           0x00100000u
#define FR_CH_SHIFT         16

static const uint8_t fifo_size[MPC5744P_CTU_NUM_FIFOS] = { 16, 16, 4, 4 };

static int64_t ctu_now(void)
{
    return qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
}

/* Nanoseconds of @ticks TGS counter clocks (MOTC_CLK over PRES) */
static int64_t ctu_ticks_ns(MPC5744PCTUState *s, uint32_t ticks)
{
    uint64_t hz = clock_get_hz(s->clk);
    uint32_t pres = TGSCR_PRES(s->tgscr) + 1;

    if (!hz) {
        return INT64_MAX;
    }
    return muldiv64((uint64_t)ticks * pres, NANOSECONDS_PER_SECOND, hz);
}

static uint8_t ctu_fst_nibble(MPC5744PCTUState *s, int f)
{
    uint8_t th = extract32(s->fth, 8 * f, 8);
    uint8_t v = 0;

    if (s->fifo_n[f] == fifo_size[f]) {
        v |= 1;     /* FULL */
    }
    if (s->fifo_n[f] == 0) {
        v |= 2;     /* EMP */
    }
    if (s->fifo_n[f] > th) {
        v |= 4;     /* OF */
    }
    return v | (extract32(s->fst_or, 4 * f + 3, 1) << 3);
}

static uint32_t ctu_fst(MPC5744PCTUState *s)
{
    uint32_t v = 0;
    int f;

    for (f = 0; f < MPC5744P_CTU_NUM_FIFOS; f++) {
        v |= ctu_fst_nibble(s, f) << (4 * f);
    }
    return v;
}

static void ctu_update_irq(MPC5744PCTUState *s)
{
    int n;

    qemu_set_irq(s->irq[MPC5744P_CTU_IRQ_MRS],
                 (s->ifr & IFR_MRS_I) && (s->ir & IR_MRS_IE));
    for (n = 0; n < MPC5744P_CTU_NUM_TRIG; n++) {
        qemu_set_irq(s->irq[MPC5744P_CTU_IRQ_T(n)],
                     (s->ifr & IFR_T_I(n)) && (s->ir & IR_T_IE(n)));
    }
    for (n = 0; n < MPC5744P_CTU_NUM_FIFOS; n++) {
        uint8_t st = ctu_fst_nibble(s, n);

        qemu_set_irq(s->irq[MPC5744P_CTU_IRQ_FIFO(n)],
                     !!(st & extract32(s->fcr, 4 * n, 4)));
        qemu_set_irq(s->fifo_dma[n], (st & 4) && (s->fdcr & BIT(n)));
    }
    qemu_set_irq(s->irq[MPC5744P_CTU_IRQ_ADC],
                 (s->ifr & IFR_ADC_I) && s->adc_irq);
    qemu_set_irq(s->irq[MPC5744P_CTU_IRQ_ERR],
                 s->efr && (s->ir & IR_IEE));
}

static void ctu_schedule(MPC5744PCTUState *s)
{
    int64_t t = s->stop_ns;
    int n;

    for (n = 0; n < MPC5744P_CTU_NUM_TRIG; n++) {
        t = MIN(t, s->trig_ns[n]);
    }
    if (t == INT64_MAX) {
        timer_del(s->timer);
    } else {
        timer_mod(s->timer, t);
    }
}

/* Send the command at the list pointer, or end the list (41.6.6) */
static void ctu_list_issue(MPC5744PCTUState *s, bool first)
{
    for (;;) {
        uint16_t cmd = s->clr[s->list_ptr];

        if (!first && (cmd & CLR_LC)) {
            s->list_active = false;
            return;
        }
        first = false;
        s->ifr |= IFR_ADC_I;
        s->adc_irq = cmd & CLR_CIR;
        if (cmd & CLR_ST0) {
            qemu_log_mask(LOG_UNIMP, "%s: self-test commands are not "
                          "modelled\n", s->name);
            s->list_ptr = (s->list_ptr + 1) % MPC5744P_CTU_NUM_CMDS;
            continue;
        }
        s->list_fifo = CLR_FIFO(cmd);
        if (cmd & CLR_CMS) {
            s->list_wait = 3;
            qemu_irq_pulse(s->adc_trig[0][CLR_CH_A(cmd)]);
            qemu_irq_pulse(s->adc_trig[1][CLR_CH_B(cmd)]);
        } else {
            int port = !!(cmd & CLR_SU);

            s->list_wait = 1 << port;
            qemu_irq_pulse(s->adc_trig[port][CLR_CH_A(cmd)]);
        }
        return;
    }
}

static void ctu_list_start(MPC5744PCTUState *s, unsigned index)
{
    if (s->list_active) {
        s->efr |= EFR_ADC_OE;   /* streaming mode: one list at a time */
        return;
    }
    if (index >= MPC5744P_CTU_NUM_CMDS) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: command list index %u\n",
                      s->name, index);
        return;
    }
    s->list_active = true;
    s->list_ptr = index;
    ctu_list_issue(s, true);
}

static void ctu_fifo_push(MPC5744PCTUState *s, int f, uint32_t entry)
{
    if (f >= MPC5744P_CTU_NUM_FIFOS) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: no FIFO %d\n", s->name, f);
        s->efr |= EFR_ICE;
    } else if (s->fifo_n[f] == fifo_size[f]) {
        s->fst_or |= BIT(4 * f + 3);    /* overrun: the word is lost */
    } else {
        s->fifo[f][s->fifo_n[f]++] = entry;
    }
}

void mpc5744p_ctu_adc_result(MPC5744PCTUState *s, int port, unsigned ch,
                             uint16_t data)
{
    int f = s->list_fifo;
    uint32_t entry;

    if (!s->list_active || !(s->list_wait & BIT(port))) {
        return;
    }
    s->list_wait &= ~BIT(port);
    entry = (port == 0 ? FR_PORT_A : 0) | (ch << FR_CH_SHIFT) | (data & 0xfff);
    if (port == 1 && (s->list_wait & 1)) {
        /* Port A's result goes into the FIFO first (41.6.7) */
        s->list_held = entry;
        s->list_has_held = true;
    } else {
        ctu_fifo_push(s, f, entry);
        if (s->list_has_held) {
            s->list_has_held = false;
            ctu_fifo_push(s, f, s->list_held);
        }
    }
    if (!s->list_wait) {
        s->list_ptr = (s->list_ptr + 1) % MPC5744P_CTU_NUM_CMDS;
        ctu_list_issue(s, false);
    }
    ctu_update_irq(s);
}

/* Trigger @n reaches the scheduler (41.6.5) */
static void ctu_trigger(MPC5744PCTUState *s, int n)
{
    uint8_t th = extract32(s->thcr[n / 4], 8 * (n % 4), 8);
    int i;

    s->ifr |= IFR_T_I(n);
    if (!(th & THCR_E) || (s->cr & CR_ODIS)) {
        return;
    }
    if (th & THCR_ADCE) {
        ctu_list_start(s, extract32(s->clcr[n / 4], 8 * (n % 4), 5));
    }
    for (i = 0; i < 4; i++) {
        if (th & (THCR_T1E << i)) {
            qemu_irq_pulse(s->etimer_trg[i]);
        }
    }
    if (th & THCR_ETE) {
        if (s->tgscr & TGSCR_ET_TM) {
            s->ext_level = !s->ext_level;
            qemu_set_irq(s->ext_trg, s->ext_level);
        } else {
            qemu_irq_pulse(s->ext_trg);
        }
    }
}

/* The TGS counter starts again from TGSCRR at @now */
static uint32_t ctu_stop_ticks(MPC5744PCTUState *s)
{
    uint32_t stop = (uint16_t)(s->tgsccr - s->tgscrr);

    /* The stop compare is off for the first count (41.6.2) */
    return stop ? stop : 0x10000;
}

static void ctu_counter_start(MPC5744PCTUState *s, int64_t now)
{
    s->stop_ns = now + ctu_ticks_ns(s, ctu_stop_ticks(s));
    if (s->stop_ns < now) {
        s->stop_ns = INT64_MAX;     /* no clock */
    }
}

/* Schedule trigger @n of this cycle if the counter gets to TnCR */
static void ctu_arm_trigger(MPC5744PCTUState *s, int n, int64_t now)
{
    uint32_t d = (uint16_t)(s->tcr[n] - s->tgscrr);
    int64_t dt = ctu_ticks_ns(s, d);

    s->trig_ns[n] = (d <= ctu_stop_ticks(s) && dt != INT64_MAX) ?
                    now + dt : INT64_MAX;
}

/* Master reload signal (41.6.2, 41.6.10) */
static void ctu_mrs(MPC5744PCTUState *s, int64_t now)
{
    int n;

    for (n = 0; n < MPC5744P_CTU_NUM_TRIG; n++) {
        uint8_t th = extract32(s->thcr[n / 4], 8 * (n % 4), 8);

        if (s->trig_ns[n] != INT64_MAX && (th & THCR_E) && (th & 0x3f)) {
            s->efr |= EFR_MRS_O;
        }
        s->trig_ns[n] = INT64_MAX;
    }
    if (s->cr & CR_GRE) {
        s->tgscr = s->tgscr_buf;
        memcpy(s->tcr, s->tcr_buf, sizeof(s->tcr));
        s->tgsccr = s->tgsccr_buf;
        s->tgscrr = s->tgscrr_buf;
        memcpy(s->clcr, s->clcr_buf, sizeof(s->clcr));
        memcpy(s->thcr, s->thcr_buf, sizeof(s->thcr));
        memcpy(s->clr, s->clr_buf, sizeof(s->clr));
        s->cr &= ~(CR_GRE | CR_FGRE);
        if (s->ir & IR_DMA) {
            qemu_log_mask(LOG_UNIMP, "%s: the reload DMA is not modelled\n",
                          s->name);
        }
    } else if (s->cr & CR_FGRE) {
        s->efr |= EFR_MRS_RE;
    }
    s->ifr |= IFR_MRS_I;
    s->es_count = 0;
    ctu_counter_start(s, now);
    if (!(s->tgscr & TGSCR_TGS_M)) {
        for (n = 0; n < MPC5744P_CTU_NUM_TRIG; n++) {
            ctu_arm_trigger(s, n, now);
        }
    }
}

/* An event signal in sequential mode (41.6.3) */
static void ctu_es(MPC5744PCTUState *s, int64_t now)
{
    int n;

    for (n = 0; n < MPC5744P_CTU_NUM_TRIG; n++) {
        if (s->trig_ns[n] != INT64_MAX) {
            s->efr |= EFR_TGS_OSM;
            s->trig_ns[n] = INT64_MAX;
        }
    }
    if (s->es_count >= MPC5744P_CTU_NUM_TRIG) {
        s->efr |= EFR_SM_TO;
        return;
    }
    ctu_counter_start(s, now);
    ctu_arm_trigger(s, s->es_count++, now);
}

/* Fire the triggers and the counter stop due by @now, in time order */
static void ctu_run(MPC5744PCTUState *s, int64_t now)
{
    for (;;) {
        int64_t t = INT64_MAX;
        int n, first = -1;

        for (n = 0; n < MPC5744P_CTU_NUM_TRIG; n++) {
            if (s->trig_ns[n] < t) {
                t = s->trig_ns[n];
                first = n;
            }
        }
        if (s->stop_ns < t) {
            t = s->stop_ns;     /* a trigger at the stop count comes first */
            first = -1;
        }
        if (t > now) {
            return;
        }
        if (first >= 0) {
            s->trig_ns[first] = INT64_MAX;
            ctu_trigger(s, first);
        } else {
            s->stop_ns = INT64_MAX;
            s->efr |= EFR_ERRCMP;
        }
    }
}

static void ctu_timer(void *opaque)
{
    MPC5744PCTUState *s = opaque;

    ctu_run(s, ctu_now());
    ctu_update_irq(s);
    ctu_schedule(s);
}

static void ctu_input(void *opaque, int n, int level)
{
    MPC5744PCTUState *s = opaque;
    int64_t now = ctu_now();
    bool high = level == 1;
    uint32_t edge;

    if (high == s->in[n]) {
        return;
    }
    s->in[n] = high;
    ctu_run(s, now);
    /* TGSISR: In_RE in bit 2n, In_FE in bit 2n + 1 */
    edge = BIT(2 * n + !high);
    if (s->tgscr & TGSCR_TGS_M) {
        if (edge == BIT(TGSCR_MRS_SM(s->tgscr))) {
            ctu_mrs(s, now);
        }
        if (edge & s->tgsisr) {
            ctu_es(s, now);
        }
    } else if (edge & s->tgsisr) {
        ctu_mrs(s, now);
    }
    ctu_run(s, now);
    ctu_update_irq(s);
    ctu_schedule(s);
}

static uint16_t ctu_fifo_read(MPC5744PCTUState *s, int f, bool low, bool la)
{
    uint32_t v = s->fifo[f][0];

    if (!low) {
        return v >> 16;
    }
    if (s->fifo_n[f]) {
        memmove(s->fifo[f], s->fifo[f] + 1,
                (MPC5744P_CTU_FIFO_MAX - 1) * sizeof(uint32_t));
        s->fifo_n[f]--;
    }
    return la ? (v & 0xfff) << 3 : v & 0xfff;
}

static uint16_t ctu_hi_lo(uint32_t v, hwaddr addr)
{
    return (addr & 2) ? v : v >> 16;
}

static uint16_t ctu_read16(MPC5744PCTUState *s, hwaddr addr)
{
    switch (addr) {
    case A_TGSISR:
    case A_TGSISR + 2:
        return ctu_hi_lo(s->tgsisr_buf, addr);
    case A_TGSCR:
        return s->tgscr_buf;
    case A_TCR0 ... A_TCR7:
        return s->tcr_buf[(addr - A_TCR0) / 2];
    case A_TGSCCR:
        return s->tgsccr_buf;
    case A_TGSCRR:
        return s->tgscrr_buf;
    case A_CLCR1 ... A_CLCR2 + 2:
        return ctu_hi_lo(s->clcr_buf[(addr - A_CLCR1) / 4], addr);
    case A_THCR1 ... A_THCR2 + 2:
        return ctu_hi_lo(s->thcr_buf[(addr - A_THCR1) / 4], addr);
    case A_CLR1 ... A_CLR24:
        return s->clr_buf[(addr - A_CLR1) / 2];
    case A_FDCR:
        return s->fdcr;
    case A_FCR:
    case A_FCR + 2:
        return ctu_hi_lo(s->fcr, addr);
    case A_FTH:
    case A_FTH + 2:
        return ctu_hi_lo(s->fth, addr);
    case A_FST:
    case A_FST + 2:
        return ctu_hi_lo(ctu_fst(s), addr);
    case A_FR0 ... A_FR3 + 2:
        return ctu_fifo_read(s, (addr - A_FR0) / 4, addr & 2, false);
    case A_FL0 ... A_FL3 + 2:
        return ctu_fifo_read(s, (addr - A_FL0) / 4, addr & 2, true);
    case A_EFR:
        return s->efr;
    case A_IFR:
        return s->ifr;
    case A_IR:
        return s->ir;
    case A_COTR:
        return s->cotr;
    case A_CR:
        return s->cr & (CR_ODIS | CR_DFE | CR_FGRE | CR_GRE);
    case A_DFR:
        return s->dfr;
    case A_EXPAR:
        return s->expar;
    case A_EXPBR:
        return s->expbr;
    case A_CNTRNGR:
        return s->cntrngr;
    case A_LISTCSR:
    case A_LISTCSR + 2:
        return ctu_hi_lo(s->listcsr, addr);
    }
    return 0;   /* reserved space: no transfer error (41.7.2) */
}

/* Write the bits of @mask in the half of the 32-bit @reg at @addr */
static void ctu_set_half(uint32_t *reg, hwaddr addr, uint16_t val,
                         uint16_t mask)
{
    int shift = (addr & 2) ? 0 : 16;
    uint32_t m = (uint32_t)mask << shift;

    *reg = (*reg & ~m) | (((uint32_t)val << shift) & m);
}

static void ctu_buf16(MPC5744PCTUState *s, uint16_t *reg, uint16_t val,
                      uint16_t mask)
{
    *reg = (*reg & ~mask) | (val & mask);
    s->cr |= CR_FGRE;
}

static void ctu_write_cr(MPC5744PCTUState *s, uint16_t val, uint16_t mask,
                         int64_t now)
{
    int n;

    val &= mask;
    s->cr = (s->cr & ~(mask & (CR_ODIS | CR_DFE))) |
            (val & (CR_ODIS | CR_DFE));
    if (val & CR_GRE) {
        s->cr |= CR_GRE;
    }
    if (val & CR_CGRE) {
        s->cr &= ~CR_GRE;   /* CGRE has precedence */
    }
    if (val & CR_TGSISR_RE) {
        s->tgsisr = s->tgsisr_buf;
    }
    if (val & CR_ADC_R) {
        s->list_active = false;
        s->list_wait = 0;
        s->list_has_held = false;
    }
    if (val & CR_MRS_SG) {
        ctu_mrs(s, now);
    }
    for (n = 0; n < MPC5744P_CTU_NUM_TRIG; n++) {
        if (val & CR_T_SG(n)) {
            ctu_trigger(s, n);
        }
    }
}

static void ctu_write16(MPC5744PCTUState *s, hwaddr addr, uint16_t val,
                        uint16_t mask, int64_t now)
{
    switch (addr) {
    case A_TGSISR:
    case A_TGSISR + 2:
        ctu_set_half(&s->tgsisr_buf, addr, val, mask);
        break;
    case A_TGSCR:
        ctu_buf16(s, &s->tgscr_buf, val, mask & TGSCR_MASK);
        break;
    case A_TCR0 ... A_TCR7:
        ctu_buf16(s, &s->tcr_buf[(addr - A_TCR0) / 2], val, mask);
        break;
    case A_TGSCCR:
        ctu_buf16(s, &s->tgsccr_buf, val, mask);
        break;
    case A_TGSCRR:
        ctu_buf16(s, &s->tgscrr_buf, val, mask);
        break;
    case A_CLCR1 ... A_CLCR2 + 2:
        ctu_set_half(&s->clcr_buf[(addr - A_CLCR1) / 4], addr, val,
                     mask & ctu_hi_lo(CLCR_MASK, addr));
        s->cr |= CR_FGRE;
        break;
    case A_THCR1 ... A_THCR2 + 2:
        ctu_set_half(&s->thcr_buf[(addr - A_THCR1) / 4], addr, val,
                     mask & ctu_hi_lo(THCR_MASK, addr));
        s->cr |= CR_FGRE;
        break;
    case A_CLR1 ... A_CLR24:
        ctu_buf16(s, &s->clr_buf[(addr - A_CLR1) / 2], val, mask);
        break;
    case A_FDCR:
        s->fdcr = (s->fdcr & ~(mask & 0x000f)) | (val & mask & 0x000f);
        s->fdcr &= ~(val & mask & 0x0f00);
        break;
    case A_FCR + 2:
        ctu_set_half(&s->fcr, addr, val, mask);
        break;
    case A_FTH:
    case A_FTH + 2:
        ctu_set_half(&s->fth, addr, val, mask);
        break;
    case A_FST + 2:
        s->fst_or &= ~(val & mask & 0x8888);
        break;
    case A_EFR:
        s->efr &= ~(val & mask & EFR_MASK);
        if (!(s->efr & EFR_LIST_BE)) {
            s->listcsr &= LISTCSR_PAR_LIST;
        }
        break;
    case A_IFR:
        s->ifr &= ~(val & mask & IFR_MASK);
        if (!(s->ifr & IFR_ADC_I)) {
            s->adc_irq = false;
        }
        break;
    case A_IR:
        s->ir = (s->ir & ~mask) | (val & mask & IR_MASK);
        if (s->ir & IR_SAF_CNT) {
            qemu_log_mask(LOG_UNIMP, "%s: the conversion time check is not "
                          "modelled\n", s->name);
        }
        break;
    case A_COTR:
        s->cotr = (s->cotr & ~mask) | (val & mask & 0xff);
        break;
    case A_CR:
        ctu_write_cr(s, val, mask, now);
        break;
    case A_DFR:
        s->dfr = (s->dfr & ~mask) | (val & mask & 0xff);
        break;
    case A_EXPAR:
        s->expar = (s->expar & ~mask) | (val & mask);
        break;
    case A_EXPBR:
        s->expbr = (s->expbr & ~mask) | (val & mask);
        break;
    case A_CNTRNGR:
        s->cntrngr = (s->cntrngr & ~mask) | (val & mask & 0xff);
        break;
    case A_LISTCSR + 2:
        if (mask & val & LISTCSR_PAR_LIST) {
            qemu_log_mask(LOG_UNIMP, "%s: parallel list mode is not "
                          "modelled; the lists run as a stream\n", s->name);
        }
        ctu_set_half(&s->listcsr, addr, val, mask & LISTCSR_PAR_LIST);
        break;
    default:
        break;  /* read-only or reserved: ignored, no error (41.7.2) */
    }
}

static uint64_t ctu_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PCTUState *s = opaque;
    uint16_t v;

    ctu_run(s, ctu_now());
    v = ctu_read16(s, addr & ~1);
    ctu_update_irq(s);
    return size == 1 ? (addr & 1 ? v & 0xff : v >> 8) : v;
}

static void ctu_write(void *opaque, hwaddr addr, uint64_t data,
                      unsigned size)
{
    MPC5744PCTUState *s = opaque;
    int64_t now = ctu_now();
    uint16_t val = data, mask = 0xffff;

    /* 8-bit writes are allowed (41.5) */
    if (size == 1) {
        mask = (addr & 1) ? 0x00ff : 0xff00;
        val = (addr & 1) ? data : data << 8;
    }
    ctu_run(s, now);
    ctu_write16(s, addr & ~1, val, mask, now);
    ctu_run(s, now);
    ctu_update_irq(s);
    ctu_schedule(s);
}

static const MemoryRegionOps ctu_ops = {
    .read = ctu_read,
    .write = ctu_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid.min_access_size = 1,
    .valid.max_access_size = 4,
    .impl.min_access_size = 1,
    .impl.max_access_size = 2,
};

static void ctu_reset_enter(Object *obj, ResetType type)
{
    MPC5744PCTUState *s = MPC5744P_CTU(obj);
    int n;

    memset(&s->tgsisr, 0, offsetof(MPC5744PCTUState, adc_irq) +
           sizeof(s->adc_irq) - offsetof(MPC5744PCTUState, tgsisr));
    s->fdcr = FDCR_RESET;
    s->expar = 0xffff;
    s->expbr = 0xffff;
    /* Out of reset the counter has met TGSCCR and every TnCR (= 0) */
    s->efr = EFR_ERRCMP;
    s->ifr = 0x01fe;
    for (n = 0; n < MPC5744P_CTU_NUM_TRIG; n++) {
        s->trig_ns[n] = INT64_MAX;
    }
    s->stop_ns = INT64_MAX;
    timer_del(s->timer);
}

static void ctu_reset_hold(Object *obj, ResetType type)
{
    MPC5744PCTUState *s = MPC5744P_CTU(obj);

    qemu_set_irq(s->ext_trg, 0);
    ctu_update_irq(s);
}

static void ctu_init(Object *obj)
{
    MPC5744PCTUState *s = MPC5744P_CTU(obj);
    DeviceState *dev = DEVICE(obj);
    int i;

    memory_region_init_io(&s->mmio, obj, &ctu_ops, s, TYPE_MPC5744P_CTU,
                          MPC5744P_CTU_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    for (i = 0; i < MPC5744P_CTU_NUM_IRQS; i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq[i]);
    }
    qdev_init_gpio_in_named(dev, ctu_input, MPC5744P_CTU_INPUT,
                            MPC5744P_CTU_NUM_INPUTS);
    qdev_init_gpio_out_named(dev, s->adc_trig[0], MPC5744P_CTU_ADC_A,
                             MPC5744P_CTU_NUM_ADC_CH);
    qdev_init_gpio_out_named(dev, s->adc_trig[1], MPC5744P_CTU_ADC_B,
                             MPC5744P_CTU_NUM_ADC_CH);
    qdev_init_gpio_out_named(dev, s->etimer_trg, MPC5744P_CTU_ETIMER_TRG, 4);
    qdev_init_gpio_out_named(dev, &s->ext_trg, MPC5744P_CTU_EXT_TRG, 1);
    qdev_init_gpio_out_named(dev, s->fifo_dma, MPC5744P_CTU_FIFO_DMA,
                             MPC5744P_CTU_NUM_FIFOS);
    s->clk = qdev_init_clock_in(dev, "clk", NULL, NULL, 0);
    s->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, ctu_timer, s);
}

static void ctu_realize(DeviceState *dev, Error **errp)
{
    MPC5744PCTUState *s = MPC5744P_CTU(dev);

    s->name = g_strdup_printf("mpc5744p-ctu_%d", s->instance);
}

static void ctu_unrealize(DeviceState *dev)
{
    MPC5744PCTUState *s = MPC5744P_CTU(dev);

    g_free(s->name);
}

static const VMStateDescription vmstate_ctu = {
    .name = TYPE_MPC5744P_CTU,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(tgsisr, MPC5744PCTUState),
        VMSTATE_UINT32(tgsisr_buf, MPC5744PCTUState),
        VMSTATE_UINT16(tgscr, MPC5744PCTUState),
        VMSTATE_UINT16(tgscr_buf, MPC5744PCTUState),
        VMSTATE_UINT16_ARRAY(tcr, MPC5744PCTUState, MPC5744P_CTU_NUM_TRIG),
        VMSTATE_UINT16_ARRAY(tcr_buf, MPC5744PCTUState,
                             MPC5744P_CTU_NUM_TRIG),
        VMSTATE_UINT16(tgsccr, MPC5744PCTUState),
        VMSTATE_UINT16(tgsccr_buf, MPC5744PCTUState),
        VMSTATE_UINT16(tgscrr, MPC5744PCTUState),
        VMSTATE_UINT16(tgscrr_buf, MPC5744PCTUState),
        VMSTATE_UINT32_ARRAY(clcr, MPC5744PCTUState, 2),
        VMSTATE_UINT32_ARRAY(clcr_buf, MPC5744PCTUState, 2),
        VMSTATE_UINT32_ARRAY(thcr, MPC5744PCTUState, 2),
        VMSTATE_UINT32_ARRAY(thcr_buf, MPC5744PCTUState, 2),
        VMSTATE_UINT16_ARRAY(clr, MPC5744PCTUState, MPC5744P_CTU_NUM_CMDS),
        VMSTATE_UINT16_ARRAY(clr_buf, MPC5744PCTUState,
                             MPC5744P_CTU_NUM_CMDS),
        VMSTATE_UINT16(fdcr, MPC5744PCTUState),
        VMSTATE_UINT32(fcr, MPC5744PCTUState),
        VMSTATE_UINT32(fth, MPC5744PCTUState),
        VMSTATE_UINT16(fst_or, MPC5744PCTUState),
        VMSTATE_UINT32_2DARRAY(fifo, MPC5744PCTUState,
                               MPC5744P_CTU_NUM_FIFOS, MPC5744P_CTU_FIFO_MAX),
        VMSTATE_UINT8_ARRAY(fifo_n, MPC5744PCTUState, MPC5744P_CTU_NUM_FIFOS),
        VMSTATE_UINT16(efr, MPC5744PCTUState),
        VMSTATE_UINT16(ifr, MPC5744PCTUState),
        VMSTATE_UINT16(ir, MPC5744PCTUState),
        VMSTATE_UINT16(cotr, MPC5744PCTUState),
        VMSTATE_UINT16(cr, MPC5744PCTUState),
        VMSTATE_UINT16(dfr, MPC5744PCTUState),
        VMSTATE_UINT16(expar, MPC5744PCTUState),
        VMSTATE_UINT16(expbr, MPC5744PCTUState),
        VMSTATE_UINT16(cntrngr, MPC5744PCTUState),
        VMSTATE_UINT32(listcsr, MPC5744PCTUState),
        VMSTATE_BOOL_ARRAY(in, MPC5744PCTUState, MPC5744P_CTU_NUM_INPUTS),
        VMSTATE_INT64_ARRAY(trig_ns, MPC5744PCTUState, MPC5744P_CTU_NUM_TRIG),
        VMSTATE_INT64(stop_ns, MPC5744PCTUState),
        VMSTATE_UINT8(es_count, MPC5744PCTUState),
        VMSTATE_BOOL(ext_level, MPC5744PCTUState),
        VMSTATE_BOOL(list_active, MPC5744PCTUState),
        VMSTATE_UINT8(list_ptr, MPC5744PCTUState),
        VMSTATE_UINT8(list_wait, MPC5744PCTUState),
        VMSTATE_UINT8(list_fifo, MPC5744PCTUState),
        VMSTATE_UINT32(list_held, MPC5744PCTUState),
        VMSTATE_BOOL(list_has_held, MPC5744PCTUState),
        VMSTATE_BOOL(adc_irq, MPC5744PCTUState),
        VMSTATE_TIMER_PTR(timer, MPC5744PCTUState),
        VMSTATE_CLOCK(clk, MPC5744PCTUState),
        VMSTATE_END_OF_LIST()
    }
};

static const Property ctu_properties[] = {
    DEFINE_PROP_UINT8("instance", MPC5744PCTUState, instance, 0),
};

static void ctu_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "MPC5744P CTU (e200 fork)";
    dc->realize = ctu_realize;
    dc->unrealize = ctu_unrealize;
    dc->vmsd = &vmstate_ctu;
    rc->phases.enter = ctu_reset_enter;
    rc->phases.hold = ctu_reset_hold;
    device_class_set_props(dc, ctu_properties);
}

static const TypeInfo ctu_info = {
    .name          = TYPE_MPC5744P_CTU,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PCTUState),
    .instance_init = ctu_init,
    .class_init    = ctu_class_init,
};

static void ctu_register_types(void)
{
    type_register_static(&ctu_info);
}

type_init(ctu_register_types)
