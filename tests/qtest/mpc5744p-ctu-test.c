/*
 * qtest for the MPC5744P CTU, SGEN and the analog pads
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU.
 *
 * Expected values come from MPC5744PRM Rev. 6: chapter 41 (reset notes
 * 41.5.19-20, FST 41.5.16, triggered mode 41.6.2, command lists 41.6.6,
 * FIFOs 41.6.9, reload 41.6.10), Table 7-26 (CTU_0 input 13 is eTimer_0
 * channel 2), Table 35-1 (pads of the ADC channels) and chapter 38 (SGEN).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"
#include "qobject/qdict.h"

#define CGM_AC0_SC  0xFFFB0800
#define CGM_AC0_DC0 0xFFFB0808
#define DC_DE       0x80000000
#define MOTC_NS     62.5

#define CTU         0xFBC10000      /* CTU_0 */
#define TGSISR      (CTU + 0x00)
#define TGSCR       (CTU + 0x04)
#define TCR(n)      (CTU + 0x06 + 2 * (n))
#define TGSCCR      (CTU + 0x16)
#define TGSCRR      (CTU + 0x18)
#define CLCR1       (CTU + 0x1C)
#define THCR1       (CTU + 0x24)
#define CLR(n)      (CTU + 0x2C + 2 * ((n) - 1))
#define FST         (CTU + 0x7C)
#define FR(n)       (CTU + 0x80 + 4 * (n))
#define FL(n)       (CTU + 0xA0 + 4 * (n))
#define EFR         (CTU + 0xC0)
#define IFR         (CTU + 0xC2)
#define CR          (CTU + 0xC8)
#define EXPAR       (CTU + 0xCC)

#define CR_FGRE     0x0008
#define CR_MRS_SG   0x0004
#define CR_GRE      0x0002
#define CR_TGSISR_RE 0x0001
#define EFR_ERRCMP  0x0400
#define EFR_ADC_OE  0x0020
#define IFR_ADC_I   0x0200
#define IFR_T0_I    0x0002
#define IFR_MRS_I   0x0001
#define CLR_LC      0x4000

#define ADC0_MCR    0xFBE00000
#define ADC0_CDR(n) (0xFBE00100 + 4 * (n))
#define ADC1_MCR    0xFFE04000
#define ADC1_CDR(n) (0xFFE04100 + 4 * (n))
#define MCR_ON      0x00000100
#define MCR_CTUEN   0x00020000

#define ET0_CH2     (0xFBC20000 + 0x40)

#define SGEN        0xFBC40000

static QTestState *start(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_writel(qts, CGM_AC0_SC, 0);
    qtest_writel(qts, CGM_AC0_DC0, DC_DE);
    return qts;
}

static void set_pad(QTestState *qts, const char *pad, int value)
{
    g_autofree char *prop = g_strdup_printf("ain-%s", pad);

    qtest_qmp_assert_success(qts, "{'execute': 'qom-set', 'arguments': "
                             "{'path': '/machine/soc', 'property': %s, "
                             "'value': %d}}", prop, value);
}

static void test_reset(void)
{
    QTestState *qts = start();

    g_assert_cmphex(qtest_readw(qts, EFR), ==, EFR_ERRCMP);
    g_assert_cmphex(qtest_readw(qts, IFR), ==, 0x01FE);
    g_assert_cmphex(qtest_readl(qts, FST), ==, 0x00002222);
    g_assert_cmphex(qtest_readw(qts, EXPAR), ==, 0xFFFF);
    qtest_quit(qts);
}

/*
 * A software MRS starts the TGS counter; trigger 0 at count 100 runs a
 * two-command list: ADC_0 channel 5 (PE2), then a dual conversion of
 * channel 0 on both ADCs, all into FIFO 0
 */
static void test_triggered_list(void)
{
    QTestState *qts = start();
    uint32_t v;

    set_pad(qts, "PE2", 1234);
    set_pad(qts, "PB7", 100);
    set_pad(qts, "PB13", 200);
    /* Out of power down first, then CTU mode */
    qtest_writel(qts, ADC0_MCR, MCR_ON);
    qtest_writel(qts, ADC0_MCR, MCR_ON | MCR_CTUEN);
    qtest_writel(qts, ADC1_MCR, MCR_ON);
    qtest_writel(qts, ADC1_MCR, MCR_ON | MCR_CTUEN);

    qtest_writew(qts, TGSCRR, 0);
    qtest_writew(qts, TGSCCR, 1000);
    qtest_writew(qts, TCR(0), 100);
    qtest_writel(qts, THCR1, 0x00000041);   /* T0_E, T0_ADCE */
    qtest_writel(qts, CLCR1, 0);            /* T0_INDEX 0 */
    qtest_writew(qts, CLR(1), 0x0005);      /* port A, channel 5 */
    qtest_writew(qts, CLR(2), 0x2000);      /* dual, A 0 and B 0 */
    qtest_writew(qts, CLR(3), CLR_LC);
    g_assert_cmphex(qtest_readw(qts, CR), ==, CR_FGRE);
    qtest_writew(qts, IFR, 0xFFFF);
    qtest_writew(qts, EFR, 0xFFFF);
    qtest_writew(qts, CR, CR_GRE | CR_MRS_SG);
    g_assert_cmphex(qtest_readw(qts, CR), ==, 0);
    /* T1CR-T7CR are 0: those triggers come with the MRS */
    g_assert_cmphex(qtest_readw(qts, IFR), ==, 0x01FC | IFR_MRS_I);

    qtest_clock_step(qts, 99 * MOTC_NS);
    g_assert_cmphex(qtest_readw(qts, IFR) & (IFR_T0_I | IFR_ADC_I), ==, 0);
    qtest_clock_step(qts, 100);
    g_assert_cmphex(qtest_readw(qts, IFR) & (IFR_T0_I | IFR_ADC_I), ==,
                    IFR_T0_I | IFR_ADC_I);
    qtest_clock_step(qts, 10000);

    g_assert_cmphex(qtest_readl(qts, FST) & 0xF, ==, 4);    /* OF */
    v = qtest_readl(qts, FR(0));
    g_assert_cmphex(v, ==, 0x00150000 | 1234);
    /* The two of the dual command, ADC port A first */
    g_assert_cmphex(qtest_readl(qts, FR(0)), ==, 0x00100000 | 100);
    g_assert_cmphex(qtest_readl(qts, FL(0)), ==, 200 << 3);
    g_assert_cmphex(qtest_readl(qts, FST) & 0xF, ==, 2);    /* EMP */
    /* The ADC kept its CTU result as well */
    g_assert_cmphex(qtest_readl(qts, ADC0_CDR(5)) & 0xFFF, ==, 1234);
    /* No error; the counter stops at TGSCCR, 1000 counts on */
    g_assert_cmphex(qtest_readw(qts, EFR), ==, 0);
    qtest_clock_step(qts, 1000 * MOTC_NS);
    g_assert_cmphex(qtest_readw(qts, EFR), ==, EFR_ERRCMP);
    qtest_quit(qts);
}

/* A rising edge on input 13 (eTimer_0 channel 2 output) is an MRS */
static void test_etimer_input(void)
{
    QTestState *qts = start();

    qtest_writel(qts, TGSISR, 1u << 26);    /* I13_RE */
    qtest_writew(qts, CR, CR_TGSISR_RE);
    qtest_writew(qts, IFR, 0xFFFF);
    qtest_writew(qts, ET0_CH2 + 0x10, 0x1800);  /* VAL, FORCE */
    g_assert_cmphex(qtest_readw(qts, IFR) & IFR_MRS_I, ==, IFR_MRS_I);
    qtest_quit(qts);
}

/* A pad shared by two ADCs sets both channels (Table 35-1) */
static void test_shared_pad(void)
{
    QTestState *qts = start();
    QDict *rsp;

    set_pad(qts, "PB9", 777);
    rsp = qtest_qmp(qts, "{'execute': 'qom-get', 'arguments': "
                    "{'path': '/machine/soc/adc_0', 'property': 'input[11]'}}");
    g_assert_cmpint(qdict_get_int(rsp, "return"), ==, 777);
    qobject_unref(rsp);
    rsp = qtest_qmp(qts, "{'execute': 'qom-get', 'arguments': "
                    "{'path': '/machine/soc/adc_1', 'property': 'input[11]'}}");
    g_assert_cmpint(qdict_get_int(rsp, "return"), ==, 777);
    qobject_unref(rsp);
    qtest_quit(qts);
}

static void test_sgen(void)
{
    QTestState *qts = start();
    QDict *rsp;

    qtest_irq_intercept_out_named(qts, "/machine/soc/sgen_0", "sysbus-irq");
    g_assert_cmphex(qtest_readl(qts, SGEN), ==, 0x00010000);
    /* LDOS loads IOFREQ and clears itself; IOAMPL 15 is 2.00 V */
    qtest_writel(qts, SGEN, 0xBC800000 | 0x1234);
    g_assert_cmphex(qtest_readl(qts, SGEN), ==, 0x3C801234);
    rsp = qtest_qmp(qts, "{'execute': 'qom-get', 'arguments': "
                    "{'path': '/machine/soc/sgen_0', 'property': 'iofreq'}}");
    g_assert_cmpint(qdict_get_int(rsp, "return"), ==, 0x1234);
    qobject_unref(rsp);
    rsp = qtest_qmp(qts, "{'execute': 'qom-get', 'arguments': "
                    "{'path': '/machine/soc/sgen_0', "
                    "'property': 'amplitude-mv'}}");
    g_assert_cmpint(qdict_get_int(rsp, "return"), ==, 2000);
    qobject_unref(rsp);
    /* FERR forces SERR, which SEMASK lets through */
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_writel(qts, SGEN + 4, 0x00080000);
    g_assert_true(qtest_get_irq(qts, 0));
    qtest_writel(qts, SGEN + 4, 0x00800000);
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    qtest_add_func("/mpc5744p-ctu/reset", test_reset);
    qtest_add_func("/mpc5744p-ctu/triggered-list", test_triggered_list);
    qtest_add_func("/mpc5744p-ctu/etimer-input", test_etimer_input);
    qtest_add_func("/mpc5744p-ctu/shared-pad", test_shared_pad);
    qtest_add_func("/mpc5744p-ctu/sgen", test_sgen);
    return g_test_run();
}
