/*
 * qtest for the MPC5744P MEMU and the EIM's reports to it
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * Expected values come from MPC5744PRM Rev. 6 chapters 68 and 24 and
 * Table 7-33 (MEMU NCF[15..23]). The EIM reports an injected error at
 * the moment the channel is enabled (see hw/misc/mpc5744p_eim.c).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"

#define MEMU                0xFFF50000
#define CTRL                (MEMU + 0x000)
#define ERR_FLAG            (MEMU + 0x004)
#define DEBUG               (MEMU + 0x00C)
#define SR_CERR_STS(n)      (MEMU + 0x020 + 8 * (n))
#define SR_CERR_ADDR(n)     (MEMU + 0x024 + 8 * (n))
#define SR_UNCERR_STS       (MEMU + 0x070)
#define SR_UNCERR_ADDR      (MEMU + 0x074)
#define SR_OFLW(n)          (MEMU + 0x078 + 4 * (n))
#define PR_CERR_STS(n)      (MEMU + 0x620 + 8 * (n))
#define PR_CERR_ADDR(n)     (MEMU + 0x624 + 8 * (n))
#define PR_UNCERR_STS       (MEMU + 0x630)
#define PR_UNCERR_ADDR      (MEMU + 0x634)
#define F_CERR_STS(n)       (MEMU + 0xC20 + 8 * (n))
#define F_UNCERR_STS        (MEMU + 0xCC0)
#define F_OFLW0             (MEMU + 0xCC8)

#define CTRL_SWR            0x00008000
#define VLD                 0x80000000

#define PR_CE               (1u << 20)
#define PR_UCE              (1u << 19)
#define PR_CEO              (1u << 18)
#define F_UCE               (1u << 11)
#define SR_CE               (1u << 4)
#define SR_UCE              (1u << 3)
#define SR_UCO              (1u << 1)

/* Intercepted "ncf" lines: NCF[15 + n] */
#define NCF_SR_CE           0
#define NCF_SR_UCE          1
#define NCF_SR_OVF          2
#define NCF_PR_CE           3
#define NCF_PR_UCE          4
#define NCF_PR_OVF          5
#define NCF_F_CE            6
#define NCF_F_UCE           7

#define EIM                 0xFC07C000
#define EIMCR               (EIM + 0x000)
#define EICHEN              (EIM + 0x004)
#define EICHD0_WORD0        (EIM + 0x100)
#define EICHD0_WORD1        (EIM + 0x104)
#define EICHD0_WORD2        (EIM + 0x108)
#define GEIEN               1
#define EICH0EN             0x80000000

static QTestState *memu_start(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_irq_intercept_out_named(qts, "/machine/soc/memu", "ncf");
    return qts;
}

static void test_reset_values(void)
{
    QTestState *qts = memu_start();
    int i;

    g_assert_cmphex(qtest_readl(qts, CTRL), ==, 0);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, 0);
    g_assert_cmphex(qtest_readl(qts, DEBUG), ==, 0);
    for (i = 0; i < 10; i++) {
        g_assert_cmphex(qtest_readl(qts, SR_CERR_STS(i)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, SR_CERR_ADDR(i)), ==, 0);
    }
    g_assert_cmphex(qtest_readl(qts, SR_UNCERR_STS), ==, 0);
    g_assert_cmphex(qtest_readl(qts, F_OFLW0), ==, 0);
    for (i = 0; i < 9; i++) {
        g_assert_false(qtest_get_irq(qts, i));
    }
    qtest_quit(qts);
}

/* A CPU write that sets VLD is a new entry and reaches the FCCU (68.7.1) */
static void test_cpu_entry(void)
{
    QTestState *qts = memu_start();

    qtest_writel(qts, SR_CERR_ADDR(3), 0x40001230);
    qtest_writel(qts, SR_CERR_STS(3), VLD | 0x12);
    g_assert_cmphex(qtest_readl(qts, SR_CERR_STS(3)), ==, VLD | 0x12);
    g_assert_cmphex(qtest_readl(qts, SR_CERR_ADDR(3)), ==, 0x40001230);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, SR_CE);
    g_assert_true(qtest_get_irq(qts, NCF_SR_CE));
    g_assert_false(qtest_get_irq(qts, NCF_SR_UCE));

    /* Reserved STS bits read as zero */
    qtest_writel(qts, SR_CERR_STS(4), 0x7FFFFF00);
    g_assert_cmphex(qtest_readl(qts, SR_CERR_STS(4)), ==, 0);

    /* w1c, and only the bit written */
    qtest_writel(qts, F_UNCERR_STS, VLD);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, SR_CE | F_UCE);
    g_assert_true(qtest_get_irq(qts, NCF_F_UCE));
    qtest_writel(qts, ERR_FLAG, SR_CE);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, F_UCE);
    g_assert_false(qtest_get_irq(qts, NCF_SR_CE));
    g_assert_true(qtest_get_irq(qts, NCF_F_UCE));

    /* The entry stays: flags and table are independent (68.4) */
    g_assert_cmphex(qtest_readl(qts, SR_CERR_STS(3)), ==, VLD | 0x12);
    qtest_quit(qts);
}

static void test_byte_access(void)
{
    QTestState *qts = memu_start();

    qtest_writeb(qts, SR_CERR_STS(0) + 3, 0x5A);
    g_assert_cmphex(qtest_readl(qts, SR_CERR_STS(0)), ==, 0x5A);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, 0);
    qtest_writeb(qts, SR_CERR_STS(0), 0x80);
    g_assert_cmphex(qtest_readl(qts, SR_CERR_STS(0)), ==, VLD | 0x5A);
    g_assert_cmphex(qtest_readb(qts, SR_CERR_STS(0)), ==, 0x80);
    g_assert_cmphex(qtest_readw(qts, SR_CERR_STS(0) + 2), ==, 0x5A);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, SR_CE);
    qtest_quit(qts);
}

static void test_debug_force(void)
{
    QTestState *qts = memu_start();

    qtest_writel(qts, DEBUG, PR_UCE | SR_UCO);
    g_assert_cmphex(qtest_readl(qts, DEBUG), ==, PR_UCE | SR_UCO);
    g_assert_true(qtest_get_irq(qts, NCF_PR_UCE));
    g_assert_true(qtest_get_irq(qts, NCF_SR_OVF));
    g_assert_false(qtest_get_irq(qts, NCF_PR_CE));
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, 0);
    qtest_writel(qts, DEBUG, 0);
    g_assert_false(qtest_get_irq(qts, NCF_PR_UCE));
    g_assert_false(qtest_get_irq(qts, NCF_SR_OVF));
    qtest_quit(qts);
}

/* SWR clears the flags and the overflow registers, not the tables */
static void test_software_reset(void)
{
    QTestState *qts = memu_start();

    qtest_writel(qts, SR_UNCERR_ADDR, 0x40000100);
    qtest_writel(qts, SR_UNCERR_STS, VLD);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, SR_UCE);
    g_assert_true(qtest_get_irq(qts, NCF_SR_UCE));
    qtest_writel(qts, CTRL, CTRL_SWR);
    g_assert_cmphex(qtest_readl(qts, CTRL), ==, 0);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, 0);
    g_assert_false(qtest_get_irq(qts, NCF_SR_UCE));
    g_assert_cmphex(qtest_readl(qts, SR_UNCERR_STS), ==, VLD);
    g_assert_cmphex(qtest_readl(qts, SR_UNCERR_ADDR), ==, 0x40000100);
    qtest_quit(qts);
}

/* One flipped bit: a correctable DMA RAM error, reported as peripheral */
static void test_eim_single_bit(void)
{
    QTestState *qts = memu_start();

    qtest_writel(qts, EICHD0_WORD1, 0x00000001);
    qtest_writel(qts, EICHEN, EICH0EN);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, 0);
    qtest_writel(qts, EIMCR, GEIEN);
    g_assert_cmphex(qtest_readl(qts, EIMCR), ==, GEIEN);
    g_assert_cmphex(qtest_readl(qts, EICHEN), ==, EICH0EN);

    g_assert_cmphex(qtest_readl(qts, PR_CERR_STS(0)), ==, VLD | 0xFF);
    g_assert_cmphex(qtest_readl(qts, PR_CERR_ADDR(0)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PR_CERR_STS(1)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PR_UNCERR_STS), ==, 0);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, PR_CE);
    g_assert_true(qtest_get_irq(qts, NCF_PR_CE));
    g_assert_false(qtest_get_irq(qts, NCF_PR_UCE));

    /* A descriptor write disables the channel (24.2.2) */
    qtest_writel(qts, EICHD0_WORD0, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, EICHD0_WORD0), ==, 0xFF000000);
    g_assert_cmphex(qtest_readl(qts, EICHEN), ==, 0);

    /* The same error again is not unique: dropped */
    qtest_writel(qts, EICHD0_WORD0, 0x01000000);
    qtest_writel(qts, EICHD0_WORD1, 0);
    qtest_writel(qts, ERR_FLAG, PR_CE);
    qtest_writel(qts, EICHEN, EICH0EN);
    g_assert_cmphex(qtest_readl(qts, PR_CERR_STS(1)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, 0);
    qtest_quit(qts);
}

static void test_eim_multi_bit(void)
{
    QTestState *qts = memu_start();

    qtest_writel(qts, EICHD0_WORD2, 0x00000003);
    qtest_writel(qts, EIMCR, GEIEN);
    qtest_writel(qts, EICHEN, EICH0EN);
    g_assert_cmphex(qtest_readl(qts, PR_UNCERR_STS), ==, VLD);
    g_assert_cmphex(qtest_readl(qts, PR_UNCERR_ADDR), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PR_CERR_STS(0)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, PR_UCE);
    g_assert_true(qtest_get_irq(qts, NCF_PR_UCE));
    g_assert_false(qtest_get_irq(qts, NCF_PR_CE));
    qtest_quit(qts);
}

static void test_eim_needs_both_enables(void)
{
    QTestState *qts = memu_start();

    qtest_writel(qts, EICHD0_WORD1, 0x00000100);
    qtest_writel(qts, EICHEN, EICH0EN);
    qtest_writel(qts, EIMCR, 0);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, 0);

    /* All masks zero: nothing is inverted, nothing is reported */
    qtest_writel(qts, EICHD0_WORD1, 0);
    qtest_writel(qts, EICHEN, EICH0EN);
    qtest_writel(qts, EIMCR, GEIEN);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, 0);
    g_assert_cmphex(qtest_readl(qts, PR_CERR_STS(0)), ==, 0);
    qtest_quit(qts);
}

/* A full correctable table: the new error is an overflow (Figure 68-3) */
static void test_ce_overflow(void)
{
    QTestState *qts = memu_start();

    qtest_writel(qts, PR_CERR_ADDR(0), 0x100);
    qtest_writel(qts, PR_CERR_STS(0), VLD | 0xFF);
    qtest_writel(qts, PR_CERR_ADDR(1), 0x200);
    qtest_writel(qts, PR_CERR_STS(1), VLD | 0xFF);
    qtest_writel(qts, ERR_FLAG, 0xFFFFFFFF);
    g_assert_false(qtest_get_irq(qts, NCF_PR_OVF));

    qtest_writel(qts, EICHD0_WORD1, 0x80000000);
    qtest_writel(qts, EIMCR, GEIEN);
    qtest_writel(qts, EICHEN, EICH0EN);
    g_assert_cmphex(qtest_readl(qts, ERR_FLAG), ==, PR_CEO);
    g_assert_true(qtest_get_irq(qts, NCF_PR_OVF));
    g_assert_false(qtest_get_irq(qts, NCF_PR_CE));
    g_assert_cmphex(qtest_readl(qts, PR_CERR_ADDR(0)), ==, 0x100);
    g_assert_cmphex(qtest_readl(qts, PR_CERR_ADDR(1)), ==, 0x200);

    qtest_writel(qts, ERR_FLAG, PR_CEO);
    g_assert_false(qtest_get_irq(qts, NCF_PR_OVF));
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/mpc5744p-memu/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-memu/cpu-entry", test_cpu_entry);
    qtest_add_func("/mpc5744p-memu/byte-access", test_byte_access);
    qtest_add_func("/mpc5744p-memu/debug-force", test_debug_force);
    qtest_add_func("/mpc5744p-memu/software-reset", test_software_reset);
    qtest_add_func("/mpc5744p-memu/eim-single-bit", test_eim_single_bit);
    qtest_add_func("/mpc5744p-memu/eim-multi-bit", test_eim_multi_bit);
    qtest_add_func("/mpc5744p-memu/eim-needs-both-enables",
                   test_eim_needs_both_enables);
    qtest_add_func("/mpc5744p-memu/ce-overflow", test_ce_overflow);

    return g_test_run();
}
