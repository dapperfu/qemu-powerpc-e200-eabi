/*
 * qtest for the MPC5744P FlexRay controller (FLEXRAY_0)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 *
 * Expected values come from MPC5744PRM Rev. 6 chapter 50. The test plays
 * the firmware through qtest and a second FlexRay node through a
 * flexray-host-socket (the frame format is in
 * net/flexray/flexray_host_socket.c). The core stays halted: the machine
 * has no boot image.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include <sys/socket.h>
#include <sys/un.h>
#include "qemu/bswap.h"
#include "libqtest.h"

#define FR          0xFFE50000
#define MVR         0x00
#define MCR         0x02
#define SYMBADHR    0x04
#define SYMBADLR    0x06
#define MBDSR       0x0C
#define MBSSUTR     0x0E
#define POCR        0x14
#define GIFER       0x16
#define PIFR0       0x18
#define PIFR1       0x1A
#define CASERCR     0x24
#define PSR0        0x28
#define PSR1        0x2A
#define PSR3        0x2E
#define MTCTR       0x30
#define CYCTR       0x32
#define SLTCTAR     0x34
#define SYMATOR     0x3E
#define PCR(n)      (0xA0 + 2 * (n))
#define EERAR       0xF4
#define MBCCSR(n)   (0x800 + 8 * (n))
#define MBCCFR(n)   (0x802 + 8 * (n))
#define MBFIDR(n)   (0x804 + 8 * (n))
#define MBIDXR(n)   (0x806 + 8 * (n))
#define MBDOR(n)    (0x1000 + 2 * (n))

#define MCR_MEN     0x8000
#define MCR_CHB     0x1000
#define MCR_CHA     0x0800

#define CMD_ALLOW_COLDSTART 0
#define CMD_CONFIG          2
#define CMD_READY           4
#define CMD_RUN             5

#define POC_CONFIG          1
#define POC_READY           3
#define POC_NORMAL_ACTIVE   5
#define POC_STARTUP         7

#define MB_MTD      0x1000
#define MB_CMT      0x0800
#define MB_EDT      0x0400
#define MB_MBIE     0x0100
#define MB_DUP      0x0010
#define MB_DVAL     0x0008
#define MB_EDS      0x0004
#define MB_MBIF     0x0001

#define F_NULL      0x02
#define F_SYNC      0x04
#define F_STARTUP   0x08
#define F_ERR_CRC   0x80

#define IRQ_RB      8

/* The FlexRay memory area in system RAM */
#define SMBA        0x40010000
#define HDR(i)      (SMBA + 8 * (i))
#define DATA(i)     (SMBA + 0x100 + 0x20 * (i))

/* 1 ms cycles: 40000 microticks of 25 ns, 1000 macroticks of 1 us */
#define CYCLE_NS    1000000

typedef struct Node {
    QTestState *qts;
    int fd;
    char *dir;
    char *path;
} Node;

static uint16_t fr_readw(QTestState *qts, uint32_t off)
{
    return qtest_readw(qts, FR + off);
}

static void fr_writew(QTestState *qts, uint32_t off, uint16_t val)
{
    qtest_writew(qts, FR + off, val);
}

static unsigned int poc_state(QTestState *qts)
{
    return (fr_readw(qts, PSR0) >> 8) & 7;
}

static uint16_t crc16(const uint8_t *p, size_t len)
{
    uint16_t crc = 0xffff;
    int i;

    while (len--) {
        crc ^= (uint16_t)*p++ << 8;
        for (i = 0; i < 8; i++) {
            crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1;
        }
    }
    return crc;
}

/* Send a FlexRay frame from the peer (e200 bus protocol, type 3) */
static void peer_send(Node *n, int ch, uint8_t cycle, uint8_t flags,
                      uint16_t id, const uint8_t *data, uint8_t words)
{
    uint8_t buf[512];
    size_t len = 2 + 10 + 8 + 2 * words;

    stw_be_p(buf, len);
    buf[2] = 3;
    buf[3] = ch;
    stq_be_p(buf + 4, 0);
    buf[12] = cycle;
    buf[13] = flags;
    stw_be_p(buf + 14, id);
    buf[16] = words;
    buf[17] = 0;
    stw_be_p(buf + 18, 0x123);
    memcpy(buf + 20, data, 2 * words);
    stw_be_p(buf + len, crc16(buf + 2, len - 2));
    g_assert_cmpint(write(n->fd, buf, len + 2), ==, len + 2);
}

static bool read_full(int fd, uint8_t *buf, size_t len)
{
    while (len) {
        ssize_t r = read(fd, buf, len);

        if (r <= 0) {
            return false;
        }
        buf += r;
        len -= r;
    }
    return true;
}

/* The next frame QEMU sent; false on time-out */
static bool peer_recv(Node *n, int *ch, uint8_t *cycle, uint8_t *flags,
                      uint16_t *id, uint8_t *data, uint8_t *words)
{
    uint8_t buf[1100];
    uint16_t len;

    if (!read_full(n->fd, buf, 2)) {
        return false;
    }
    len = lduw_be_p(buf);
    g_assert_cmpuint(len, >=, 20);
    g_assert_true(read_full(n->fd, buf + 2, len));
    g_assert_cmpuint(crc16(buf + 2, len - 2), ==, lduw_be_p(buf + len));
    g_assert_cmpuint(buf[2], ==, 3);
    *ch = buf[3];
    *cycle = buf[12];
    *flags = buf[13];
    *id = lduw_be_p(buf + 14);
    *words = buf[16];
    memcpy(data, buf + 20, 2 * *words);
    return true;
}

static Node *node_start(void)
{
    Node *n = g_new0(Node, 1);
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    struct timeval tv = { .tv_sec = 0, .tv_usec = 200000 };
    g_autofree char *args = NULL;

    n->dir = g_dir_make_tmp("e200-flexray-XXXXXX", NULL);
    g_assert_nonnull(n->dir);
    n->path = g_build_filename(n->dir, "fr", NULL);
    args = g_strdup_printf("-object flexray-bus,id=frbus0 "
                           "-chardev socket,id=fr,path=%s,server=on,wait=off "
                           "-object flexray-host-socket,id=frhost,"
                           "flexraybus=frbus0,chardev=fr "
                           "-M devkit-mpc5744p,flexraybus0=frbus0", n->path);
    n->qts = qtest_init(args);
    n->fd = socket(AF_UNIX, SOCK_STREAM, 0);
    g_assert_cmpint(n->fd, >=, 0);
    strcpy(addr.sun_path, n->path);
    g_assert_cmpint(connect(n->fd, (struct sockaddr *)&addr, sizeof(addr)),
                    ==, 0);
    setsockopt(n->fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    /* Let the main loop accept the connection */
    for (int i = 0; i < 10; i++) {
        fr_readw(n->qts, MVR);
        g_usleep(10000);
    }
    qtest_irq_intercept_out_named(n->qts, "/machine/soc/flexray_0",
                                  "sysbus-irq");
    return n;
}

static void node_stop(Node *n)
{
    close(n->fd);
    qtest_quit(n->qts);
    unlink(n->path);
    rmdir(n->dir);
    g_free(n->path);
    g_free(n->dir);
    g_free(n);
}

static void command(QTestState *qts, unsigned int cmd)
{
    fr_writew(qts, POCR, cmd);
}

/*
 * Configure: 10 static slots of 50 MT, key slot 1 (startup and sync),
 * 4-word static payload. MB0 transmits in slot 1 on both channels, MB1
 * receives slot 3 on A, MB2 slot 4 on A.
 */
static void configure(QTestState *qts)
{
    static const uint8_t tx[8] = { 0x11, 0x22, 0x33, 0x44,
                                   0x55, 0x66, 0x77, 0x88 };
    int i;

    fr_writew(qts, MCR, MCR_CHA | MCR_CHB);
    fr_writew(qts, SYMBADHR, SMBA >> 16);
    fr_writew(qts, SYMBADLR, SMBA & 0xFFFF);
    fr_writew(qts, MCR, MCR_MEN | MCR_CHA | MCR_CHB);
    g_assert_cmphex(fr_readw(qts, MCR), ==, MCR_MEN | MCR_CHA | MCR_CHB);

    command(qts, CMD_CONFIG);
    g_assert_cmpuint(poc_state(qts), ==, POC_CONFIG);

    fr_writew(qts, PCR(0), 50);             /* gdStaticSlot */
    fr_writew(qts, PCR(2), 10);             /* gNumberOfStaticSlots */
    fr_writew(qts, PCR(3), 2);              /* gColdstartAttempts */
    fr_writew(qts, PCR(10), 1000);          /* gMacroPerCycle */
    fr_writew(qts, PCR(11), 0xC000);        /* key slot: startup, sync */
    fr_writew(qts, PCR(15), 400);           /* pdListenTimeout - 1 */
    fr_writew(qts, PCR(18), 1);             /* pKeySlotId */
    fr_writew(qts, PCR(19), 4);             /* gPayloadLengthStatic */
    fr_writew(qts, PCR(23), 40000);         /* pMicroPerCycle */

    fr_writew(qts, MBSSUTR, 0x0303);
    fr_writew(qts, MBDSR, 0x0808);
    for (i = 0; i < 3; i++) {
        fr_writew(qts, MBFIDR(i), i ? i + 2 : 1);
        fr_writew(qts, MBIDXR(i), i);
        fr_writew(qts, MBDOR(i), DATA(i) - SMBA);
        fr_writew(qts, MBCCFR(i), i ? 0x4000 : 0x6000);
        fr_writew(qts, MBCCSR(i), i ? 0 : MB_MTD);
        fr_writew(qts, MBCCSR(i), MB_EDT);
        g_assert_true(fr_readw(qts, MBCCSR(i)) & MB_EDS);
    }
    qtest_writew(qts, HDR(0), 0x0001);      /* FID 1 */
    qtest_writew(qts, HDR(0) + 2, 4);
    qtest_memwrite(qts, DATA(0), tx, sizeof(tx));

    command(qts, CMD_READY);
    g_assert_cmpuint(poc_state(qts), ==, POC_READY);
}

static void test_reset(void)
{
    Node *n = node_start();
    QTestState *qts = n->qts;

    g_assert_cmphex(fr_readw(qts, MVR), ==, 0xA468);
    g_assert_cmphex(fr_readw(qts, MCR), ==, 0);
    g_assert_cmphex(fr_readw(qts, MBSSUTR), ==, 0x3F3F);
    g_assert_cmphex(fr_readw(qts, SYMATOR), ==, 0x0006);
    g_assert_cmphex(fr_readw(qts, EERAR), ==, 0x7000);
    g_assert_cmphex(fr_readw(qts, PSR0), ==, 0);
    g_assert_cmphex(fr_readw(qts, GIFER), ==, 0);
    g_assert_cmphex(fr_readw(qts, CYCTR), ==, 0);

    /* PCRs are written in POC:config only, listen time-out checked */
    fr_writew(qts, MCR, MCR_MEN | MCR_CHA);
    fr_writew(qts, PCR(0), 50);
    g_assert_cmphex(fr_readw(qts, PCR(0)), ==, 0);
    command(qts, CMD_RUN);
    g_assert_cmphex(fr_readw(qts, PIFR1) & 0x4000, ==, 0x4000);  /* IPC */
    command(qts, CMD_CONFIG);
    command(qts, CMD_READY);
    g_assert_cmphex(fr_readw(qts, PIFR0) & 0x2000, ==, 0x2000);  /* ILCF */
    g_assert_cmpuint(poc_state(qts), ==, 6);                      /* halt */
    node_stop(n);
}

static Node *start_normal_active(void)
{
    static const uint8_t none[2];
    Node *n = node_start();
    QTestState *qts = n->qts;
    uint8_t cycle, flags, words, data[256];
    uint16_t id;
    int ch, i;

    configure(qts);
    command(qts, CMD_ALLOW_COLDSTART);
    fr_writew(qts, MBCCSR(0), MB_CMT);
    command(qts, CMD_RUN);
    g_assert_cmpuint(poc_state(qts), ==, POC_STARTUP);

    /* The peer, the second coldstart node, answers in slot 2 */
    peer_send(n, 0, 0xff, F_SYNC | F_STARTUP, 2, none, 0);
    for (i = 0; i < 10 && poc_state(qts) != POC_NORMAL_ACTIVE; i++) {
        qtest_clock_step(qts, CYCLE_NS);
    }
    g_assert_cmpuint(poc_state(qts), ==, POC_NORMAL_ACTIVE);
    g_assert_cmphex(fr_readw(qts, PSR1) & 0x4000, ==, 0x4000);   /* CSP */

    /* Our startup frame went out in the key slot */
    g_assert_true(peer_recv(n, &ch, &cycle, &flags, &id, data, &words));
    g_assert_cmpuint(id, ==, 1);
    g_assert_cmphex(flags & (F_SYNC | F_STARTUP), ==, F_SYNC | F_STARTUP);
    /* Drain the rest */
    while (peer_recv(n, &ch, &cycle, &flags, &id, data, &words)) {
        ;
    }
    return n;
}

static void test_cycle(void)
{
    Node *n = start_normal_active();
    QTestState *qts = n->qts;
    uint16_t c0 = fr_readw(qts, CYCTR);

    qtest_clock_step(qts, 3 * CYCLE_NS);
    g_assert_cmpuint(fr_readw(qts, CYCTR), ==, (c0 + 3) & 63);
    g_assert_cmphex(fr_readw(qts, PIFR0) & 1, ==, 1);             /* CYS */
    g_assert_cmpuint(fr_readw(qts, MTCTR), <, 1000);
    g_assert_cmpuint(fr_readw(qts, SLTCTAR), >=, 1);
    node_stop(n);
}

static void test_transmit(void)
{
    static const uint8_t tx[8] = { 0xde, 0xad, 0xbe, 0xef,
                                   0x01, 0x02, 0x03, 0x04 };
    Node *n = start_normal_active();
    QTestState *qts = n->qts;
    uint8_t cycle, flags, words, data[256];
    uint16_t id;
    int ch;
    bool seen[2] = { false, false };

    qtest_memwrite(qts, DATA(0), tx, sizeof(tx));
    fr_writew(qts, MBCCSR(0), MB_MBIF);
    fr_writew(qts, MBCCSR(0), MB_CMT);
    qtest_clock_step(qts, CYCLE_NS);
    while (peer_recv(n, &ch, &cycle, &flags, &id, data, &words)) {
        if (id == 1 && !(flags & F_NULL)) {
            g_assert_cmpuint(words, ==, 4);
            g_assert_cmpmem(data, 8, tx, 8);
            seen[ch] = true;
        }
    }
    g_assert_true(seen[0] && seen[1]);
    /* Event mode: CMT cleared, MBIF set, TCA and TCB in the slot status */
    g_assert_cmphex(fr_readw(qts, MBCCSR(0)) & (MB_CMT | MB_MBIF), ==,
                    MB_MBIF);
    g_assert_cmphex(qtest_readw(qts, HDR(0) + 6), ==, 0x0101);
    g_assert_cmphex(fr_readw(qts, GIFER) & 0x0100, ==, 0);   /* no MBIE */
    node_stop(n);
}

static void test_receive(void)
{
    static const uint8_t rx[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    Node *n = start_normal_active();
    QTestState *qts = n->qts;
    uint8_t buf[8];
    int i;

    fr_writew(qts, GIFER, 0x0002);                   /* RBIE */
    fr_writew(qts, MBCCSR(1), MB_MBIE);
    fr_writew(qts, MBCCSR(1), MB_MBIE | MB_MBIF);
    peer_send(n, 0, 0xff, 0, 3, rx, 4);
    for (i = 0; i < 20 && !(fr_readw(qts, MBCCSR(1)) & MB_DUP); i++) {
        qtest_clock_step(qts, CYCLE_NS);
    }
    g_assert_cmphex(fr_readw(qts, MBCCSR(1)) & (MB_DUP | MB_DVAL | MB_MBIF),
                    ==, MB_DUP | MB_DVAL | MB_MBIF);
    g_assert_cmphex(fr_readw(qts, GIFER) & 0x0200, ==, 0x0200);
    g_assert_true(qtest_get_irq(qts, IRQ_RB));
    qtest_memread(qts, DATA(1), buf, sizeof(buf));
    g_assert_cmpmem(buf, 8, rx, 8);
    g_assert_cmphex(qtest_readw(qts, HDR(1)) & 0x27FF, ==, 0x2003);
    g_assert_cmphex(qtest_readw(qts, HDR(1) + 2) & 0x7F, ==, 4);
    g_assert_cmphex(qtest_readw(qts, HDR(1) + 6) & 0xFF, ==, 0xA0); /* VF NF */

    /* Clearing MBIF drops the interrupt until the next update */
    fr_writew(qts, MBCCSR(1), MB_MBIE | MB_MBIF);
    g_assert_false(qtest_get_irq(qts, IRQ_RB));
    node_stop(n);
}

static void test_crc_error(void)
{
    static const uint8_t rx[8];
    Node *n = start_normal_active();
    QTestState *qts = n->qts;
    int i;

    fr_writew(qts, PSR3, 0xFFFF);
    peer_send(n, 0, 0xff, F_ERR_CRC, 4, rx, 4);
    for (i = 0; i < 20 && !fr_readw(qts, CASERCR); i++) {
        qtest_clock_step(qts, CYCLE_NS);
    }
    g_assert_cmpuint(fr_readw(qts, CASERCR), ==, 1);
    g_assert_cmphex(fr_readw(qts, PSR3) & 0x0002, ==, 0x0002);     /* ASEA */
    g_assert_cmphex(qtest_readw(qts, HDR(2) + 6) & 0xFF, ==, 0x08); /* SEA */
    g_assert_cmphex(fr_readw(qts, MBCCSR(2)) & (MB_DUP | MB_DVAL), ==, 0);
    node_stop(n);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/mpc5744p-flexray/reset", test_reset);
    qtest_add_func("/mpc5744p-flexray/cycle", test_cycle);
    qtest_add_func("/mpc5744p-flexray/transmit", test_transmit);
    qtest_add_func("/mpc5744p-flexray/receive", test_receive);
    qtest_add_func("/mpc5744p-flexray/crc-error", test_crc_error);
    return g_test_run();
}
