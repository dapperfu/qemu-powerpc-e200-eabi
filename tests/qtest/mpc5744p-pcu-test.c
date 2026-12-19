/*
 * qtest for the MPC5744P MC_PCU and PMC registers
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * Q6.
 *
 * Expected values come from MPC5744PRM Rev. 6: the MC_PCU memory map
 * (58.3) and the PMC memory map and field descriptions (57.2).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"

#define PCU         0xFFFA0000
#define PMC         (PCU + 0x400)

static void test_reset_values(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    g_assert_cmphex(qtest_readl(qts, PCU + 0x00), ==, 0x000005FF);
    g_assert_cmphex(qtest_readl(qts, PCU + 0x40), ==, 0x00000001);
    g_assert_cmphex(qtest_readl(qts, PMC + 0x000), ==, 0x00000002);
    g_assert_cmphex(qtest_readl(qts, PMC + 0x004), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PMC + 0x008), ==, 0x00000002);
    g_assert_cmphex(qtest_readl(qts, PMC + 0x030), ==, 0x00007C98);
    g_assert_cmphex(qtest_readl(qts, PMC + 0x10C), ==, 0x00000303);
    g_assert_cmphex(qtest_readl(qts, PMC + 0x13C), ==, 0x0000007F);
    qtest_quit(qts);
}

static void test_fields(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* Read-only registers keep their values */
    qtest_writel(qts, PCU + 0x00, 0);
    g_assert_cmphex(qtest_readl(qts, PCU + 0x00), ==, 0x000005FF);
    qtest_writel(qts, PMC + 0x000, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PMC + 0x000), ==, 0x00000002);
    /* Only the fields of 57.2.4, 57.2.7 and 57.2.12 hold a value */
    qtest_writel(qts, PMC + 0x010, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PMC + 0x010), ==, 0xBF007C98);
    qtest_writel(qts, PMC + 0x040, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PMC + 0x040), ==, 0x00007C98);
    qtest_writel(qts, PMC + 0x10C, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PMC + 0x10C), ==, 0x00007F7F);
    /* No supply or temperature event: the status flags stay clear */
    qtest_writel(qts, PMC + 0x020, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PMC + 0x020), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PMC + 0x100), ==, 0);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    qtest_add_func("/mpc5744p-pcu/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-pcu/fields", test_fields);
    return g_test_run();
}
