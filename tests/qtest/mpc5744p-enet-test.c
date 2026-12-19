/*
 * qtest for the MPC5744P Ethernet MAC (ENET_0)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * D14 and Q14.
 *
 * ENET_0 is the i.MX ENET with big-endian registers and buffer
 * descriptors (MPC5744PRM chapter 53). The host side is a socket netdev
 * on one end of a socket pair; the test holds the other end.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/bswap.h"
#include "libqtest.h"

#define ENET        0xFC0B0000
#define EIR         (ENET + 0x004)
#define EIMR        (ENET + 0x008)
#define RDAR        (ENET + 0x010)
#define TDAR        (ENET + 0x014)
#define ECR         (ENET + 0x024)
#define MMFR        (ENET + 0x040)
#define MSCR        (ENET + 0x044)
#define RCR         (ENET + 0x084)
#define PALR        (ENET + 0x0E4)
#define RDSR        (ENET + 0x180)
#define TDSR        (ENET + 0x184)
#define MRBR        (ENET + 0x188)
#define ATCR        (ENET + 0x400)
#define ATVR        (ENET + 0x404)
#define ATPER       (ENET + 0x40C)
#define ATINC       (ENET + 0x414)

#define EIR_TXF     (1u << 27)
#define EIR_RXF     (1u << 25)
#define EIR_MII     (1u << 23)
#define EIR_TS_TIMER (1u << 15)
#define ATCR_EN     (1u << 0)
#define ATCR_PEREN  (1u << 4)
#define ATCR_CAPTURE (1u << 11)
#define ECR_ETHEREN (1u << 1)

/* Legacy buffer descriptor, big-endian (53.6.3 and 53.6.4) */
#define BD_E        0x8000          /* Rx empty, Tx ready */
#define BD_W        0x2000
#define BD_L        0x0800
#define BD_TC       0x0400

/* "irq-split" outputs: INTC vectors 216-219 */
#define IRQ_TIMER   0
#define IRQ_TX      1
#define IRQ_RX      2
#define IRQ_ERR     3

#define TX_BD       0x40000000
#define RX_BD       0x40000100
#define TX_BUF      0x40001000
#define RX_BUF      0x40002000
#define FRAME_LEN   64

static QTestState *enet_start(int *fd)
{
    QTestState *qts;
    int sv[2];

    g_assert_cmpint(socketpair(PF_UNIX, SOCK_STREAM, 0, sv), ==, 0);
    qts = qtest_initf("-M devkit-mpc5744p -nic socket,fd=%d", sv[1]);
    close(sv[1]);
    *fd = sv[0];
    qtest_irq_intercept_out_named(qts, "/machine/soc/enet_0", "irq-split");
    return qts;
}

static void test_registers(void)
{
    int fd;
    QTestState *qts = enet_start(&fd);

    g_assert_cmphex(qtest_readl(qts, ECR), ==, 0xF0000000);
    g_assert_cmphex(qtest_readl(qts, EIR), ==, 0);

    /* Registers are 32-bit only (53.4) */
    qtest_writel(qts, PALR, 0x12345678);
    g_assert_cmphex(qtest_readl(qts, PALR), ==, 0x12345678);
    qtest_quit(qts);
    close(fd);
}

static void test_mii(void)
{
    int fd;
    QTestState *qts = enet_start(&fd);

    qtest_writel(qts, EIMR, EIR_MII);
    qtest_writel(qts, MSCR, 0x1A);
    /* ST 01, OP read, PA 0, RA 2 (PHY identifier 1), TA 10 */
    qtest_writel(qts, MMFR, 0x60000000 | (2 << 18) | 0x20000);
    g_assert_cmphex(qtest_readl(qts, MMFR) & 0xffff, ==, 0x0007);
    g_assert_cmphex(qtest_readl(qts, EIR) & EIR_MII, ==, EIR_MII);
    g_assert_true(qtest_get_irq(qts, IRQ_ERR));
    g_assert_false(qtest_get_irq(qts, IRQ_TX));

    qtest_writel(qts, EIR, EIR_MII);
    g_assert_false(qtest_get_irq(qts, IRQ_ERR));
    qtest_quit(qts);
    close(fd);
}

static void test_tx(void)
{
    uint8_t frame[FRAME_LEN];
    uint8_t got[4 + FRAME_LEN + 4];
    uint32_t len;
    ssize_t n;
    int fd, i;
    QTestState *qts = enet_start(&fd);

    for (i = 0; i < FRAME_LEN; i++) {
        frame[i] = i < 6 ? 0xff : i;
    }
    qtest_memwrite(qts, TX_BUF, frame, sizeof(frame));
    qtest_writew(qts, TX_BD, BD_E | BD_W | BD_L | BD_TC);
    qtest_writew(qts, TX_BD + 2, FRAME_LEN);
    qtest_writel(qts, TX_BD + 4, TX_BUF);

    qtest_writel(qts, EIMR, EIR_TXF);
    qtest_writel(qts, TDSR, TX_BD);
    qtest_writel(qts, ECR, ECR_ETHEREN);
    qtest_writel(qts, TDAR, 0x01000000);

    /* Ready cleared, frame sent, TXF on the transmit vector only */
    g_assert_cmphex(qtest_readw(qts, TX_BD) & BD_E, ==, 0);
    g_assert_cmphex(qtest_readl(qts, EIR) & EIR_TXF, ==, EIR_TXF);
    g_assert_true(qtest_get_irq(qts, IRQ_TX));
    g_assert_false(qtest_get_irq(qts, IRQ_RX));

    n = recv(fd, got, 4, MSG_WAITALL);
    g_assert_cmpint(n, ==, 4);
    len = ldl_be_p(got);
    g_assert_cmpuint(len, >=, FRAME_LEN);
    g_assert_cmpuint(len, <=, sizeof(got) - 4);
    n = recv(fd, got + 4, len, MSG_WAITALL);
    g_assert_cmpint(n, ==, len);
    g_assert_cmpmem(got + 4, FRAME_LEN, frame, FRAME_LEN);
    qtest_quit(qts);
    close(fd);
}

static void test_rx(void)
{
    uint8_t pkt[4 + FRAME_LEN];
    uint8_t buf[FRAME_LEN];
    gint64 end;
    int fd, i;
    QTestState *qts = enet_start(&fd);

    qtest_writew(qts, RX_BD, BD_E | BD_W);
    qtest_writew(qts, RX_BD + 2, 0);
    qtest_writel(qts, RX_BD + 4, RX_BUF);
    qtest_writel(qts, EIMR, EIR_RXF);
    qtest_writel(qts, MRBR, 1536);
    qtest_writel(qts, RDSR, RX_BD);
    qtest_writel(qts, ECR, ECR_ETHEREN);
    qtest_writel(qts, RDAR, 0x01000000);

    stl_be_p(pkt, FRAME_LEN);
    for (i = 0; i < FRAME_LEN; i++) {
        pkt[4 + i] = i < 6 ? 0xff : 0x80 + i;
    }
    g_assert_cmpint(send(fd, pkt, sizeof(pkt), 0), ==, sizeof(pkt));

    end = g_get_monotonic_time() + 5 * G_TIME_SPAN_SECOND;
    while (!(qtest_readl(qts, EIR) & EIR_RXF) &&
           g_get_monotonic_time() < end) {
        qtest_clock_step(qts, 1000);
    }
    g_assert_cmphex(qtest_readl(qts, EIR) & EIR_RXF, ==, EIR_RXF);
    g_assert_true(qtest_get_irq(qts, IRQ_RX));
    g_assert_false(qtest_get_irq(qts, IRQ_TX));

    /* Empty cleared, last set; the length counts the CRC */
    g_assert_cmphex(qtest_readw(qts, RX_BD) & (BD_E | BD_L), ==, BD_L);
    g_assert_cmpuint(qtest_readw(qts, RX_BD + 2), ==, FRAME_LEN + 4);
    qtest_memread(qts, RX_BUF, buf, sizeof(buf));
    g_assert_cmpmem(buf, sizeof(buf), pkt + 4, FRAME_LEN);
    qtest_quit(qts);
    close(fd);
}

/*
 * The 1588 timer counts ATINC ns per ENET_TIME_CLK cycle, IRCOSC (16 MHz)
 * in this model until MC_CGM provides the clock, and wraps at ATPER.
 */
static void test_ptp_timer(void)
{
    int fd;
    QTestState *qts = enet_start(&fd);
    uint32_t v;

    qtest_writel(qts, ATINC, 62);
    qtest_writel(qts, ATPER, 1000000);
    qtest_writel(qts, EIMR, EIR_TS_TIMER);
    qtest_writel(qts, ATCR, ATCR_EN | ATCR_PEREN);

    /* 500 us: 8000 cycles of 62 ns */
    qtest_clock_step(qts, 500000);
    qtest_writel(qts, ATCR, ATCR_EN | ATCR_PEREN | ATCR_CAPTURE);
    v = qtest_readl(qts, ATVR);
    g_assert_cmpuint(v, ==, 8000 * 62);
    g_assert_cmphex(qtest_readl(qts, ATCR) & ATCR_CAPTURE, ==, 0);
    g_assert_false(qtest_get_irq(qts, IRQ_TIMER));

    /* The wrap at 1000000 ns of count, after 16130 cycles */
    qtest_clock_step(qts, 510000);
    g_assert_cmphex(qtest_readl(qts, EIR) & EIR_TS_TIMER, ==, EIR_TS_TIMER);
    g_assert_true(qtest_get_irq(qts, IRQ_TIMER));
    qtest_writel(qts, ATCR, ATCR_EN | ATCR_PEREN | ATCR_CAPTURE);
    g_assert_cmpuint(qtest_readl(qts, ATVR), <, 62 * 200);
    qtest_quit(qts);
    close(fd);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("mpc5744p-enet/registers", test_registers);
    qtest_add_func("mpc5744p-enet/mii", test_mii);
    qtest_add_func("mpc5744p-enet/tx", test_tx);
    qtest_add_func("mpc5744p-enet/rx", test_rx);
    qtest_add_func("mpc5744p-enet/ptp-timer", test_ptp_timer);

    return g_test_run();
}
