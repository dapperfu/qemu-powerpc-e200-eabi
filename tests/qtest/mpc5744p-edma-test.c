/*
 * qtest for the MPC5744P eDMA and DMAMUX (MPC5744PRM Rev. 6 ch. 22, 23)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"

#define DMA         0xFC0A0000
#define CR          (DMA + 0x00)
#define ES          (DMA + 0x04)
#define ERQ         (DMA + 0x0C)
#define EEI         (DMA + 0x14)
#define SERQ        (DMA + 0x18)
#define CERQ        (DMA + 0x19)
#define SEEI        (DMA + 0x1A)
#define CINT        (DMA + 0x1C)
#define CERR        (DMA + 0x1D)
#define SSRT        (DMA + 0x1E)
#define CDNE        (DMA + 0x1F)
#define INT         (DMA + 0x24)
#define ERR         (DMA + 0x2C)
#define HRS         (DMA + 0x34)
#define DCHPRI(n)   (DMA + 0x100 + (n))
#define TCD(n)      (DMA + 0x1000 + 32 * (n))
#define SADDR(n)    (TCD(n) + 0x00)
#define ATTR(n)     (TCD(n) + 0x04)
#define SOFF(n)     (TCD(n) + 0x06)
#define NBYTES(n)   (TCD(n) + 0x08)
#define SLAST(n)    (TCD(n) + 0x0C)
#define DADDR(n)    (TCD(n) + 0x10)
#define CITER(n)    (TCD(n) + 0x14)
#define DOFF(n)     (TCD(n) + 0x16)
#define DLAST(n)    (TCD(n) + 0x18)
#define BITER(n)    (TCD(n) + 0x1C)
#define CSR(n)      (TCD(n) + 0x1E)

#define CR_EMLM     0x80
#define CR_HALT     0x20
#define CR_HOE      0x10
#define ES_VLD      0x80000000
#define ES_SAE      0x80
#define ES_NCE      0x08
#define ES_SGE      0x04
#define ES_ERRCHN(x) (((x) >> 8) & 0x1f)

#define CSR_DONE        0x0080
#define CSR_MAJORELINK  0x0020
#define CSR_ESG         0x0010
#define CSR_DREQ        0x0008
#define CSR_INTHALF     0x0004
#define CSR_INTMAJOR    0x0002
#define CSR_START       0x0001
#define ITER_ELINK      0x8000

/* SSIZE/DSIZE codes */
#define SZ8     0
#define SZ16    1
#define SZ32    2
#define ATTR_SZ(s, d)   (((s) << 8) | (d))

#define DMAMUX0     0xFFF6C000
#define DMAMUX1     0xFBF6C000
#define CHCFG_ENBL  0x80

#define SRAM        0x40010000
#define SRC         (SRAM + 0x000)
#define DST         (SRAM + 0x400)

/* INTC_0 (MPC5744PRM 21.5): PSR selects processor and priority */
#define INTC_CPR    (0xFC040000 + 0x10)
#define INTC_IACKR  (0xFC040000 + 0x20)
#define INTC_EOIR   (0xFC040000 + 0x30)
#define INTC_PSR(n) (0xFC040000 + 0x60 + 2 * (n))

static void fill_src(QTestState *qts, unsigned n)
{
    unsigned i;

    for (i = 0; i < n; i++) {
        qtest_writeb(qts, SRC + i, 0xa0 + i);
    }
}

/* A plain TCD: @nbytes a minor loop, @iter minor loops */
static void tcd(QTestState *qts, int ch, uint32_t src, uint32_t dst,
                uint16_t attr, uint16_t soff, uint16_t doff,
                uint32_t nbytes, uint16_t iter)
{
    qtest_writel(qts, SADDR(ch), src);
    qtest_writew(qts, ATTR(ch), attr);
    qtest_writew(qts, SOFF(ch), soff);
    qtest_writel(qts, NBYTES(ch), nbytes);
    qtest_writel(qts, SLAST(ch), 0);
    qtest_writel(qts, DADDR(ch), dst);
    qtest_writew(qts, CITER(ch), iter);
    qtest_writew(qts, DOFF(ch), doff);
    qtest_writel(qts, DLAST(ch), 0);
    qtest_writew(qts, BITER(ch), iter);
    qtest_writew(qts, CSR(ch), 0);
}

static void test_reset(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");
    int i;

    g_assert_cmphex(qtest_readl(qts, CR), ==, 0x00000400);
    g_assert_cmphex(qtest_readl(qts, ES), ==, 0);
    g_assert_cmphex(qtest_readl(qts, ERQ), ==, 0);
    /* GRPPRI reads CR: group 1 has priority 1 */
    for (i = 0; i < 32; i++) {
        g_assert_cmphex(qtest_readb(qts, DCHPRI(i)), ==,
                        ((i >> 4) << 4) | (i & 15));
    }
    g_assert_cmphex(qtest_readb(qts, DMAMUX0), ==, 0);
    g_assert_cmphex(qtest_readb(qts, DMAMUX1 + 15), ==, 0);
    qtest_quit(qts);
}

/* The set/clear byte registers, singly and as one word */
static void test_set_clear(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_writeb(qts, SERQ, 5);
    qtest_writeb(qts, SERQ, 31);
    g_assert_cmphex(qtest_readl(qts, ERQ), ==, 0x80000020);
    /* SERQ = NOP, CERQ = 31, SEEI = 3, CEEI = NOP */
    qtest_writel(qts, SERQ, 0x801f0380);
    g_assert_cmphex(qtest_readl(qts, ERQ), ==, 0x00000020);
    g_assert_cmphex(qtest_readl(qts, EEI), ==, 0x00000008);
    qtest_writeb(qts, SERQ, 0x40);
    g_assert_cmphex(qtest_readl(qts, ERQ), ==, 0xffffffff);
    qtest_writeb(qts, CERQ, 0x40);
    g_assert_cmphex(qtest_readl(qts, ERQ), ==, 0);
    g_assert_cmphex(qtest_readl(qts, SERQ), ==, 0);
    qtest_quit(qts);
}

/* Memory to memory: one minor loop started by software */
static void test_mem_to_mem(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");
    int i;

    fill_src(qts, 64);
    tcd(qts, 0, SRC, DST, ATTR_SZ(SZ32, SZ32), 4, 4, 64, 1);
    qtest_writel(qts, SLAST(0), -64);
    qtest_writel(qts, DLAST(0), -64);
    qtest_writew(qts, CSR(0), CSR_INTMAJOR | CSR_START);
    for (i = 0; i < 64; i++) {
        g_assert_cmphex(qtest_readb(qts, DST + i), ==, 0xa0 + i);
    }
    g_assert_cmphex(qtest_readw(qts, CSR(0)), ==, CSR_DONE | CSR_INTMAJOR);
    g_assert_cmphex(qtest_readl(qts, INT), ==, 1);
    /* SLAST/DLAST restore the addresses, BITER reloads CITER */
    g_assert_cmphex(qtest_readl(qts, SADDR(0)), ==, SRC);
    g_assert_cmphex(qtest_readl(qts, DADDR(0)), ==, DST);
    g_assert_cmphex(qtest_readw(qts, CITER(0)), ==, 1);
    /* The channel interrupt reaches INTC_0: vector 53 */
    qtest_writel(qts, INTC_CPR, 0);
    qtest_writew(qts, INTC_PSR(53), 0x8000 | 1);
    g_assert_cmphex(qtest_readl(qts, INTC_IACKR), ==, 53 << 2);
    qtest_writel(qts, INTC_EOIR, 0);
    qtest_writeb(qts, CINT, 0);
    g_assert_cmphex(qtest_readl(qts, INT), ==, 0);
    qtest_writeb(qts, CDNE, 0);
    g_assert_cmphex(qtest_readw(qts, CSR(0)), ==, CSR_INTMAJOR);
    qtest_quit(qts);
}

/* Mixed sizes: byte reads, word writes; a major loop of minor loops */
static void test_major_loop(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");
    int i;

    fill_src(qts, 16);
    tcd(qts, 3, SRC, DST, ATTR_SZ(SZ8, SZ32), 1, 4, 4, 4);
    qtest_writew(qts, CSR(3), CSR_INTHALF);
    for (i = 0; i < 4; i++) {
        qtest_writeb(qts, SSRT, 3);
        g_assert_cmphex(qtest_readw(qts, CITER(3)), ==, i < 3 ? 3 - i : 4);
        /* The half-way interrupt at CITER == BITER / 2 */
        g_assert_cmphex(qtest_readl(qts, INT), ==, i >= 1 ? 8 : 0);
    }
    g_assert_cmphex(qtest_readl(qts, DST), ==, 0xa0a1a2a3);
    g_assert_cmphex(qtest_readl(qts, DST + 12), ==, 0xacadaeaf);
    g_assert_true(qtest_readw(qts, CSR(3)) & CSR_DONE);
    qtest_quit(qts);
}

/* Minor loop mapping: a source offset after each minor loop; modulo */
static void test_mloff_modulo(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    fill_src(qts, 32);
    qtest_writel(qts, CR, 0x400 | CR_EMLM);
    /* Two bytes of each 8-byte record: SMLOE, MLOFF = +6 */
    tcd(qts, 1, SRC, DST, ATTR_SZ(SZ8, SZ8), 1, 1, 0, 3);
    qtest_writel(qts, NBYTES(1), 0x80000000 | (6 << 10) | 2);
    qtest_writeb(qts, SSRT, 1);
    qtest_writeb(qts, SSRT, 1);
    qtest_writeb(qts, SSRT, 1);
    g_assert_cmphex(qtest_readw(qts, DST), ==, 0xa0a1);
    g_assert_cmphex(qtest_readw(qts, DST + 2), ==, 0xa8a9);
    g_assert_cmphex(qtest_readw(qts, DST + 4), ==, 0xb0b1);

    /* DMOD = 2: the destination wraps in a 4-byte queue */
    tcd(qts, 2, SRC, DST + 0x100, ATTR_SZ(SZ8, SZ8) | (2 << 3), 1, 1, 6, 1);
    qtest_writew(qts, CSR(2), CSR_START);
    g_assert_cmphex(qtest_readl(qts, DST + 0x100), ==, 0xa4a5a2a3);
    qtest_quit(qts);
}

/* Major loop link and minor loop link */
static void test_link(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    fill_src(qts, 8);
    /* Channel 4, two minor loops, each linking to channel 5 */
    tcd(qts, 4, SRC, DST, ATTR_SZ(SZ8, SZ8), 1, 1, 1, 2);
    qtest_writew(qts, CITER(4), ITER_ELINK | (5 << 9) | 2);
    qtest_writew(qts, BITER(4), ITER_ELINK | (5 << 9) | 2);
    /* Channel 5 links to 6 at its major loop end */
    tcd(qts, 5, SRC + 4, DST + 4, ATTR_SZ(SZ8, SZ8), 1, 1, 1, 1);
    qtest_writew(qts, CSR(5), (6 << 8) | CSR_MAJORELINK);
    tcd(qts, 6, SRC + 6, DST + 6, ATTR_SZ(SZ16, SZ16), 2, 2, 2, 1);

    qtest_writeb(qts, SSRT, 4);
    g_assert_cmphex(qtest_readb(qts, DST), ==, 0xa0);
    g_assert_cmphex(qtest_readb(qts, DST + 4), ==, 0xa4);
    g_assert_cmphex(qtest_readw(qts, DST + 6), ==, 0xa6a7);
    g_assert_true(qtest_readw(qts, CSR(6)) & CSR_DONE);
    /* The last minor loop does not link: the major loop has ended */
    qtest_writeb(qts, SSRT, 4);
    g_assert_cmphex(qtest_readb(qts, DST + 1), ==, 0xa1);
    g_assert_cmphex(qtest_readb(qts, DST + 5), ==, 0);
    g_assert_true(qtest_readw(qts, CSR(4)) & CSR_DONE);

    /* MAJORELINK cannot be written while DONE is set */
    qtest_writew(qts, CSR(6), CSR_DONE | CSR_MAJORELINK);
    g_assert_cmphex(qtest_readw(qts, CSR(6)), ==, CSR_DONE);
    qtest_quit(qts);
}

/* Scatter/gather: the next TCD comes from memory */
static void test_scatter_gather(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");
    uint32_t next = SRAM + 0x800;

    fill_src(qts, 8);
    tcd(qts, 7, SRC, DST, ATTR_SZ(SZ32, SZ32), 4, 4, 4, 1);
    qtest_writel(qts, DLAST(7), next);
    qtest_writew(qts, CSR(7), CSR_ESG);
    /* The second TCD copies the next word and starts itself */
    qtest_writel(qts, next + 0x00, SRC + 4);
    qtest_writel(qts, next + 0x04, (ATTR_SZ(SZ32, SZ32) << 16) | 4);
    qtest_writel(qts, next + 0x08, 4);
    qtest_writel(qts, next + 0x0C, 0);
    qtest_writel(qts, next + 0x10, DST + 4);
    qtest_writel(qts, next + 0x14, (1 << 16) | 4);
    qtest_writel(qts, next + 0x18, 0);
    qtest_writel(qts, next + 0x1C, (1 << 16) | CSR_START | CSR_INTMAJOR);

    qtest_writeb(qts, SSRT, 7);
    g_assert_cmphex(qtest_readl(qts, DST), ==, 0xa0a1a2a3);
    g_assert_cmphex(qtest_readl(qts, DST + 4), ==, 0xa4a5a6a7);
    g_assert_cmphex(qtest_readl(qts, INT), ==, 0x80);

    /* A DLAST_SGA not on 32 bytes: SGE */
    tcd(qts, 7, SRC, DST, ATTR_SZ(SZ32, SZ32), 4, 4, 4, 1);
    qtest_writel(qts, DLAST(7), next + 4);
    qtest_writew(qts, CSR(7), CSR_ESG | CSR_START);
    g_assert_cmphex(qtest_readl(qts, ES), ==, ES_VLD | ES_SGE | (7 << 8));
    g_assert_cmphex(qtest_readl(qts, ERR), ==, 0x80);
    qtest_quit(qts);
}

/* Configuration errors, the error interrupt and HOE */
static void test_errors(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_writeb(qts, SEEI, 9);
    tcd(qts, 9, SRC + 1, DST, ATTR_SZ(SZ32, SZ32), 4, 4, 4, 1);
    qtest_writew(qts, CSR(9), CSR_START);
    g_assert_cmphex(qtest_readl(qts, ES), ==, ES_VLD | ES_SAE | (9 << 8));
    g_assert_cmphex(qtest_readl(qts, ERR), ==, 1 << 9);
    g_assert_cmphex(qtest_readl(qts, DST), ==, 0);
    /* The combined error interrupt: vector 52 */
    qtest_writel(qts, INTC_CPR, 0);
    qtest_writew(qts, INTC_PSR(52), 0x8000 | 1);
    g_assert_cmphex(qtest_readl(qts, INTC_IACKR), ==, 52 << 2);
    qtest_writel(qts, INTC_EOIR, 0);
    qtest_writeb(qts, CERR, 9);
    g_assert_cmphex(qtest_readl(qts, ERR), ==, 0);
    g_assert_false(qtest_readl(qts, ES) & ES_VLD);

    /* CITER = 0, with HOE: NCE and HALT */
    qtest_writel(qts, CR, 0x400 | CR_HOE);
    tcd(qts, 9, SRC, DST, ATTR_SZ(SZ32, SZ32), 4, 4, 4, 0);
    qtest_writew(qts, CSR(9), CSR_START);
    g_assert_cmphex(qtest_readl(qts, ES), ==, ES_VLD | ES_NCE | (9 << 8));
    g_assert_true(qtest_readl(qts, CR) & CR_HALT);
    /* Halted: a new start waits */
    tcd(qts, 10, SRC, DST, ATTR_SZ(SZ32, SZ32), 4, 4, 4, 1);
    qtest_writew(qts, CSR(10), CSR_START);
    g_assert_cmphex(qtest_readl(qts, DST), ==, 0);
    qtest_writel(qts, CR, 0x400);
    g_assert_cmphex(qtest_readl(qts, DST), ==, 0);
    /* The halted start ran on release; run it again from the top */
    fill_src(qts, 4);
    qtest_writel(qts, SADDR(10), SRC);
    qtest_writel(qts, DADDR(10), DST);
    qtest_writew(qts, CSR(10), CSR_START);
    g_assert_cmphex(qtest_readl(qts, DST), ==, 0xa0a1a2a3);
    qtest_quit(qts);
}

/* Fixed priority: the higher CHPRI goes first; GPE on equal groups */
static void test_priority(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* Halted, two channels write the same word; the last one wins */
    qtest_writel(qts, CR, 0x400 | CR_HALT);
    qtest_writel(qts, SRC, 0x11111111);
    qtest_writel(qts, SRC + 4, 0x22222222);
    tcd(qts, 0, SRC, DST, ATTR_SZ(SZ32, SZ32), 4, 4, 4, 1);
    tcd(qts, 1, SRC + 4, DST, ATTR_SZ(SZ32, SZ32), 4, 4, 4, 1);
    qtest_writew(qts, CSR(0), CSR_START);
    qtest_writew(qts, CSR(1), CSR_START);
    /* Channel 1 (CHPRI 1) before channel 0 (CHPRI 0) */
    qtest_writel(qts, CR, 0x400);
    g_assert_cmphex(qtest_readl(qts, DST), ==, 0x11111111);

    /* Swapped priorities */
    qtest_writel(qts, CR, 0x400 | CR_HALT);
    qtest_writeb(qts, DCHPRI(0), 1);
    qtest_writeb(qts, DCHPRI(1), 0);
    tcd(qts, 0, SRC, DST, ATTR_SZ(SZ32, SZ32), 4, 4, 4, 1);
    tcd(qts, 1, SRC + 4, DST, ATTR_SZ(SZ32, SZ32), 4, 4, 4, 1);
    qtest_writew(qts, CSR(0), CSR_START);
    qtest_writew(qts, CSR(1), CSR_START);
    qtest_writel(qts, CR, 0x400);
    g_assert_cmphex(qtest_readl(qts, DST), ==, 0x22222222);

    /* Equal group priorities with both groups requesting: GPE */
    qtest_writel(qts, CR, CR_HALT);
    tcd(qts, 16, SRC, DST, ATTR_SZ(SZ32, SZ32), 4, 4, 4, 1);
    qtest_writew(qts, CSR(0), CSR_START);
    qtest_writew(qts, CSR(16), CSR_START);
    qtest_writel(qts, CR, CR_HOE);
    g_assert_cmphex(qtest_readl(qts, ES) & 0x8000c000, ==,
                    ES_VLD | 0x8000);
    g_assert_true(qtest_readl(qts, CR) & CR_HALT);
    qtest_quit(qts);
}

/* DMAMUX_1 always-on slot 28 on channel 16, run by ERQ, stopped by DREQ */
static void test_dmamux_always(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    fill_src(qts, 8);
    tcd(qts, 16, SRC, DST, ATTR_SZ(SZ16, SZ16), 2, 2, 2, 4);
    qtest_writel(qts, SLAST(16), -8);
    qtest_writew(qts, CSR(16), CSR_DREQ);
    qtest_writeb(qts, DMAMUX1, CHCFG_ENBL | 28);
    g_assert_cmphex(qtest_readb(qts, DMAMUX1), ==, CHCFG_ENBL | 28);
    g_assert_cmphex(qtest_readl(qts, HRS), ==, 0);
    qtest_writeb(qts, SERQ, 16);
    qtest_clock_step(qts, 1000);
    g_assert_cmphex(qtest_readl(qts, DST), ==, 0xa0a1a2a3);
    g_assert_cmphex(qtest_readl(qts, DST + 4), ==, 0xa4a5a6a7);
    /* DREQ cleared ERQ at the major loop end */
    g_assert_cmphex(qtest_readl(qts, ERQ), ==, 0);
    g_assert_true(qtest_readw(qts, CSR(16)) & CSR_DONE);
    g_assert_cmphex(qtest_readl(qts, SADDR(16)), ==, SRC);
    qtest_quit(qts);
}

/*
 * DSPI_2 by DMA, both ways (DMAMUX_0 slots 1 and 2, Table 7-18): channel
 * 0 feeds PUSHR from memory on TFFF, channel 1 empties POPR into memory
 * on RFDF. An n25q064 flash on PCS0 answers READ ID (0x9F) with its
 * JEDEC ID 20 BA 17.
 */
#define DSPI2       0xFBE70000
#define DSPI_MCR    (DSPI2 + 0x00)
#define DSPI_CTAR0  (DSPI2 + 0x0C)
#define DSPI_RSER   (DSPI2 + 0x30)
#define DSPI_PUSHR  (DSPI2 + 0x34)
#define DSPI_POPR   (DSPI2 + 0x38)
#define SIUL2       0xFFFC0000
#define MSCR(n)     (SIUL2 + 0x240 + 4 * (n))
#define IMCR(n)     (SIUL2 + 0xA40 + 4 * (n))

static void test_dspi(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p "
                                 "-device n25q064,bus=dspi2,cs=0");
    static const uint32_t cmd[4] = {
        0x80010000 | 0x9f, 0x80010000, 0x80010000, 0x00010000,
    };
    int i;

    for (i = 0; i < 4; i++) {
        qtest_writel(qts, SRC + 4 * i, cmd[i]);
    }
    /* PA0 SCK, PA1 SOUT, PA2 SIN, PA3 CS0 */
    qtest_writel(qts, MSCR(0), 0x02000002);
    qtest_writel(qts, MSCR(1), 0x02000002);
    qtest_writel(qts, MSCR(2), 0x00080000);
    qtest_writel(qts, IMCR(47), 2);
    qtest_writel(qts, MSCR(3), 0x02000002);
    qtest_writel(qts, DSPI_MCR, 0x80010001);
    qtest_writel(qts, DSPI_CTAR0, 7 << 27);

    /* Memory to PUSHR, four 32-bit commands, one a request */
    tcd(qts, 0, SRC, DSPI_PUSHR, ATTR_SZ(SZ32, SZ32), 4, 0, 4, 4);
    qtest_writew(qts, CSR(0), CSR_DREQ);
    /* POPR to memory, four frames */
    tcd(qts, 1, DSPI_POPR, DST, ATTR_SZ(SZ32, SZ32), 0, 4, 4, 4);
    qtest_writew(qts, CSR(1), CSR_DREQ | CSR_INTMAJOR);
    qtest_writeb(qts, DMAMUX0 + 0, CHCFG_ENBL | 1);
    qtest_writeb(qts, DMAMUX0 + 1, CHCFG_ENBL | 2);
    qtest_writel(qts, ERQ, 3);
    /* TFFF and RFDF as DMA requests */
    qtest_writel(qts, DSPI_RSER, 0x03030000);
    qtest_writel(qts, DSPI_MCR, 0x80010000);

    qtest_clock_step(qts, 30000);
    g_assert_cmphex(qtest_readl(qts, ERQ), ==, 0);
    g_assert_cmphex(qtest_readl(qts, INT), ==, 2);
    g_assert_cmphex(qtest_readl(qts, DST + 4), ==, 0x20);
    g_assert_cmphex(qtest_readl(qts, DST + 8), ==, 0xba);
    g_assert_cmphex(qtest_readl(qts, DST + 12), ==, 0x17);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/mpc5744p-edma/reset", test_reset);
    qtest_add_func("/mpc5744p-edma/set-clear", test_set_clear);
    qtest_add_func("/mpc5744p-edma/mem-to-mem", test_mem_to_mem);
    qtest_add_func("/mpc5744p-edma/major-loop", test_major_loop);
    qtest_add_func("/mpc5744p-edma/mloff-modulo", test_mloff_modulo);
    qtest_add_func("/mpc5744p-edma/link", test_link);
    qtest_add_func("/mpc5744p-edma/scatter-gather", test_scatter_gather);
    qtest_add_func("/mpc5744p-edma/errors", test_errors);
    qtest_add_func("/mpc5744p-edma/priority", test_priority);
    qtest_add_func("/mpc5744p-edma/dmamux-always", test_dmamux_always);
    qtest_add_func("/mpc5744p-edma/dspi", test_dspi);
    return g_test_run();
}
