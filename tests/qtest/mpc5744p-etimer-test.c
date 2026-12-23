/*
 * qtest for the MPC5744P eTimer
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU.
 *
 * Expected values come from MPC5744PRM Rev. 6 chapter 39: the variable
 * frequency PWM of 39.4.2.12 (one leg is COMPx + 1 counts from LOAD 0),
 * compare flags 39.4.2.16, capture 39.4.3.3, cascade 39.4.2.9, ONCE
 * clearing CNTMODE (39.4.2), and Table 4-7 (eTimer_0 ETC0 on PA0, SSS 1).
 * The PWM is measured at the pad in virtual time.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"

#define SIUL2_PATH  "/machine/soc/siul2"
#define SIUL2       0xFFFC0000
#define MSCR(n)     (SIUL2 + 0x240 + 4 * (n))
#define MSCR_OBE    0x02000000
#define PAD_ETC0    0               /* PA0 */

#define CGM_AC0_SC  0xFFFB0800
#define CGM_AC0_DC0 0xFFFB0808
#define DC_DE       0x80000000
#define MOTC_NS     62.5            /* 16 MHz IRCOSC */

#define ET          0xFBC20000      /* eTimer_0 */
#define CH(n)       (ET + 0x20 * (n))
#define COMP1       0x00
#define COMP2       0x02
#define CAPT1       0x04
#define LOAD        0x08
#define HOLD        0x0A
#define CNTR        0x0C
#define CTRL1       0x0E
#define CTRL2       0x10
#define CTRL3       0x12
#define STS         0x14
#define INTDMA      0x16
#define CMPLD1      0x18
#define CMPLD2      0x1A
#define CCCTRL      0x1C
#define ENBL        (ET + 0x10C)

/* CTRL1: CNTMODE 001, PRISRC MOTC_CLK / 1 */
#define CTRL1_COUNT_CLK 0x3800
#define CTRL1_ONCE      0x0080
#define CTRL1_LENGTH    0x0040
#define CTRL1_CASCADE   0xE000
#define CTRL2_OEN       0x8000
#define CTRL2_INPUT     0x2000
#define CTRL2_VAL       0x1000
#define CTRL2_FORCE     0x0800
#define STS_TCF2        0x0004
#define STS_TCF1        0x0002
#define STS_TCF         0x0001

static void wr(QTestState *qts, int ch, uint32_t reg, uint16_t val)
{
    qtest_writew(qts, CH(ch) + reg, val);
}

static uint16_t rd(QTestState *qts, int ch, uint32_t reg)
{
    return qtest_readw(qts, CH(ch) + reg);
}

/* The machine with MOTC_CLK at 16 MHz, watching the pads or the IRQs */
static QTestState *start_irqs(bool pads)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    if (pads) {
        qtest_irq_intercept_out_named(qts, SIUL2_PATH, "pad-out");
    } else {
        qtest_irq_intercept_out_named(qts, "/machine/soc/etimer_0",
                                      "sysbus-irq");
    }
    qtest_writel(qts, CGM_AC0_SC, 0);
    qtest_writel(qts, CGM_AC0_DC0, DC_DE);
    return qts;
}

static QTestState *start(void)
{
    return start_irqs(true);
}

static void test_reset(void)
{
    QTestState *qts = start();

    g_assert_cmphex(rd(qts, 0, CTRL3), ==, 0x0F00);
    g_assert_cmphex(qtest_readw(qts, ENBL), ==, 0x003F);
    g_assert_cmphex(rd(qts, 5, CTRL1), ==, 0);
    qtest_quit(qts);
}

/* Variable frequency PWM on ETC0 (PA0): 100 counts low, 50 high */
static void test_pwm_pad(void)
{
    QTestState *qts = start();
    int64_t rise[3], fall[2];
    bool level;
    int r = 0, f = 0;

    qtest_writel(qts, MSCR(PAD_ETC0), MSCR_OBE | 1);
    wr(qts, 0, COMP1, 99);
    wr(qts, 0, COMP2, 49);
    wr(qts, 0, LOAD, 0);
    wr(qts, 0, CTRL2, CTRL2_OEN | 4);
    g_assert_false(qtest_get_irq(qts, PAD_ETC0));
    wr(qts, 0, CTRL1, CTRL1_COUNT_CLK | CTRL1_LENGTH);

    level = false;
    while (r < 3) {
        int64_t now = qtest_clock_step_next(qts);
        bool l = qtest_get_irq(qts, PAD_ETC0);

        g_assert_cmpint(now, <, 1000000);
        if (l && !level) {
            rise[r++] = now;
        } else if (!l && level && f < 2) {
            fall[f++] = now;
        }
        level = l;
    }
    g_assert_cmpint(fall[0] - rise[0], ==, (int64_t)(50 * MOTC_NS));
    g_assert_cmpint(rise[1] - fall[0], ==, (int64_t)(100 * MOTC_NS));
    g_assert_cmpint(rise[2] - rise[1], ==, (int64_t)(150 * MOTC_NS));
    g_assert_true(rd(qts, 0, STS) & STS_TCF1);
    qtest_quit(qts);
}

/* TCF with TCFIE raises TC0IR; writing 1 clears it */
static void test_compare_irq(void)
{
    QTestState *qts = start_irqs(false);

    wr(qts, 1, COMP1, 9);
    wr(qts, 1, COMP2, 9);   /* CMPMODE 00: both up */
    wr(qts, 1, INTDMA, STS_TCF);
    wr(qts, 1, CTRL1, CTRL1_COUNT_CLK | CTRL1_LENGTH);
    qtest_clock_step(qts, 9 * MOTC_NS);
    g_assert_false(qtest_get_irq(qts, 1));
    qtest_clock_step(qts, 2 * MOTC_NS);
    g_assert_true(qtest_get_irq(qts, 1));
    wr(qts, 1, STS, STS_TCF | STS_TCF1);
    g_assert_false(qtest_get_irq(qts, 1));
    qtest_quit(qts);
}

/*
 * Channel 1 captures its count on the rising edges of channel 0's
 * output, a 1000-count square wave: the two captures are 1000 apart
 */
static void test_capture(void)
{
    QTestState *qts = start();
    uint16_t a, b;

    wr(qts, 0, COMP1, 499);
    wr(qts, 0, COMP2, 499);
    wr(qts, 0, CTRL2, 4);
    wr(qts, 1, CCCTRL, 0x0021);         /* CPT1MODE rising, ARM */
    /* SECSRC counter #0 output, primary MOTC_CLK */
    wr(qts, 1, CTRL1, CTRL1_COUNT_CLK | 0x10);
    wr(qts, 0, CTRL1, CTRL1_COUNT_CLK | CTRL1_LENGTH);
    qtest_clock_step(qts, 2500 * MOTC_NS);
    g_assert_cmphex(rd(qts, 1, CTRL3) & 0x1C, ==, 2 << 2);   /* C1FCNT */
    a = rd(qts, 1, CAPT1);
    b = rd(qts, 1, CAPT1);
    g_assert_cmpint((uint16_t)(b - a), ==, 1000);
    g_assert_cmphex(rd(qts, 1, CTRL3) & 0x1C, ==, 0);
    qtest_quit(qts);
}

/* Channel 3 counts the compares of channel 2 (10 counts each) */
static void test_cascade(void)
{
    QTestState *qts = start();

    wr(qts, 2, COMP1, 9);
    wr(qts, 2, COMP2, 9);   /* CMPMODE 00: both up */
    wr(qts, 3, CTRL1, CTRL1_CASCADE | 0x1200);
    wr(qts, 2, CTRL1, CTRL1_COUNT_CLK | CTRL1_LENGTH);
    qtest_clock_step(qts, 1000 * MOTC_NS + 1);
    g_assert_cmpint(rd(qts, 3, CNTR), ==, 100);
    /* The read of CNTR latched every counter */
    g_assert_cmpint(qtest_readw(qts, CH(2) + HOLD), ==, 0);
    qtest_quit(qts);
}

/* ONCE: the count stops at the compare and CNTMODE reads 000 */
static void test_once(void)
{
    QTestState *qts = start();

    wr(qts, 4, COMP1, 20);
    wr(qts, 4, COMP2, 20);   /* CMPMODE 00: both up */
    wr(qts, 4, CTRL1, CTRL1_COUNT_CLK | CTRL1_ONCE);
    qtest_clock_step(qts, 100 * MOTC_NS);
    g_assert_cmphex(rd(qts, 4, CTRL1), ==, 0x1800 | CTRL1_ONCE);
    g_assert_cmpint(rd(qts, 4, CNTR), ==, 21);
    qtest_quit(qts);
}

/* FORCE drives VAL on a pin; with OEN clear the pin is not driven */
static void test_force(void)
{
    QTestState *qts = start();

    qtest_writel(qts, MSCR(PAD_ETC0), MSCR_OBE | 1);
    wr(qts, 0, CTRL2, CTRL2_OEN | CTRL2_VAL | CTRL2_FORCE);
    g_assert_true(qtest_get_irq(qts, PAD_ETC0));
    /* SECSRC 0 is the channel's own pin: INPUT shows what it drives */
    g_assert_cmphex(rd(qts, 0, CTRL2), ==,
                    CTRL2_OEN | CTRL2_INPUT | CTRL2_VAL);
    wr(qts, 0, CTRL2, CTRL2_FORCE);
    g_assert_false(qtest_get_irq(qts, PAD_ETC0));
    qtest_quit(qts);
}

/*
 * LENGTH with COMP2 equal to LOAD (0): every count matches COMP2 and
 * reloads 0, so the counter stays at 0 (39.3.8, "upon matching either
 * COMP register"). After the first of those compares nothing changes,
 * and the model must not make an event of every count. This is the green
 * LED PWM of the HeartBeatCAN example at duty 0.
 */
static void test_length_idle(void)
{
    QTestState *qts = start();
    int64_t first, next;

    wr(qts, 5, LOAD, 0);
    wr(qts, 5, COMP1, 8000);
    wr(qts, 5, CMPLD1, 8000);
    wr(qts, 5, COMP2, 0);
    wr(qts, 5, CMPLD2, 0);
    wr(qts, 5, CCCTRL, 0x8000);         /* CLC2 100 */
    wr(qts, 5, CTRL2, CTRL2_OEN | 0x0028);  /* OPS, OUTMODE 1000 */
    wr(qts, 5, CTRL1, CTRL1_COUNT_CLK | CTRL1_LENGTH);

    first = qtest_clock_step_next(qts);
    g_assert_cmphex(rd(qts, 5, STS) & STS_TCF2, ==, STS_TCF2);
    next = qtest_clock_step_next(qts);
    g_assert_cmpint(next - first, >, (int64_t)(8000 * MOTC_NS));
    qtest_clock_step(qts, 1000000);
    g_assert_cmpint(rd(qts, 5, CNTR), ==, 0);
    g_assert_cmphex(rd(qts, 5, STS) & STS_TCF1, ==, 0);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    qtest_add_func("/mpc5744p-etimer/reset", test_reset);
    qtest_add_func("/mpc5744p-etimer/pwm-pad", test_pwm_pad);
    qtest_add_func("/mpc5744p-etimer/compare-irq", test_compare_irq);
    qtest_add_func("/mpc5744p-etimer/capture", test_capture);
    qtest_add_func("/mpc5744p-etimer/cascade", test_cascade);
    qtest_add_func("/mpc5744p-etimer/once", test_once);
    qtest_add_func("/mpc5744p-etimer/force", test_force);
    qtest_add_func("/mpc5744p-etimer/length-idle", test_length_idle);
    return g_test_run();
}
