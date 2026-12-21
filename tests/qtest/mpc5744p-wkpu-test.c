/*
 * qtest for the MPC5744P wakeup unit (WKPU)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * Q6-Q7.
 *
 * Expected values come from MPC5744PRM Rev. 6: 72.4 (NSR, NCR, transfer
 * error on reserved registers), 72.5.1 (edges, overrun) and Table 7-35
 * (NCR reset value).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"

#define WKPU_PATH   "/machine/soc/wkpu"
#define NSR         0xFFF98000
#define NCR         0xFFF98008

#define NIF0        0x80000000
#define NOVF0       0x40000000
#define NLOCK0      0x80000000
#define NDSS_CRIT   0x20000000
#define NDSS_MCHK   0x40000000
#define NWRE0       0x10000000
#define NREE0       0x04000000
#define NFEE0       0x02000000

static void test_nmi(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_irq_intercept_out_named(qts, WKPU_PATH, "critical");
    g_assert_cmphex(qtest_readl(qts, NSR), ==, 0);
    g_assert_cmphex(qtest_readl(qts, NCR), ==, 0);

    /* Edges are ignored until enabled */
    qtest_set_irq_in(qts, WKPU_PATH, "nmi-pad", 0, 1);
    qtest_set_irq_in(qts, WKPU_PATH, "nmi-pad", 0, 0);
    g_assert_cmphex(qtest_readl(qts, NSR), ==, 0);

    /* Falling edge, critical interrupt, wakeup */
    qtest_writel(qts, NCR, NDSS_CRIT | NWRE0 | NFEE0 | 0x08000000);
    g_assert_cmphex(qtest_readl(qts, NCR), ==, NDSS_CRIT | NWRE0 | NFEE0);
    qtest_set_irq_in(qts, WKPU_PATH, "nmi-pad", 0, 1);
    g_assert_cmphex(qtest_readl(qts, NSR), ==, 0);
    qtest_set_irq_in(qts, WKPU_PATH, "nmi-pad", 0, 0);
    g_assert_cmphex(qtest_readl(qts, NSR), ==, NIF0);
    g_assert_true(qtest_get_irq(qts, 0));

    /* A second event before service: overrun */
    qtest_set_irq_in(qts, WKPU_PATH, "nmi-pad", 0, 1);
    qtest_set_irq_in(qts, WKPU_PATH, "nmi-pad", 0, 0);
    g_assert_cmphex(qtest_readl(qts, NSR), ==, NIF0 | NOVF0);
    qtest_writel(qts, NSR, NIF0 | NOVF0);
    g_assert_cmphex(qtest_readl(qts, NSR), ==, 0);
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_quit(qts);
}

/*
 * NDSS0 = 10 asks for a machine check (72.4.2), which goes to the
 * core's p_mcp_b; it does not reset the chip
 */
static void test_machine_check(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_writel(qts, NCR, NDSS_MCHK | NREE0);
    qtest_set_irq_in(qts, WKPU_PATH, "nmi-pad", 0, 1);
    g_assert_cmphex(qtest_readl(qts, NSR), ==, NIF0);
    /* NCR is cleared by a reset: still set, so there was none */
    g_assert_cmphex(qtest_readl(qts, NCR), ==, NDSS_MCHK | NREE0);
    qtest_quit(qts);
}

static void test_lock(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_writeb(qts, NCR, (NLOCK0 | NREE0) >> 24);
    g_assert_cmphex(qtest_readl(qts, NCR), ==, NLOCK0 | NREE0);
    qtest_writel(qts, NCR, 0);
    g_assert_cmphex(qtest_readl(qts, NCR), ==, NLOCK0 | NREE0);
    qtest_qmp_assert_success(qts, "{'execute': 'system_reset'}");
    qtest_qmp_eventwait(qts, "RESET");
    g_assert_cmphex(qtest_readl(qts, NCR), ==, 0);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    qtest_add_func("/mpc5744p-wkpu/nmi", test_nmi);
    qtest_add_func("/mpc5744p-wkpu/machine-check", test_machine_check);
    qtest_add_func("/mpc5744p-wkpu/lock", test_lock);
    return g_test_run();
}
