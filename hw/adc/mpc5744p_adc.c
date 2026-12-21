/*
 * MPC5744P Analog-to-Digital Converter (ADC)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU.
 *
 * Reference: MPC5744PRM Rev. 6 chapter 36.
 *
 * Modelled:
 *   - normal conversions in one-shot and scan mode and injected
 *     conversions, started by software (MCR[NSTART], MCR[JSTART]), with
 *     ABORT and ABORT_CHAIN (36.5.1);
 *   - MSR, ISR, CEOCFR0, IMR and CIMR0, and the ADC_EOC interrupt;
 *   - CDRn with VALID (cleared by a read), OVERW, RESULT and the alignment
 *     of MCR[WLSIDE], and the overwrite rule of MCR[OWREN];
 *   - the calibration of CALBISTREG, which ends at once and passes.
 * A conversion gives the 12-bit value of the QOM property "input[n]"
 * (0-4095) at the time it ends. The property can be set at run time.
 *
 * Timing: a conversion takes CTR0[INPSAMP] sampling cycles, at least 8,
 * and 60 more of the ADC clock, which is the "clock-frequency" property
 * (the bus clock, 80 MHz) or half of it (MCR[ADCLKSEL]). The manual has no
 * formula for the second part; 60 gives the 1 us it quotes for a
 * conversion (36.5.1.4) at 80 MHz with INPSAMP at its reset value. The
 * converter is not stepped in real time: the registers are brought up to
 * date when they are accessed, and a timer runs only while an interrupt
 * is awaited.
 *
 *   - external triggers (36.5.1.2): with MCR[TRGEN] an edge of the GPIO
 *     input "trigger" starts the normal chain, with MCR[JTRGEN] an edge of
 *     "jtrigger" the injected chain; MCR[EDGE]/[JEDGE] = 1 selects the
 *     rising edge, 0 the falling one;
 *   - CTU triggers (36.5.1.3): with MCR[CTUEN] a rising edge of GPIO input
 *     "ctu-trigger" n converts channel n once, ahead of the chains (which
 *     wait one conversion time), with CDR[RESULT] = 2, ISR[EOCTU] and
 *     MSR[CTUSTART] while it runs. The result also goes to the CTU, through
 *     the sink mpc5744p_adc_set_ctu_sink() sets;
 *   - DMA (36.5.4): DMAE[DMAEN] and DMAR0 make a conversion of a selected
 *     channel raise GPIO output "dma-req". With DMAE[DCLR] = 1 the read of
 *     that channel's CDR clears it, otherwise the DMA controller's
 *     acknowledge, the GPIO input "dma-ack" (eDMA is not modelled);
 *   - presampling (36.5.2): with PSCR[PRECONV] = 1 a channel set in PSR0
 *     converts the presampling voltage that PSCR[PREVAL0] selects instead
 *     of its input: 0 = VREFL (0), 1 = VREFH / 2 (2048), 2 = VREFH
 *     (4095), 3 = VREFL. Without PRECONV, presampling only precharges and
 *     the result is the input's;
 *   - the 16 analog watchdogs (36.5.3): CWENR0 enables a channel, CWSELR0/1
 *     (4 bits a channel, channel 0 in bits 3:0) pick its threshold
 *     register THRHLR0-15 (THRH bits 27:16, THRL bits 11:0). A result
 *     above THRH sets WTISR[WDGxH] (bit 2x + 1), below THRL WTISR[WDGxL]
 *     (bit 2x), and the channel's AWORR0 bit; WTISR & WTIMR is ADC_WD;
 *   - self test and ADC_ER: the self-test registers keep what is written
 *     and the self test, like the calibration, passes: STSR1-4 stay 0 and
 *     ADC_ER is never raised. CTR1 (channels 32-95) has no channels here.
 * Not checked against the RM in this tree: the CWSELR field order, the
 * PREVAL0 encoding and the EDGE polarity above.
 * Every channel 0-15 converts, whatever the instance has bonded out.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/bitops.h"
#include "qemu/host-utils.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qapi/error.h"
#include "qapi/qapi-builtin-type-infos.h"
#include "qapi/visitor.h"
#include "hw/adc/mpc5744p_adc.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"

#define A_MCR           0x000
#define A_MSR           0x004
#define A_ISR           0x010
#define A_CEOCFR0       0x014
#define A_IMR           0x020
#define A_CIMR0         0x024
#define A_WTISR         0x030
#define A_WTIMR         0x034
#define A_DMAE          0x040
#define A_DMAR0         0x044
#define A_THRHLR0       0x060
#define A_PSCR          0x080
#define A_PSR0          0x084
#define A_THRHLR4       0x280
#define A_CWSELR0       0x2b0
#define A_CWENR0        0x2e0
#define A_AWORR0        0x2f0
#define A_CTR0          0x094
#define A_NCMR0         0x0a4
#define A_JCMR0         0x0b4
#define A_CDR           0x100
#define A_CALBISTREG    0x3a0
#define A_END           0x400

#define REG(s, addr)    ((s)->regs[(addr) / 4])

#define MCR_OWREN       0x80000000
#define MCR_WLSIDE      0x40000000
#define MCR_MODE        0x20000000
#define MCR_TRGEN       0x08000000
#define MCR_EDGE        0x04000000
#define MCR_NSTART      0x01000000
#define MCR_JTRGEN      0x00400000
#define MCR_JEDGE       0x00200000
#define MCR_JSTART      0x00100000
#define MCR_CTUEN       0x00020000
#define MCR_STCL        0x00008000
#define MCR_ADCLKSEL    0x00000100
#define MCR_ABORT_CHAIN 0x00000080
#define MCR_ABORT       0x00000040
#define MCR_ACKO        0x00000020
#define MCR_REFSEL      0x00000006
#define MCR_PWDN        0x00000001
#define MCR_WMASK       (MCR_OWREN | MCR_WLSIDE | MCR_MODE | MCR_TRGEN | \
                         MCR_EDGE | MCR_NSTART | MCR_JTRGEN | MCR_JEDGE | \
                         MCR_JSTART | MCR_CTUEN | MCR_STCL | MCR_ADCLKSEL | \
                         MCR_ABORT_CHAIN | MCR_ABORT | MCR_ACKO | \
                         MCR_REFSEL | MCR_PWDN)

#define MSR_CALIBRTD    0x80000000
#define MSR_NSTART      0x01000000
#define MSR_JSTART      0x00100000
#define MSR_CTUSTART    0x00010000
#define MSR_CHADDR_SHIFT 9
#define MSR_ACKO        0x00000020
#define MSR_IDLE        0
#define MSR_POWER_DOWN  1
#define MSR_SAMPLE      4
#define MSR_CONVERSION  6

#define ISR_EOCTU       0x10
#define ISR_JEOC        0x08
#define ISR_JECH        0x04
#define ISR_EOC         0x02
#define ISR_ECH         0x01
#define ISR_MASK        0x1f

#define CHANNEL_MASK    0xffff
#define CTR_INPSAMP     0xff
#define INPSAMP_MIN     8
/* See "Timing" above */
#define EVAL_CYCLES     60

#define CDR_VALID       0x00080000
#define CDR_OVERW       0x00040000
#define CDR_RESULT_SHIFT 16
#define CDR_CDATA       0x00000fff
#define RESULT_NORMAL   0
#define RESULT_INJECTED 1
#define RESULT_CTU      2

#define DMAE_DMAEN      0x1
#define DMAE_DCLR       0x2
#define PSCR_PRECONV    0x1
#define PSCR_PREVAL0(v) (((v) >> 1) & 3)
#define THRH(v)         (((v) >> 16) & 0xfff)
#define THRL(v)         ((v) & 0xfff)

#define CALBISTREG_C_T_BUSY     0x00008000
#define CALBISTREG_TEST_FAIL    0x00000008
#define CALBISTREG_TEST_EN      0x00000001

/* Reset values that are not 0 (36.4, memory map) */
static const struct {
    hwaddr addr;
    uint32_t val;
} adc_reset_values[] = {
    { A_MCR, MCR_ADCLKSEL | MCR_PWDN },
    { 0x060, 0x0fff0000 }, { 0x064, 0x0fff0000 },   /* THRHLR0-3 */
    { 0x068, 0x0fff0000 }, { 0x06c, 0x0fff0000 },
    { A_CTR0, 0x00000014 }, { 0x098, 0x00000014 },
    { 0x280, 0x0fff0000 }, { 0x284, 0x0fff0000 },   /* THRHLR4-15 */
    { 0x288, 0x0fff0000 }, { 0x28c, 0x0fff0000 },
    { 0x290, 0x0fff0000 }, { 0x294, 0x0fff0000 },
    { 0x298, 0x0fff0000 }, { 0x29c, 0x0fff0000 },
    { 0x2a0, 0x0fff0000 }, { 0x2a4, 0x0fff0000 },
    { 0x2a8, 0x0fff0000 }, { 0x2ac, 0x0fff0000 },
    { 0x340, 0x18182507 }, { 0x344, 0x00000005 },   /* STCR1-3, STBRR */
    { 0x348, 0x00000300 }, { 0x34c, 0x00050000 },
    { 0x380, 0x072704c5 }, { 0x384, 0x00030001 },   /* STAWnR */
    { 0x388, 0x03e80ed0 }, { 0x38c, 0x00000ff9 },
    { 0x394, 0x00100ff0 }, { 0x398, 0x00100ff0 },
    { A_CALBISTREG, 0xc03706f0 },
};

static bool adc_busy(MPC5744PADCState *s)
{
    return s->n_active || s->j_active;
}

static uint64_t adc_cycles_ns(MPC5744PADCState *s, uint32_t cycles)
{
    uint32_t hz = REG(s, A_MCR) & MCR_ADCLKSEL ? s->freq_hz : s->freq_hz / 2;

    return MAX(muldiv64(cycles, NANOSECONDS_PER_SECOND, hz), 1);
}

/* The length of one conversion */
static uint64_t adc_conv_ns(MPC5744PADCState *s)
{
    uint32_t inpsamp = MAX(REG(s, A_CTR0) & CTR_INPSAMP, INPSAMP_MIN);

    return adc_cycles_ns(s, inpsamp + EVAL_CYCLES);
}

/* Start the chain that MCR[NSTART] asks for */
static void adc_start_normal(MPC5744PADCState *s)
{
    uint16_t mask = REG(s, A_NCMR0) & CHANNEL_MASK;

    if (!(REG(s, A_MCR) & MCR_MODE)) {
        /* One shot: the bit is free for the next request */
        REG(s, A_MCR) &= ~MCR_NSTART;
    }
    if (!mask) {
        /* 36.4.3: without a channel the chain is over at once */
        REG(s, A_ISR) |= ISR_ECH;
        return;
    }
    s->n_active = true;
    s->n_mask = mask;
    s->n_ch = ctz32(mask);
}

static void adc_start_injected(MPC5744PADCState *s)
{
    uint16_t mask = REG(s, A_JCMR0) & CHANNEL_MASK;

    REG(s, A_MCR) &= ~MCR_JSTART;
    if (!mask) {
        REG(s, A_ISR) |= ISR_JECH;
        return;
    }
    s->j_active = true;
    s->j_mask = mask;
    s->j_ch = ctz32(mask);
}

/* What a conversion of channel ch gives now */
static uint16_t adc_sample(MPC5744PADCState *s, unsigned ch)
{
    static const uint16_t preval[4] = { 0, 2048, 4095, 0 };

    if ((REG(s, A_PSCR) & PSCR_PRECONV) && (REG(s, A_PSR0) & BIT(ch))) {
        return preval[PSCR_PREVAL0(REG(s, A_PSCR))];
    }
    return s->input[ch] & CDR_CDATA;
}

static uint32_t adc_thrhlr(MPC5744PADCState *s, unsigned wd)
{
    return wd < 4 ? REG(s, A_THRHLR0 + 4 * wd)
                  : REG(s, A_THRHLR4 + 4 * (wd - 4));
}

/* 36.5.3: compare a result with the channel's watchdog */
static void adc_watchdog(MPC5744PADCState *s, unsigned ch, uint16_t data)
{
    unsigned wd;
    uint32_t thr;

    if (!(REG(s, A_CWENR0) & BIT(ch))) {
        return;
    }
    wd = (REG(s, A_CWSELR0 + 4 * (ch / 8)) >> (4 * (ch % 8))) & 0xf;
    thr = adc_thrhlr(s, wd);
    if (data > THRH(thr)) {
        REG(s, A_WTISR) |= BIT(2 * wd + 1);
        REG(s, A_AWORR0) |= BIT(ch);
    } else if (data < THRL(thr)) {
        REG(s, A_WTISR) |= BIT(2 * wd);
        REG(s, A_AWORR0) |= BIT(ch);
    }
}

static void adc_store(MPC5744PADCState *s, unsigned ch, unsigned result)
{
    uint32_t old = s->cdr[ch];
    uint32_t val = old & ~CDR_OVERW;
    uint16_t data = adc_sample(s, ch);

    if (!(old & CDR_VALID) || (REG(s, A_MCR) & MCR_OWREN)) {
        val = (result << CDR_RESULT_SHIFT) | data;
    }
    if (old & CDR_VALID) {
        val |= CDR_OVERW;
    }
    s->cdr[ch] = val | CDR_VALID;
    REG(s, A_CEOCFR0) |= BIT(ch);
    adc_watchdog(s, ch, data);
    if ((REG(s, A_DMAE) & DMAE_DMAEN) && (REG(s, A_DMAR0) & BIT(ch))) {
        s->dma_pending = true;
        s->dma_ch = ch;
    }
}

/*
 * The conversion under way is over: with a result, or without one when
 * it was aborted. Go to the next channel, chain or request. Returns
 * whether another conversion follows.
 */
static bool adc_next(MPC5744PADCState *s, bool store)
{
    uint16_t rest;

    if (s->j_active) {
        if (store) {
            adc_store(s, s->j_ch, RESULT_INJECTED);
            REG(s, A_ISR) |= ISR_JEOC;
        }
        rest = s->j_mask & ~MAKE_64BIT_MASK(0, s->j_ch + 1);
        if (rest) {
            s->j_ch = ctz32(rest);
        } else {
            REG(s, A_ISR) |= ISR_JECH;
            s->j_active = false;
            if (REG(s, A_MCR) & MCR_JSTART) {
                adc_start_injected(s);
            }
            /* Else the normal chain takes up the channel it was at */
        }
    } else {
        if (store) {
            adc_store(s, s->n_ch, RESULT_NORMAL);
            REG(s, A_ISR) |= ISR_EOC;
        }
        rest = s->n_mask & ~MAKE_64BIT_MASK(0, s->n_ch + 1);
        if (rest) {
            s->n_ch = ctz32(rest);
        } else {
            REG(s, A_ISR) |= ISR_ECH;
            s->n_active = false;
            /* Scan mode, or a request made while the chain was running */
            if (REG(s, A_MCR) & MCR_NSTART) {
                adc_start_normal(s);
            }
        }
    }
    return adc_busy(s);
}

/* The CTU conversion is over: store it and hand the result to the CTU */
static void adc_ctu_done(MPC5744PADCState *s)
{
    adc_store(s, s->ctu_ch, RESULT_CTU);
    REG(s, A_ISR) |= ISR_EOCTU;
    s->ctu_active = false;
    if (s->ctu_sink) {
        s->ctu_sink(s->ctu_opaque, s->ctu_ch, adc_sample(s, s->ctu_ch));
    }
}

void mpc5744p_adc_set_ctu_sink(MPC5744PADCState *s, MPC5744PADCCTUSink fn,
                               void *opaque)
{
    s->ctu_sink = fn;
    s->ctu_opaque = opaque;
}

/* Do the conversions that ended since the registers were last looked at */
static void adc_run(MPC5744PADCState *s)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    uint64_t conv_ns = adc_conv_ns(s);

    if (s->n_active && !s->j_active && s->conv_end <= now &&
        (REG(s, A_MCR) & MCR_MODE) && (REG(s, A_MCR) & MCR_NSTART)) {
        /*
         * A scan left alone: after two rounds every channel holds a
         * valid, overwritten result and more rounds change nothing.
         */
        uint64_t chain_ns = conv_ns * ctpop32(s->n_mask);
        uint64_t chains = (now - s->conv_end) / chain_ns;

        if (chains > 2) {
            s->conv_end += (chains - 2) * chain_ns;
        }
    }
    if (s->ctu_active && s->ctu_end <= MIN(now, s->conv_end)) {
        adc_ctu_done(s);
    }
    while (adc_busy(s) && s->conv_end <= now) {
        if (adc_next(s, true)) {
            s->conv_end += conv_ns;
        }
    }
    if (s->ctu_active && s->ctu_end <= now) {
        adc_ctu_done(s);
    }
}

static void adc_update(MPC5744PADCState *s)
{
    uint32_t pending = REG(s, A_ISR) & REG(s, A_IMR);
    bool channel = REG(s, A_CEOCFR0) & REG(s, A_CIMR0);
    bool level = (pending & (ISR_ECH | ISR_JECH)) ||
                 ((pending & (ISR_EOC | ISR_JEOC)) && channel);
    bool wanted = (REG(s, A_IMR) & (ISR_ECH | ISR_JECH)) ||
                  ((REG(s, A_IMR) & (ISR_EOC | ISR_JEOC)) &&
                   REG(s, A_CIMR0));

    bool ctu_wanted = REG(s, A_IMR) & ISR_EOCTU;
    bool wd = REG(s, A_WTISR) & REG(s, A_WTIMR);
    int64_t next = INT64_MAX;

    level |= (pending & ISR_EOCTU) && channel;
    qemu_set_irq(s->irq, level);
    qemu_set_irq(s->irq_wd, wd);
    qemu_set_irq(s->irq_er, 0);     /* the self test passes */
    qemu_set_irq(s->dma_req, s->dma_pending);

    /*
     * Run a timer while something that a conversion ends could raise is
     * awaited: an interrupt, a DMA request or a watchdog; and while the
     * CTU awaits a result.
     */
    wanted = ((wanted || ctu_wanted) && !level) ||
             (REG(s, A_WTIMR) && REG(s, A_CWENR0) && !wd) ||
             ((REG(s, A_DMAE) & DMAE_DMAEN) && REG(s, A_DMAR0) &&
              !s->dma_pending);
    if (wanted) {
        if (adc_busy(s)) {
            next = s->conv_end;
        }
        if (s->ctu_active) {
            next = MIN(next, s->ctu_end);
        }
    }
    /* A CTU waits for the result of its conversion */
    if (s->ctu_active && s->ctu_sink) {
        next = MIN(next, s->ctu_end);
    }
    if (next != INT64_MAX) {
        timer_mod(&s->timer, next);
    } else {
        timer_del(&s->timer);
    }
}

static void adc_timer(void *opaque)
{
    MPC5744PADCState *s = opaque;

    adc_run(s);
    adc_update(s);
}

static void adc_calibrate(MPC5744PADCState *s)
{
    REG(s, A_CALBISTREG) &= ~(CALBISTREG_TEST_EN | CALBISTREG_C_T_BUSY |
                              CALBISTREG_TEST_FAIL);
    s->calibrated = true;
}

static void adc_write_mcr(MPC5744PADCState *s, uint32_t val)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    uint32_t old = REG(s, A_MCR);

    val &= MCR_WMASK;
    if (!(old & MCR_PWDN)) {
        /* The clock selection can be written in power down only */
        val = (val & ~MCR_ADCLKSEL) | (old & MCR_ADCLKSEL);
    }
    if (val & MCR_PWDN) {
        val &= ~(MCR_NSTART | MCR_JSTART | MCR_ABORT | MCR_ABORT_CHAIN);
        s->n_active = false;
        s->j_active = false;
        REG(s, A_MCR) = val;
        return;
    }
    /* The abort bits clear themselves and do nothing to an idle ADC */
    REG(s, A_MCR) = val & ~(MCR_ABORT | MCR_ABORT_CHAIN);

    if (REG(s, A_CALBISTREG) & CALBISTREG_TEST_EN) {
        adc_calibrate(s);
    }
    if ((val & MCR_ABORT_CHAIN) && adc_busy(s)) {
        if (s->j_active) {
            /* An injected chain goes, and the normal one under it */
            s->j_active = false;
            s->n_active = false;
        } else if (val & MCR_MODE) {
            /* Scan mode: the chain is reported over and a new one runs */
            REG(s, A_ISR) |= ISR_ECH;
            adc_start_normal(s);
            s->conv_end = now + adc_conv_ns(s);
        } else {
            s->n_active = false;
        }
    } else if ((val & MCR_ABORT) && adc_busy(s)) {
        if (adc_next(s, false)) {
            s->conv_end = now + adc_conv_ns(s);
        }
    }
    if ((REG(s, A_MCR) & MCR_JSTART) && !s->j_active) {
        adc_start_injected(s);
        if (s->j_active) {
            /* Whatever normal conversion was under way starts over later */
            s->conv_end = now + adc_conv_ns(s);
        }
    }
    if ((REG(s, A_MCR) & MCR_NSTART) && !s->n_active) {
        adc_start_normal(s);
        if (s->n_active && !s->j_active) {
            s->conv_end = now + adc_conv_ns(s);
        }
    }
}

static uint32_t adc_read_msr(MPC5744PADCState *s)
{
    uint32_t mcr = REG(s, A_MCR);
    uint32_t val = mcr & MCR_ACKO ? MSR_ACKO : 0;

    if (s->calibrated) {
        val |= MSR_CALIBRTD;
    }
    if (s->n_active) {
        val |= MSR_NSTART;
    }
    if (s->j_active) {
        val |= MSR_JSTART;
    }
    if (s->ctu_active) {
        val |= MSR_CTUSTART;
    }
    if (mcr & MCR_PWDN) {
        val |= MSR_POWER_DOWN;
    } else if (adc_busy(s)) {
        int64_t left = s->conv_end - qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

        val |= (s->j_active ? s->j_ch : s->n_ch) << MSR_CHADDR_SHIFT;
        val |= left > adc_cycles_ns(s, EVAL_CYCLES) ? MSR_SAMPLE
                                                    : MSR_CONVERSION;
    }
    return val;
}

static uint64_t adc_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PADCState *s = opaque;
    hwaddr reg = addr & ~3;
    unsigned shift = 8 * (4 - size - (addr & 3));
    uint32_t val = 0;

    adc_run(s);
    if (reg >= A_CDR && reg < A_CDR + 4 * MPC5744P_ADC_NUM_CHANNELS) {
        unsigned ch = (reg - A_CDR) / 4;
        uint32_t cdata = s->cdr[ch] & CDR_CDATA;

        if (REG(s, A_MCR) & MCR_WLSIDE) {
            cdata <<= 4;
        }
        val = (s->cdr[ch] & ~CDR_CDATA) | cdata;
        /* 36.4.19: reading the data takes VALID away */
        s->cdr[ch] &= ~CDR_VALID;
        if (s->dma_pending && s->dma_ch == ch &&
            (REG(s, A_DMAE) & DMAE_DCLR)) {
            s->dma_pending = false;
        }
    } else if (reg == A_MSR) {
        val = adc_read_msr(s);
    } else if (reg < A_END) {
        val = REG(s, reg);
    }
    adc_update(s);
    return (val >> shift) & MAKE_64BIT_MASK(0, 8 * size);
}

static void adc_write(void *opaque, hwaddr addr, uint64_t val64,
                      unsigned size)
{
    MPC5744PADCState *s = opaque;
    hwaddr reg = addr & ~3;
    unsigned shift = 8 * (4 - size - (addr & 3));
    uint32_t mask = MAKE_64BIT_MASK(0, 8 * size) << shift;
    uint32_t val = (val64 << shift) & mask;
    uint32_t merged;

    if (reg >= A_END) {
        return;
    }
    adc_run(s);
    merged = (REG(s, reg) & ~mask) | val;

    switch (reg) {
    case A_MCR:
        adc_write_mcr(s, merged);
        break;
    case A_MSR:
    case A_CDR ... A_CDR + 4 * MPC5744P_ADC_NUM_CHANNELS - 4:
        /* Read-only */
        break;
    case A_ISR:
        REG(s, reg) &= ~(val & ISR_MASK);
        break;
    case A_CEOCFR0:
        REG(s, reg) &= ~(val & CHANNEL_MASK);
        break;
    case A_IMR:
        REG(s, reg) = merged & ISR_MASK;
        break;
    case A_WTISR:
    case A_AWORR0:
        REG(s, reg) &= ~val;        /* write 1 to clear */
        break;
    case A_CWENR0:
    case A_DMAR0:
    case A_PSR0:
        REG(s, reg) = merged & CHANNEL_MASK;
        break;
    case A_DMAE:
        REG(s, reg) = merged & (DMAE_DMAEN | DMAE_DCLR);
        if (!(merged & DMAE_DMAEN)) {
            s->dma_pending = false;
        }
        break;
    case A_CIMR0:
    case A_NCMR0:
    case A_JCMR0:
        REG(s, reg) = merged & CHANNEL_MASK;
        break;
    case A_CALBISTREG:
        /* TEST_FAIL is write 1 to clear, C_T_BUSY follows TEST_EN */
        merged &= ~(CALBISTREG_C_T_BUSY | CALBISTREG_TEST_FAIL);
        if (merged & CALBISTREG_TEST_EN) {
            merged |= CALBISTREG_C_T_BUSY;
        }
        REG(s, reg) = merged;
        /* The test waits for the ADC to leave power down */
        if ((merged & CALBISTREG_TEST_EN) && !(REG(s, A_MCR) & MCR_PWDN)) {
            adc_calibrate(s);
        }
        break;
    default:
        REG(s, reg) = merged;
        break;
    }
    adc_update(s);
}

static const MemoryRegionOps adc_ops = {
    .read = adc_read,
    .write = adc_write,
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

static void adc_get_input(Object *obj, Visitor *v, const char *name,
                          void *opaque, Error **errp)
{
    MPC5744PADCState *s = MPC5744P_ADC(obj);

    visit_type_uint16(v, name, &s->input[(uintptr_t)opaque], errp);
}

static void adc_set_input(Object *obj, Visitor *v, const char *name,
                          void *opaque, Error **errp)
{
    MPC5744PADCState *s = MPC5744P_ADC(obj);
    uint16_t val;

    if (!visit_type_uint16(v, name, &val, errp)) {
        return;
    }
    if (qdev_is_realized(DEVICE(s))) {
        /* Conversions that ended before now saw the old level */
        adc_run(s);
        adc_update(s);
    }
    s->input[(uintptr_t)opaque] = val;
}

static void adc_reset_enter(Object *obj, ResetType type)
{
    MPC5744PADCState *s = MPC5744P_ADC(obj);
    int i;

    /* The inputs are the outside world: they keep their values */
    memset(s->regs, 0, sizeof(s->regs));
    for (i = 0; i < ARRAY_SIZE(adc_reset_values); i++) {
        REG(s, adc_reset_values[i].addr) = adc_reset_values[i].val;
    }
    memset(s->cdr, 0, sizeof(s->cdr));
    s->n_active = false;
    s->j_active = false;
    s->calibrated = false;
    s->ctu_active = false;
    s->dma_pending = false;
    timer_del(&s->timer);
}

static void adc_reset_hold(Object *obj, ResetType type)
{
    MPC5744PADCState *s = MPC5744P_ADC(obj);

    qemu_irq_lower(s->irq);
    qemu_irq_lower(s->irq_er);
    qemu_irq_lower(s->irq_wd);
    qemu_irq_lower(s->dma_req);
}

/* Start what a trigger asks for, the way a write of MCR would */
static void adc_trigger(MPC5744PADCState *s, bool injected)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    if (REG(s, A_MCR) & MCR_PWDN) {
        return;
    }
    adc_run(s);
    if (injected) {
        if (!s->j_active) {
            adc_start_injected(s);
            if (s->j_active) {
                s->conv_end = now + adc_conv_ns(s);
            }
        }
    } else if (!s->n_active) {
        adc_start_normal(s);
        if (s->n_active && !s->j_active) {
            s->conv_end = now + adc_conv_ns(s);
        }
    }
    adc_update(s);
}

static bool adc_edge(bool old, bool level, bool rising)
{
    return rising ? (!old && level) : (old && !level);
}

static void adc_trigger_in(void *opaque, int n, int level)
{
    MPC5744PADCState *s = opaque;
    uint32_t mcr = REG(s, A_MCR);
    bool old = s->trig_level;

    s->trig_level = level;
    if ((mcr & MCR_TRGEN) && adc_edge(old, level, mcr & MCR_EDGE)) {
        adc_trigger(s, false);
    }
}

static void adc_jtrigger_in(void *opaque, int n, int level)
{
    MPC5744PADCState *s = opaque;
    uint32_t mcr = REG(s, A_MCR);
    bool old = s->jtrig_level;

    s->jtrig_level = level;
    if ((mcr & MCR_JTRGEN) && adc_edge(old, level, mcr & MCR_JEDGE)) {
        adc_trigger(s, true);
    }
}

/* A CTU trigger for channel n (its rising edge) */
static void adc_ctu_in(void *opaque, int n, int level)
{
    MPC5744PADCState *s = opaque;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    uint64_t conv_ns;

    if (!level || !(REG(s, A_MCR) & MCR_CTUEN) ||
        (REG(s, A_MCR) & MCR_PWDN)) {
        return;
    }
    adc_run(s);
    if (s->ctu_active) {
        return;     /* one CTU conversion at a time; this one is lost */
    }
    conv_ns = adc_conv_ns(s);
    s->ctu_active = true;
    s->ctu_ch = n;
    s->ctu_end = now + conv_ns;
    if (adc_busy(s)) {
        /* The chain's conversion under way starts again after it */
        s->conv_end = s->ctu_end + conv_ns;
    }
    adc_update(s);
}

static void adc_dma_ack_in(void *opaque, int n, int level)
{
    MPC5744PADCState *s = opaque;

    if (level && !(REG(s, A_DMAE) & DMAE_DCLR)) {
        s->dma_pending = false;
        adc_update(s);
    }
}

static void adc_realize(DeviceState *dev, Error **errp)
{
    MPC5744PADCState *s = MPC5744P_ADC(dev);

    if (s->freq_hz < 2) {
        error_setg(errp, "%s: clock-frequency must be at least 2",
                   TYPE_MPC5744P_ADC);
        return;
    }
    timer_init_ns(&s->timer, QEMU_CLOCK_VIRTUAL, adc_timer, s);
}

static void adc_init(Object *obj)
{
    MPC5744PADCState *s = MPC5744P_ADC(obj);
    uintptr_t i;

    memory_region_init_io(&s->mmio, obj, &adc_ops, s, TYPE_MPC5744P_ADC,
                          MPC5744P_ADC_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq_er);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq_wd);
    qdev_init_gpio_out_named(DEVICE(obj), &s->dma_req, "dma-req", 1);
    qdev_init_gpio_in_named(DEVICE(obj), adc_trigger_in, "trigger", 1);
    qdev_init_gpio_in_named(DEVICE(obj), adc_jtrigger_in, "jtrigger", 1);
    qdev_init_gpio_in_named(DEVICE(obj), adc_ctu_in, "ctu-trigger",
                            MPC5744P_ADC_NUM_CHANNELS);
    qdev_init_gpio_in_named(DEVICE(obj), adc_dma_ack_in, "dma-ack", 1);
    for (i = 0; i < MPC5744P_ADC_NUM_CHANNELS; i++) {
        g_autofree char *name = g_strdup_printf("input[%d]", (int)i);

        object_property_add(obj, name, "uint16", &uint16_type_info,
                            adc_get_input, adc_set_input, NULL, (void *)i);
    }
}

static const VMStateDescription vmstate_adc = {
    .name = TYPE_MPC5744P_ADC,
    .version_id = 3,
    .minimum_version_id = 3,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(regs, MPC5744PADCState, MPC5744P_ADC_NUM_REGS),
        VMSTATE_UINT32_ARRAY(cdr, MPC5744PADCState,
                             MPC5744P_ADC_NUM_CHANNELS),
        VMSTATE_UINT16_ARRAY(input, MPC5744PADCState,
                             MPC5744P_ADC_NUM_CHANNELS),
        VMSTATE_BOOL(n_active, MPC5744PADCState),
        VMSTATE_BOOL(j_active, MPC5744PADCState),
        VMSTATE_UINT16(n_mask, MPC5744PADCState),
        VMSTATE_UINT16(j_mask, MPC5744PADCState),
        VMSTATE_UINT8(n_ch, MPC5744PADCState),
        VMSTATE_UINT8(j_ch, MPC5744PADCState),
        VMSTATE_INT64(conv_end, MPC5744PADCState),
        VMSTATE_BOOL(calibrated, MPC5744PADCState),
        VMSTATE_TIMER(timer, MPC5744PADCState),
        VMSTATE_BOOL(ctu_active, MPC5744PADCState),
        VMSTATE_UINT8(ctu_ch, MPC5744PADCState),
        VMSTATE_INT64(ctu_end, MPC5744PADCState),
        VMSTATE_BOOL(trig_level, MPC5744PADCState),
        VMSTATE_BOOL(jtrig_level, MPC5744PADCState),
        VMSTATE_UINT8(dma_ch, MPC5744PADCState),
        VMSTATE_BOOL(dma_pending, MPC5744PADCState),
        VMSTATE_END_OF_LIST()
    },
};

static const Property adc_properties[] = {
    DEFINE_PROP_UINT32("clock-frequency", MPC5744PADCState, freq_hz,
                       80000000),
};

static void adc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "MPC5744P ADC (e200 fork)";
    dc->realize = adc_realize;
    dc->vmsd = &vmstate_adc;
    rc->phases.enter = adc_reset_enter;
    rc->phases.hold = adc_reset_hold;
    device_class_set_props(dc, adc_properties);
}

static const TypeInfo adc_info = {
    .name          = TYPE_MPC5744P_ADC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PADCState),
    .instance_init = adc_init,
    .class_init    = adc_class_init,
};

static void adc_register_types(void)
{
    type_register_static(&adc_info);
}

type_init(adc_register_types)
