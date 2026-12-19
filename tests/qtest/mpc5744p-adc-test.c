/*
 * qtest for the MPC5744P ADC (ADC_1)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU.
 *
 * Expected values come from MPC5744PRM Rev. 6 chapter 36. The times are
 * the model's: 80 cycles of the 80 MHz ADC clock for a conversion with
 * CTR0[INPSAMP] at its reset value, the last 60 of them after sampling.
 * The machine has no boot image: it stays in static mode with the core
 * halted, which these registers do not depend on.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"

#define ADC1        0xFFE04000
#define MCR         (ADC1 + 0x000)
#define MSR         (ADC1 + 0x004)
#define ISR         (ADC1 + 0x010)
#define CEOCFR0     (ADC1 + 0x014)
#define IMR         (ADC1 + 0x020)
#define CIMR0       (ADC1 + 0x024)
#define CTR0        (ADC1 + 0x094)
#define NCMR0       (ADC1 + 0x0A4)
#define JCMR0       (ADC1 + 0x0B4)
#define CDR(n)      (ADC1 + 0x100 + 4 * (n))
#define CALBISTREG  (ADC1 + 0x3A0)
#define WTISR       (ADC1 + 0x030)
#define WTIMR       (ADC1 + 0x034)
#define DMAE        (ADC1 + 0x040)
#define DMAR0       (ADC1 + 0x044)
#define THRHLR(n)   (ADC1 + ((n) < 4 ? 0x060 + 4 * (n) : 0x280 + 4 * ((n) - 4)))
#define PSCR        (ADC1 + 0x080)
#define PSR0        (ADC1 + 0x084)
#define CWSELR(n)   (ADC1 + 0x2B0 + 4 * (n))
#define CWENR0      (ADC1 + 0x2E0)
#define AWORR0      (ADC1 + 0x2F0)
#define MCR_TRGEN   0x08000000
#define MCR_EDGE    0x04000000
#define MCR_JTRGEN  0x00400000
#define MCR_JEDGE   0x00200000
#define MCR_CTUEN   0x00020000
#define MSR_CTUSTART 0x00010000
#define ISR_EOCTU   0x10
#define CDR_CTU     0x00020000
#define IRQ_EOC     0
#define IRQ_WD      2

#define MCR_OWREN   0x80000000
#define MCR_WLSIDE  0x40000000
#define MCR_MODE    0x20000000
#define MCR_NSTART  0x01000000
#define MCR_JSTART  0x00100000
#define MCR_ADCLKSEL 0x00000100
#define MCR_ABORT   0x00000040
#define MCR_PWDN    0x00000001
/* Out of power down, on the full clock */
#define MCR_ON      MCR_ADCLKSEL

#define MSR_CALIBRTD 0x80000000
#define MSR_NSTART  0x01000000
#define MSR_JSTART  0x00100000
#define MSR_CHADDR(n) ((n) << 9)
#define MSR_PWDN    1
#define MSR_SAMPLE  4
#define MSR_CONV    6

#define ISR_JEOC    0x08
#define ISR_JECH    0x04
#define ISR_EOC     0x02
#define ISR_ECH     0x01

#define CDR_VALID   0x00080000
#define CDR_OVERW   0x00040000
#define CDR_INJECTED 0x00010000

#define C_T_BUSY    0x00008000
#define TEST_EN     0x00000001

#define CONV_NS     1000

static QTestState *adc_start(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_irq_intercept_out_named(qts, "/machine/soc/adc_1", "sysbus-irq");
    return qts;
}

static void set_input(QTestState *qts, int channel, int value)
{
    g_autofree char *prop = g_strdup_printf("input[%d]", channel);

    qtest_qmp_assert_success(qts, "{'execute': 'qom-set', 'arguments': "
                             "{'path': '/machine/soc/adc_1', "
                             "'property': %s, 'value': %d}}", prop, value);
}

static void test_reset_values(void)
{
    QTestState *qts = adc_start();

    g_assert_cmphex(qtest_readl(qts, MCR), ==, MCR_ADCLKSEL | MCR_PWDN);
    g_assert_cmphex(qtest_readl(qts, MSR), ==, MSR_PWDN);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, 0);
    g_assert_cmphex(qtest_readl(qts, CTR0), ==, 0x14);
    g_assert_cmphex(qtest_readl(qts, CALBISTREG), ==, 0xC03706F0);
    /* No result before a conversion, whatever the input */
    set_input(qts, 6, 3000);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==, 0);

    /* A byte write changes its byte only */
    qtest_writel(qts, NCMR0, 0x00000040);
    qtest_writeb(qts, NCMR0 + 2, 0x80);
    g_assert_cmphex(qtest_readl(qts, NCMR0), ==, 0x00008040);
    /* NSTART cannot be set in power down, nor the clock changed out of it */
    qtest_writel(qts, MCR, MCR_NSTART | MCR_ADCLKSEL | MCR_PWDN);
    g_assert_cmphex(qtest_readl(qts, MCR), ==, MCR_ADCLKSEL | MCR_PWDN);
    qtest_writel(qts, MCR, MCR_ON);
    qtest_writel(qts, MCR, 0);
    g_assert_cmphex(qtest_readl(qts, MCR), ==, MCR_ON);
    g_assert_cmphex(qtest_readl(qts, MSR), ==, 0);
    qtest_quit(qts);
}

static void test_one_shot(void)
{
    QTestState *qts = adc_start();

    set_input(qts, 6, 3000);
    set_input(qts, 15, 0xFFFF);
    qtest_writel(qts, NCMR0, 0x8040);
    qtest_writel(qts, MCR, MCR_ON);
    qtest_writel(qts, MCR, MCR_ON | MCR_NSTART);

    /* 36.5.1.2.1: MCR[NSTART] is free again, MSR[NSTART] tells */
    g_assert_cmphex(qtest_readl(qts, MCR), ==, MCR_ON);
    g_assert_cmphex(qtest_readl(qts, MSR), ==,
                    MSR_NSTART | MSR_CHADDR(6) | MSR_SAMPLE);
    qtest_clock_step(qts, CONV_NS / 2);
    g_assert_cmphex(qtest_readl(qts, MSR), ==,
                    MSR_NSTART | MSR_CHADDR(6) | MSR_CONV);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, 0);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==, 0);

    qtest_clock_step(qts, CONV_NS / 2);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, ISR_EOC);
    g_assert_cmphex(qtest_readl(qts, CEOCFR0), ==, 0x0040);
    g_assert_cmphex(qtest_readl(qts, MSR), ==,
                    MSR_NSTART | MSR_CHADDR(15) | MSR_SAMPLE);
    /* 36.4.19: VALID goes with the read */
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==, CDR_VALID | 3000);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==, 3000);

    qtest_clock_step(qts, CONV_NS);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, ISR_EOC | ISR_ECH);
    g_assert_cmphex(qtest_readl(qts, CEOCFR0), ==, 0x8040);
    g_assert_cmphex(qtest_readl(qts, MSR), ==, 0);
    /* The result is 12 bits */
    g_assert_cmphex(qtest_readl(qts, CDR(15)), ==, CDR_VALID | 0xFFF);
    /* The result registers are read-only */
    qtest_writel(qts, CDR(15), 0x123);
    g_assert_cmphex(qtest_readl(qts, CDR(15)), ==, 0xFFF);

    /* Write 1 to clear */
    qtest_writel(qts, ISR, ISR_EOC);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, ISR_ECH);
    qtest_writel(qts, CEOCFR0, 0x0040);
    g_assert_cmphex(qtest_readl(qts, CEOCFR0), ==, 0x8000);

    /* Nothing converts after the chain */
    qtest_clock_step(qts, 10 * CONV_NS);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==, 3000);

    /* Left-aligned data (MCR[WLSIDE]) */
    qtest_writel(qts, MCR, MCR_ON | MCR_WLSIDE | MCR_NSTART);
    qtest_clock_step(qts, 2 * CONV_NS);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==, CDR_VALID | 3000 << 4);

    /* 36.4.3: a chain without a channel is over at once */
    qtest_writel(qts, ISR, ISR_EOC | ISR_ECH);
    qtest_writel(qts, NCMR0, 0);
    qtest_writel(qts, MCR, MCR_ON | MCR_NSTART);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, ISR_ECH);
    g_assert_cmphex(qtest_readl(qts, MSR), ==, 0);

    /* Half the clock, the longest sampling: (255 + 60) cycles at 40 MHz */
    qtest_writel(qts, ISR, ISR_ECH);
    qtest_writel(qts, MCR, MCR_PWDN);
    qtest_writel(qts, MCR, 0);
    qtest_writel(qts, CTR0, 0xFF);
    qtest_writel(qts, NCMR0, 0x0040);
    qtest_writel(qts, MCR, MCR_NSTART);
    qtest_clock_step(qts, 7874);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, 0);
    qtest_clock_step(qts, 1);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, ISR_EOC | ISR_ECH);
    qtest_quit(qts);
}

static void test_scan(void)
{
    QTestState *qts = adc_start();

    set_input(qts, 6, 100);
    qtest_writel(qts, NCMR0, 0x0040);
    qtest_writel(qts, MCR, MCR_ON | MCR_MODE);
    qtest_writel(qts, MCR, MCR_ON | MCR_MODE | MCR_NSTART);
    /* 36.5.1.2.2: in scan mode the start bit stays */
    g_assert_cmphex(qtest_readl(qts, MCR), ==,
                    MCR_ON | MCR_MODE | MCR_NSTART);

    /* MCR[OWREN] = 0: a result that was not read is kept */
    qtest_clock_step(qts, CONV_NS);
    set_input(qts, 6, 200);
    qtest_clock_step(qts, CONV_NS);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, ISR_EOC | ISR_ECH);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==,
                    CDR_VALID | CDR_OVERW | 100);
    qtest_clock_step(qts, CONV_NS);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==, CDR_VALID | 200);

    /* However long it is left alone */
    set_input(qts, 6, 300);
    qtest_clock_step(qts, 1000000000);
    g_assert_cmphex(qtest_readl(qts, MSR) & MSR_NSTART, ==, MSR_NSTART);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==,
                    CDR_VALID | CDR_OVERW | 300);

    /* MCR[OWREN] = 1: the newest result */
    qtest_writel(qts, MCR, MCR_ON | MCR_MODE | MCR_NSTART | MCR_OWREN);
    qtest_clock_step(qts, CONV_NS);
    set_input(qts, 6, 400);
    qtest_clock_step(qts, CONV_NS);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==,
                    CDR_VALID | CDR_OVERW | 400);

    /* Without the start bit the scan stops after its chain */
    qtest_writel(qts, MCR, MCR_ON | MCR_MODE | MCR_OWREN);
    g_assert_cmphex(qtest_readl(qts, MSR) & MSR_NSTART, ==, MSR_NSTART);
    qtest_clock_step(qts, CONV_NS);
    g_assert_cmphex(qtest_readl(qts, MSR), ==, 0);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==, CDR_VALID | 400);
    qtest_clock_step(qts, 10 * CONV_NS);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==, 400);

    /* Power down ends a scan there and then */
    qtest_writel(qts, MCR, MCR_ON | MCR_MODE | MCR_NSTART);
    qtest_writel(qts, MCR, MCR_ON | MCR_MODE | MCR_NSTART | MCR_PWDN);
    g_assert_cmphex(qtest_readl(qts, MCR), ==,
                    MCR_ON | MCR_MODE | MCR_PWDN);
    g_assert_cmphex(qtest_readl(qts, MSR), ==, MSR_PWDN);
    qtest_quit(qts);
}

static void test_injected(void)
{
    QTestState *qts = adc_start();

    set_input(qts, 5, 55);
    set_input(qts, 6, 66);
    qtest_writel(qts, NCMR0, 0x0040);
    qtest_writel(qts, JCMR0, 0x0020);
    qtest_writel(qts, MCR, MCR_ON);
    qtest_writel(qts, MCR, MCR_ON | MCR_NSTART);
    qtest_clock_step(qts, CONV_NS / 2);

    /* 36.5.1.3: the normal conversion is put off and starts over after */
    qtest_writel(qts, MCR, MCR_ON | MCR_JSTART);
    g_assert_cmphex(qtest_readl(qts, MCR), ==, MCR_ON);
    g_assert_cmphex(qtest_readl(qts, MSR), ==,
                    MSR_NSTART | MSR_JSTART | MSR_CHADDR(5) | MSR_SAMPLE);
    qtest_clock_step(qts, CONV_NS);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, ISR_JEOC | ISR_JECH);
    g_assert_cmphex(qtest_readl(qts, MSR), ==,
                    MSR_NSTART | MSR_CHADDR(6) | MSR_SAMPLE);
    g_assert_cmphex(qtest_readl(qts, CDR(5)), ==,
                    CDR_VALID | CDR_INJECTED | 55);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==, 0);
    qtest_clock_step(qts, CONV_NS);
    g_assert_cmphex(qtest_readl(qts, ISR), ==,
                    ISR_JEOC | ISR_JECH | ISR_EOC | ISR_ECH);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==, CDR_VALID | 66);
    g_assert_cmphex(qtest_readl(qts, MSR), ==, 0);
    qtest_quit(qts);
}

static void test_abort(void)
{
    QTestState *qts = adc_start();

    qtest_writel(qts, NCMR0, 0x8040);
    qtest_writel(qts, MCR, MCR_ON);
    /* Aborting an idle ADC does nothing */
    qtest_writel(qts, MCR, MCR_ON | MCR_ABORT);
    g_assert_cmphex(qtest_readl(qts, MCR), ==, MCR_ON);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, 0);

    /* 36.5.1.4: no EOC for the aborted channel, the next one starts */
    qtest_writel(qts, MCR, MCR_ON | MCR_NSTART);
    qtest_clock_step(qts, CONV_NS / 2);
    qtest_writel(qts, MCR, MCR_ON | MCR_ABORT);
    g_assert_cmphex(qtest_readl(qts, MCR), ==, MCR_ON);
    g_assert_cmphex(qtest_readl(qts, MSR), ==,
                    MSR_NSTART | MSR_CHADDR(15) | MSR_SAMPLE);
    qtest_clock_step(qts, CONV_NS - 1);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, 0);
    qtest_clock_step(qts, 1);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, ISR_EOC | ISR_ECH);
    g_assert_cmphex(qtest_readl(qts, CEOCFR0), ==, 0x8000);
    g_assert_cmphex(qtest_readl(qts, CDR(6)), ==, 0);
    qtest_quit(qts);
}

static void test_interrupts(void)
{
    QTestState *qts = adc_start();

    qtest_writel(qts, NCMR0, 0x8040);
    qtest_writel(qts, MCR, MCR_ON);

    /* End of chain */
    qtest_writel(qts, IMR, ISR_ECH);
    qtest_writel(qts, MCR, MCR_ON | MCR_NSTART);
    qtest_clock_step(qts, 2 * CONV_NS - 1);
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_clock_step(qts, 1);
    g_assert_true(qtest_get_irq(qts, 0));
    qtest_writel(qts, ISR, ISR_ECH);
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_writel(qts, ISR, ISR_EOC);
    qtest_writel(qts, CEOCFR0, 0xFFFF);

    /* 36.5.1.2.3: end of conversion, for the channels CIMR0 selects */
    qtest_writel(qts, IMR, ISR_EOC);
    qtest_writel(qts, CIMR0, 0x8000);
    qtest_writel(qts, MCR, MCR_ON | MCR_NSTART);
    qtest_clock_step(qts, CONV_NS);
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_clock_step(qts, CONV_NS);
    g_assert_true(qtest_get_irq(qts, 0));
    qtest_writel(qts, IMR, 0);
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_quit(qts);
}

static void test_calibration(void)
{
    QTestState *qts = adc_start();
    uint32_t reg = qtest_readl(qts, CALBISTREG);

    /* The order of the NXP examples: the test runs out of power down */
    qtest_writel(qts, MCR, MCR_PWDN);
    qtest_writel(qts, CALBISTREG, reg | TEST_EN);
    g_assert_cmphex(qtest_readl(qts, CALBISTREG), ==,
                    reg | TEST_EN | C_T_BUSY);
    g_assert_cmphex(qtest_readl(qts, MSR), ==, MSR_PWDN);
    qtest_writel(qts, MCR, 0);
    g_assert_cmphex(qtest_readl(qts, CALBISTREG), ==, reg);
    g_assert_cmphex(qtest_readl(qts, MSR), ==, MSR_CALIBRTD);
    qtest_quit(qts);
}

static void set_trigger(QTestState *qts, const char *name, int n, int level)
{
    qtest_set_irq_in(qts, "/machine/soc/adc_1", name, n, level);
}

/* Normal results of channels 0-3 */
static void convert_0_3(QTestState *qts)
{
    qtest_writel(qts, NCMR0, 0x000F);
    qtest_writel(qts, MCR, MCR_ON | MCR_NSTART);
    qtest_clock_step(qts, 4 * CONV_NS);
}

/* 36.5.3: four channels through two threshold registers */
static void test_watchdog(void)
{
    QTestState *qts = adc_start();

    set_input(qts, 0, 100);         /* below THRL of watchdog 5 */
    set_input(qts, 1, 2000);        /* inside */
    set_input(qts, 2, 4000);        /* above THRH of watchdog 5 */
    set_input(qts, 3, 4000);        /* not enabled */
    qtest_writel(qts, MCR, MCR_ON);
    qtest_writel(qts, THRHLR(5), (3000 << 16) | 1000);
    g_assert_cmphex(qtest_readl(qts, THRHLR(15)), ==, 0x0FFF0000);
    qtest_writel(qts, CWSELR(0), 0x0555);   /* channels 0-2: watchdog 5 */
    qtest_writel(qts, CWENR0, 0x0007);
    qtest_writel(qts, WTIMR, 1 << (2 * 5 + 1));     /* WDG5H only */

    convert_0_3(qts);
    g_assert_cmphex(qtest_readl(qts, WTISR), ==,
                    (1 << (2 * 5)) | (1 << (2 * 5 + 1)));
    g_assert_cmphex(qtest_readl(qts, AWORR0), ==, 0x0005);
    g_assert_true(qtest_get_irq(qts, IRQ_WD));

    /* Write 1 to clear */
    qtest_writel(qts, WTISR, 1 << (2 * 5 + 1));
    qtest_writel(qts, AWORR0, 0x0005);
    g_assert_cmphex(qtest_readl(qts, WTISR), ==, 1 << (2 * 5));
    g_assert_cmphex(qtest_readl(qts, AWORR0), ==, 0);
    g_assert_false(qtest_get_irq(qts, IRQ_WD));

    /* With no register access, the timer still raises ADC_WD */
    set_input(qts, 2, 3500);
    qtest_writel(qts, MCR, MCR_ON | MCR_NSTART);
    g_assert_false(qtest_get_irq(qts, IRQ_WD));
    qtest_clock_step(qts, 4 * CONV_NS);
    g_assert_true(qtest_get_irq(qts, IRQ_WD));
    qtest_quit(qts);
}

/* 36.5.2: presampled channels convert the presampling voltage */
static void test_presampling(void)
{
    QTestState *qts = adc_start();

    set_input(qts, 0, 1234);
    set_input(qts, 1, 1234);
    qtest_writel(qts, MCR, MCR_ON);
    qtest_writel(qts, PSR0, 0x0001);
    /* Presampling without PRECONV: the input converts */
    qtest_writel(qts, PSCR, 2 << 1);
    convert_0_3(qts);
    g_assert_cmphex(qtest_readl(qts, CDR(0)) & 0xFFF, ==, 1234);
    qtest_writel(qts, PSCR, (2 << 1) | 1);
    convert_0_3(qts);
    g_assert_cmphex(qtest_readl(qts, CDR(0)) & 0xFFF, ==, 4095);
    g_assert_cmphex(qtest_readl(qts, CDR(1)) & 0xFFF, ==, 1234);
    qtest_writel(qts, PSCR, (1 << 1) | 1);
    convert_0_3(qts);
    g_assert_cmphex(qtest_readl(qts, CDR(0)) & 0xFFF, ==, 2048);
    qtest_quit(qts);
}

/* 36.5.1.2: external triggers, on the edge MCR asks for */
static void test_external_trigger(void)
{
    QTestState *qts = adc_start();

    set_input(qts, 3, 777);
    qtest_writel(qts, MCR, MCR_ON);
    qtest_writel(qts, NCMR0, 0x0008);
    qtest_writel(qts, JCMR0, 0x0010);

    /* Without TRGEN an edge does nothing */
    set_trigger(qts, "trigger", 0, 1);
    set_trigger(qts, "trigger", 0, 0);
    qtest_clock_step(qts, 2 * CONV_NS);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, 0);

    /* Rising edge selected: the falling one does nothing */
    qtest_writel(qts, MCR, MCR_ON | MCR_TRGEN | MCR_EDGE);
    set_trigger(qts, "trigger", 0, 1);
    g_assert_cmphex(qtest_readl(qts, MSR) & MSR_NSTART, ==, MSR_NSTART);
    qtest_clock_step(qts, 2 * CONV_NS);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, ISR_EOC | ISR_ECH);
    g_assert_cmphex(qtest_readl(qts, CDR(3)), ==, CDR_VALID | 777);
    qtest_writel(qts, ISR, 0x1F);
    set_trigger(qts, "trigger", 0, 0);
    qtest_clock_step(qts, 2 * CONV_NS);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, 0);

    /* Injected, on the falling edge */
    qtest_writel(qts, MCR, MCR_ON | MCR_JTRGEN);
    set_trigger(qts, "jtrigger", 0, 1);
    qtest_clock_step(qts, 2 * CONV_NS);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, 0);
    set_trigger(qts, "jtrigger", 0, 0);
    qtest_clock_step(qts, 2 * CONV_NS);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, ISR_JEOC | ISR_JECH);
    g_assert_cmphex(qtest_readl(qts, CDR(4)) & CDR_INJECTED, ==,
                    CDR_INJECTED);
    qtest_quit(qts);
}

/* 36.5.1.3: a CTU trigger converts one channel ahead of the chain */
static void test_ctu_trigger(void)
{
    QTestState *qts = adc_start();

    set_input(qts, 9, 1500);
    qtest_writel(qts, MCR, MCR_ON);
    qtest_writel(qts, IMR, ISR_EOCTU);
    qtest_writel(qts, CIMR0, 1 << 9);

    set_trigger(qts, "ctu-trigger", 9, 1);  /* CTUEN clear: ignored */
    set_trigger(qts, "ctu-trigger", 9, 0);
    qtest_writel(qts, MCR, MCR_ON | MCR_CTUEN);
    set_trigger(qts, "ctu-trigger", 9, 1);
    g_assert_cmphex(qtest_readl(qts, MSR) & MSR_CTUSTART, ==, MSR_CTUSTART);
    g_assert_false(qtest_get_irq(qts, IRQ_EOC));
    qtest_clock_step(qts, CONV_NS);
    g_assert_true(qtest_get_irq(qts, IRQ_EOC));
    g_assert_cmphex(qtest_readl(qts, MSR) & MSR_CTUSTART, ==, 0);
    g_assert_cmphex(qtest_readl(qts, ISR), ==, ISR_EOCTU);
    g_assert_cmphex(qtest_readl(qts, CDR(9)), ==, CDR_VALID | CDR_CTU | 1500);
    qtest_quit(qts);
}

/* 36.5.4: the DMA request, cleared by the CDR read or the acknowledge */
static void test_dma(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_irq_intercept_out_named(qts, "/machine/soc/adc_1", "dma-req");
    set_input(qts, 2, 42);
    qtest_writel(qts, MCR, MCR_ON);
    qtest_writel(qts, DMAR0, 0x0004);
    qtest_writel(qts, DMAE, 0x3);           /* DMAEN, DCLR */

    convert_0_3(qts);
    g_assert_true(qtest_get_irq(qts, 0));
    qtest_readl(qts, CDR(1));               /* not the channel: stays */
    g_assert_true(qtest_get_irq(qts, 0));
    g_assert_cmphex(qtest_readl(qts, CDR(2)) & 0xFFF, ==, 42);
    g_assert_false(qtest_get_irq(qts, 0));

    /* DCLR = 0: the read leaves it, the DMA acknowledge takes it */
    qtest_writel(qts, DMAE, 0x1);
    convert_0_3(qts);
    g_assert_true(qtest_get_irq(qts, 0));
    qtest_readl(qts, CDR(2));
    g_assert_true(qtest_get_irq(qts, 0));
    qtest_set_irq_in(qts, "/machine/soc/adc_1", "dma-ack", 0, 1);
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_quit(qts);
}

/* ADC_0, ADC_2 and ADC_3 are there and convert */
static void test_instances(void)
{
    static const uint32_t base[] = { 0xFBE00000, 0xFBE08000, 0xFFE0C000 };
    static const char *path[] = {
        "/machine/soc/adc_0", "/machine/soc/adc_2", "/machine/soc/adc_3",
    };
    QTestState *qts = qtest_init("-M devkit-mpc5744p");
    int i;

    for (i = 0; i < 3; i++) {
        qtest_qmp_assert_success(qts, "{'execute': 'qom-set', 'arguments': "
                                 "{'path': %s, 'property': 'input[1]', "
                                 "'value': %d}}", path[i], 100 + i);
        g_assert_cmphex(qtest_readl(qts, base[i]), ==, 0x00000101);
        qtest_writel(qts, base[i] + 0x0A4, 0x0002);
        qtest_writel(qts, base[i], MCR_ON);
        qtest_writel(qts, base[i], MCR_ON | MCR_NSTART);
        qtest_clock_step(qts, CONV_NS);
        g_assert_cmphex(qtest_readl(qts, base[i] + 0x104), ==,
                        CDR_VALID | (100 + i));
    }
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/mpc5744p-adc/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-adc/one-shot", test_one_shot);
    qtest_add_func("/mpc5744p-adc/scan", test_scan);
    qtest_add_func("/mpc5744p-adc/injected", test_injected);
    qtest_add_func("/mpc5744p-adc/abort", test_abort);
    qtest_add_func("/mpc5744p-adc/interrupts", test_interrupts);
    qtest_add_func("/mpc5744p-adc/calibration", test_calibration);
    qtest_add_func("/mpc5744p-adc/watchdog", test_watchdog);
    qtest_add_func("/mpc5744p-adc/presampling", test_presampling);
    qtest_add_func("/mpc5744p-adc/external-trigger", test_external_trigger);
    qtest_add_func("/mpc5744p-adc/ctu-trigger", test_ctu_trigger);
    qtest_add_func("/mpc5744p-adc/dma", test_dma);
    qtest_add_func("/mpc5744p-adc/instances", test_instances);
    return g_test_run();
}
