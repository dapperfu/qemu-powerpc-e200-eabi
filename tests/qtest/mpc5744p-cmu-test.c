/*
 * qtest for the MPC5744P clock monitor units (CMU_0-4)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * Q6.
 *
 * Expected values come from MPC5744PRM Rev. 6: 26.4 (registers), 26.5
 * (frequency meter and CLKMN1 supervisor) and 13.7.1 (CMU_0-4 on this
 * chip: RCDIV resets to 11b, CMU_1 watches the core clock).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"

#define CMU(n)      (0xFBFB0200 + 0x40 * (n))
#define CSR         0x00
#define FDR         0x04
#define HFREFR      0x08
#define LFREFR      0x0C
#define ISR         0x10
#define MDR         0x18

#define CSR_SFM     0x00800000
#define CSR_CME     0x00000001

#define ME_MCTL     0xFFFB8004
#define ME_DRUN_MC  0xFFFB802C

static void test_reset_values(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");
    int i;

    for (i = 0; i < 5; i++) {
        g_assert_cmphex(qtest_readl(qts, CMU(i) + CSR), ==, 0x00000006);
        g_assert_cmphex(qtest_readl(qts, CMU(i) + HFREFR), ==, 0x00000FFF);
        g_assert_cmphex(qtest_readl(qts, CMU(i) + LFREFR), ==, 0);
        g_assert_cmphex(qtest_readl(qts, CMU(i) + ISR), ==, 0);
    }
    /* SFM, FDR and MDR are CMU_0 only (Table 13-7) */
    qtest_writel(qts, CMU(1) + CSR, CSR_SFM);
    g_assert_cmphex(qtest_readl(qts, CMU(1) + CSR), ==, 0);
    qtest_quit(qts);
}

static void test_frequency_meter(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_writel(qts, CMU(0) + MDR, 1000);
    qtest_writel(qts, CMU(0) + CSR, CSR_SFM | 0x6);
    /* XOSC is off: nothing to count, the measurement does not end */
    g_assert_cmphex(qtest_readl(qts, CMU(0) + CSR), ==, CSR_SFM | 0x6);

    /* DRUN with XOSC on; it is stable after EOCV x 512 cycles */
    qtest_writel(qts, ME_DRUN_MC, 0x00130030);
    qtest_writel(qts, ME_MCTL, 0x30005AF0);
    qtest_writel(qts, ME_MCTL, 0x3000A50F);
    qtest_clock_step(qts, 1000000);

    /* FD = f(XOSC) x MD / f(IRCOSC) = 40 MHz x 1000 / 16 MHz */
    g_assert_cmphex(qtest_readl(qts, CMU(0) + CSR), ==, 0x6);
    g_assert_cmpuint(qtest_readl(qts, CMU(0) + FDR), ==, 2500);
    qtest_quit(qts);
}

static void test_monitor(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* CMU_1 watches the 16 MHz system clock: limits REF/16 x 4 MHz */
    qtest_writel(qts, CMU(1) + HFREFR, 63);
    qtest_writel(qts, CMU(1) + LFREFR, 65);
    g_assert_cmphex(qtest_readl(qts, CMU(1) + ISR), ==, 0);
    qtest_writel(qts, CMU(1) + CSR, CSR_CME | 0x6);
    g_assert_cmphex(qtest_readl(qts, CMU(1) + ISR), ==, 0x6);
    qtest_writel(qts, CMU(1) + HFREFR, 65);
    qtest_writel(qts, CMU(1) + LFREFR, 63);
    qtest_writel(qts, CMU(1) + ISR, 0x6);
    g_assert_cmphex(qtest_readl(qts, CMU(1) + ISR), ==, 0);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    qtest_add_func("/mpc5744p-cmu/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-cmu/frequency-meter", test_frequency_meter);
    qtest_add_func("/mpc5744p-cmu/monitor", test_monitor);
    return g_test_run();
}
