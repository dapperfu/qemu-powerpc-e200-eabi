/*
 * qtest for the MPC5744P system timer module (STM_0)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU. Plan: plans/qemu-mpc5744p.md, T4.
 *
 * Expected values come from MPC5744PRM Rev. 6 chapter 42. The module
 * clock is PBRIDGEx_CLK, 40 MHz (25 ns a tick) once
 * mpc5744p_system160mhz() has brought the clocks up as the NXP examples
 * do.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"
#include "mpc5744p-clocks.h"

#define STM         0xFC068000
#define CR          (STM + 0x00)
#define CNT         (STM + 0x04)
#define CCR(n)      (STM + 0x10 + 0x10 * (n))
#define CIR(n)      (STM + 0x14 + 0x10 * (n))
#define CMP(n)      (STM + 0x18 + 0x10 * (n))

#define CR_TEN      1
#define CR_CPS(d)   (((d) - 1) << 8)

#define INTC        0xFC040000
#define INTC_CPR    (INTC + 0x10)
#define INTC_IACKR  (INTC + 0x20)
#define INTC_PSR(n) (INTC + 0x60 + 2 * (n))
#define VEC_STM0    36

static QTestState *stm_start(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    mpc5744p_system160mhz(qts);

    qtest_irq_intercept_out_named(qts, "/machine/soc/stm_0", "sysbus-irq");
    return qts;
}

static void test_reset_values(void)
{
    QTestState *qts = stm_start();
    int i;

    g_assert_cmphex(qtest_readl(qts, CR), ==, 0);
    g_assert_cmphex(qtest_readl(qts, CNT), ==, 0);
    for (i = 0; i < 4; i++) {
        g_assert_cmphex(qtest_readl(qts, CCR(i)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, CIR(i)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, CMP(i)), ==, 0);
    }
    qtest_quit(qts);
}

static void test_count_and_prescaler(void)
{
    QTestState *qts = stm_start();

    /* Stopped: CNT holds and can be written */
    qtest_writel(qts, CNT, 100);
    qtest_clock_step(qts, 1000);
    g_assert_cmphex(qtest_readl(qts, CNT), ==, 100);

    qtest_writel(qts, CR, CR_TEN);
    qtest_clock_step(qts, 1000);                /* 40 ticks */
    g_assert_cmphex(qtest_readl(qts, CNT), ==, 140);

    qtest_writel(qts, CR, CR_CPS(4) | CR_TEN);  /* 100 ns a tick */
    qtest_clock_step(qts, 1000);
    g_assert_cmphex(qtest_readl(qts, CNT), ==, 150);

    qtest_writel(qts, CR, CR_CPS(4));
    qtest_clock_step(qts, 1000);
    g_assert_cmphex(qtest_readl(qts, CNT), ==, 150);

    /* The largest divider, 6.4 us a tick, for the count and the match */
    qtest_writel(qts, CNT, 0);
    qtest_writel(qts, CMP(1), 20);
    qtest_writel(qts, CCR(1), 1);
    qtest_writel(qts, CR, CR_CPS(256) | CR_TEN);
    qtest_clock_step(qts, 19 * 6400);
    g_assert_cmphex(qtest_readl(qts, CNT), ==, 19);
    g_assert_false(qtest_get_irq(qts, 1));
    qtest_clock_step(qts, 6400);
    g_assert_cmphex(qtest_readl(qts, CNT), ==, 20);
    g_assert_true(qtest_get_irq(qts, 1));
    qtest_quit(qts);
}

/* The RTOS tick idiom: on each match, CMP += period */
static void test_compare(void)
{
    QTestState *qts = stm_start();
    uint32_t period = 40000;                    /* 1 ms */
    int i;

    qtest_writel(qts, CMP(2), period);
    qtest_writel(qts, CCR(2), 1);
    qtest_writel(qts, CR, CR_TEN);

    for (i = 1; i <= 50; i++) {
        qtest_clock_step(qts, 999000);
        g_assert_false(qtest_get_irq(qts, 2));
        qtest_clock_step(qts, 1000);
        g_assert_true(qtest_get_irq(qts, 2));
        g_assert_cmphex(qtest_readl(qts, CIR(2)), ==, 1);
        qtest_writel(qts, CIR(2), 1);
        g_assert_false(qtest_get_irq(qts, 2));
        qtest_writel(qts, CMP(2), period * (i + 1));
    }
    g_assert_false(qtest_get_irq(qts, 0));

    /* A disabled channel does not match */
    qtest_writel(qts, CCR(2), 0);
    qtest_clock_step(qts, 2000000);
    g_assert_cmphex(qtest_readl(qts, CIR(2)), ==, 0);
    qtest_quit(qts);
}

/*
 * The virtual clock follows the host's here, as when a user runs firmware
 * (the machine has no boot image, so the core stays halted). The timer
 * then always fires after CNT has passed CMP, and the match must not be
 * lost. With @busy, writes to another channel come between the two.
 */
static void run_late_match(bool busy)
{
    QTestState *qts = qtest_init("-accel tcg -M devkit-mpc5744p");
    int i;

    /* The clock of reset, 16 MHz: the set-up steps the virtual clock */
    qtest_irq_intercept_out_named(qts, "/machine/soc/stm_0", "sysbus-irq");
    qtest_writel(qts, CR, CR_TEN);
    for (i = 0; i < 20; i++) {
        int64_t end = g_get_monotonic_time() + 5 * G_TIME_SPAN_SECOND;

        qtest_writel(qts, CMP(0), qtest_readl(qts, CNT) + 32000);  /* 2 ms */
        qtest_writel(qts, CCR(0), 1);
        while (!qtest_get_irq(qts, 0) && g_get_monotonic_time() < end) {
            if (busy) {
                qtest_writel(qts, CMP(3), i);
            } else {
                g_usleep(1000);
            }
            qtest_readl(qts, CR);
        }
        g_assert_true(qtest_get_irq(qts, 0));
        g_assert_cmphex(qtest_readl(qts, CIR(0)), ==, 1);
        qtest_writel(qts, CCR(0), 0);
        qtest_writel(qts, CIR(0), 1);
        g_assert_false(qtest_get_irq(qts, 0));
    }
    qtest_quit(qts);
}

static void test_late_match(void)
{
    run_late_match(false);
}

static void test_late_match_busy(void)
{
    run_late_match(true);
}

/* CNT wraps at 2^32: a compare below the count matches after the wrap */
static void test_wrap(void)
{
    QTestState *qts = stm_start();

    qtest_writel(qts, CNT, 0xFFFFFF00);
    qtest_writel(qts, CMP(0), 0x10);
    qtest_writel(qts, CCR(0), 1);
    qtest_writel(qts, CR, CR_TEN);
    qtest_clock_step(qts, 0x10f * 25);
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_clock_step(qts, 25);
    g_assert_true(qtest_get_irq(qts, 0));
    qtest_quit(qts);
}

/* Channel 0 reaches INTC vector 36 */
static void test_intc_vector(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    mpc5744p_system160mhz(qts);

    qtest_irq_intercept_out_named(qts, "/machine/soc/intc_0", "sysbus-irq");
    qtest_writew(qts, INTC_PSR(VEC_STM0), 0x8000 | 3);
    qtest_writel(qts, INTC_CPR, 0);
    qtest_writel(qts, CMP(0), 400);
    qtest_writel(qts, CCR(0), 1);
    qtest_writel(qts, CR, CR_TEN);
    qtest_clock_step(qts, 10000);
    g_assert_true(qtest_get_irq(qts, 0));
    g_assert_cmphex(qtest_readl(qts, INTC_IACKR), ==, VEC_STM0 << 2);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/mpc5744p-stm/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-stm/count-and-prescaler",
                   test_count_and_prescaler);
    qtest_add_func("/mpc5744p-stm/compare", test_compare);
    qtest_add_func("/mpc5744p-stm/late-match", test_late_match);
    qtest_add_func("/mpc5744p-stm/late-match-busy", test_late_match_busy);
    qtest_add_func("/mpc5744p-stm/wrap", test_wrap);
    qtest_add_func("/mpc5744p-stm/intc-vector", test_intc_vector);
    return g_test_run();
}
