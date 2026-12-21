/*
 * qtest for the MPC5744P cyclic redundancy check unit (CRC_0)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU. Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * Reset values come from MPC5744PRM Rev. 6 67.5, the options from 67.5.1
 * and 67.7.2. The signatures are the standard check values over the
 * ASCII string "123456789": CRC-16/CCITT-FALSE 0x29B1, CRC-16/MCRF4XX
 * 0x6F91 (bit-swapped input and output), CRC-32 (IEEE 802.3) 0xCBF43926,
 * CRC-8 SAE J1850 0x4B (poly 0x1D, seed and inversion 0xFF).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"

#define CRC_BASE        0xFFF64000
#define CRC_CFG(n)      (CRC_BASE + 0x10 * ((n) - 1) + 0x0)
#define CRC_INP(n)      (CRC_BASE + 0x10 * ((n) - 1) + 0x4)
#define CRC_CSTAT(n)    (CRC_BASE + 0x10 * ((n) - 1) + 0x8)
#define CRC_OUTP(n)     (CRC_BASE + 0x10 * ((n) - 1) + 0xC)

#define CFG_INV             0x01
#define CFG_SWAP            0x02
#define CFG_POLYG_CCITT     0x00
#define CFG_POLYG_CRC32     0x04
#define CFG_POLYG_CRC8      0x08
#define CFG_SWAP_BITWISE    0x10
#define CFG_SWAP_BYTEWISE   0x20

static const char check[] = "123456789";

static QTestState *crc_start(void)
{
    return qtest_init("-M devkit-mpc5744p");
}

static void crc_setup(QTestState *qts, int n, uint32_t cfg, uint32_t seed)
{
    qtest_writel(qts, CRC_CFG(n), cfg);
    qtest_writel(qts, CRC_CSTAT(n), seed);
}

/* Feed the check string one byte at a time, on byte lane @lane */
static void feed_bytes(QTestState *qts, int n, int lane)
{
    size_t i;

    for (i = 0; i < strlen(check); i++) {
        qtest_writeb(qts, CRC_INP(n) + lane, check[i]);
    }
}

static void test_reset_values(void)
{
    QTestState *qts = crc_start();
    int n;

    for (n = 1; n <= 3; n++) {
        /* Three contexts: POLYG resets to 00b (67.5.1) */
        g_assert_cmphex(qtest_readl(qts, CRC_CFG(n)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, CRC_INP(n)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, CRC_CSTAT(n)), ==, 0xFFFFFFFF);
        g_assert_cmphex(qtest_readl(qts, CRC_OUTP(n)), ==, 0xFFFFFFFF);
    }
    qtest_quit(qts);
}

static void test_ccitt(void)
{
    QTestState *qts = crc_start();

    crc_setup(qts, 1, CFG_POLYG_CCITT, 0xFFFF);
    feed_bytes(qts, 1, 3);
    g_assert_cmphex(qtest_readl(qts, CRC_CSTAT(1)), ==, 0x29B1);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(1)), ==, 0x29B1);
    g_assert_cmphex(qtest_readl(qts, CRC_INP(1)), ==, '9');

    /* Output options act on the 16 least-significant bits only */
    qtest_writel(qts, CRC_CFG(1), CFG_POLYG_CCITT | CFG_INV);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(1)), ==, 0xD64E);
    qtest_writel(qts, CRC_CFG(1), CFG_POLYG_CCITT | CFG_SWAP);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(1)), ==, 0x8D94);
    qtest_writel(qts, CRC_CFG(1), CFG_POLYG_CCITT | CFG_SWAP | CFG_INV);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(1)), ==, 0x726B);
    g_assert_cmphex(qtest_readl(qts, CRC_CSTAT(1)), ==, 0x29B1);
    qtest_quit(qts);
}

/* Words, halfwords and bytes in any mix give the same signature */
static void test_ccitt_widths(void)
{
    QTestState *qts = crc_start();

    crc_setup(qts, 1, CFG_POLYG_CCITT, 0xFFFF);
    qtest_writel(qts, CRC_INP(1), 0x31323334);
    qtest_writew(qts, CRC_INP(1), 0x3536);
    qtest_writew(qts, CRC_INP(1) + 2, 0x3738);
    qtest_writeb(qts, CRC_INP(1) + 1, 0x39);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(1)), ==, 0x29B1);
    g_assert_cmphex(qtest_readl(qts, CRC_INP(1)), ==, 0x35393738);
    qtest_quit(qts);
}

/* CRC-16 with SWAP_BITWISE and SWAP (67.7.2): CRC-16/MCRF4XX */
static void test_ccitt_bitwise(void)
{
    QTestState *qts = crc_start();

    crc_setup(qts, 1, CFG_POLYG_CCITT | CFG_SWAP_BITWISE | CFG_SWAP,
              0xFFFF);
    feed_bytes(qts, 1, 0);
    g_assert_cmphex(qtest_readl(qts, CRC_CSTAT(1)), ==, 0x89F6);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(1)), ==, 0x6F91);

    /* SWAP_BITWISE mirrors the whole word and wins over SWAP_BYTEWISE */
    crc_setup(qts, 2, CFG_POLYG_CCITT | CFG_SWAP_BITWISE |
              CFG_SWAP_BYTEWISE, 0xFFFF);
    qtest_writel(qts, CRC_INP(2), 0x31323334);
    g_assert_cmphex(qtest_readl(qts, CRC_CSTAT(2)), ==, 0xB78F);
    qtest_quit(qts);
}

/* CRC-32 Ethernet: SWAP_BYTEWISE, INV and SWAP (67.7.2) */
static void test_crc32(void)
{
    QTestState *qts = crc_start();
    uint32_t cfg = CFG_POLYG_CRC32 | CFG_SWAP_BYTEWISE | CFG_SWAP | CFG_INV;

    crc_setup(qts, 1, cfg, 0xFFFFFFFF);
    feed_bytes(qts, 1, 2);
    g_assert_cmphex(qtest_readl(qts, CRC_CSTAT(1)), ==, 0x9B63D02C);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(1)), ==, 0xCBF43926);

    /* Same stream as a word, a halfword and two bytes */
    crc_setup(qts, 2, cfg, 0xFFFFFFFF);
    qtest_writel(qts, CRC_INP(2), 0x31323334);
    qtest_writel(qts, CRC_INP(2), 0x35363738);
    qtest_writeb(qts, CRC_INP(2) + 3, 0x39);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(2)), ==, 0xCBF43926);

    /* No options: plain MSB-first CRC-32 (CRC-32/MPEG-2) */
    crc_setup(qts, 3, CFG_POLYG_CRC32, 0xFFFFFFFF);
    feed_bytes(qts, 3, 0);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(3)), ==, 0x0376E6E7);
    qtest_quit(qts);
}

static void test_crc8(void)
{
    QTestState *qts = crc_start();

    crc_setup(qts, 1, CFG_POLYG_CRC8, 0xFF);
    feed_bytes(qts, 1, 3);
    g_assert_cmphex(qtest_readl(qts, CRC_CSTAT(1)), ==, 0xB4);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(1)), ==, 0xB4);
    qtest_writel(qts, CRC_CFG(1), CFG_POLYG_CRC8 | CFG_INV);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(1)), ==, 0x4B);
    qtest_writel(qts, CRC_CFG(1), CFG_POLYG_CRC8 | CFG_SWAP);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(1)), ==, 0x2D);
    qtest_writel(qts, CRC_CFG(1), CFG_POLYG_CRC8 | CFG_SWAP | CFG_INV);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(1)), ==, 0xD2);
    qtest_quit(qts);
}

/* The contexts have their own engines and can be interleaved (67.6) */
static void test_contexts_interleaved(void)
{
    QTestState *qts = crc_start();
    size_t i;

    crc_setup(qts, 1, CFG_POLYG_CRC32 | CFG_SWAP_BYTEWISE | CFG_SWAP |
              CFG_INV, 0xFFFFFFFF);
    crc_setup(qts, 2, CFG_POLYG_CCITT, 0xFFFF);
    crc_setup(qts, 3, CFG_POLYG_CRC8, 0xFF);
    for (i = 0; i < strlen(check); i++) {
        qtest_writeb(qts, CRC_INP(1) + 3, check[i]);
        qtest_writeb(qts, CRC_INP(2) + 3, check[i]);
        qtest_writeb(qts, CRC_INP(3) + 3, check[i]);
    }
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(1)), ==, 0xCBF43926);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(2)), ==, 0x29B1);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(3)), ==, 0xB4);
    qtest_quit(qts);
}

/* Byte and halfword access to CFG and CSTAT; OUTP is read-only */
static void test_narrow_access(void)
{
    QTestState *qts = crc_start();

    qtest_writeb(qts, CRC_CFG(1) + 3, 0xFF);
    g_assert_cmphex(qtest_readl(qts, CRC_CFG(1)), ==, 0x3F);
    g_assert_cmphex(qtest_readb(qts, CRC_CFG(1) + 3), ==, 0x3F);
    qtest_writew(qts, CRC_CSTAT(1), 0x1234);
    g_assert_cmphex(qtest_readl(qts, CRC_CSTAT(1)), ==, 0x1234FFFF);
    g_assert_cmphex(qtest_readw(qts, CRC_CSTAT(1)), ==, 0x1234);
    qtest_writel(qts, CRC_OUTP(2), 0);
    g_assert_cmphex(qtest_readl(qts, CRC_OUTP(2)), ==, 0xFFFFFFFF);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/mpc5744p-crc/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-crc/ccitt", test_ccitt);
    qtest_add_func("/mpc5744p-crc/ccitt-widths", test_ccitt_widths);
    qtest_add_func("/mpc5744p-crc/ccitt-bitwise", test_ccitt_bitwise);
    qtest_add_func("/mpc5744p-crc/crc32", test_crc32);
    qtest_add_func("/mpc5744p-crc/crc8", test_crc8);
    qtest_add_func("/mpc5744p-crc/contexts-interleaved",
                   test_contexts_interleaved);
    qtest_add_func("/mpc5744p-crc/narrow-access", test_narrow_access);

    return g_test_run();
}
