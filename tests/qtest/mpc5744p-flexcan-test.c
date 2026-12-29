/*
 * qtest for the MPC5744P FlexCAN (CAN_0, CAN_1)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU. Plan: plans/qemu-mpc5744p.md, T4.
 *
 * Expected values come from MPC5744PRM Rev. 6 chapter 37 (modes, message
 * buffer codes, receive masks, flags). CAN_0 and CAN_1 share one can-bus.
 * The machine has no boot image: it stays in static mode with the core
 * halted, which these registers do not depend on. The candump log is the
 * can-host-candump host endpoint (can-utils candump -l). For
 * can-host-socketcand the test is the socketcand server.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/sockets.h"
#include "libqtest.h"
#include "qobject/qdict.h"
#include "hw/net/can_bit.h"

#define CAN0        0xFFEC0000
#define CAN1        0xFFEC4000
#define MCR         0x00
#define CTRL1       0x04
#define TIMER       0x08
#define ESR1        0x20
#define RXMGMASK    0x10
#define RX14MASK    0x14
#define IMASK1      0x28
#define IFLAG1      0x30
#define MB_CS(n)    (0x80 + 16 * (n))
#define MB_ID(n)    (0x84 + 16 * (n))
#define MB_D0(n)    (0x88 + 16 * (n))
#define MB_D1(n)    (0x8C + 16 * (n))
#define RXIMR(n)    (0x880 + 4 * (n))

#define MCR_RESET   0xD890000F
#define MCR_MDIS    0x80000000
#define MCR_FRZ     0x40000000
#define MCR_HALT    0x10000000
#define MCR_NOTRDY  0x08000000
#define MCR_SOFTRST 0x02000000
#define MCR_FRZACK  0x01000000
#define MCR_LPMACK  0x00100000
#define MCR_SRXDIS  0x00020000
#define MCR_IRMQ    0x00010000
#define MCR_RUN     0x0000003F      /* 64 buffers */

#define CODE(cs)    (((cs) >> 24) & 0xf)
#define DLC(cs)     (((cs) >> 16) & 0xf)
#define CS(code, dlc) (((code) << 24) | ((dlc) << 16))
#define CS_SRR      0x00400000
#define CS_IDE      0x00200000
#define CS_RTR      0x00100000
#define RX_EMPTY    0x4
#define RX_FULL     0x2
#define RX_OVERRUN  0x6
#define TX_INACTIVE 0x8
#define TX_DATA     0xc
#define STD(id)     ((uint32_t)(id) << 18)

/*
 * The pins of CAN_0 and CAN_1 (MPC5744PRM Table 4-7): CAN0 TXD on PB0
 * (MSCR16 SSS 1), RXD from PB1 (IMCR32 SSS 2); CAN1 TXD on PA14 (MSCR14
 * SSS 1), RXD from PA15 (IMCR33 SSS 1)
 */
#define SIUL2_PATH  "/machine/soc/siul2"
#define SIUL2       0xFFFC0000
#define MSCR(n)     (SIUL2 + 0x240 + 4 * (n))
#define IMCR(n)     (SIUL2 + 0xA40 + 4 * (n))
#define MSCR_OBE    0x02000000
#define MSCR_IBE    0x00080000
#define CAN0_TXD    16
#define CAN0_RXD    17
#define CAN1_TXD    14
#define CAN1_RXD    15
/* pad-drive (hw/gpio/mpc57xx_siul2.h): a module drives the pad high */
#define DRIVE_HIGH      0x02
#define DRIVE_MODULE    0x80

/* Interrupt output of the buffers 4-7 (after error, bus off, 0-3) */
#define IRQ_MB4_7   3

static void mux_can0(QTestState *qts, bool tx, bool rx)
{
    qtest_writel(qts, MSCR(CAN0_TXD), tx ? MSCR_OBE | 1 : 0);
    qtest_writel(qts, MSCR(CAN0_RXD), MSCR_IBE);
    qtest_writel(qts, IMCR(32), rx ? 2 : 0);
}

static void mux_can1(QTestState *qts, bool tx, bool rx)
{
    qtest_writel(qts, MSCR(CAN1_TXD), tx ? MSCR_OBE | 1 : 0);
    qtest_writel(qts, MSCR(CAN1_RXD), MSCR_IBE);
    qtest_writel(qts, IMCR(33), rx ? 1 : 0);
}

static QTestState *can_start_unrouted(void)
{
    QTestState *qts = qtest_init("-object can-bus,id=bus "
                                 "-M devkit-mpc5744p,canbus0=bus,canbus1=bus");

    qtest_irq_intercept_out_named(qts, "/machine/soc/can_1", "sysbus-irq");
    return qts;
}

static QTestState *can_start(void)
{
    QTestState *qts = can_start_unrouted();

    mux_can0(qts, true, true);
    mux_can1(qts, true, true);
    return qts;
}

static int pad_drive(QTestState *qts, int pad)
{
    g_autofree char *prop = g_strdup_printf("drive[%d]", pad);
    QDict *rsp = qtest_qmp(qts, "{ 'execute': 'qom-get', 'arguments': "
                           "{ 'path': %s, 'property': %s } }",
                           SIUL2_PATH, prop);
    int val = qdict_get_int(rsp, "return");

    qobject_unref(rsp);
    return val;
}

static uint32_t rd(QTestState *qts, uint32_t can, uint32_t reg)
{
    return qtest_readl(qts, can + reg);
}

static void wr(QTestState *qts, uint32_t can, uint32_t reg, uint32_t val)
{
    qtest_writel(qts, can + reg, val);
}

/* Send from buffer @mb of @can */
static void can_send(QTestState *qts, uint32_t can, int mb, uint32_t cs_flags,
                 uint32_t id, int dlc, uint32_t d0, uint32_t d1)
{
    wr(qts, can, MB_ID(mb), id);
    wr(qts, can, MB_D0(mb), d0);
    wr(qts, can, MB_D1(mb), d1);
    wr(qts, can, MB_CS(mb), CS(TX_DATA, dlc) | cs_flags);
}

static void test_modes(void)
{
    QTestState *qts = can_start();

    g_assert_cmphex(rd(qts, CAN0, MCR), ==, MCR_RESET);
    g_assert_cmphex(rd(qts, CAN0, RXMGMASK), ==, 0xFFFFFFFF);

    /* Enabled, with FRZ and HALT still set: freeze mode */
    wr(qts, CAN0, MCR, MCR_RESET & ~MCR_MDIS);
    g_assert_cmphex(rd(qts, CAN0, MCR) &
                    (MCR_MDIS | MCR_LPMACK | MCR_FRZACK | MCR_NOTRDY), ==,
                    MCR_FRZACK | MCR_NOTRDY);

    wr(qts, CAN0, MCR, MCR_RUN);
    g_assert_cmphex(rd(qts, CAN0, MCR), ==, MCR_RUN);

    wr(qts, CAN0, MCR, MCR_RUN | MCR_FRZ | MCR_HALT);
    g_assert_cmphex(rd(qts, CAN0, MCR), ==,
                    MCR_RUN | MCR_FRZ | MCR_HALT | MCR_FRZACK | MCR_NOTRDY);

    wr(qts, CAN0, MCR, MCR_RUN | MCR_MDIS);
    g_assert_cmphex(rd(qts, CAN0, MCR), ==,
                    MCR_RUN | MCR_MDIS | MCR_LPMACK | MCR_NOTRDY);

    /* Soft reset: MCR back to reset, the masks and buffers stay */
    wr(qts, CAN0, RXMGMASK, 0x12345678);
    wr(qts, CAN0, MB_ID(3), STD(0x55));
    wr(qts, CAN0, IMASK1, 0xFF);
    wr(qts, CAN0, MCR, MCR_SOFTRST);
    g_assert_cmphex(rd(qts, CAN0, MCR), ==, MCR_RESET);
    g_assert_cmphex(rd(qts, CAN0, IMASK1), ==, 0);
    g_assert_cmphex(rd(qts, CAN0, RXMGMASK), ==, 0x12345678);
    g_assert_cmphex(rd(qts, CAN0, MB_ID(3)), ==, STD(0x55));
    qtest_quit(qts);
}

static void test_transfer(void)
{
    QTestState *qts = can_start();
    uint32_t cs;

    wr(qts, CAN1, MB_ID(4), STD(0x123));
    wr(qts, CAN1, MB_CS(4), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MB_ID(5), STD(0x124));
    wr(qts, CAN1, MB_CS(5), CS(RX_EMPTY, 0));
    wr(qts, CAN1, IMASK1, 1 << 4);
    wr(qts, CAN1, MCR, MCR_RUN);
    wr(qts, CAN0, MCR, MCR_RUN);

    can_send(qts, CAN0, 0, 0, STD(0x123), 8, 0x11223344, 0x55667788);

    /* The sender: buffer inactive again, its flag set */
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_INACTIVE);
    g_assert_cmphex(rd(qts, CAN0, IFLAG1), ==, 1 << 0);

    /* The receiver: only the buffer with this identifier */
    cs = rd(qts, CAN1, MB_CS(4));
    g_assert_cmphex(CODE(cs), ==, RX_FULL);
    g_assert_cmphex(DLC(cs), ==, 8);
    g_assert_cmphex(rd(qts, CAN1, MB_ID(4)), ==, STD(0x123));
    g_assert_cmphex(rd(qts, CAN1, MB_D0(4)), ==, 0x11223344);
    g_assert_cmphex(rd(qts, CAN1, MB_D1(4)), ==, 0x55667788);
    g_assert_cmphex(CODE(rd(qts, CAN1, MB_CS(5))), ==, RX_EMPTY);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, 1 << 4);
    g_assert_true(qtest_get_irq(qts, IRQ_MB4_7));

    /* Data bytes are in bus order from the first byte of the word */
    g_assert_cmphex(qtest_readb(qts, CAN1 + MB_D0(4)), ==, 0x11);
    g_assert_cmphex(qtest_readb(qts, CAN1 + MB_D1(4) + 3), ==, 0x88);

    /*
     * The C/S read above locked the buffer; reading the timer unlocks it,
     * serviced. Two more frames: the first finds it serviced and leaves it
     * full, the second overruns it.
     */
    rd(qts, CAN1, TIMER);
    can_send(qts, CAN0, 0, 0, STD(0x123), 1, 0x99000000, 0);
    can_send(qts, CAN0, 0, 0, STD(0x123), 2, 0xAABB0000, 0);
    cs = rd(qts, CAN1, MB_CS(4));
    g_assert_cmphex(CODE(cs), ==, RX_OVERRUN);
    g_assert_cmphex(DLC(cs), ==, 2);
    g_assert_cmphex(rd(qts, CAN1, MB_D0(4)), ==, 0xAABB0000);
    rd(qts, CAN1, TIMER);

    /* An identifier no buffer has is dropped */
    wr(qts, CAN1, IFLAG1, 1 << 4);
    can_send(qts, CAN0, 0, 0, STD(0x321), 1, 0, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, 0);
    qtest_quit(qts);
}

static void test_flags(void)
{
    QTestState *qts = can_start();

    wr(qts, CAN1, MB_ID(4), STD(0x10));
    wr(qts, CAN1, MB_CS(4), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MB_ID(9), STD(0x11));
    wr(qts, CAN1, MB_CS(9), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MCR, MCR_RUN);
    wr(qts, CAN0, MCR, MCR_RUN);

    can_send(qts, CAN0, 0, 0, STD(0x10), 0, 0, 0);
    can_send(qts, CAN0, 0, 0, STD(0x11), 0, 0, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, (1 << 4) | (1 << 9));

    /* Masked: no interrupt until IMASK1 has the bit */
    g_assert_false(qtest_get_irq(qts, IRQ_MB4_7));
    wr(qts, CAN1, IMASK1, 1 << 4);
    g_assert_true(qtest_get_irq(qts, IRQ_MB4_7));

    /* Writing 0 clears nothing; a byte write clears in its byte only */
    wr(qts, CAN1, IFLAG1, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, (1 << 4) | (1 << 9));
    qtest_writeb(qts, CAN1 + IFLAG1 + 3, 1 << 4);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, 1 << 9);
    g_assert_false(qtest_get_irq(qts, IRQ_MB4_7));
    qtest_quit(qts);
}

static void test_masks(void)
{
    QTestState *qts = can_start();

    /* The global mask leaves the low four identifier bits out */
    wr(qts, CAN1, RXMGMASK, STD(0x7F0));
    wr(qts, CAN1, MB_ID(4), STD(0x200));
    wr(qts, CAN1, MB_CS(4), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MCR, MCR_RUN);
    wr(qts, CAN0, MCR, MCR_RUN);

    can_send(qts, CAN0, 0, 0, STD(0x210), 0, 0, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, 0);
    can_send(qts, CAN0, 0, 0, STD(0x20A), 0, 0, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, 1 << 4);
    /* The buffer shows the identifier that came */
    g_assert_cmphex(rd(qts, CAN1, MB_ID(4)), ==, STD(0x20A));

    /* Buffer 14 has a mask of its own */
    wr(qts, CAN1, MCR, MCR_RUN | MCR_FRZ | MCR_HALT);
    wr(qts, CAN1, IFLAG1, 0xFFFFFFFF);
    wr(qts, CAN1, MB_CS(4), 0);
    wr(qts, CAN1, RX14MASK, 0);
    wr(qts, CAN1, MB_ID(14), STD(0x001));
    wr(qts, CAN1, MB_CS(14), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MCR, MCR_RUN);
    can_send(qts, CAN0, 0, 0, STD(0x555), 0, 0, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, 1 << 14);

    /* MCR[IRMQ]: one mask per buffer */
    wr(qts, CAN1, MCR, MCR_RUN | MCR_FRZ | MCR_HALT);
    wr(qts, CAN1, IFLAG1, 0xFFFFFFFF);
    wr(qts, CAN1, MB_CS(14), 0);
    wr(qts, CAN1, RXIMR(6), STD(0x700));
    wr(qts, CAN1, MB_ID(6), STD(0x300));
    wr(qts, CAN1, MB_CS(6), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MCR, MCR_RUN | MCR_IRMQ);
    can_send(qts, CAN0, 0, 0, STD(0x3FF), 0, 0, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, 1 << 6);
    qtest_quit(qts);
}

/*
 * MPC5744PRM 45.4.6.3 and Table 45-6: a frame into a full buffer that has
 * been read and unlocked keeps it full; one into a locked buffer waits
 * for the unlock; with IRMQ an earlier serviced buffer wins over a later
 * empty one (45.4.4)
 */
static void test_lock(void)
{
    QTestState *qts = can_start();
    uint32_t cs;

    wr(qts, CAN1, RXIMR(4), STD(0x7FF));
    wr(qts, CAN1, MB_ID(4), STD(0x0C0));
    wr(qts, CAN1, MB_CS(4), CS(RX_EMPTY, 0));
    wr(qts, CAN1, RXIMR(5), STD(0x7FF));
    wr(qts, CAN1, MB_ID(5), STD(0x0C0));
    wr(qts, CAN1, MB_CS(5), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MCR, MCR_RUN | MCR_IRMQ);
    wr(qts, CAN0, MCR, MCR_RUN);

    /* Into buffer 4, then serviced: read C/S, data, timer; clear flag */
    can_send(qts, CAN0, 0, 0, STD(0x0C0), 1, 0x01000000, 0);
    g_assert_cmphex(CODE(rd(qts, CAN1, MB_CS(4))), ==, RX_FULL);
    g_assert_cmphex(rd(qts, CAN1, MB_D0(4)), ==, 0x01000000);
    rd(qts, CAN1, TIMER);
    wr(qts, CAN1, IFLAG1, 1 << 4);

    /* Buffer 4 is free to receive again and comes before empty 5 */
    can_send(qts, CAN0, 0, 0, STD(0x0C0), 1, 0x02000000, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, 1 << 4);
    cs = rd(qts, CAN1, MB_CS(4));
    g_assert_cmphex(CODE(cs), ==, RX_FULL);
    g_assert_cmphex(CODE(rd(qts, CAN1, MB_CS(5))), ==, RX_EMPTY);

    /*
     * Reading C/S of 5 unlocked 4, serviced: the next frame goes to 4
     * again, the one after to 5. Lock 5: with neither free, the next
     * frame is for the last match, 5, and waits in the SMB
     */
    can_send(qts, CAN0, 0, 0, STD(0x0C0), 1, 0x03000000, 0);
    can_send(qts, CAN0, 0, 0, STD(0x0C0), 1, 0x04000000, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, (1 << 4) | (1 << 5));
    g_assert_cmphex(CODE(rd(qts, CAN1, MB_CS(5))), ==, RX_FULL);
    can_send(qts, CAN0, 0, 0, STD(0x0C0), 1, 0x05000000, 0);
    g_assert_cmphex(rd(qts, CAN1, MB_D0(5)), ==, 0x04000000);
    g_assert_cmphex(CODE(rd(qts, CAN1, MB_CS(5))), ==, RX_FULL);

    /* The unlock moves it in; 5 was serviced, so it stays full */
    rd(qts, CAN1, TIMER);
    g_assert_cmphex(CODE(rd(qts, CAN1, MB_CS(5))), ==, RX_FULL);
    g_assert_cmphex(rd(qts, CAN1, MB_D0(5)), ==, 0x05000000);
    qtest_quit(qts);
}

static void test_extended_id(void)
{
    QTestState *qts = can_start();
    uint32_t cs;

    wr(qts, CAN1, MB_ID(4), 0x1ABCDEF0);
    wr(qts, CAN1, MB_CS(4), CS(RX_EMPTY, 0) | CS_IDE);
    /* Same 29 bits as a standard buffer would hold: must not match */
    wr(qts, CAN1, MB_ID(5), 0x1ABCDEF0);
    wr(qts, CAN1, MB_CS(5), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MCR, MCR_RUN);
    wr(qts, CAN0, MCR, MCR_RUN);

    can_send(qts, CAN0, 0, CS_IDE | CS_SRR, 0x1ABCDEF0, 3, 0x01020300, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, 1 << 4);
    cs = rd(qts, CAN1, MB_CS(4));
    g_assert_cmphex(CODE(cs), ==, RX_FULL);
    g_assert_cmphex(cs & (CS_IDE | CS_SRR), ==, CS_IDE | CS_SRR);
    g_assert_cmphex(DLC(cs), ==, 3);
    g_assert_cmphex(rd(qts, CAN1, MB_ID(4)), ==, 0x1ABCDEF0);
    g_assert_cmphex(rd(qts, CAN1, MB_D0(4)), ==, 0x01020300);
    qtest_quit(qts);
}

static void test_send_after_freeze(void)
{
    QTestState *qts = can_start();

    wr(qts, CAN1, MB_ID(4), STD(0x40));
    wr(qts, CAN1, MB_CS(4), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MCR, MCR_RUN);

    /* CAN_0 is in freeze mode: the frame waits */
    wr(qts, CAN0, MCR, MCR_RUN | MCR_FRZ | MCR_HALT);
    can_send(qts, CAN0, 2, 0, STD(0x40), 1, 0x99000000, 0);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(2))), ==, TX_DATA);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, 0);

    wr(qts, CAN0, MCR, MCR_RUN);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(2))), ==, TX_INACTIVE);
    g_assert_cmphex(rd(qts, CAN0, IFLAG1), ==, 1 << 2);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, 1 << 4);

    /* A receiver in freeze mode takes nothing */
    wr(qts, CAN1, IFLAG1, 1 << 4);
    wr(qts, CAN1, MB_CS(4), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MCR, MCR_RUN | MCR_FRZ | MCR_HALT);
    can_send(qts, CAN0, 2, 0, STD(0x40), 1, 0, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, 0);
    qtest_quit(qts);
}

static void test_self_reception(void)
{
    QTestState *qts = can_start();

    wr(qts, CAN0, MB_ID(8), STD(0x77));
    wr(qts, CAN0, MB_CS(8), CS(RX_EMPTY, 0));
    wr(qts, CAN0, MCR, MCR_RUN);
    can_send(qts, CAN0, 0, 0, STD(0x77), 1, 0x42000000, 0);
    g_assert_cmphex(rd(qts, CAN0, IFLAG1), ==, (1 << 0) | (1 << 8));
    g_assert_cmphex(rd(qts, CAN0, MB_D0(8)), ==, 0x42000000);

    wr(qts, CAN0, IFLAG1, 0xFFFFFFFF);
    wr(qts, CAN0, MB_CS(8), CS(RX_EMPTY, 0));
    wr(qts, CAN0, MCR, MCR_RUN | MCR_FRZ | MCR_HALT);
    wr(qts, CAN0, MCR, MCR_RUN | MCR_SRXDIS);
    can_send(qts, CAN0, 0, 0, STD(0x77), 1, 0, 0);
    g_assert_cmphex(rd(qts, CAN0, IFLAG1), ==, 1 << 0);
    qtest_quit(qts);
}

/*
 * can-host-candump writes candump -l lines. The default interface name
 * is can0; if= selects another. No receive buffer is armed: the log is
 * the bus, not what a controller accepts.
 */
static void assert_candump_line(const char *line, const char *iface,
                                const char *frame, long long *prev_us)
{
    const char *dot, *paren, *sp;
    char got_if[32];
    long long sec, usec, stamp;
    int n;

    g_assert_nonnull(line);
    g_assert_cmpint(line[0], ==, '(');
    dot = strchr(line, '.');
    paren = dot ? strchr(dot, ')') : NULL;
    g_assert_nonnull(dot);
    g_assert_nonnull(paren);
    g_assert_cmpint(dot - (line + 1), ==, 10);
    g_assert_cmpint(paren - (dot + 1), ==, 6);

    n = sscanf(line, "(%lld.%lld) %31s", &sec, &usec, got_if);
    g_assert_cmpint(n, ==, 3);
    g_assert_cmpint(usec, >=, 0);
    g_assert_cmpint(usec, <=, 999999);
    g_assert_cmpstr(got_if, ==, iface);

    sp = strrchr(line, ' ');
    g_assert_nonnull(sp);
    g_assert_cmpstr(sp + 1, ==, frame);

    stamp = sec * 1000000 + usec;
    g_assert_cmpint(stamp, >=, *prev_us);
    *prev_us = stamp;
}

static void assert_candump_file(const char *path, const char *iface,
                                const char *const *frames, int nframes)
{
    g_autofree char *contents = NULL;
    g_auto(GStrv) lines = NULL;
    GError *err = NULL;
    long long prev_us = -1;
    int i;

    g_assert_true(g_file_get_contents(path, &contents, NULL, &err));
    g_assert_no_error(err);
    lines = g_strsplit(contents, "\n", -1);
    /* A trailing newline produces one empty string after the last frame. */
    g_assert_cmpint(g_strv_length(lines), ==, nframes + 1);
    g_assert_cmpstr(lines[nframes], ==, "");
    for (i = 0; i < nframes; i++) {
        assert_candump_line(lines[i], iface, frames[i], &prev_us);
    }
}

static void test_candump_log(void)
{
    g_autofree char *path_a = g_strdup_printf("%s/qemu-candump-%u-a.log",
                                              g_get_tmp_dir(),
                                              (unsigned)getpid());
    g_autofree char *path_b = g_strdup_printf("%s/qemu-candump-%u-b.log",
                                              g_get_tmp_dir(),
                                              (unsigned)getpid());
    g_autofree char *args = g_strdup_printf(
        "-object can-bus,id=bus "
        "-object can-host-candump,id=loga,canbus=bus,file=%s "
        "-object can-host-candump,id=logb,canbus=bus,file=%s,if=vcan0 "
        "-M devkit-mpc5744p,canbus0=bus",
        path_a, path_b);
    static const char *frames[] = {
        "000#",
        "005#ABCD",
        "123#1122334455667788",
        "010#R",
        "011#R4",
        "1ABCDEF0#010203",
    };
    QTestState *qts;

    g_unlink(path_a);
    g_unlink(path_b);
    qts = qtest_init(args);
    mux_can0(qts, true, true);
    wr(qts, CAN0, MCR, MCR_RUN);
    can_send(qts, CAN0, 0, 0, STD(0x000), 0, 0, 0);
    can_send(qts, CAN0, 0, 0, STD(0x005), 2, 0xABCD0000, 0);
    can_send(qts, CAN0, 0, 0, STD(0x123), 8, 0x11223344, 0x55667788);
    can_send(qts, CAN0, 0, CS_RTR, STD(0x010), 0, 0, 0);
    can_send(qts, CAN0, 0, CS_RTR, STD(0x011), 4, 0, 0);
    can_send(qts, CAN0, 0, CS_IDE | CS_SRR, 0x1ABCDEF0, 3, 0x01020300, 0);
    qtest_quit(qts);

    assert_candump_file(path_a, "can0", frames, G_N_ELEMENTS(frames));
    assert_candump_file(path_b, "vcan0", frames, G_N_ELEMENTS(frames));
    g_unlink(path_a);
    g_unlink(path_b);
}

/* The next command up to its '>', without what is before the '<' */
static char *socketcand_command(int fd)
{
    GString *text = g_string_new(NULL);
    char ch;

    do {
        g_assert_cmpint(recv(fd, &ch, 1, 0), ==, 1);
        g_string_append_c(text, ch);
    } while (ch != '>');
    return g_string_free(text, FALSE);
}

static void socketcand_say(int fd, const char *text)
{
    g_assert_cmpint(qemu_send_full(fd, text, strlen(text)), ==,
                    strlen(text));
}

static void assert_socketcand_command(int fd, const char *expected)
{
    g_autofree char *text = socketcand_command(fd);

    g_assert_cmpstr(text, ==, expected);
}

/* The opening, in a thread: QEMU does it before qtest_init() returns */
static gpointer socketcand_open(gpointer opaque)
{
    int fd = qemu_accept(GPOINTER_TO_INT(opaque), NULL, NULL);

    g_assert_cmpint(fd, >=, 0);
    socket_set_nodelay(fd);
    socketcand_say(fd, "< hi >");
    assert_socketcand_command(fd, "< open vcan3 >");
    socketcand_say(fd, "< ok >");
    assert_socketcand_command(fd, "< rawmode >");
    socketcand_say(fd, "< ok >");
    return GINT_TO_POINTER(fd);
}

/* The frame arrives through the main loop: wait for its flags */
static void wait_iflag1(QTestState *qts, uint32_t can, uint32_t flags)
{
    int i;

    for (i = 0; i < 1000 && rd(qts, can, IFLAG1) != flags; i++) {
        g_usleep(10 * 1000);
    }
    g_assert_cmphex(rd(qts, can, IFLAG1), ==, flags);
}

static void test_socketcand(void)
{
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = htonl(INADDR_LOOPBACK),
    };
    socklen_t len = sizeof(addr);
    g_autofree char *args = NULL;
    QTestState *qts;
    GThread *server;
    uint32_t cs;
    int listener, fd;

    g_assert_cmpint(socket_init(), ==, 0);
    listener = qemu_socket(AF_INET, SOCK_STREAM, 0);
    g_assert_cmpint(listener, >=, 0);
    g_assert_cmpint(bind(listener, (struct sockaddr *)&addr, len), ==, 0);
    g_assert_cmpint(listen(listener, 1), ==, 0);
    g_assert_cmpint(getsockname(listener, (struct sockaddr *)&addr, &len),
                    ==, 0);
    server = g_thread_new("socketcand", socketcand_open,
                          GINT_TO_POINTER(listener));
    args = g_strdup_printf("-object can-bus,id=bus "
                           "-object can-host-socketcand,id=host,canbus=bus,"
                           "if=vcan3,port=%u "
                           "-M devkit-mpc5744p,canbus0=bus",
                           ntohs(addr.sin_port));
    qts = qtest_init(args);
    fd = GPOINTER_TO_INT(g_thread_join(server));
    close(listener);

    mux_can0(qts, true, true);
    wr(qts, CAN0, MB_ID(8), STD(0x7E0));
    wr(qts, CAN0, MB_CS(8), CS(RX_EMPTY, 0));
    wr(qts, CAN0, MB_ID(9), 0x1ABCDEF0);
    wr(qts, CAN0, MB_CS(9), CS(RX_EMPTY, 0) | CS_IDE);
    wr(qts, CAN0, MB_ID(10), STD(0x001));
    wr(qts, CAN0, MB_CS(10), CS(RX_EMPTY, 0));
    wr(qts, CAN0, MCR, MCR_RUN);

    /* To the host. The remote frame has no command and is left out. */
    can_send(qts, CAN0, 0, 0, STD(0x005), 0, 0, 0);
    can_send(qts, CAN0, 0, CS_RTR, STD(0x010), 0, 0, 0);
    can_send(qts, CAN0, 0, 0, STD(0x7E1), 8, 0x11223344, 0x55667788);
    can_send(qts, CAN0, 0, CS_IDE | CS_SRR, 0x00000123, 3, 0x0102FF00, 0);
    assert_socketcand_command(fd, "< send 005 0 >");
    assert_socketcand_command(fd, "< send 7E1 8 11 22 33 44 55 66 77 88 >");
    assert_socketcand_command(fd, "< send 00000123 3 01 02 FF >");
    wr(qts, CAN0, IFLAG1, 0xFFFFFFFF);

    /*
     * From the host: what is no data frame is skipped, and an element may
     * come in pieces. The last frame is empty.
     */
    socketcand_say(fd, "< echo >< frame 7E0 23.424242 0102030405060708F9 >"
                       "< frame 7E0 23.424242 FF00 >< frame 1ABCDEF0 23.4");
    wait_iflag1(qts, CAN0, 1 << 8);
    socketcand_say(fd, "24242 A1 B2 C3 >< frame 001 23.424242  >");
    wait_iflag1(qts, CAN0, (1 << 8) | (1 << 9) | (1 << 10));
    cs = rd(qts, CAN0, MB_CS(8));
    g_assert_cmphex(CODE(cs), ==, RX_FULL);
    g_assert_cmphex(DLC(cs), ==, 2);
    g_assert_cmphex(rd(qts, CAN0, MB_D0(8)) >> 16, ==, 0xFF00);
    cs = rd(qts, CAN0, MB_CS(9));
    g_assert_cmphex(CODE(cs), ==, RX_FULL);
    g_assert_cmphex(DLC(cs), ==, 3);
    g_assert_cmphex(rd(qts, CAN0, MB_D0(9)) >> 8, ==, 0xA1B2C3);
    cs = rd(qts, CAN0, MB_CS(10));
    g_assert_cmphex(CODE(cs), ==, RX_FULL);
    g_assert_cmphex(DLC(cs), ==, 0);

    /* Without the server the guest runs on, on a bus of its own */
    close(fd);
    g_usleep(50 * 1000);
    wr(qts, CAN0, IFLAG1, 0xFFFFFFFF);
    can_send(qts, CAN0, 0, 0, STD(0x005), 1, 0, 0);
    can_send(qts, CAN0, 1, 0, STD(0x005), 1, 0, 0);
    g_assert_cmphex(rd(qts, CAN0, IFLAG1) & 3, ==, 3);
    qtest_quit(qts);
}

/*
 * canbus0=vcan3 is a bus joined to the interface vcan3, and canbus1=vcan3
 * is the same bus: the server sees one client, and CAN_1 hears CAN_0.
 *
 * This needs a host without SocketCAN, where the server is the one of
 * vcan-gateway, so its port must be free.
 */
static void test_ifname(void)
{
#ifdef CONFIG_LINUX
    g_test_skip("the endpoint is SocketCAN, which needs an interface");
#else
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(29537),
        .sin_addr.s_addr = htonl(INADDR_LOOPBACK),
    };
    QTestState *qts;
    GThread *server;
    int listener, fd;

    g_assert_cmpint(socket_init(), ==, 0);
    listener = qemu_socket(AF_INET, SOCK_STREAM, 0);
    g_assert_cmpint(listener, >=, 0);
    if (bind(listener, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(listener);
        g_test_skip("port 29537 is in use, by vcan-gateway?");
        return;
    }
    g_assert_cmpint(listen(listener, 1), ==, 0);
    server = g_thread_new("socketcand", socketcand_open,
                          GINT_TO_POINTER(listener));
    qts = qtest_init("-M devkit-mpc5744p,canbus0=vcan3,canbus1=vcan3");
    fd = GPOINTER_TO_INT(g_thread_join(server));
    close(listener);

    mux_can0(qts, true, true);
    mux_can1(qts, true, true);
    wr(qts, CAN1, MB_ID(4), STD(0x123));
    wr(qts, CAN1, MB_CS(4), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MCR, MCR_RUN);
    wr(qts, CAN0, MCR, MCR_RUN);

    can_send(qts, CAN0, 0, 0, STD(0x123), 2, 0xABCD0000, 0);
    assert_socketcand_command(fd, "< send 123 2 AB CD >");
    wait_iflag1(qts, CAN1, 1 << 4);
    wr(qts, CAN1, IFLAG1, 0xFFFFFFFF);

    wr(qts, CAN1, MB_CS(4), CS(RX_EMPTY, 0));
    socketcand_say(fd, "< frame 123 23.424242 FF00 >");
    wait_iflag1(qts, CAN1, 1 << 4);
    g_assert_cmphex(rd(qts, CAN1, MB_D0(4)) >> 16, ==, 0xFF00);

    close(fd);
    qtest_quit(qts);
#endif
}

/* A name that is no can-bus and cannot be an interface ends QEMU */
static void test_ifname_invalid(void)
{
    const char *argv[] = {
        qtest_qemu_binary(NULL), "-display", "none", "-accel", "qtest",
        "-M", "devkit-mpc5744p,canbus0=no/bus", NULL
    };
    g_autoptr(GError) err = NULL;
    g_autofree char *text = NULL;
    int status;

    g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_STDOUT_TO_DEV_NULL,
                 NULL, NULL, NULL, &text, &status, &err);
    g_assert_no_error(err);
    g_assert_cmpint(status, !=, 0);
    g_assert_nonnull(strstr(text, "'no/bus' is neither a can-bus nor"));
}

/*
 * A FlexCAN reaches the bus only through its pads (MPC5744PRM 16.2.11,
 * 16.2.12, Table 4-9). Without CAN Rx the controller cannot see its own
 * frame or the acknowledge, so a frame stays pending (45.3.9 ESR1 BIT0ERR,
 * ACKERR) until both pins are set up; a receiver without CAN Rx hears
 * nothing.
 */
static void test_pins(void)
{
    QTestState *qts = can_start_unrouted();

    wr(qts, CAN1, MB_ID(4), STD(0x123));
    wr(qts, CAN1, MB_CS(4), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MCR, MCR_RUN);
    wr(qts, CAN0, MCR, MCR_RUN);

    g_assert_cmpint(pad_drive(qts, CAN0_TXD) & DRIVE_MODULE, ==, 0);
    can_send(qts, CAN0, 0, 0, STD(0x123), 1, 0x5A000000, 0);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_DATA);
    g_assert_cmphex(rd(qts, CAN0, IFLAG1), ==, 0);

    /* CAN Tx alone: the recessive level is on PB0, the frame still waits */
    mux_can0(qts, true, false);
    g_assert_cmphex(pad_drive(qts, CAN0_TXD), ==, DRIVE_MODULE | DRIVE_HIGH);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_DATA);

    /* Both pins: the frame goes, but CAN_1 has no CAN Rx */
    mux_can0(qts, true, true);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_INACTIVE);
    g_assert_cmphex(rd(qts, CAN0, IFLAG1), ==, 1 << 0);
    g_assert_cmphex(CODE(rd(qts, CAN1, MB_CS(4))), ==, RX_EMPTY);
    /* With IRMQ = 0 that read locked the empty MB (45.4.6.3 note 1) */
    rd(qts, CAN1, TIMER);

    mux_can1(qts, false, true);
    can_send(qts, CAN0, 0, 0, STD(0x123), 1, 0xA5000000, 0);
    g_assert_cmphex(CODE(rd(qts, CAN1, MB_CS(4))), ==, RX_FULL);
    g_assert_cmphex(rd(qts, CAN1, MB_D0(4)), ==, 0xA5000000);
    qtest_quit(qts);
}

/*
 * Without a can-bus, CAN_0 is on its pins. The test is the rest of the
 * bus: a CAN node (hw/net/can/can_bit.c) and a wired-AND of its level
 * with CAN Tx, put on CAN Rx. CTRL1 0x04DB0086 with the 40 MHz crystal,
 * as the board's examples set it: 125 ns quanta, 16 to the bit, 500
 * kbit/s, sample point at quantum 12.
 */
#define CAN0_PATH       "/machine/soc/can_0"
#define CTRL1_500K      0x04DB0086
#define TQ_NS           125
#define TQ_PER_BIT      16
#define SAMPLE_TQ       12
#define ESR1_ACKERR     0x00002000
#define ESR1_BIT0ERR    0x00004000
#define ESR1_ERRINT     0x00000002
#define ESR1_IDLE       0x00000080

typedef struct Remote {
    CanBitNode node;
    int tick;                       /* quanta into its bit */
    bool bus;
    const qemu_can_frame *pending;
    qemu_can_frame rx;
    int rx_count;
    int tx_count;
    int err_count;
    bool stuck_recessive;           /* CAN Rx never sees a dominant level */
} Remote;

static void remote_init(Remote *r)
{
    memset(r, 0, sizeof(*r));
    r->node.ack = true;
    r->node.error_flag = true;
    r->bus = true;
    can_bit_reset(&r->node);
}

static void remote_run(QTestState *qts, Remote *r, int bits)
{
    int i;

    for (i = 0; i < bits * TQ_PER_BIT; i++) {
        bool tx = qtest_get_irq(qts, 0);
        bool bus;

        if (r->tick == 0 && r->pending && can_bit_idle(&r->node)) {
            can_bit_begin_tx(&r->node, r->pending);
        }
        bus = r->stuck_recessive || (tx && can_bit_level(&r->node));
        if (!bus && can_bit_idle(&r->node)) {
            /* SOF from CAN_0: hard synchronisation */
            can_bit_begin_rx(&r->node);
            r->tick = 0;
        }
        if (bus != r->bus) {
            r->bus = bus;
            qtest_set_irq_in(qts, CAN0_PATH, "rx", 0, bus);
        }
        if (r->tick == SAMPLE_TQ) {
            switch (can_bit_sample(&r->node, bus)) {
            case CAN_BIT_EV_RX:
                r->rx = *can_bit_frame(&r->node);
                r->rx_count++;
                break;
            case CAN_BIT_EV_TX:
                r->pending = NULL;
                r->tx_count++;
                break;
            case CAN_BIT_EV_ERROR:
                r->err_count++;
                break;
            default:
                break;
            }
        }
        qtest_clock_step(qts, TQ_NS);
        r->tick = (r->tick + 1) % TQ_PER_BIT;
    }
}

static QTestState *can_start_bits(Remote *r)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_irq_intercept_out_named(qts, CAN0_PATH, "tx");
    mux_can0(qts, true, true);
    qtest_set_irq_in(qts, CAN0_PATH, "rx", 0, 1);
    wr(qts, CAN0, CTRL1, CTRL1_500K);
    wr(qts, CAN0, MCR, MCR_RUN);
    remote_init(r);
    /* Both join the bus after eleven recessive bits */
    remote_run(qts, r, 12);
    g_assert_cmphex(rd(qts, CAN0, ESR1) & ESR1_IDLE, ==, ESR1_IDLE);
    return qts;
}

static void test_bits_receive(void)
{
    qemu_can_frame f = { .can_id = 0x123, .can_dlc = 4,
                         .data = { 0xDE, 0xAD, 0xBE, 0xEF } };
    Remote r;
    QTestState *qts = can_start_bits(&r);

    wr(qts, CAN0, MB_ID(4), STD(0x123));
    wr(qts, CAN0, MB_CS(4), CS(RX_EMPTY, 0));
    r.pending = &f;
    remote_run(qts, &r, 100);
    /* CAN_0 acknowledged it */
    g_assert_cmpint(r.tx_count, ==, 1);
    g_assert_cmpint(r.err_count, ==, 0);
    g_assert_cmphex(rd(qts, CAN0, IFLAG1), ==, 1 << 4);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(4))), ==, RX_FULL);
    g_assert_cmpint(DLC(rd(qts, CAN0, MB_CS(4))), ==, 4);
    g_assert_cmphex(rd(qts, CAN0, MB_D0(4)), ==, 0xDEADBEEF);
    qtest_quit(qts);
}

static void test_bits_transmit(void)
{
    Remote r;
    QTestState *qts = can_start_bits(&r);

    wr(qts, CAN0, MCR, MCR_RUN | MCR_SRXDIS);
    can_send(qts, CAN0, 0, CS_IDE | CS_SRR, 0x18FF0001, 2, 0xA55A0000, 0);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_DATA);
    remote_run(qts, &r, 120);
    g_assert_cmpint(r.rx_count, ==, 1);
    g_assert_cmphex(r.rx.can_id, ==, 0x18FF0001 | QEMU_CAN_EFF_FLAG);
    g_assert_cmpint(r.rx.can_dlc, ==, 2);
    g_assert_cmphex(r.rx.data[0], ==, 0xA5);
    g_assert_cmphex(r.rx.data[1], ==, 0x5A);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_INACTIVE);
    g_assert_cmphex(rd(qts, CAN0, IFLAG1), ==, 1 << 0);
    g_assert_cmphex(rd(qts, CAN0, ESR1) & ~ESR1_IDLE, ==, 0x00040000);
    qtest_quit(qts);
}

static void test_bits_arbitration(void)
{
    qemu_can_frame f = { .can_id = 0x100, .can_dlc = 1, .data = { 0x11 } };
    Remote r;
    QTestState *qts = can_start_bits(&r);

    wr(qts, CAN0, MB_ID(4), STD(0x100));
    wr(qts, CAN0, MB_CS(4), CS(RX_EMPTY, 0));
    wr(qts, CAN0, MCR, MCR_RUN | MCR_SRXDIS);
    /* Both start with the same bit: the lower identifier wins */
    r.pending = &f;
    can_send(qts, CAN0, 0, 0, STD(0x200), 1, 0x22000000, 0);
    remote_run(qts, &r, 200);
    g_assert_cmpint(r.tx_count, ==, 1);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(4))), ==, RX_FULL);
    g_assert_cmphex(rd(qts, CAN0, MB_D0(4)), ==, 0x11000000);
    /* Then CAN_0 sends its frame */
    g_assert_cmpint(r.rx_count, ==, 1);
    g_assert_cmphex(r.rx.can_id, ==, 0x200);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_INACTIVE);
    g_assert_cmpint(r.err_count, ==, 0);
    qtest_quit(qts);
}

static void test_bits_no_ack(void)
{
    Remote r;
    QTestState *qts = can_start_bits(&r);

    r.node.ack = false;
    can_send(qts, CAN0, 0, 0, STD(0x321), 1, 0x01000000, 0);
    remote_run(qts, &r, 70);
    g_assert_cmphex(rd(qts, CAN0, ESR1) & (ESR1_ACKERR | ESR1_ERRINT), ==,
                    ESR1_ACKERR | ESR1_ERRINT);
    /* Read clears the error bits; the frame is still to be sent */
    g_assert_cmphex(rd(qts, CAN0, ESR1) & ESR1_ACKERR, ==, 0);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_DATA);
    g_assert_cmphex(rd(qts, CAN0, IFLAG1), ==, 0);

    /* Acknowledged the next time round */
    r.node.ack = true;
    remote_run(qts, &r, 120);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_INACTIVE);
    g_assert_cmphex(r.rx.can_id, ==, 0x321);
    qtest_quit(qts);
}


#define CTRL2       0x34
#define ESR2        0x38
#define CRCR        0x44
#define RXFGMASK    0x48
#define RXFIR       0x4C
#define ECR         0x1C
#define MECR        0xAE0
#define ERRIAR      0xAE4
#define ERRIDPR     0xAE8
#define RERRAR      0xAF0
#define ERRSR       0xAFC
#define MCR_RFEN    0x20000000
#define MCR_WRNEN   0x00200000
#define MCR_AEN     0x00001000
#define MCR_FREEZE  (MCR_FRZ | MCR_HALT | MCR_RUN)
#define CTRL1_LPB   0x00001000
#define CTRL2_RESET 0x00800000
#define CTRL2_ECRWRE 0x20000000
#define CTRL2_RRS   0x00020000
#define TX_ABORT    0x9
#define TX_RANSWER  0xa
#define FIFO_AVAIL  (1u << 5)
#define FIFO_WARN   (1u << 6)
#define FIFO_OVF    (1u << 7)
#define ESR1_FLTCONF 0x00000030
#define ESR1_BOFFINT 0x00000004
#define ESR1_TWRNINT 0x00020000
#define ESR1_TXWRN  0x00000200
#define ESR1_RXWRN  0x00000100

/*
 * Rx FIFO (MPC5744PRM 45.3.29, 45.4.7): format A table at 0xE0, frames
 * out at MB0 with RXFIR[IDHIT], BUF5I written 1 to pop, BUF6I at five
 * frames, BUF7I when a sixth is followed by a seventh.
 */
static void test_rx_fifo(void)
{
    QTestState *qts = can_start();
    int i;

    wr(qts, CAN1, MCR, MCR_FREEZE | MCR_RFEN);
    wr(qts, CAN1, 0xE0, STD(0x123) << 1);   /* element 0: ID 0x123 */
    wr(qts, CAN1, 0xE4, STD(0x200) << 1);   /* element 1: ID 0x200 */
    for (i = 2; i < 8; i++) {
        wr(qts, CAN1, 0xE0 + 4 * i, 0x3FFFFFFE);
    }
    wr(qts, CAN1, MCR, MCR_RUN | MCR_RFEN);
    wr(qts, CAN0, MCR, MCR_RUN);

    for (i = 0; i < 6; i++) {
        can_send(qts, CAN0, 8, 0, STD(0x200), 1, (uint32_t)i << 24, 0);
        g_assert_cmphex(rd(qts, CAN1, IFLAG1) & FIFO_WARN, ==,
                        i >= 4 ? FIFO_WARN : 0);
    }
    g_assert_cmphex(rd(qts, CAN1, IFLAG1) & FIFO_OVF, ==, 0);
    can_send(qts, CAN0, 8, 0, STD(0x123), 1, 0x77000000, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1) & FIFO_OVF, ==, FIFO_OVF);

    for (i = 0; i < 6; i++) {
        g_assert_cmphex(rd(qts, CAN1, IFLAG1) & FIFO_AVAIL, ==, FIFO_AVAIL);
        g_assert_cmphex(rd(qts, CAN1, MB_ID(0)), ==, STD(0x200));
        g_assert_cmphex(rd(qts, CAN1, RXFIR), ==, 1);
        g_assert_cmphex(rd(qts, CAN1, MB_D0(0)), ==, (uint32_t)i << 24);
        wr(qts, CAN1, IFLAG1, FIFO_AVAIL);
    }
    g_assert_cmphex(rd(qts, CAN1, IFLAG1) & FIFO_AVAIL, ==, 0);
    /* A frame no filter accepts does not enter */
    can_send(qts, CAN0, 8, 0, STD(0x124), 1, 0, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1) & FIFO_AVAIL, ==, 0);
    can_send(qts, CAN0, 8, 0, STD(0x123), 2, 0xBEEF0000, 0);
    g_assert_cmphex(rd(qts, CAN1, RXFIR), ==, 0);
    g_assert_cmphex(rd(qts, CAN1, MB_D0(0)), ==, 0xBEEF0000);
    qtest_quit(qts);
}

/*
 * Remote frames (45.4.8.1): with RRS = 0 a mailbox with CODE 0b1010 and
 * the same ID answers; the request mailbox becomes a receive one and
 * takes the answer. With RRS = 1 the request is stored like data.
 */
static void test_remote(void)
{
    QTestState *qts = can_start();

    wr(qts, CAN1, MB_ID(8), STD(0x055));
    wr(qts, CAN1, MB_D0(8), 0xCAFE0000);
    wr(qts, CAN1, MB_CS(8), CS(TX_RANSWER, 2));
    wr(qts, CAN1, MCR, MCR_RUN);
    wr(qts, CAN0, MCR, MCR_RUN);

    can_send(qts, CAN0, 0, CS_RTR, STD(0x055), 2, 0, 0);
    g_assert_cmphex(rd(qts, CAN1, IFLAG1), ==, 1u << 8);
    g_assert_cmphex(CODE(rd(qts, CAN1, MB_CS(8))), ==, TX_RANSWER);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, RX_FULL);
    g_assert_cmphex(rd(qts, CAN0, MB_D0(0)), ==, 0xCAFE0000);

    wr(qts, CAN1, MCR, MCR_FREEZE);
    wr(qts, CAN1, CTRL2, CTRL2_RESET | CTRL2_RRS);
    wr(qts, CAN1, MB_ID(9), STD(0x066));
    wr(qts, CAN1, MB_CS(9), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MCR, MCR_RUN);
    can_send(qts, CAN0, 1, CS_RTR, STD(0x066), 0, 0, 0);
    g_assert_cmphex(rd(qts, CAN1, MB_CS(9)) & (0xf << 24 | CS_RTR), ==,
                    CS(RX_FULL, 0) | CS_RTR);
    qtest_quit(qts);
}

/*
 * Abort (MCR[AEN], 45.4.6.1): a frame not yet started is inactivated
 * with CODE 0b1001 and its flag; a transmit buffer with its flag set
 * refuses writes until the flag is cleared.
 */
static void test_abort(void)
{
    QTestState *qts = can_start_unrouted();

    wr(qts, CAN0, MCR, MCR_RUN | MCR_AEN);
    can_send(qts, CAN0, 0, 0, STD(0x100), 1, 0, 0);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_DATA);
    wr(qts, CAN0, MB_CS(0), CS(TX_ABORT, 1));
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_ABORT);
    g_assert_cmphex(rd(qts, CAN0, IFLAG1), ==, 1);

    mux_can0(qts, true, true);
    wr(qts, CAN0, MB_CS(0), CS(TX_DATA, 1));
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_ABORT);
    wr(qts, CAN0, IFLAG1, 1);
    wr(qts, CAN0, MB_CS(0), CS(TX_DATA, 1));
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_INACTIVE);
    qtest_quit(qts);
}

/* Loop-back (45.4.10): the frame comes back, nothing reaches the bus */
static void test_loopback(void)
{
    QTestState *qts = can_start();

    wr(qts, CAN1, MB_ID(4), STD(0x077));
    wr(qts, CAN1, MB_CS(4), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MCR, MCR_RUN | MCR_IRMQ);
    wr(qts, CAN0, MB_ID(4), STD(0x077));
    wr(qts, CAN0, MB_CS(4), CS(RX_EMPTY, 0));
    wr(qts, CAN0, CTRL1, CTRL1_LPB);
    wr(qts, CAN0, MCR, MCR_RUN | MCR_SRXDIS | MCR_IRMQ);
    can_send(qts, CAN0, 0, 0, STD(0x077), 1, 0x42000000, 0);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(4))), ==, RX_FULL);
    g_assert_cmphex(rd(qts, CAN0, MB_D0(4)), ==, 0x42000000);
    g_assert_cmphex(CODE(rd(qts, CAN1, MB_CS(4))), ==, RX_EMPTY);
    qtest_quit(qts);
}

/*
 * ECR, CTRL2, RXFGMASK and RXIMRn are written only in Freeze mode; the
 * counters there give the fault confinement state (45.3.8).
 */
static void test_freeze_only(void)
{
    QTestState *qts = can_start();

    wr(qts, CAN0, MCR, MCR_FREEZE);
    wr(qts, CAN0, RXIMR(0), 0x11111111);
    wr(qts, CAN0, MCR, MCR_RUN);
    wr(qts, CAN0, RXIMR(0), 0x22222222);
    wr(qts, CAN0, ECR, 0x9090);
    g_assert_cmphex(rd(qts, CAN0, RXIMR(0)), ==, 0x11111111);
    g_assert_cmphex(rd(qts, CAN0, ECR), ==, 0);

    wr(qts, CAN0, MCR, MCR_FREEZE);
    wr(qts, CAN0, ECR, 0x6090);     /* REC 96, TEC 144 */
    g_assert_cmphex(rd(qts, CAN0, ESR1) &
                    (ESR1_FLTCONF | ESR1_TXWRN | ESR1_RXWRN), ==,
                    0x10 | ESR1_TXWRN | ESR1_RXWRN);
    wr(qts, CAN0, ECR, 0);
    g_assert_cmphex(rd(qts, CAN0, ESR1) & ESR1_FLTCONF, ==, 0);
    qtest_quit(qts);
}

/* CAN_ESR2 lowest inactive mailbox; CAN_CRCR the CRC last sent */
static void test_esr2_crcr(void)
{
    qemu_can_frame f = { .can_id = 0x321, .can_dlc = 2,
                         .data = { 0x12, 0x34 } };
    uint8_t bits[CAN_BIT_MAX_PLAIN];
    size_t len = can_bit_encode(&f, bits);
    uint16_t crc = 0;
    size_t i;
    QTestState *qts = can_start();

    for (i = len - 15; i < len; i++) {
        crc = crc << 1 | bits[i];
    }
    wr(qts, CAN0, MCR, MCR_RUN);
    wr(qts, CAN0, MB_CS(0), CS(RX_EMPTY, 0));
    g_assert_cmphex(rd(qts, CAN0, ESR2) & 0x00060000, ==, 0x00060000);
    can_send(qts, CAN0, 3, 0, STD(0x321), 2, 0x12340000, 0);
    g_assert_cmphex(rd(qts, CAN0, CRCR), ==, 3u << 16 | crc);
    qtest_quit(qts);
}

/*
 * Memory error injection (45.4.13): MECR opens only through CTRL2[ECRWRE]
 * then ECRWRDIS = 0; one flipped bit is corrected and reported in ERRSR
 * CEIF, two are not and report HANCEIF with RERRAR[NCE].
 */
static void test_ecc(void)
{
    QTestState *qts = can_start();

    wr(qts, CAN0, MCR, MCR_FREEZE);
    wr(qts, CAN0, MB_CS(1), 0x0A0B0C0D);
    wr(qts, CAN0, MECR, 0x000C0080);            /* no ECRWRE: refused */
    g_assert_cmphex(rd(qts, CAN0, MECR), ==, 0x800C0080);
    wr(qts, CAN0, CTRL2, CTRL2_RESET | CTRL2_ECRWRE);
    wr(qts, CAN0, MECR, 0x000C0080);
    wr(qts, CAN0, MECR, 0x000D8080);            /* HAERRIE, CEI_MSK */
    g_assert_cmphex(rd(qts, CAN0, MECR), ==, 0x000D8080);
    wr(qts, CAN0, ERRIAR, 0x10);                /* MB1 C/S */
    wr(qts, CAN0, ERRIDPR, 0x00000001);
    g_assert_cmphex(rd(qts, CAN0, MB_CS(1)), ==, 0x0A0B0C0D);
    g_assert_cmphex(rd(qts, CAN0, ERRSR), ==, 0x00010000);
    g_assert_cmphex(rd(qts, CAN0, RERRAR), ==, 0x00040010);
    wr(qts, CAN0, ERRSR, 0x00010000);
    wr(qts, CAN0, ERRIDPR, 0x00000003);
    rd(qts, CAN0, MB_CS(1));
    g_assert_cmphex(rd(qts, CAN0, ERRSR) & 0x00080000, ==, 0x00080000);
    g_assert_cmphex(rd(qts, CAN0, RERRAR), ==, 0x01040010);
    qtest_quit(qts);
}

/*
 * Fault confinement on the pins (45.3.8): with CAN Rx stuck recessive
 * every dominant bit sent is a bit error, TEC climbs by 8 through error
 * passive (with TWRNINT at 96) to bus off at 256, and 128 runs of 11
 * recessive bits later the controller is error active again.
 */
static void test_bits_bus_off(void)
{
    Remote r;
    QTestState *qts = can_start_bits(&r);
    int bits = 0;

    wr(qts, CAN0, MCR, MCR_RUN | MCR_WRNEN);
    r.stuck_recessive = true;
    can_send(qts, CAN0, 0, 0, STD(0x321), 1, 0x01000000, 0);
    while ((rd(qts, CAN0, ESR1) & ESR1_FLTCONF) != 0x20 && bits < 4000) {
        remote_run(qts, &r, 10);
        bits += 10;
    }
    g_assert_cmpint(bits, <, 4000);
    g_assert_cmphex(rd(qts, CAN0, ESR1) & (ESR1_BOFFINT | ESR1_TWRNINT), ==,
                    ESR1_BOFFINT | ESR1_TWRNINT);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_DATA);

    bits = 0;
    while ((rd(qts, CAN0, ESR1) & ESR1_FLTCONF) == 0x20 && bits < 2000) {
        remote_run(qts, &r, 10);
        bits += 10;
    }
    g_assert_cmpint(bits, >=, 128 * 11 - 20);
    g_assert_cmpint(bits, <=, 128 * 11 + 20);
    qtest_quit(qts);
}

/* With CAN Rx from no pad, CAN_0 stays off the bus */
static void test_bits_unrouted(void)
{
    Remote r;
    QTestState *qts = can_start_bits(&r);

    mux_can0(qts, true, false);
    can_send(qts, CAN0, 0, 0, STD(0x55), 0, 0, 0);
    remote_run(qts, &r, 50);
    /* Not on the bus: no bit leaves CAN Tx and the buffer waits */
    g_assert_cmpint(r.rx_count + r.err_count, ==, 0);
    g_assert_cmphex(CODE(rd(qts, CAN0, MB_CS(0))), ==, TX_DATA);
    mux_can0(qts, true, true);
    remote_run(qts, &r, 80);
    g_assert_cmpint(r.rx_count, ==, 1);
    qtest_quit(qts);
}

/* Firmware fills the data field byte by byte */
static void test_byte_writes(void)
{
    QTestState *qts = can_start();
    int i;

    wr(qts, CAN1, MB_ID(4), STD(0x100));
    wr(qts, CAN1, MB_CS(4), CS(RX_EMPTY, 0));
    wr(qts, CAN1, MCR, MCR_RUN);
    wr(qts, CAN0, MCR, MCR_RUN);

    wr(qts, CAN0, MB_ID(1), STD(0x100));
    for (i = 0; i < 8; i++) {
        qtest_writeb(qts, CAN0 + MB_D0(1) + i, 0xA0 + i);
    }
    wr(qts, CAN0, MB_CS(1), CS(TX_DATA, 8));
    g_assert_cmphex(rd(qts, CAN1, MB_D0(4)), ==, 0xA0A1A2A3);
    g_assert_cmphex(rd(qts, CAN1, MB_D1(4)), ==, 0xA4A5A6A7);
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/mpc5744p-flexcan/modes", test_modes);
    qtest_add_func("/mpc5744p-flexcan/transfer", test_transfer);
    qtest_add_func("/mpc5744p-flexcan/flags", test_flags);
    qtest_add_func("/mpc5744p-flexcan/masks", test_masks);
    qtest_add_func("/mpc5744p-flexcan/lock", test_lock);
    qtest_add_func("/mpc5744p-flexcan/extended-id", test_extended_id);
    qtest_add_func("/mpc5744p-flexcan/send-after-freeze",
                   test_send_after_freeze);
    qtest_add_func("/mpc5744p-flexcan/self-reception", test_self_reception);
    qtest_add_func("/mpc5744p-flexcan/byte-writes", test_byte_writes);
    qtest_add_func("/mpc5744p-flexcan/pins", test_pins);
    qtest_add_func("/mpc5744p-flexcan/candump-log", test_candump_log);
    qtest_add_func("/mpc5744p-flexcan/socketcand", test_socketcand);
    qtest_add_func("/mpc5744p-flexcan/ifname", test_ifname);
    qtest_add_func("/mpc5744p-flexcan/ifname-invalid", test_ifname_invalid);
    qtest_add_func("/mpc5744p-flexcan/bits/receive", test_bits_receive);
    qtest_add_func("/mpc5744p-flexcan/bits/transmit", test_bits_transmit);
    qtest_add_func("/mpc5744p-flexcan/bits/arbitration",
                   test_bits_arbitration);
    qtest_add_func("/mpc5744p-flexcan/bits/no-ack", test_bits_no_ack);
    qtest_add_func("/mpc5744p-flexcan/bits/unrouted", test_bits_unrouted);
    qtest_add_func("/mpc5744p-flexcan/rx-fifo", test_rx_fifo);
    qtest_add_func("/mpc5744p-flexcan/remote", test_remote);
    qtest_add_func("/mpc5744p-flexcan/abort", test_abort);
    qtest_add_func("/mpc5744p-flexcan/loopback", test_loopback);
    qtest_add_func("/mpc5744p-flexcan/freeze-only", test_freeze_only);
    qtest_add_func("/mpc5744p-flexcan/esr2-crcr", test_esr2_crcr);
    qtest_add_func("/mpc5744p-flexcan/ecc", test_ecc);
    qtest_add_func("/mpc5744p-flexcan/bits/bus-off", test_bits_bus_off);
    return g_test_run();
}
