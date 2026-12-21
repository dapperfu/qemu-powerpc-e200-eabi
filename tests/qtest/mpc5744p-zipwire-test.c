/*
 * qtest for the MPC5744P Zipwire interface: SIPI_0 and LFAST_0
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * D14.
 *
 * Expected values come from MPC5744PRM Rev. 6 chapters 47 and 48. The test
 * plays the other chip: it listens on the "sipi0" chardev's socket and
 * speaks the framed protocol of include/hw/net/e200_busproto.h, with the
 * SIPI frame as payload (see hw/net/mpc5744p_sipi.c).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <poll.h>
#include "libqtest.h"
#include "qobject/qdict.h"
#include "hw/net/e200_busproto.h"

#define SIPI        0xFFFD0000
#define CH_BASE(n)  (SIPI + ((n) == 3 ? 0x7C : 0x20 * (n)))
#define CCR(n)      (CH_BASE(n) + 0x00)
#define CSR(n)      (CH_BASE(n) + 0x04)
#define CIR(n)      (CH_BASE(n) + 0x0C)
#define CTOR(n)     (CH_BASE(n) + 0x10)
#define CAR(n)      (CH_BASE(n) + 0x18)
#define CDR(n)      (CH_BASE(n) + 0x1C)
#define SIPI_MCR    (SIPI + 0x9C)
#define SIPI_SR     (SIPI + 0xA0)
#define MAXCR       (SIPI + 0xA4)
#define SIPI_ERR    (SIPI + 0xB0)

#define CCR_TC      0x00010000
#define CCR_WL32    0x00000080
#define CCR_CHEN    0x00000020
#define CCR_IDT     0x00000008
#define CCR_RRT     0x00000004
#define CCR_WRT     0x00000002
#define CSR_RAR     0x80
#define CSR_ACKR    0x08
#define CSR_CB      0x04
#define MCR_TEN     0x08
#define MCR_INIT    0x04
#define MCR_MOEN    0x02
#define SR_GCRCE    0x400
#define SR_TE1      0x20

#define LFAST       0xFFFD8000
#define L_MCR       (LFAST + 0x00)
#define L_SCR       (LFAST + 0x04)
#define L_ICR       (LFAST + 0x1C)
#define L_PICR      (LFAST + 0x20)
#define L_LCR       (LFAST + 0x40)
#define L_GSR       (LFAST + 0x80)
#define L_PISR      (LFAST + 0x84)
#define L_TISR      (LFAST + 0x98)
#define L_RIISR     (LFAST + 0xA0)
#define L_PLLLSR    (LFAST + 0xA4)
#define L_PLLCR     (LFAST + 0x3C)

#define LMCR_MSEN   0x80000000
#define LMCR_DRFEN  0x8000
#define LMCR_RXEN   0x4000
#define LMCR_TXEN   0x2000
#define LMCR_DATAEN 0x1
#define ICR_ICLCSEQ 0x20000
#define ICR_SNDICLC 0x10000

#define SRAM        0x40000000

/* Default timeout: TOR FFh x PRSCLR 64 at 50 MHz */
#define TIMEOUT_NS  (255ULL * 64 * 20)

typedef struct Peer {
    QTestState *qts;
    char *dir;
    char *path;
    int fd;
    E200BusProtoRx rx;
} Peer;

static bool qom_bool(QTestState *qts, const char *path, const char *prop)
{
    QDict *rsp = qtest_qmp(qts, "{ 'execute': 'qom-get', 'arguments': "
                           "{ 'path': %s, 'property': %s } }", path, prop);
    bool val = qdict_get_bool(rsp, "return");

    qobject_unref(rsp);
    return val;
}

static Peer *peer_new(void)
{
    Peer *p = g_new0(Peer, 1);
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    g_autofree char *args = NULL;
    int i;

    p->dir = g_dir_make_tmp("e200-sipi-XXXXXX", NULL);
    g_assert_nonnull(p->dir);
    p->path = g_build_filename(p->dir, "sipi", NULL);
    args = g_strdup_printf("-M devkit-mpc5744p -chardev "
                           "socket,id=sipi0,path=%s,server=on,wait=off",
                           p->path);
    p->qts = qtest_init(args);
    p->fd = socket(AF_UNIX, SOCK_STREAM, 0);
    g_assert_cmpint(p->fd, >=, 0);
    strcpy(addr.sun_path, p->path);
    g_assert_cmpint(connect(p->fd, (struct sockaddr *)&addr, sizeof(addr)),
                    ==, 0);
    for (i = 0; !qom_bool(p->qts, "/machine/soc/lfast_0", "peer"); i++) {
        g_assert_cmpint(i, <, 5000);
        g_usleep(1000);
    }
    return p;
}

static void peer_free(Peer *p)
{
    qtest_quit(p->qts);
    close(p->fd);
    unlink(p->path);
    rmdir(p->dir);
    g_free(p->path);
    g_free(p->dir);
    g_free(p);
}

/* Send a SIPI frame; the CRC is appended, inverted if @bad_crc */
static void peer_send(Peer *p, int ch, uint8_t *sipi, size_t len,
                      bool bad_crc)
{
    E200BusProtoFrame f = {
        .type = E200_BUSPROTO_ZIPWIRE, .channel = ch, .len = len + 2,
    };
    uint8_t out[E200_BUSPROTO_MAX_FRAME];
    size_t n;

    stw_be_p(sipi + len, e200_busproto_crc16(sipi, len) ^
             (bad_crc ? 0xFFFF : 0));
    memcpy(f.payload, sipi, len + 2);
    n = e200_busproto_encode(&f, out);
    g_assert_cmpint(write(p->fd, out, n), ==, n);
}

/* The next frame from QEMU; its SIPI CRC is checked */
static void peer_recv(Peer *p, E200BusProtoFrame *f)
{
    struct pollfd pfd = { .fd = p->fd, .events = POLLIN };
    uint8_t b;

    for (;;) {
        g_assert_cmpint(poll(&pfd, 1, 5000), ==, 1);
        g_assert_cmpint(read(p->fd, &b, 1), ==, 1);
        if (e200_busproto_rx_byte(&p->rx, b, f) == 1) {
            break;
        }
    }
    g_assert_cmpint(f->type, ==, E200_BUSPROTO_ZIPWIRE);
    g_assert_cmphex(e200_busproto_crc16(f->payload, f->len - 2), ==,
                    lduw_be_p(f->payload + f->len - 2));
}

static bool peer_quiet(Peer *p)
{
    struct pollfd pfd = { .fd = p->fd, .events = POLLIN };

    return poll(&pfd, 1, 100) == 0;
}

/* Wait until QEMU has taken our frame in */
static void wait_bits(QTestState *qts, uint64_t addr, uint32_t bits)
{
    int i;

    for (i = 0; (qtest_readl(qts, addr) & bits) != bits; i++) {
        g_assert_cmpint(i, <, 5000);
        g_usleep(1000);
    }
}

/* LFAST master start-up (MPC5744PRM 48.7.1.1), without the speed change */
static void lfast_start(QTestState *qts)
{
    qtest_writel(qts, L_MCR, LMCR_MSEN | LMCR_DATAEN | 0x10);
    qtest_writel(qts, L_MCR, LMCR_MSEN | LMCR_DATAEN | 0x10 | LMCR_DRFEN);
    qtest_writel(qts, L_MCR, LMCR_MSEN | LMCR_DATAEN | 0x10 | LMCR_DRFEN |
                 LMCR_RXEN | LMCR_TXEN);
    qtest_writel(qts, L_ICR, 0x31 | ICR_SNDICLC | ICR_ICLCSEQ);
    g_assert_cmphex(qtest_readl(qts, L_ICR), ==, 0x31 | ICR_SNDICLC |
                    ICR_ICLCSEQ);         /* the Tx arbiter is off */
    qtest_writel(qts, L_MCR, LMCR_MSEN | LMCR_DATAEN | LMCR_DRFEN |
                 LMCR_RXEN | LMCR_TXEN);
    g_assert_cmphex(qtest_readl(qts, L_ICR), ==, 0x31 | ICR_ICLCSEQ);
    g_assert_cmphex(qtest_readl(qts, L_TISR), ==, 0x2);    /* TXICLCF */
    qtest_writel(qts, L_ICR, ICR_SNDICLC | ICR_ICLCSEQ);   /* ping */
    g_assert_cmphex(qtest_readl(qts, L_RIISR), ==, 0x1000); /* ICPSF */
    g_assert_cmphex(qtest_readl(qts, L_PISR), ==, 0xCA);
    qtest_writel(qts, L_PLLCR, 0x10000 | 0x5C);           /* SWPON */
    g_assert_cmphex(qtest_readl(qts, L_PLLLSR), ==, 0x10000);
    g_assert_false(qom_bool(qts, "/machine/soc/lfast_0", "link-up"));
    qtest_writel(qts, L_ICR, 0);
    g_assert_true(qom_bool(qts, "/machine/soc/lfast_0", "link-up"));
}

static void sipi_start(QTestState *qts)
{
    int n;

    qtest_writel(qts, SIPI_MCR, 0x00400000 | MCR_MOEN);
    qtest_writel(qts, SIPI_MCR, 0x00400000 | MCR_MOEN | MCR_INIT);
    for (n = 0; n < 4; n++) {
        qtest_writel(qts, CCR(n), CCR_CHEN);
    }
    qtest_writel(qts, SIPI_MCR, 0x00400000 | MCR_MOEN | MCR_TEN);
}

static Peer *zipwire_up(void)
{
    Peer *p = peer_new();

    lfast_start(p->qts);
    sipi_start(p->qts);
    return p;
}

static void test_reset_values(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");
    int n;

    for (n = 0; n < 4; n++) {
        g_assert_cmphex(qtest_readl(qts, CCR(n)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, CSR(n)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, CIR(n)), ==, 0);
        g_assert_cmphex(qtest_readl(qts, CTOR(n)), ==, 0xFF);
        g_assert_cmphex(qtest_readl(qts, CAR(n)), ==, 0);
    }
    g_assert_cmphex(qtest_readl(qts, SIPI_MCR), ==, 0x00400000);
    g_assert_cmphex(qtest_readl(qts, SIPI_SR), ==, 0);
    g_assert_cmphex(qtest_readl(qts, MAXCR), ==, 0xFFFFFFFC);
    g_assert_cmphex(qtest_readl(qts, SIPI_ERR), ==, 0);

    g_assert_cmphex(qtest_readl(qts, L_MCR), ==, 0x10);
    g_assert_cmphex(qtest_readl(qts, L_SCR), ==, 0x00010000);
    g_assert_cmphex(qtest_readl(qts, L_PICR), ==, 0x80CA);
    g_assert_cmphex(qtest_readl(qts, L_LCR), ==, 0x5024);
    g_assert_cmphex(qtest_readl(qts, L_GSR), ==, 0x80000000);
    g_assert_cmphex(qtest_readl(qts, L_PLLLSR), ==, 0x00020003);
    /* No peer: the link stays down */
    g_assert_false(qom_bool(qts, "/machine/soc/lfast_0", "peer"));
    qtest_quit(qts);
}

static void test_lfast_startup(void)
{
    Peer *p = peer_new();

    lfast_start(p->qts);
    g_assert_cmphex(qtest_readl(p->qts, L_PLLLSR) & 3, ==, 0);
    peer_free(p);
}

static void test_write(void)
{
    Peer *p = zipwire_up();
    E200BusProtoFrame f;
    uint8_t ack[4];

    qtest_writel(p->qts, CCR(0), CCR_CHEN | CCR_WL32 | CCR_WRT);
    qtest_writel(p->qts, CDR(0), 0xCCDDEEFF);
    qtest_writel(p->qts, CAR(0), 0x11223344);
    g_assert_cmphex(qtest_readl(p->qts, CSR(0)), ==, CSR_CB);
    peer_recv(p, &f);
    g_assert_cmpint(f.channel, ==, 0);
    g_assert_cmpint(f.len, ==, 12);
    g_assert_cmphex(lduw_be_p(f.payload), ==, 0x0608);  /* TID 0, ch 0 */
    g_assert_cmphex((uint32_t)ldl_be_p(f.payload + 2), ==, 0x11223344);
    g_assert_cmphex((uint32_t)ldl_be_p(f.payload + 6), ==, 0xCCDDEEFF);

    stw_be_p(ack, 0x0808);
    peer_send(p, 0, ack, 2, false);
    wait_bits(p->qts, CSR(0), CSR_ACKR);
    g_assert_cmphex(qtest_readl(p->qts, CSR(0)), ==, CSR_ACKR);
    g_assert_cmphex(qtest_readl(p->qts, SIPI_ERR), ==, 0);

    /* A NACK (ACK - Fault) is an acknowledge error */
    qtest_writel(p->qts, CSR(0), CSR_ACKR);
    qtest_writel(p->qts, CAR(0), 0x11223348);
    peer_recv(p, &f);
    g_assert_cmphex(lduw_be_p(f.payload), ==, 0x2608);  /* TID 1 */
    stw_be_p(ack, 0x2908);
    peer_send(p, 0, ack, 2, false);
    wait_bits(p->qts, SIPI_ERR, 0x1);                   /* ACKE0 */
    g_assert_cmphex(qtest_readl(p->qts, CSR(0)) & CSR_CB, ==, 0);
    peer_free(p);
}

static void test_read_and_id(void)
{
    Peer *p = zipwire_up();
    E200BusProtoFrame f;
    uint8_t ans[8];

    qtest_writel(p->qts, CCR(2), CCR_CHEN | CCR_WL32 | CCR_RRT);
    qtest_writel(p->qts, CAR(2), 0x89ABCDEF);
    peer_recv(p, &f);
    g_assert_cmpint(f.channel, ==, 2);
    g_assert_cmpint(f.len, ==, 8);
    g_assert_cmphex(lduw_be_p(f.payload), ==, 0x020C);
    g_assert_cmphex((uint32_t)ldl_be_p(f.payload + 2), ==, 0x89ABCDEF);
    stw_be_p(ans, 0x0A0C);
    stl_be_p(ans + 2, 0xDEADBEEF);
    peer_send(p, 2, ans, 6, false);
    wait_bits(p->qts, CSR(2), CSR_RAR);
    g_assert_cmphex(qtest_readl(p->qts, CDR(2)), ==, 0xDEADBEEF);

    qtest_writel(p->qts, CCR(2), CCR_CHEN | CCR_IDT);
    qtest_writel(p->qts, CSR(2), CSR_RAR);
    qtest_writel(p->qts, CAR(2), 0);
    peer_recv(p, &f);
    g_assert_cmpint(f.len, ==, 4);
    g_assert_cmphex(lduw_be_p(f.payload), ==, 0x320C);  /* TID 1, 12h */
    stw_be_p(ans, 0x2A0C);
    stl_be_p(ans + 2, 0x19B4501D);
    peer_send(p, 2, ans, 6, false);
    wait_bits(p->qts, CSR(2), CSR_RAR);
    g_assert_cmphex(qtest_readl(p->qts, CDR(2)), ==, 0x19B4501D);
    peer_free(p);
}

static void test_trigger(void)
{
    Peer *p = zipwire_up();
    E200BusProtoFrame f;
    uint8_t buf[4];

    /* Initiator: CCR1[TC] alone sends the trigger */
    qtest_writel(p->qts, CCR(1), CCR_CHEN | CCR_TC);
    peer_recv(p, &f);
    g_assert_cmpint(f.channel, ==, 1);
    g_assert_cmphex(lduw_be_p(f.payload), ==, 0x0C0A);
    stw_be_p(buf, 0x080A);
    peer_send(p, 1, buf, 2, false);
    wait_bits(p->qts, CSR(1), CSR_ACKR);
    g_assert_cmphex(qtest_readl(p->qts, CCR(1)), ==, CCR_CHEN);

    /* Target: the peer's trigger sets SR[TE1] and is acknowledged */
    stw_be_p(buf, 0x6C0A);
    peer_send(p, 1, buf, 2, false);
    peer_recv(p, &f);
    g_assert_cmphex(lduw_be_p(f.payload), ==, 0x680A);
    g_assert_cmphex(qtest_readl(p->qts, SIPI_SR), ==, SR_TE1);
    peer_free(p);
}

static void test_target_write(void)
{
    Peer *p = zipwire_up();
    E200BusProtoFrame f;
    uint8_t buf[12];

    stw_be_p(buf, 0x4608);
    stl_be_p(buf + 2, SRAM);
    stl_be_p(buf + 6, 0xA5A55A5A);
    peer_send(p, 0, buf, 10, false);
    peer_recv(p, &f);
    g_assert_cmpint(f.len, ==, 4);
    g_assert_cmphex(lduw_be_p(f.payload), ==, 0x4808);  /* ACK - OK */
    g_assert_cmphex(qtest_readl(p->qts, SRAM), ==, 0xA5A55A5A);

    /* 8-bit write: the address picks the byte */
    stw_be_p(buf, 0x6408);
    stl_be_p(buf + 2, SRAM + 2);
    stl_be_p(buf + 6, 0x77777777);
    peer_send(p, 0, buf, 10, false);
    peer_recv(p, &f);
    g_assert_cmphex(qtest_readl(p->qts, SRAM), ==, 0xA5A5775A);

    /* Target read back */
    stw_be_p(buf, 0x0208);
    stl_be_p(buf + 2, SRAM);
    peer_send(p, 0, buf, 6, false);
    peer_recv(p, &f);
    g_assert_cmphex(lduw_be_p(f.payload), ==, 0x0A08);
    g_assert_cmphex((uint32_t)ldl_be_p(f.payload + 2), ==, 0xA5A5775A);

    /* A bad SIPI CRC: SR[GCRCE] and no answer */
    stw_be_p(buf, 0x4608);
    stl_be_p(buf + 2, SRAM);
    stl_be_p(buf + 6, 0);
    peer_send(p, 0, buf, 10, true);
    wait_bits(p->qts, SIPI_SR, SR_GCRCE);
    g_assert_true(peer_quiet(p));
    g_assert_cmphex(qtest_readl(p->qts, SRAM), ==, 0xA5A5775A);
    peer_free(p);
}

static void test_timeout(void)
{
    Peer *p = zipwire_up();
    E200BusProtoFrame f;
    uint8_t ans[8];

    qtest_writel(p->qts, CIR(3), 0x4);                  /* TOIE */
    qtest_irq_intercept_out_named(p->qts, "/machine/soc/sipi_0",
                                  "sysbus-irq");
    qtest_writel(p->qts, CCR(3), CCR_CHEN | CCR_WL32 | CCR_RRT);
    qtest_writel(p->qts, CAR(3), SRAM);
    peer_recv(p, &f);

    qtest_clock_step(p->qts, TIMEOUT_NS - 1);
    g_assert_cmphex(qtest_readl(p->qts, SIPI_ERR), ==, 0);
    g_assert_cmphex(qtest_readl(p->qts, CSR(3)), ==, CSR_CB);
    qtest_clock_step(p->qts, 1);
    g_assert_cmphex(qtest_readl(p->qts, SIPI_ERR), ==, 0x04000000); /* TOE3 */
    g_assert_cmphex(qtest_readl(p->qts, CSR(3)), ==, 0);
    g_assert_true(qtest_get_irq(p->qts, 4));            /* Error 1 */

    /* A late answer still lands (47.11.1) */
    stw_be_p(ans, lduw_be_p(f.payload) | 0x0800);
    stl_be_p(ans + 2, 42);
    peer_send(p, 3, ans, 6, false);
    wait_bits(p->qts, CSR(3), CSR_RAR);
    g_assert_cmphex(qtest_readl(p->qts, CDR(3)), ==, 42);
    peer_free(p);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("mpc5744p-zipwire/reset", test_reset_values);
    qtest_add_func("mpc5744p-zipwire/lfast-startup", test_lfast_startup);
    qtest_add_func("mpc5744p-zipwire/sipi-write", test_write);
    qtest_add_func("mpc5744p-zipwire/sipi-read-id", test_read_and_id);
    qtest_add_func("mpc5744p-zipwire/sipi-trigger", test_trigger);
    qtest_add_func("mpc5744p-zipwire/sipi-target-write", test_target_write);
    qtest_add_func("mpc5744p-zipwire/sipi-timeout", test_timeout);
    return g_test_run();
}
