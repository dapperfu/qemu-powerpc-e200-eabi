/*
 * qtest for the MPC5744P system memory protection unit (SMPU_0)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * this is not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * Expected values come from MPC5744PRM Rev. 6 chapter 20.
 * qtest accesses go through the core's address space, which the SoC
 * routes through the SMPU, so they are checked as master 0 (the core)
 * once CESR0[GVLD] is set; the SMPU does not exempt its own registers.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"

#define SMPU        0xFC010000
#define CESR0       (SMPU + 0x000)
#define CESR1       (SMPU + 0x004)
#define EAR(n)      (SMPU + 0x100 + 8 * (n))
#define EDR(n)      (SMPU + 0x104 + 8 * (n))
#define RGD(n, w)   (SMPU + 0x400 + 16 * (n) + 4 * (w))

#define CESR0_GVLD  1
#define W3_RO       8
#define W3_CI       2
#define W3_VLD      1

static void test_reset_values(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");
    int n;

    g_assert_cmphex(qtest_readl(qts, CESR0), ==, 0x00008002);
    g_assert_cmphex(qtest_readl(qts, CESR1), ==, 0x00008004);
    for (n = 0; n < 16; n++) {
        g_assert_cmphex(qtest_readl(qts, EAR(n)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, EDR(n)), ==, 0x00000080);
        g_assert_cmphex(qtest_readl(qts, RGD(n, 0)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, RGD(n, 1)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, RGD(n, 2)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, RGD(n, 3)), ==, 0);
    }
    qtest_quit(qts);
}

/* RGD0 gives master 0 read and write on the SMPU's own registers */
static void grant_smpu(QTestState *qts)
{
    qtest_writel(qts, RGD(0, 0), SMPU);
    qtest_writel(qts, RGD(0, 1), SMPU + 0x3FFF);
    qtest_writel(qts, RGD(0, 2), 0xC0000000);   /* M0P rw */
    qtest_writel(qts, RGD(0, 3), W3_VLD);
}

static void test_gvld(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    grant_smpu(qts);
    qtest_writel(qts, CESR0, CESR0_GVLD);
    g_assert_cmphex(qtest_readl(qts, CESR0), ==, 0x00008003);
    qtest_writel(qts, CESR0, 0);
    g_assert_cmphex(qtest_readl(qts, CESR0), ==, 0x00008002);
    /* CESR1 is read-only */
    qtest_writel(qts, CESR1, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, CESR1), ==, 0x00008004);
    qtest_quit(qts);
}

static void test_descriptor(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_writel(qts, RGD(3, 0), 0x40000000);
    qtest_writel(qts, RGD(3, 1), 0x4005FFFF);
    qtest_writel(qts, RGD(3, 2), 0xC0000000);   /* M0P rw */
    qtest_writel(qts, RGD(3, 3), 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, RGD(3, 0)), ==, 0x40000000);
    g_assert_cmphex(qtest_readl(qts, RGD(3, 1)), ==, 0x4005FFFF);
    g_assert_cmphex(qtest_readl(qts, RGD(3, 2)), ==, 0xC0000000);
    g_assert_cmphex(qtest_readl(qts, RGD(3, 3)), ==,
                    W3_RO | W3_CI | W3_VLD);
    qtest_quit(qts);
}

static void test_word_write_clears_vld(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");
    int w;

    for (w = 0; w < 3; w++) {
        qtest_writel(qts, RGD(0, 3), W3_VLD);
        g_assert_cmphex(qtest_readl(qts, RGD(0, 3)), ==, W3_VLD);
        qtest_writel(qts, RGD(0, w), 0x1000);
        g_assert_cmphex(qtest_readl(qts, RGD(0, 3)), ==, 0);
    }
    /* Clearing VLD through word 3 */
    qtest_writel(qts, RGD(0, 3), W3_VLD | W3_CI);
    qtest_writel(qts, RGD(0, 3), W3_CI);
    g_assert_cmphex(qtest_readl(qts, RGD(0, 3)), ==, W3_CI);
    qtest_quit(qts);
}

static void test_read_only_descriptor(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_writel(qts, RGD(15, 0), 0x00FA0000);
    qtest_writel(qts, RGD(15, 1), 0x00FFFFFF);
    qtest_writel(qts, RGD(15, 2), 0x80000000);
    qtest_writel(qts, RGD(15, 3), W3_RO | W3_VLD);

    /* Writes are ignored, VLD and RO stay */
    qtest_writel(qts, RGD(15, 0), 0);
    qtest_writel(qts, RGD(15, 2), 0xFFFFFFFF);
    qtest_writel(qts, RGD(15, 3), 0);
    g_assert_cmphex(qtest_readl(qts, RGD(15, 0)), ==, 0x00FA0000);
    g_assert_cmphex(qtest_readl(qts, RGD(15, 2)), ==, 0x80000000);
    g_assert_cmphex(qtest_readl(qts, RGD(15, 3)), ==, W3_RO | W3_VLD);

    /* Until reset */
    qtest_system_reset(qts);
    g_assert_cmphex(qtest_readl(qts, RGD(15, 3)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, RGD(15, 0)), ==, 0);
    qtest_quit(qts);
}

static void test_error_registers_read_only(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_writel(qts, EAR(0), 0x12345678);
    qtest_writel(qts, EDR(0), 0x12345678);
    g_assert_cmphex(qtest_readl(qts, EAR(0)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, EDR(0)), ==, 0x00000080);
    /* Writing MERR with no error captured leaves it clear */
    qtest_writel(qts, CESR0, 0xFFFF0000);
    g_assert_cmphex(qtest_readl(qts, CESR0), ==, 0x00008002);
    qtest_quit(qts);
}

/* A write that no descriptor grants is refused and recorded */
static void test_blocked_write(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");
    const uint32_t sram = 0x40000000;

    qtest_writel(qts, sram, 0x12345678);
    grant_smpu(qts);
    qtest_writel(qts, RGD(1, 0), sram);
    qtest_writel(qts, RGD(1, 1), sram + 0x7FFFF);
    qtest_writel(qts, RGD(1, 2), 0x80000000);   /* M0P read only */
    qtest_writel(qts, RGD(1, 3), W3_VLD);
    qtest_writel(qts, CESR0, CESR0_GVLD);

    g_assert_cmphex(qtest_readl(qts, sram), ==, 0x12345678);
    qtest_writel(qts, sram + 4, 0xDEADBEEF);
    g_assert_cmphex(qtest_readl(qts, CESR0) & 0x80000000, ==, 0x80000000);
    g_assert_cmphex(qtest_readl(qts, EAR(0)), ==, sram + 4);
    g_assert_cmphex(qtest_readl(qts, sram + 4), !=, 0xDEADBEEF);

    /* Turned off, everything passes again */
    qtest_writel(qts, CESR0, 0);
    qtest_writel(qts, sram + 4, 0xDEADBEEF);
    g_assert_cmphex(qtest_readl(qts, sram + 4), ==, 0xDEADBEEF);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/mpc5744p-smpu/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-smpu/gvld", test_gvld);
    qtest_add_func("/mpc5744p-smpu/descriptor", test_descriptor);
    qtest_add_func("/mpc5744p-smpu/word-write-clears-vld",
                   test_word_write_clears_vld);
    qtest_add_func("/mpc5744p-smpu/read-only-descriptor",
                   test_read_only_descriptor);
    qtest_add_func("/mpc5744p-smpu/error-registers-read-only",
                   test_error_registers_read_only);
    qtest_add_func("/mpc5744p-smpu/blocked-write", test_blocked_write);
    return g_test_run();
}
