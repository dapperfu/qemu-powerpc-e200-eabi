/*
 * qtest for the MPC5744P self-test control unit (STCU2)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * Expected values come from MPC5744PRM Rev. 6 chapter 70 (keys and
 * shutdown self-test configuration from Table 70-4) and Table 7-33
 * (STCU2 NCF[7..9]). The model's self-tests always pass at once; see
 * hw/misc/mpc5744p_stcu2.c.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"

#define STCU            0xFFF44000
#define RUNSW           (STCU + 0x004)
#define SKC             (STCU + 0x008)
#define CFG             (STCU + 0x00C)
#define WDG             (STCU + 0x014)
#define ERR_STAT        (STCU + 0x024)
#define LBS             (STCU + 0x02C)
#define LBE             (STCU + 0x030)
#define LBSSW           (STCU + 0x034)
#define LBESW           (STCU + 0x038)
#define LBRMSW          (STCU + 0x03C)
#define MBSL            (STCU + 0x044)
#define MBEL            (STCU + 0x050)
#define MBSLSW          (STCU + 0x05C)
#define MBELSW          (STCU + 0x068)
#define LB_CTRL(n)      (STCU + 0x100 + 0x40 * (n))
#define LB_PCS(n)       (STCU + 0x104 + 0x40 * (n))
#define LB_MISRELSW(n)  (STCU + 0x120 + 0x40 * (n))
#define LB_MISREHSW(n)  (STCU + 0x124 + 0x40 * (n))
#define MB_CTRL(n)      (STCU + 0x600 + 4 * (n))

#define KEY1            0x753F924E
#define KEY2            0x8AC06DB1

#define ALL_LBIST       0x0000000F
#define ALL_MBIST       0x07FFFFFF

#define ERR_NCFSF       0x00000100
#define ERR_CFSF        0x00000200

/* Intercepted "ncf" lines: NCF[7 + n] */
#define NCF_CF          1
#define NCF_NCF         2

static QTestState *stcu_start(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_irq_intercept_out_named(qts, "/machine/soc/stcu2", "ncf");
    return qts;
}

static void unlock(QTestState *qts)
{
    qtest_writel(qts, SKC, KEY1);
    qtest_writel(qts, SKC, KEY2);
}

/* The startup self-test has run and passed on a good chip */
static void test_reset_values(void)
{
    QTestState *qts = stcu_start();

    g_assert_cmphex(qtest_readl(qts, ERR_STAT), ==, 0);
    g_assert_cmphex(qtest_readl(qts, LBS), ==, ALL_LBIST);
    g_assert_cmphex(qtest_readl(qts, LBE), ==, ALL_LBIST);
    g_assert_cmphex(qtest_readl(qts, MBSL), ==, ALL_MBIST);
    g_assert_cmphex(qtest_readl(qts, MBEL), ==, ALL_MBIST);
    g_assert_cmphex(qtest_readl(qts, LBSSW), ==, 0);
    g_assert_cmphex(qtest_readl(qts, LBESW), ==, 0);
    g_assert_cmphex(qtest_readl(qts, MBSLSW), ==, 0);
    g_assert_cmphex(qtest_readl(qts, MBELSW), ==, 0);
    g_assert_cmphex(qtest_readl(qts, RUNSW), ==, 0);
    g_assert_false(qtest_get_irq(qts, NCF_CF));
    g_assert_false(qtest_get_irq(qts, NCF_NCF));
    qtest_quit(qts);
}

static void test_keys(void)
{
    QTestState *qts = stcu_start();

    /* Locked: the write has no effect */
    qtest_writel(qts, CFG, 0x12000008);
    g_assert_cmphex(qtest_readl(qts, CFG), ==, 0);

    unlock(qts);
    qtest_writel(qts, CFG, 0x12000008);
    g_assert_cmphex(qtest_readl(qts, CFG), ==, 0x12000008);
    g_assert_cmphex(qtest_readl(qts, SKC), ==, 0);

    /* A wrong key locks again */
    qtest_writel(qts, SKC, 0x12345678);
    qtest_writel(qts, WDG, 0x00060000);
    g_assert_cmphex(qtest_readl(qts, WDG), ==, 0);

    /* key2 alone does not unlock */
    qtest_writel(qts, SKC, KEY2);
    qtest_writel(qts, WDG, 0x00060000);
    g_assert_cmphex(qtest_readl(qts, WDG), ==, 0);

    /* The keys must be consecutive */
    qtest_writel(qts, SKC, KEY1);
    qtest_writel(qts, WDG, 0x00060000);
    qtest_writel(qts, SKC, KEY2);
    qtest_writel(qts, WDG, 0x00060000);
    g_assert_cmphex(qtest_readl(qts, WDG), ==, 0);

    /* Status registers are read-only */
    unlock(qts);
    qtest_writel(qts, LBS, 0);
    g_assert_cmphex(qtest_readl(qts, LBS), ==, ALL_LBIST);
    qtest_quit(qts);
}

/* Normal shutdown self-test with the values of Table 70-4 */
static void test_shutdown_self_test(void)
{
    static const uint32_t lb_ctrl[4] = {
        0x83031107, 0x82031107, 0x7F031107, 0x01031107
    };
    QTestState *qts = stcu_start();
    int i;

    unlock(qts);
    for (i = 0; i < 27; i++) {
        qtest_writel(qts, MB_CTRL(i), 0x91000000 + (i << 24));
    }
    qtest_writel(qts, CFG, 0x12000008);
    for (i = 0; i < 4; i++) {
        qtest_writel(qts, LB_CTRL(i), lb_ctrl[i]);
        qtest_writel(qts, LB_PCS(i), 0x00000708);
        qtest_writel(qts, LB_MISRELSW(i), 0x6D73AE0D);
        qtest_writel(qts, LB_MISREHSW(i), 0xBD380512);
    }
    qtest_writel(qts, WDG, 0x00060000);
    qtest_writel(qts, LBRMSW, 0x0000000F);
    g_assert_cmphex(qtest_readl(qts, LB_CTRL(2)), ==, 0x7F031107);
    g_assert_cmphex(qtest_readl(qts, MB_CTRL(26)), ==, 0xAB000000);

    qtest_writel(qts, RUNSW, 0x00000301);

    g_assert_cmphex(qtest_readl(qts, LBSSW), ==, ALL_LBIST);
    g_assert_cmphex(qtest_readl(qts, LBESW), ==, ALL_LBIST);
    g_assert_cmphex(qtest_readl(qts, MBSLSW), ==, ALL_MBIST);
    g_assert_cmphex(qtest_readl(qts, MBELSW), ==, ALL_MBIST);
    g_assert_cmphex(qtest_readl(qts, ERR_STAT), ==, 0);
    g_assert_false(qtest_get_irq(qts, NCF_CF));
    g_assert_false(qtest_get_irq(qts, NCF_NCF));

    /* The run locks the registers again */
    qtest_writel(qts, CFG, 0);
    g_assert_cmphex(qtest_readl(qts, CFG), ==, 0x12000008);

    /* The shutdown results survive the functional reset */
    qtest_system_reset(qts);
    g_assert_cmphex(qtest_readl(qts, LBESW), ==, ALL_LBIST);
    g_assert_cmphex(qtest_readl(qts, MBELSW), ==, ALL_MBIST);
    g_assert_cmphex(qtest_readl(qts, LBE), ==, ALL_LBIST);
    qtest_quit(qts);
}

/* CFSF and NCFSF set and clear the FCCU lines (70.5.1) */
static void test_fault_flags(void)
{
    QTestState *qts = stcu_start();

    qtest_writeb(qts, ERR_STAT + 2, ERR_CFSF >> 8);
    g_assert_cmphex(qtest_readl(qts, ERR_STAT), ==, ERR_CFSF);
    g_assert_true(qtest_get_irq(qts, NCF_CF));
    g_assert_false(qtest_get_irq(qts, NCF_NCF));

    qtest_writel(qts, ERR_STAT, ERR_NCFSF);
    g_assert_cmphex(qtest_readl(qts, ERR_STAT), ==, ERR_NCFSF);
    g_assert_false(qtest_get_irq(qts, NCF_CF));
    g_assert_true(qtest_get_irq(qts, NCF_NCF));

    /* Other bits cannot be changed */
    qtest_writel(qts, ERR_STAT, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, ERR_STAT), ==, ERR_CFSF | ERR_NCFSF);

    qtest_writel(qts, ERR_STAT, 0);
    g_assert_false(qtest_get_irq(qts, NCF_CF));
    g_assert_false(qtest_get_irq(qts, NCF_NCF));
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/mpc5744p-stcu2/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-stcu2/keys", test_keys);
    qtest_add_func("/mpc5744p-stcu2/shutdown-self-test",
                   test_shutdown_self_test);
    qtest_add_func("/mpc5744p-stcu2/fault-flags", test_fault_flags);

    return g_test_run();
}
