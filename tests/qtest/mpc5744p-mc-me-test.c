/*
 * qtest for the MPC5744P Mode Entry Module (MC_ME)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * Q6.
 *
 * Expected values come from MPC5744PRM Rev. 6: the MC_ME memory map and
 * 59.3 (reset values), 59.4.1 (key sequence), 59.4.4 (mode configuration
 * protection), 59.4.6.2 (invalid transitions), 13.5.1.4 (PLL bring-up),
 * 25.7.2 and 28.3.1 (lock and oscillator start-up times). The PLL values
 * are those of the NXP DEVKIT example that runs at 160 MHz: 40 MHz XOSC,
 * PLL0 x20 / 2 / 2 (PHI 200 MHz, PHI1 40 MHz), PLL1 x16 / 4.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"
#include "qobject/qdict.h"

#define ME          0xFFFB8000
#define ME_GS       (ME + 0x000)
#define ME_MCTL     (ME + 0x004)
#define ME_ME       (ME + 0x008)
#define ME_IS       (ME + 0x00C)
#define ME_IMTS     (ME + 0x014)
#define ME_DMTS     (ME + 0x018)
#define ME_MC(m)    (ME + 0x020 + 4 * (m))
#define ME_PS0      (ME + 0x060)
#define ME_RUN_PC0  (ME + 0x080)
#define ME_PCTL(n)  (ME + 0x0C0 + (n))
#define ME_CS       (ME + 0x1C0)
#define ME_CCTL0    (ME + 0x1C4)

#define CGM         0xFFFB0000
#define PLL0SR      (CGM + 0x104)
#define PLL0DV      (CGM + 0x108)
#define PLL1SR      (CGM + 0x124)
#define PLL1DV      (CGM + 0x128)
#define SC_SS       (CGM + 0x7E4)
#define AC3_SC      (CGM + 0x860)
#define AC4_SC      (CGM + 0x880)
#define XOSC_CTL    (CGM + 0x080)

#define DRUN        3
#define RUN0        4
#define RUN1        5
#define HALT0       8

#define GS_MTRANS   0x08000000
#define GS_DRUN_RESET 0x34130010
#define IS_I_ICONF  0x08
#define IS_I_IMODE  0x04
#define IS_I_MTC    0x01

static uint64_t sys_clk_hz(QTestState *qts)
{
    QDict *rsp = qtest_qmp(qts, "{'execute': 'qom-get', 'arguments': "
                           "{'path': '/machine/soc/mc_cgm', "
                           "'property': 'sys-clk-hz'}}");
    uint64_t hz = qdict_get_uint(rsp, "return");

    qobject_unref(rsp);
    return hz;
}

static void request(QTestState *qts, unsigned mode)
{
    qtest_writel(qts, ME_MCTL, (mode << 28) | 0x5AF0);
    qtest_writel(qts, ME_MCTL, (mode << 28) | 0xA50F);
}

static void test_reset_values(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* DRUN, as the reset sequence leaves it (59.4.2.2) */
    g_assert_cmphex(qtest_readl(qts, ME_GS), ==, GS_DRUN_RESET);
    g_assert_cmphex(qtest_readl(qts, ME_MCTL), ==, 0x3000A50F);
    g_assert_cmphex(qtest_readl(qts, ME_ME), ==, 0x0000801D);
    g_assert_cmphex(qtest_readl(qts, ME_MC(0)), ==, 0x00130010);
    g_assert_cmphex(qtest_readl(qts, ME_MC(2)), ==, 0x00930010);
    g_assert_cmphex(qtest_readl(qts, ME_MC(DRUN)), ==, 0x00130010);
    g_assert_cmphex(qtest_readl(qts, ME_MC(HALT0)), ==, 0x00120010);
    g_assert_cmphex(qtest_readl(qts, ME_MC(0xA)), ==, 0x00110010);
    g_assert_cmphex(qtest_readl(qts, ME_CS), ==, 1);
    g_assert_cmphex(qtest_readw(qts, ME_CCTL0), ==, 0x00FE);
    g_assert_cmphex(qtest_readl(qts, ME_DMTS) >> 28, ==, 0);
    qtest_quit(qts);
}

static void test_run0(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* PIT_0 (PCTL30) runs in RUN0 with RUN_PC1 */
    qtest_writel(qts, ME_RUN_PC0 + 4, 0x000000FE);
    qtest_writeb(qts, ME_PCTL(30), 1);
    g_assert_cmphex(qtest_readl(qts, ME_PS0), ==, 0);

    /* A wrong second key is ignored */
    qtest_writel(qts, ME_MCTL, (RUN0 << 28) | 0x5AF0);
    qtest_writel(qts, ME_MCTL, (RUN0 << 28) | 0x1234);
    g_assert_cmphex(qtest_readl(qts, ME_GS) >> 28, ==, DRUN);

    request(qts, RUN0);
    g_assert_cmphex(qtest_readl(qts, ME_GS), ==,
                    (GS_DRUN_RESET & 0x0FFFFFFF) | (RUN0 << 28));
    g_assert_cmphex(qtest_readl(qts, ME_MCTL), ==, 0x4000A50F);
    g_assert_cmphex(qtest_readl(qts, ME_IS), ==, IS_I_MTC);
    g_assert_cmphex(qtest_readl(qts, ME_DMTS) >> 28, ==, DRUN);
    g_assert_cmphex(qtest_readl(qts, ME_PS0), ==, 1u << 30);
    qtest_writel(qts, ME_IS, IS_I_MTC);
    g_assert_cmphex(qtest_readl(qts, ME_IS), ==, 0);
    qtest_quit(qts);
}

static void test_pll_160mhz(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* 13.5.1.4 steps 1-3: XOSC and PLL0, system clock PLL0 PHI */
    qtest_writel(qts, AC3_SC, 0x01000000);
    qtest_writel(qts, PLL0DV, 0x50000000 | 0x00020000 | 0x00002000 | 20);
    qtest_writel(qts, ME_MC(DRUN), 0x00130072);
    g_assert_cmphex(qtest_readl(qts, ME_MC(DRUN)), ==, 0x00130072);
    request(qts, DRUN);
    /* XOSC: EOCV 0x30 x 512 cycles at 40 MHz = 614.4 us, then the lock */
    g_assert_cmphex(qtest_readl(qts, ME_GS), ==, GS_DRUN_RESET | GS_MTRANS);
    qtest_clock_step(qts, 600000);
    g_assert_cmphex(qtest_readl(qts, ME_GS) & GS_MTRANS, ==, GS_MTRANS);
    g_assert_cmphex(qtest_readl(qts, PLL0SR), ==, 0);
    g_assert_cmpuint(sys_clk_hz(qts), ==, 16000000);
    qtest_clock_step(qts, 100000);
    g_assert_cmphex(qtest_readl(qts, ME_GS), ==, 0x34130072);
    g_assert_cmphex(qtest_readl(qts, PLL0SR), ==, 0x4);
    g_assert_cmphex(qtest_readl(qts, XOSC_CTL) & 0x80, ==, 0x80);
    g_assert_cmphex(qtest_readl(qts, SC_SS), ==, 0x02020000);
    g_assert_cmpuint(sys_clk_hz(qts), ==, 200000000);

    /* Steps 4-6: PLL1 from PLL0 PHI1, system clock PLL1 PHI */
    qtest_writel(qts, AC4_SC, 0x03000000);
    qtest_writel(qts, PLL1DV, 0x00020000 | 16);
    qtest_writel(qts, ME_MC(DRUN), 0x001300F4);
    request(qts, DRUN);
    g_assert_cmphex(qtest_readl(qts, ME_GS) & GS_MTRANS, ==, GS_MTRANS);
    qtest_clock_step(qts, 10000);
    g_assert_cmphex(qtest_readl(qts, ME_GS), ==, 0x341300F4);
    g_assert_cmphex(qtest_readl(qts, PLL1SR), ==, 0x4);
    g_assert_cmpuint(sys_clk_hz(qts), ==, 160000000);
    qtest_quit(qts);
}

static void test_config_protection(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* PLL0 PHI as system clock with PLL0 off (59.4.4) */
    qtest_writel(qts, ME_MC(RUN0), 0x00130012);
    g_assert_cmphex(qtest_readl(qts, ME_MC(RUN0)), ==, 0x00130010);
    g_assert_cmphex(qtest_readl(qts, ME_IS), ==, IS_I_ICONF);
    qtest_writel(qts, ME_IS, IS_I_ICONF);
    /* PLL0 on its default IRCOSC reference with IRCOSC off */
    qtest_writel(qts, ME_MC(RUN0), 0x00130040);
    g_assert_cmphex(qtest_readl(qts, ME_IS), ==, IS_I_ICONF);
    qtest_writel(qts, ME_IS, IS_I_ICONF);
    /* FLAON 00 is reserved; SYSCLK 1111 only in TEST */
    qtest_writel(qts, ME_MC(RUN0), 0x00100010);
    qtest_writel(qts, ME_MC(RUN0), 0x0013001F);
    g_assert_cmphex(qtest_readl(qts, ME_MC(RUN0)), ==, 0x00130010);
    /* RESET_MC is read-only */
    qtest_writel(qts, ME_MC(0), 0x00130030);
    g_assert_cmphex(qtest_readl(qts, ME_MC(0)), ==, 0x00130010);
    qtest_quit(qts);
}

static void test_invalid_transitions(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* 1001 does not exist, RUN1 is disabled by ME, HALT0 needs RUN0-3 */
    qtest_writel(qts, ME_MCTL, (9u << 28) | 0x5AF0);
    g_assert_cmphex(qtest_readl(qts, ME_IMTS), ==, 0x02);
    request(qts, RUN1);
    g_assert_cmphex(qtest_readl(qts, ME_IMTS), ==, 0x06);
    qtest_writel(qts, ME_ME, 0x0000811D);
    request(qts, HALT0);
    g_assert_cmphex(qtest_readl(qts, ME_IMTS), ==, 0x0E);
    g_assert_cmphex(qtest_readl(qts, ME_IS), ==, IS_I_IMODE);
    g_assert_cmphex(qtest_readl(qts, ME_GS) >> 28, ==, DRUN);
    qtest_writel(qts, ME_IMTS, 0x3F);
    qtest_writel(qts, ME_IS, 0x3F);

    /* A PLL with PREDIV 000 never locks: the transition does not end */
    qtest_writel(qts, ME_ME, 0x0000803D);
    qtest_writel(qts, ME_MC(RUN0), 0x00130052);
    request(qts, RUN0);
    qtest_clock_step(qts, 10000000);
    g_assert_cmphex(qtest_readl(qts, ME_GS), ==, GS_DRUN_RESET | GS_MTRANS);
    /* Another mode meanwhile is illegal (S_MTI) */
    request(qts, RUN1);
    g_assert_cmphex(qtest_readl(qts, ME_IMTS), ==, 0x10);
    /* The parent mode aborts the transition */
    request(qts, DRUN);
    g_assert_cmphex(qtest_readl(qts, ME_GS), ==, GS_DRUN_RESET);
    qtest_quit(qts);
}

static void test_reset_request(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    request(qts, RUN0);
    request(qts, 0);
    qtest_qmp_eventwait(qts, "RESET");
    g_assert_cmphex(qtest_readl(qts, ME_GS), ==, GS_DRUN_RESET);
    qtest_quit(qts);
}

/*
 * "mode-requested" (the FCCU NMIOUT mask, Addendum 3.7.5): low from the
 * reset until software asks for a mode, invalid requests and the key
 * alone not counting
 */
static void test_mode_requested(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_irq_intercept_out_named(qts, "/machine/soc/mc_me",
                                  "mode-requested");
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_writel(qts, ME_MCTL, (DRUN << 28) | 0x5AF0);
    g_assert_false(qtest_get_irq(qts, 0));
    /* HALT0 is disabled in ME: S_DMA, no request */
    request(qts, HALT0);
    g_assert_false(qtest_get_irq(qts, 0));
    request(qts, DRUN);
    g_assert_true(qtest_get_irq(qts, 0));
    qtest_qmp_assert_success(qts, "{'execute': 'system_reset'}");
    qtest_qmp_eventwait(qts, "RESET");
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    qtest_add_func("/mpc5744p-mc-me/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-mc-me/run0", test_run0);
    qtest_add_func("/mpc5744p-mc-me/pll-160mhz", test_pll_160mhz);
    qtest_add_func("/mpc5744p-mc-me/config-protection",
                   test_config_protection);
    qtest_add_func("/mpc5744p-mc-me/invalid-transitions",
                   test_invalid_transitions);
    qtest_add_func("/mpc5744p-mc-me/reset-request", test_reset_request);
    qtest_add_func("/mpc5744p-mc-me/mode-requested", test_mode_requested);
    return g_test_run();
}
