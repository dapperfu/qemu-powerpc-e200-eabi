/*
 * qtest for the MPC5744P periodic interrupt timer (PIT_0)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU. Plan: plans/qemu-mpc5744p.md, T4.
 *
 * Expected values come from MPC5744PRM Rev. 6 chapter 41. The module
 * clock is PBRIDGEx_CLK, 40 MHz once mpc5744p_system160mhz() has
 * brought the clocks up as the NXP examples do.
 * The machine has no boot image: it stays in static mode with the core
 * halted, which these registers do not depend on.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"
#include "mpc5744p-clocks.h"

#define PIT         0xFFF84000
#define MCR         (PIT + 0x00)
#define LDVAL(n)    (PIT + 0x100 + 0x10 * (n))
#define CVAL(n)     (PIT + 0x104 + 0x10 * (n))
#define TCTRL(n)    (PIT + 0x108 + 0x10 * (n))
#define TFLG(n)     (PIT + 0x10C + 0x10 * (n))

#define MCR_MDIS    2
#define TCTRL_TEN   1
#define TCTRL_TIE   2
#define TCTRL_CHN   4

#define INTC        0xFC040000
#define INTC_CPR    (INTC + 0x10)
#define INTC_IACKR  (INTC + 0x20)
#define INTC_EOIR   (INTC + 0x30)
#define INTC_SSCIR(n) (INTC + 0x40 + (n))
#define INTC_PSR(n) (INTC + 0x60 + 2 * (n))
#define PSR_CPU0    0x8000
#define SSCIR_SET   2
#define SSCIR_CLR   1
#define VTBA        0x40001000
#define VEC_PIT0    226     /* PIT_0 channel 0 */

#define CLOCK_HZ    40000000
#define NS_PER_MS   1000000
/* 1 ms: the period is LDVAL + 1 cycles */
#define LDVAL_1MS   (CLOCK_HZ / 1000 - 1)

static QTestState *pit_start(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    mpc5744p_system160mhz(qts);

    qtest_irq_intercept_out_named(qts, "/machine/soc/pit_0", "sysbus-irq");
    return qts;
}

static void test_reset_values(void)
{
    QTestState *qts = pit_start();
    int i;

    g_assert_cmphex(qtest_readl(qts, MCR), ==, MCR_MDIS);
    for (i = 0; i < 4; i++) {
        g_assert_cmphex(qtest_readl(qts, LDVAL(i)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, TCTRL(i)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, TFLG(i)), ==, 0);
    }
    qtest_quit(qts);
}

static void test_period(void)
{
    QTestState *qts = pit_start();
    int hits = 0;
    int i;

    qtest_writel(qts, MCR, 0);
    qtest_writel(qts, LDVAL(0), LDVAL_1MS);
    qtest_writel(qts, TCTRL(0), TCTRL_TEN | TCTRL_TIE);

    qtest_clock_step(qts, NS_PER_MS * 9 / 10);
    g_assert_cmphex(qtest_readl(qts, TFLG(0)), ==, 0);
    g_assert_false(qtest_get_irq(qts, 0));

    qtest_clock_step(qts, NS_PER_MS * 2 / 10);
    g_assert_cmphex(qtest_readl(qts, TFLG(0)), ==, 1);
    g_assert_true(qtest_get_irq(qts, 0));

    /* Write 1 to clear; writing 0 leaves the flag */
    qtest_writel(qts, TFLG(0), 0);
    g_assert_cmphex(qtest_readl(qts, TFLG(0)), ==, 1);
    qtest_writel(qts, TFLG(0), 1);
    g_assert_cmphex(qtest_readl(qts, TFLG(0)), ==, 0);
    g_assert_false(qtest_get_irq(qts, 0));

    /* 100 more periods, looked at twice per period */
    for (i = 0; i < 200; i++) {
        qtest_clock_step(qts, NS_PER_MS / 2);
        if (qtest_readl(qts, TFLG(0))) {
            hits++;
            qtest_writel(qts, TFLG(0), 1);
        }
    }
    g_assert_cmpint(hits, ==, 100);
    qtest_quit(qts);
}

static void test_cval(void)
{
    QTestState *qts = pit_start();
    uint32_t cval;

    qtest_writel(qts, LDVAL(1), LDVAL_1MS);
    /* Stopped: the load value */
    g_assert_cmphex(qtest_readl(qts, CVAL(1)), ==, LDVAL_1MS);

    qtest_writel(qts, MCR, 0);
    qtest_writel(qts, TCTRL(1), TCTRL_TEN);
    qtest_clock_step(qts, NS_PER_MS / 4);
    cval = qtest_readl(qts, CVAL(1));
    g_assert_cmpuint(cval, >=, LDVAL_1MS * 3 / 4 - 2);
    g_assert_cmpuint(cval, <=, LDVAL_1MS * 3 / 4 + 2);
    qtest_quit(qts);
}

static void test_no_interrupt_without_tie(void)
{
    QTestState *qts = pit_start();

    qtest_writel(qts, MCR, 0);
    qtest_writel(qts, LDVAL(0), LDVAL_1MS);
    qtest_writel(qts, TCTRL(0), TCTRL_TEN);
    qtest_clock_step(qts, NS_PER_MS * 11 / 10);
    g_assert_cmphex(qtest_readl(qts, TFLG(0)), ==, 1);
    g_assert_false(qtest_get_irq(qts, 0));

    /* Enabling the interrupt with the flag set raises it */
    qtest_writel(qts, TCTRL(0), TCTRL_TEN | TCTRL_TIE);
    g_assert_true(qtest_get_irq(qts, 0));
    qtest_quit(qts);
}

static void test_disabled(void)
{
    QTestState *qts = pit_start();

    /* MCR[MDIS] is set out of reset: the channel does not count */
    qtest_writel(qts, LDVAL(0), LDVAL_1MS);
    qtest_writel(qts, TCTRL(0), TCTRL_TEN | TCTRL_TIE);
    qtest_clock_step(qts, 3 * NS_PER_MS);
    g_assert_cmphex(qtest_readl(qts, TFLG(0)), ==, 0);

    /* It starts when the module is enabled */
    qtest_writel(qts, MCR, 0);
    qtest_clock_step(qts, NS_PER_MS * 11 / 10);
    g_assert_cmphex(qtest_readl(qts, TFLG(0)), ==, 1);
    qtest_writel(qts, TFLG(0), 1);

    /* And stops with TEN clear */
    qtest_writel(qts, TCTRL(0), TCTRL_TIE);
    qtest_clock_step(qts, 3 * NS_PER_MS);
    g_assert_cmphex(qtest_readl(qts, TFLG(0)), ==, 0);
    qtest_quit(qts);
}

static void test_channels_independent(void)
{
    QTestState *qts = pit_start();

    qtest_writel(qts, MCR, 0);
    qtest_writel(qts, LDVAL(2), LDVAL_1MS);
    qtest_writel(qts, LDVAL(3), 2 * (LDVAL_1MS + 1) - 1);
    qtest_writel(qts, TCTRL(2), TCTRL_TEN | TCTRL_TIE);
    qtest_writel(qts, TCTRL(3), TCTRL_TEN | TCTRL_TIE);

    qtest_clock_step(qts, NS_PER_MS * 11 / 10);
    g_assert_true(qtest_get_irq(qts, 2));
    g_assert_false(qtest_get_irq(qts, 3));
    qtest_clock_step(qts, NS_PER_MS);
    g_assert_true(qtest_get_irq(qts, 3));
    g_assert_false(qtest_get_irq(qts, 0));
    g_assert_false(qtest_get_irq(qts, 1));
    qtest_quit(qts);
}

/* A new LDVAL is taken at the next reload, not at once (41.4.1.1) */
static void test_ldval_next_reload(void)
{
    QTestState *qts = pit_start();

    qtest_writel(qts, MCR, 0);
    qtest_writel(qts, LDVAL(0), LDVAL_1MS);
    qtest_writel(qts, TCTRL(0), TCTRL_TEN);

    qtest_clock_step(qts, NS_PER_MS / 2);
    qtest_writel(qts, LDVAL(0), 2 * (LDVAL_1MS + 1) - 1);
    /* The period under way still ends at 1 ms */
    qtest_clock_step(qts, NS_PER_MS * 6 / 10);
    g_assert_cmphex(qtest_readl(qts, TFLG(0)), ==, 1);
    qtest_writel(qts, TFLG(0), 1);

    /* The next one is 2 ms long: nothing at 3 - 0.1 ms, a flag at 3.1 ms */
    qtest_clock_step(qts, NS_PER_MS * 18 / 10);
    g_assert_cmphex(qtest_readl(qts, TFLG(0)), ==, 0);
    qtest_clock_step(qts, NS_PER_MS * 2 / 10);
    g_assert_cmphex(qtest_readl(qts, TFLG(0)), ==, 1);
    qtest_quit(qts);
}

/*
 * The RTOS tick as the DEVKIT FreeRTOS port runs it, with the core played
 * by the test: PIT_0 channel 0 at 1 ms through INTC vector 226 in software
 * vector mode, and a lower priority software interrupt 0 (the port's
 * yield) that the tick preempts. Each "handler" reads INTC_IACKR0, clears
 * its source and writes INTC_EOIR0.
 */
static void test_rtos_tick(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");
    int ticks = 0;
    int i;

    mpc5744p_system160mhz(qts);
    qtest_irq_intercept_out_named(qts, "/machine/soc/intc_0", "sysbus-irq");
    qtest_writel(qts, INTC_IACKR, VTBA);
    qtest_writew(qts, INTC_PSR(VEC_PIT0), PSR_CPU0 | 2);
    qtest_writew(qts, INTC_PSR(0), PSR_CPU0 | 1);
    qtest_writel(qts, INTC_CPR, 0);

    qtest_writel(qts, MCR, 0);
    qtest_writel(qts, LDVAL(0), LDVAL_1MS);
    qtest_writel(qts, TCTRL(0), TCTRL_TEN | TCTRL_TIE);
    g_assert_false(qtest_get_irq(qts, 0));

    /* A yield is taken and is still running when the tick comes */
    qtest_writeb(qts, INTC_SSCIR(0), SSCIR_SET);
    g_assert_true(qtest_get_irq(qts, 0));
    g_assert_cmphex(qtest_readl(qts, INTC_IACKR), ==, VTBA | (0 << 2));
    g_assert_cmphex(qtest_readl(qts, INTC_CPR), ==, 1);
    qtest_writeb(qts, INTC_SSCIR(0), SSCIR_CLR);
    g_assert_false(qtest_get_irq(qts, 0));

    qtest_clock_step(qts, NS_PER_MS * 11 / 10);
    g_assert_true(qtest_get_irq(qts, 0));
    g_assert_cmphex(qtest_readl(qts, INTC_IACKR), ==,
                    VTBA | (VEC_PIT0 << 2));
    g_assert_cmphex(qtest_readl(qts, INTC_CPR), ==, 2);
    qtest_writel(qts, TFLG(0), 1);
    qtest_writel(qts, INTC_EOIR, 0);
    g_assert_cmphex(qtest_readl(qts, INTC_CPR), ==, 1);
    ticks++;

    /* While the yield masks priority 1 and below, a pending yield waits */
    qtest_writeb(qts, INTC_SSCIR(0), SSCIR_SET);
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_writeb(qts, INTC_SSCIR(0), SSCIR_CLR);
    qtest_writel(qts, INTC_EOIR, 0);
    g_assert_cmphex(qtest_readl(qts, INTC_CPR), ==, 0);

    /* 1000 more ticks, looked at four times per period: none lost */
    for (i = 0; i < 4000; i++) {
        qtest_clock_step(qts, NS_PER_MS / 4);
        if (qtest_get_irq(qts, 0)) {
            g_assert_cmphex(qtest_readl(qts, INTC_IACKR), ==,
                            VTBA | (VEC_PIT0 << 2));
            qtest_writel(qts, TFLG(0), 1);
            g_assert_false(qtest_get_irq(qts, 0));
            qtest_writel(qts, INTC_EOIR, 0);
            ticks++;
        }
    }
    g_assert_cmpint(ticks, ==, 1001);
    g_assert_cmphex(qtest_readl(qts, INTC_CPR), ==, 0);

    /* A tick taken late (handler busy for 1.5 periods) is one tick */
    qtest_clock_step(qts, NS_PER_MS * 15 / 10);
    g_assert_true(qtest_get_irq(qts, 0));
    qtest_writel(qts, TFLG(0), 1);
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_quit(qts);
}

/* Channel 1 chained to channel 0 counts its expiries (41.4.1.3) */
static void test_chained(void)
{
    QTestState *qts = pit_start();
    int i;

    qtest_writel(qts, MCR, 0);
    qtest_writel(qts, LDVAL(1), 2);         /* every 3 expiries */
    qtest_writel(qts, TCTRL(1), TCTRL_CHN | TCTRL_TIE | TCTRL_TEN);
    qtest_writel(qts, LDVAL(0), LDVAL_1MS);
    qtest_writel(qts, TCTRL(0), TCTRL_TEN);
    g_assert_cmphex(qtest_readl(qts, CVAL(1)), ==, 2);

    for (i = 1; i <= 9; i++) {
        qtest_clock_step(qts, NS_PER_MS);
        if (i % 3) {
            g_assert_cmphex(qtest_readl(qts, TFLG(1)), ==, 0);
            g_assert_cmphex(qtest_readl(qts, CVAL(1)), ==, 2 - i % 3);
        } else {
            g_assert_cmphex(qtest_readl(qts, TFLG(1)), ==, 1);
            g_assert_true(qtest_get_irq(qts, 1));
            g_assert_cmphex(qtest_readl(qts, CVAL(1)), ==, 2);
            qtest_writel(qts, TFLG(1), 1);
        }
    }

    /* Channel 0 stopped: the chained channel stops counting too */
    qtest_writel(qts, TCTRL(0), 0);
    qtest_clock_step(qts, 10 * NS_PER_MS);
    g_assert_cmphex(qtest_readl(qts, TFLG(1)), ==, 0);

    /* CHN on channel 0 has nothing to count: it runs on the clock */
    qtest_writel(qts, TCTRL(0), TCTRL_CHN | TCTRL_TEN);
    qtest_clock_step(qts, NS_PER_MS * 11 / 10);
    g_assert_cmphex(qtest_readl(qts, TFLG(0)), ==, 1);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/mpc5744p-pit/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-pit/period", test_period);
    qtest_add_func("/mpc5744p-pit/cval", test_cval);
    qtest_add_func("/mpc5744p-pit/ldval-next-reload",
                   test_ldval_next_reload);
    qtest_add_func("/mpc5744p-pit/rtos-tick", test_rtos_tick);
    qtest_add_func("/mpc5744p-pit/chained", test_chained);
    qtest_add_func("/mpc5744p-pit/no-interrupt-without-tie",
                   test_no_interrupt_without_tie);
    qtest_add_func("/mpc5744p-pit/disabled", test_disabled);
    qtest_add_func("/mpc5744p-pit/channels-independent",
                   test_channels_independent);
    return g_test_run();
}
