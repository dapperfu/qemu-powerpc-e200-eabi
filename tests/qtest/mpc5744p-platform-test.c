/*
 * qtest for the MPC5744P platform configuration registers: PFLASH,
 * PRAMC, PCM, PBRIDGE_0/1 and XBAR
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * Q6.
 *
 * Expected values come from MPC5744PRM Rev. 6: 31.4 (PFLASH), 30.2.1
 * (PRAMC), 7.3 (PCM), 19.2 and Table 7-15 (PBRIDGE), 17.2 and 7.4.3
 * (XBAR).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"

#define PBRIDGE_1   0xF8000000
#define PBRIDGE_0   0xFC000000
#define XBAR        0xFC004000
#define PRAMC       0xFC020000
#define PCM         0xFC028000
#define PFLASH      0xFC030000

#define PFCR1       (PFLASH + 0x000)
#define PFCR3       (PFLASH + 0x008)
#define PFAPR       (PFLASH + 0x00C)
#define PFCRDE      (PFLASH + 0x014)
#define PFCRD(n, w) (PFLASH + 0x100 + 0x10 * (n) + 4 * (w))

#define PRS(n)      (XBAR + 0x100 * (n))
#define CRS(n)      (XBAR + 0x100 * (n) + 0x10)

static void test_reset_values(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    g_assert_cmphex(qtest_readl(qts, PFCR1), ==, 0x00000601);
    g_assert_cmphex(qtest_readl(qts, PFAPR), ==, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PRAMC), ==, 0x00000200);
    g_assert_cmphex(qtest_readl(qts, PCM + 0x4), ==, 0x00070707);
    g_assert_cmphex(qtest_readl(qts, PCM + 0x8), ==, 0x00070707);
    g_assert_cmphex(qtest_readl(qts, PCM + 0xC), ==, 0x00000707);
    /* Table 7-15: PBRIDGE A is PBRIDGE_0, B is PBRIDGE_1 */
    g_assert_cmphex(qtest_readl(qts, PBRIDGE_0), ==, 0x70000000);
    g_assert_cmphex(qtest_readl(qts, PBRIDGE_0 + 0x100), ==, 0x54004040);
    g_assert_cmphex(qtest_readl(qts, PBRIDGE_0 + 0x10C), ==, 0x00400004);
    g_assert_cmphex(qtest_readl(qts, PBRIDGE_1 + 0x100), ==, 0x50000000);
    g_assert_cmphex(qtest_readl(qts, PBRIDGE_1 + 0x1BC), ==, 0x44444444);
    g_assert_cmphex(qtest_readl(qts, PRS(0)), ==, 0x03200010);
    g_assert_cmphex(qtest_readl(qts, PRS(7)), ==, 0x03200010);
    g_assert_cmphex(qtest_readl(qts, CRS(4)), ==, 0);
    qtest_quit(qts);
}

static void test_writable_fields(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_writel(qts, PRAMC, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PRAMC), ==, 0x000003C1);
    qtest_writel(qts, PCM + 0x4, 0);
    g_assert_cmphex(qtest_readl(qts, PCM + 0x4), ==, 0x00040707);
    qtest_writel(qts, PCM + 0xC, 0);
    g_assert_cmphex(qtest_readl(qts, PCM + 0xC), ==, 0);
    qtest_writel(qts, PBRIDGE_0, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PBRIDGE_0), ==, 0x70777700);
    qtest_writeb(qts, PBRIDGE_1 + 0x140, 0x00);
    g_assert_cmphex(qtest_readl(qts, PBRIDGE_1 + 0x140), ==, 0x00444444);
    /* No PACRE */
    qtest_writel(qts, PBRIDGE_0 + 0x110, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PBRIDGE_0 + 0x110), ==, 0);
    qtest_quit(qts);
}

static void test_pflash(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_writel(qts, PFCR1, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PFCR1), ==, 0xFFFFEF57);
    /* BFEN_LOCK makes P0_BFEN read-only */
    qtest_writel(qts, PFCR3, 0x00010000);
    qtest_writel(qts, PFCR1, 0x00000600);
    g_assert_cmphex(qtest_readl(qts, PFCR1), ==, 0x00000601);
    qtest_writel(qts, PFCR3, 0);
    qtest_writel(qts, PFCR1, 0x00000600);
    g_assert_cmphex(qtest_readl(qts, PFCR1), ==, 0x00000600);

    /* A write to any word of descriptor n clears CRDnEN */
    qtest_writel(qts, PFCRDE, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PFCRDE), ==, 0xFF000000);
    qtest_writel(qts, PFCRD(0, 0), 0x0100000F);
    g_assert_cmphex(qtest_readl(qts, PFCRD(0, 0)), ==, 0x01000000);
    qtest_writel(qts, PFCRD(7, 2), 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PFCRD(7, 2)), ==, 0xFFFF001F);
    g_assert_cmphex(qtest_readl(qts, PFCRDE), ==, 0x7E000000);
    qtest_quit(qts);
}

static void test_xbar(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* M0 3, M1 2, M5 1, M6 0 */
    qtest_writel(qts, PRS(0), 0x00100023);
    g_assert_cmphex(qtest_readl(qts, PRS(0)), ==, 0x00100023);
    /* Two masters at priority 1: refused */
    qtest_writel(qts, PRS(0), 0x00100021);
    g_assert_cmphex(qtest_readl(qts, PRS(0)), ==, 0x00100023);
    /* Priority 4 with four masters: refused */
    qtest_writel(qts, PRS(2), 0x03200014);
    g_assert_cmphex(qtest_readl(qts, PRS(2)), ==, 0x03200010);
    /* Not 32 bits: refused */
    qtest_writeb(qts, CRS(2) + 3, 0x01);
    g_assert_cmphex(qtest_readl(qts, CRS(2)), ==, 0);

    qtest_writel(qts, CRS(5), 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, CRS(5)), ==, 0xC0630337);
    /* RO: PRS5 and CRS5 can no longer be written */
    qtest_writel(qts, PRS(5), 0x00100023);
    g_assert_cmphex(qtest_readl(qts, PRS(5)), ==, 0x03200010);
    qtest_writel(qts, CRS(5), 0);
    g_assert_cmphex(qtest_readl(qts, CRS(5)), ==, 0xC0630337);
    /* Other slave ports are not affected */
    qtest_writel(qts, CRS(7), 0x00000001);
    g_assert_cmphex(qtest_readl(qts, CRS(7)), ==, 0x00000001);

    /* No PRS1: unconnected slave port */
    qtest_writel(qts, PRS(1), 0x00100023);
    g_assert_cmphex(qtest_readl(qts, PRS(1)), ==, 0);

    /* Only a reset clears RO */
    qtest_system_reset(qts);
    g_assert_cmphex(qtest_readl(qts, CRS(5)), ==, 0);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    qtest_add_func("/mpc5744p-platform/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-platform/writable-fields",
                   test_writable_fields);
    qtest_add_func("/mpc5744p-platform/pflash", test_pflash);
    qtest_add_func("/mpc5744p-platform/xbar", test_xbar);
    return g_test_run();
}
