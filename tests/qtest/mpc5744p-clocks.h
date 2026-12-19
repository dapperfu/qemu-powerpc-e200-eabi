/*
 * qtest helper: bring the MPC5744P clocks up as the NXP DEVKIT examples do
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 *
 * The sequence of MPC5744PRM Rev. 6 13.5.1.4, with the values of the
 * examples' system160mhz(): 40 MHz XOSC, PLL0 PHI 200 MHz and PHI1
 * 40 MHz, PLL1 PHI 160 MHz as the system clock, PBRIDGEx_CLK the system
 * clock / 4 (40 MHz, under the 50 MHz of Table 13-2) and HALFSYS_CLK
 * 80 MHz.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef TESTS_QTEST_MPC5744P_CLOCKS_H
#define TESTS_QTEST_MPC5744P_CLOCKS_H

#include "libqtest.h"

static inline void mpc5744p_drun(QTestState *qts)
{
    qtest_writel(qts, 0xFFFB8004, (3u << 28) | 0x5AF0);  /* ME_MCTL */
    qtest_writel(qts, 0xFFFB8004, (3u << 28) | 0xA50F);
}

static inline void mpc5744p_system160mhz(QTestState *qts)
{
    qtest_writel(qts, 0xFFFB07E8, 0x80030000);  /* SC_DC0: / 4 */
    qtest_writel(qts, 0xFFFB0860, 0x01000000);  /* AC3_SC: XOSC */
    qtest_writel(qts, 0xFFFB0108, 0x50022014);  /* PLL0DV */
    qtest_writel(qts, 0xFFFB802C, 0x00130072);  /* ME_DRUN_MC: PLL0 */
    mpc5744p_drun(qts);
    qtest_clock_step(qts, 1000000);
    qtest_writel(qts, 0xFFFB0880, 0x03000000);  /* AC4_SC: PLL0 PHI1 */
    qtest_writel(qts, 0xFFFB0128, 0x00020010);  /* PLL1DV */
    qtest_writel(qts, 0xFFFB802C, 0x001300F4);  /* ME_DRUN_MC: PLL1 */
    mpc5744p_drun(qts);
    qtest_clock_step(qts, 100000);
    g_assert_cmphex(qtest_readl(qts, 0xFFFB8000), ==, 0x341300F4);
}

#endif
