/*
 * qtest for the MPC5744P MC_CGM, XOSC and PLLDIG registers
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * Q6.
 *
 * Expected values come from MPC5744PRM Rev. 6: Tables 13-4 and 13-5 (PLL
 * divider and XOSC_CTL reset values), 25.5 (PLLDIG), 27.3.11-27.3.24
 * (MC_CGM), 28.3.1 (XOSC_CTL) and 29.3.1 (IRCOSC_CTL). Mode
 * transitions that switch the sources on are in mpc5744p-mc-me-test.c.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"
#include "qobject/qdict.h"

#define CGM_PATH    "/machine/soc/mc_cgm"
#define CGM         0xFFFB0000
#define IRCOSC_CTL  (CGM + 0x000)
#define XOSC_CTL    (CGM + 0x080)
#define PLL0CR      (CGM + 0x100)
#define PLL0SR      (CGM + 0x104)
#define PLL0DV      (CGM + 0x108)
#define PLL1CR      (CGM + 0x120)
#define PLL1SR      (CGM + 0x124)
#define PLL1DV      (CGM + 0x128)
#define PLL1FM      (CGM + 0x12C)
#define PLL1FD      (CGM + 0x130)
#define SC_SS       (CGM + 0x7E4)
#define SC_DC0      (CGM + 0x7E8)
#define AC3_SC      (CGM + 0x860)
#define AC3_SS      (CGM + 0x864)
#define AC4_SC      (CGM + 0x880)
#define AC4_SS      (CGM + 0x884)

#define XOSC_OSCBYP 0x80000000
#define XOSC_I_OSC  0x00000080
#define XOSC_M_OSC  0x00008000

static uint64_t sys_clk_hz(QTestState *qts)
{
    QDict *rsp = qtest_qmp(qts, "{'execute': 'qom-get', 'arguments': "
                           "{'path': '" CGM_PATH "', "
                           "'property': 'sys-clk-hz'}}");
    uint64_t hz = qdict_get_uint(rsp, "return");

    qobject_unref(rsp);
    return hz;
}

static void test_reset_values(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    g_assert_cmphex(qtest_readl(qts, XOSC_CTL), ==, 0x00300000);
    g_assert_cmphex(qtest_readl(qts, PLL0CR), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PLL0SR), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PLL0DV), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PLL1CR), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PLL1SR), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PLL1DV), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PLL1FM), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PLL1FD), ==, 0);
    /* IRCOSC, switched at power-on (SWTRG 000) */
    g_assert_cmphex(qtest_readl(qts, SC_SS), ==, 0);
    g_assert_cmphex(qtest_readl(qts, SC_DC0), ==, 0x80010000);
    g_assert_cmphex(qtest_readl(qts, AC3_SC), ==, 0);
    g_assert_cmphex(qtest_readl(qts, AC4_SC), ==, 0x01000000);
    g_assert_cmphex(qtest_readl(qts, AC4_SS), ==, 0x01000000);
    g_assert_cmpuint(sys_clk_hz(qts), ==, 16000000);

    /* Any later reset switches to IRCOSC with SWTRG 100 (27.3.11) */
    qtest_qmp_assert_success(qts, "{'execute': 'system_reset'}");
    qtest_qmp_eventwait(qts, "RESET");
    g_assert_cmphex(qtest_readl(qts, SC_SS), ==, 0x00080000);
    qtest_quit(qts);
}

static void test_plldig_fields(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* Only the divider fields of 25.5.3 and 25.5.6 hold a value */
    qtest_writel(qts, PLL0DV, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PLL0DV), ==, 0x783F707F);
    qtest_writel(qts, PLL1DV, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PLL1DV), ==, 0x003F007F);
    qtest_writel(qts, PLL1FM, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PLL1FM), ==, 0x7FFF7FFF);
    qtest_writel(qts, PLL1FD, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PLL1FD), ==, 0x40030FFF);

    /* CLKCFG "can be written, but writes have no effect" (25.5.1) */
    qtest_writel(qts, PLL0CR, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PLL0CR) & 0x300, ==, 0);
    g_assert_cmphex(qtest_readl(qts, PLL0CR) & 0x0A, ==, 0x0A);

    /* LOCK is status only; the PLLs are off */
    qtest_writel(qts, PLL0SR, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, PLL0SR), ==, 0);

    /* Byte access is allowed (25.5) */
    qtest_writeb(qts, PLL1DV + 3, 0x10);
    g_assert_cmphex(qtest_readl(qts, PLL1DV), ==, 0x003F0010);
    qtest_quit(qts);
}

static void test_xosc_ctl(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* EOCV 0x80, M_OSC; bits 17-18 are read-only zero */
    qtest_writel(qts, XOSC_CTL, 0x00806000 | XOSC_M_OSC);
    g_assert_cmphex(qtest_readl(qts, XOSC_CTL), ==, 0x00800000 | XOSC_M_OSC);
    /* EOCV alone, by byte */
    qtest_writeb(qts, XOSC_CTL + 1, 0x20);
    g_assert_cmphex(qtest_readl(qts, XOSC_CTL), ==, 0x00200000 | XOSC_M_OSC);
    /* OSCBYP: "Software can only set this bit" */
    qtest_writel(qts, XOSC_CTL, XOSC_OSCBYP);
    g_assert_cmphex(qtest_readl(qts, XOSC_CTL), ==, XOSC_OSCBYP);
    qtest_writel(qts, XOSC_CTL, 0);
    g_assert_cmphex(qtest_readl(qts, XOSC_CTL), ==, XOSC_OSCBYP);
    /* I_OSC is set only when the oscillator has started */
    g_assert_cmphex(qtest_readl(qts, XOSC_CTL) & XOSC_I_OSC, ==, 0);
    qtest_quit(qts);
}

static void test_ircosc_ctl(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    g_assert_cmphex(qtest_readl(qts, IRCOSC_CTL), ==, 0);
    /* USER_TRIM, bit 7 and bits 19-23 read back; the rest stay 0 */
    qtest_writel(qts, IRCOSC_CTL, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, IRCOSC_CTL), ==, 0x011F1F00);
    /* USER_TRIM alone, by byte */
    qtest_writeb(qts, IRCOSC_CTL + 1, 0x10);
    g_assert_cmphex(qtest_readl(qts, IRCOSC_CTL), ==, 0x01101F00);
    qtest_quit(qts);
}

static void test_pll_references(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* AC3 selects IRCOSC or XOSC for PLL0, AC4 XOSC or PLL0 PHI1 */
    qtest_writel(qts, AC3_SC, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, AC3_SC), ==, 0x01000000);
    g_assert_cmphex(qtest_readl(qts, AC3_SS), ==, 0x01000000);
    qtest_writel(qts, AC4_SC, 0x03000000);
    g_assert_cmphex(qtest_readl(qts, AC4_SS), ==, 0x03000000);
    /* SC_SS is read-only */
    qtest_writel(qts, SC_SS, 0x04000000);
    g_assert_cmphex(qtest_readl(qts, SC_SS), ==, 0);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    qtest_add_func("/mpc5744p-cgm/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-cgm/plldig-fields", test_plldig_fields);
    qtest_add_func("/mpc5744p-cgm/xosc-ctl", test_xosc_ctl);
    qtest_add_func("/mpc5744p-cgm/ircosc-ctl", test_ircosc_ctl);
    qtest_add_func("/mpc5744p-cgm/pll-references", test_pll_references);
    return g_test_run();
}
