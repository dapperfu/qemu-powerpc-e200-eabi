/*
 * qtest for the MPC5744P crossbar integrity checkers (XBIC_0, XBIC_1)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * this is not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * Expected values come from MPC5744PRM Rev. 6 chapter 18. The "ncf"
 * output is a pulse, which qtest's IRQ intercept cannot see (it keeps
 * only the last level); the fault reaching the FCCU belongs in the FCCU
 * test.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"

#define XBIC_0      0xFC018000
#define XBIC_1      0xFC034000
#define MCR(b)      ((b) + 0x0)
#define EIR(b)      ((b) + 0x4)
#define ESR(b)      ((b) + 0x8)
#define EAR(b)      ((b) + 0xC)

#define EIR_EIE     0x80000000u
#define EIR_SLV(n)  ((n) << 12)
#define EIR_MST(n)  ((n) << 8)
#define ESR_VLD     0x80000000u
#define MCR_SE(n)   (0x80000000u >> (n))

static void test_reset_values(gconstpointer data)
{
    uint32_t base = GPOINTER_TO_UINT(data);
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    g_assert_cmphex(qtest_readl(qts, MCR(base)), ==, 0xFFFF0000);
    g_assert_cmphex(qtest_readl(qts, EIR(base)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, ESR(base)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, EAR(base)), ==, 0);
    qtest_quit(qts);
}

static void test_registers(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* Reserved bits read 0 */
    qtest_writel(qts, MCR(XBIC_0), 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, MCR(XBIC_0)), ==, 0xFFFF0000);
    qtest_writel(qts, MCR(XBIC_0), 0x12340000);
    g_assert_cmphex(qtest_readl(qts, MCR(XBIC_0)), ==, 0x12340000);
    qtest_writel(qts, EIR(XBIC_0), 0x7FFF0000 | EIR_SLV(7) | 0x05);
    g_assert_cmphex(qtest_readl(qts, EIR(XBIC_0)), ==, EIR_SLV(7) | 0x05);
    /* ESR and EAR are read-only */
    qtest_writel(qts, ESR(XBIC_0), 0xFFFFFFFF);
    qtest_writel(qts, EAR(XBIC_0), 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, ESR(XBIC_0)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, EAR(XBIC_0)), ==, 0);
    qtest_quit(qts);
}

static void test_injection(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");
    uint32_t eir = EIR_EIE | EIR_SLV(2) | EIR_MST(0) | 0x07;   /* hwrite */

    qtest_writel(qts, EIR(XBIC_0), eir);
    g_assert_cmphex(qtest_readl(qts, ESR(XBIC_0)), ==,
                    ESR_VLD | EIR_SLV(2) | EIR_MST(0) | 0x07);
    g_assert_cmphex(qtest_readl(qts, EAR(XBIC_0)), ==, 0);
    /* The other checker saw nothing */
    g_assert_cmphex(qtest_readl(qts, ESR(XBIC_1)), ==, 0);

    /* ESR is only cleared by reset */
    qtest_writel(qts, EIR(XBIC_0), 0);
    g_assert_cmphex(qtest_readl(qts, ESR(XBIC_0)) & ESR_VLD, ==, ESR_VLD);
    qtest_system_reset(qts);
    g_assert_cmphex(qtest_readl(qts, ESR(XBIC_0)), ==, 0);
    qtest_quit(qts);
}

static void test_no_injection(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* SYN 0 does not generate an error */
    qtest_writel(qts, EIR(XBIC_1), EIR_EIE | EIR_MST(1));
    g_assert_cmphex(qtest_readl(qts, ESR(XBIC_1)), ==, 0);
    /* EIE clear */
    qtest_writel(qts, EIR(XBIC_1), EIR_MST(1) | 0x0B);
    g_assert_cmphex(qtest_readl(qts, ESR(XBIC_1)), ==, 0);
    /* Slave port check disabled */
    qtest_writel(qts, MCR(XBIC_1), 0xFFFF0000 & ~MCR_SE(0));
    qtest_writel(qts, EIR(XBIC_1), EIR_EIE | EIR_MST(1) | 0x0B);
    g_assert_cmphex(qtest_readl(qts, ESR(XBIC_1)), ==, 0);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_data_func("/mpc5744p-xbic/0/reset-values",
                        GUINT_TO_POINTER(XBIC_0), test_reset_values);
    qtest_add_data_func("/mpc5744p-xbic/1/reset-values",
                        GUINT_TO_POINTER(XBIC_1), test_reset_values);
    qtest_add_func("/mpc5744p-xbic/registers", test_registers);
    qtest_add_func("/mpc5744p-xbic/injection", test_injection);
    qtest_add_func("/mpc5744p-xbic/no-injection", test_no_injection);
    return g_test_run();
}
