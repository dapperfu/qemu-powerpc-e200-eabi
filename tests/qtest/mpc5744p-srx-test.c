/*
 * qtest for the MPC5744P SENT receiver (SRX)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md.
 *
 * Expected values come from MPC5744PRM Rev. 6 chapter 51: the reset
 * values of the memory map (51.3), the field layout of 51.3.1-51.3.25,
 * the diagnostics of 51.4.7 and the FIFO of 51.4.2.1, four deep (7.10.5).
 * The sensor is this test, on the chardev "srx0", speaking the framed
 * protocol of include/hw/net/e200_busproto.h.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include <sys/socket.h>
#include <sys/un.h>
#include "libqtest.h"
#include "hw/net/e200_busproto.h"

#define SRX0        0xFFE5C000
#define SRX1        0xFBE5C000
#define SRX0_PATH   "/machine/soc/srx_0"

#define GBL_CTRL        0x00
#define CHNL_EN         0x04
#define GBL_STATUS      0x08
#define FMSG_RDY        0x0C
#define SMSG_RDY        0x10
#define DATA_CTRL1      0x18
#define FDMA_CTRL       0x28
#define SDMA_CTRL       0x2C
#define FRDY_IE         0x34
#define SRDY_IE         0x38
#define DMA_FMSG_DATA   0x40
#define CH_CLK_CTRL(n)  (0x60 + 0x10 * (n))
#define CH_STATUS(n)    (0x64 + 0x10 * (n))
#define CH_CONFIG(n)    (0x68 + 0x10 * (n))
#define CH_FMSG_DATA(n) (0x160 + 0x18 * (n))
#define CH_FMSG_CRC(n)  (0x164 + 0x18 * (n))
#define CH_FMSG_TS(n)   (0x168 + 0x18 * (n))
#define CH_SMSG_BIT3(n) (0x16C + 0x18 * (n))
#define CH_SMSG_BIT2(n) (0x170 + 0x18 * (n))
#define CH_SMSG_TS(n)   (0x174 + 0x18 * (n))

#define GBL_SENT_EN     0x00000001
#define GBL_FAST_CLR    0x00000010
#define GBL_FIFO_EN     0x00000040
#define GBL_FIFOWM(n)   ((n) << 16)
#define GBL_TSPRSC(n)   ((n) << 24)
#define GBL_FMFO        0x00000400
#define ST_CAL_LEN_ERR  0x00200000
#define ST_NIB_VAL_ERR  0x00080000
#define ST_FMSG_CRC_ERR 0x00020000
#define ST_FMSG_OFLW    0x01000000
#define CFG_RESET       0x00000104

/* IRCOSC is 16 MHz: 48 cycles make a 3 us tick */
#define TICK_NS     3000
#define PRSC        48

enum { IRQ_FAST, IRQ_SLOW, IRQ_ERR };

static char *boot_image;

/* A boot sector, so that the machine does not enter static mode */
static void make_boot_image(void)
{
    static const uint8_t img[8] = {
        0x00, 0x5A, 0x00, 0x00, 0x00, 0xFA, 0x00, 0x08,
    };
    GError *err = NULL;
    int fd = g_file_open_tmp("mpc5744p-boot-XXXXXX.bin", &boot_image, &err);

    g_assert_no_error(err);
    g_assert_cmpint(write(fd, img, sizeof(img)), ==, sizeof(img));
    close(fd);
}

typedef struct Ctx {
    QTestState *qts;
    int fd;
    char *dir;
    char *path;
} Ctx;

static void start(Ctx *c)
{
    struct sockaddr_un addr = { .sun_family = AF_UNIX };

    c->dir = g_dir_make_tmp("qtest-srx-XXXXXX", NULL);
    g_assert_nonnull(c->dir);
    c->path = g_strdup_printf("%s/sock", c->dir);
    c->qts = qtest_initf("-M devkit-mpc5744p -cpu e200z446n3 "
                         "-device loader,file=%s,addr=0x00FA0000,"
                         "force-raw=on "
                         "-chardev socket,id=srx0,path=%s,server=on,wait=off",
                         boot_image, c->path);
    c->fd = socket(AF_UNIX, SOCK_STREAM, 0);
    g_assert_cmpint(c->fd, >=, 0);
    g_strlcpy(addr.sun_path, c->path, sizeof(addr.sun_path));
    g_assert_cmpint(connect(c->fd, (struct sockaddr *)&addr,
                            sizeof(addr)), ==, 0);
}

static void stop(Ctx *c)
{
    close(c->fd);
    qtest_quit(c->qts);
    unlink(c->path);
    rmdir(c->dir);
    g_free(c->path);
    g_free(c->dir);
}

static uint32_t rd(Ctx *c, uint32_t off)
{
    return qtest_readl(c->qts, SRX0 + off);
}

static void wr(Ctx *c, uint32_t off, uint32_t val)
{
    qtest_writel(c->qts, SRX0 + off, val);
}

/* J2716 CRC-4, recommended form */
static uint8_t crc4(const uint8_t *nib, int n)
{
    static const uint8_t tab[16] = {
        0, 13, 7, 10, 14, 3, 9, 4, 1, 12, 6, 11, 15, 2, 8, 5,
    };
    uint8_t crc = 5;
    int i;

    for (i = 0; i < n; i++) {
        crc = nib[i] ^ tab[crc];
    }
    return tab[crc];
}

/* Send one message of status @scn and six data nibbles @d */
static void send_msg(Ctx *c, uint16_t cal, uint8_t scn, const uint8_t *d,
                     int bad_crc, int bad_nibble)
{
    E200BusProtoFrame f = { .type = E200_BUSPROTO_SENT, .channel = 0 };
    uint8_t buf[E200_BUSPROTO_MAX_FRAME];
    uint16_t pulse[9];
    size_t len;
    int i;

    pulse[0] = cal;
    pulse[1] = 12 + scn;
    for (i = 0; i < 6; i++) {
        pulse[2 + i] = 12 + d[i];
    }
    pulse[8] = 12 + (crc4(d, 6) ^ bad_crc);
    if (bad_nibble) {
        pulse[3] = 30;
    }
    stl_be_p(f.payload, TICK_NS);
    f.payload[4] = 9;
    for (i = 0; i < 9; i++) {
        stw_be_p(f.payload + 5 + 2 * i, pulse[i]);
    }
    f.len = 5 + 2 * 9;
    len = e200_busproto_encode(&f, buf);
    g_assert_cmpint(write(c->fd, buf, len), ==, len);
}

/* Let QEMU's main loop take the bytes, until @off has any of @mask */
static void wait_for(Ctx *c, uint32_t off, uint32_t mask)
{
    int i;

    for (i = 0; i < 2000; i++) {
        if (rd(c, off) & mask) {
            return;
        }
        g_usleep(1000);
    }
    g_assert_not_reached();
}

/* Give QEMU time to take a message that changes no register */
static void settle(Ctx *c)
{
    int i;

    for (i = 0; i < 50; i++) {
        rd(c, GBL_CTRL);
        g_usleep(1000);
    }
}

/* Channel 0: 3 us tick, six nibbles, then enable */
static void setup(Ctx *c, uint32_t gbl, uint32_t config)
{
    wr(c, CH_CLK_CTRL(0), PRSC);
    wr(c, CH_CONFIG(0), config);
    wr(c, DATA_CTRL1, 0x66000000);
    wr(c, GBL_CTRL, gbl | GBL_TSPRSC(15) | GBL_SENT_EN);
    wr(c, CHNL_EN, 1);
}

static void test_reset(void)
{
    Ctx c;
    int n;

    start(&c);
    g_assert_cmphex(rd(&c, GBL_CTRL), ==, 0x00010010);
    g_assert_cmphex(rd(&c, DATA_CTRL1), ==, 0x11000000);
    for (n = 0; n < 2; n++) {
        g_assert_cmphex(rd(&c, CH_CLK_CTRL(n)), ==, 0x00008000);
        g_assert_cmphex(rd(&c, CH_STATUS(n)), ==, 0);
        g_assert_cmphex(rd(&c, CH_CONFIG(n)), ==, CFG_RESET);
        g_assert_cmphex(rd(&c, CH_FMSG_DATA(n)), ==, 0);
        g_assert_cmphex(rd(&c, CH_SMSG_BIT3(n)), ==, 0);
    }
    g_assert_cmphex(rd(&c, CHNL_EN), ==, 0);
    g_assert_cmphex(rd(&c, GBL_STATUS), ==, 0);
    g_assert_cmphex(qtest_readl(c.qts, SRX1 + GBL_CTRL), ==, 0x00010010);

    /* Write masks: reserved bits and CM_PRSC read as written zero */
    wr(&c, GBL_CTRL, 0xFFFFFFFE);
    g_assert_cmphex(rd(&c, GBL_CTRL), ==, 0xFF1F0054);
    wr(&c, DATA_CTRL1, 0xFFFFFFFF);
    g_assert_cmphex(rd(&c, DATA_CTRL1), ==, 0x77000000);
    wr(&c, CH_CLK_CTRL(1), 0xFFFFFFFF);
    g_assert_cmphex(rd(&c, CH_CLK_CTRL(1)), ==, 0x0000BFFF);
    wr(&c, CHNL_EN, 0xFFFFFFFF);
    g_assert_cmphex(rd(&c, CHNL_EN), ==, 3);
    /* Enabled: the clock control is locked, CONFIG keeps all but IEs */
    wr(&c, CH_CLK_CTRL(1), 5);
    g_assert_cmphex(rd(&c, CH_CLK_CTRL(1)), ==, 0x0000BFFF);
    wr(&c, CH_CONFIG(1), 0xFFFFFFFF);
    g_assert_cmphex(rd(&c, CH_CONFIG(1)), ==, 0x0F7F0104);
    wr(&c, CHNL_EN, 0);

    /* FRDY_IE and FDMA_EN exclude each other (51.3.7, 51.3.9) */
    wr(&c, FRDY_IE, 1);
    wr(&c, FDMA_CTRL, 3);
    g_assert_cmphex(rd(&c, FDMA_CTRL), ==, 2);
    wr(&c, FRDY_IE, 3);
    g_assert_cmphex(rd(&c, FRDY_IE), ==, 1);
    wr(&c, SRDY_IE, 0xFFFFFFFF);
    g_assert_cmphex(rd(&c, SRDY_IE), ==, 3);
    wr(&c, SDMA_CTRL, 3);
    g_assert_cmphex(rd(&c, SDMA_CTRL), ==, 0);
    stop(&c);
}

static void test_fast(void)
{
    static const uint8_t d[6] = { 1, 2, 3, 4, 5, 6 };
    uint32_t ts;
    Ctx c;

    start(&c);
    qtest_irq_intercept_out_named(c.qts, SRX0_PATH, "sysbus-irq");
    setup(&c, GBL_FAST_CLR, CFG_RESET);
    wr(&c, FRDY_IE, 1);
    g_assert_false(qtest_get_irq(c.qts, IRQ_FAST));

    qtest_clock_step(c.qts, 1000000);
    send_msg(&c, 56, 0x9, d, 0, 0);
    wait_for(&c, FMSG_RDY, 1);
    g_assert_true(qtest_get_irq(c.qts, IRQ_FAST));
    g_assert_false(qtest_get_irq(c.qts, IRQ_ERR));
    g_assert_cmphex(rd(&c, CH_STATUS(0)), ==, 0);
    /* COMP_EN written 0: CM_PRSC is PRSC */
    g_assert_cmphex(rd(&c, CH_CLK_CTRL(0)), ==, 0x00300030);

    g_assert_cmphex(rd(&c, CH_FMSG_DATA(0)), ==, 0x09123456);
    g_assert_true(qtest_get_irq(c.qts, IRQ_FAST));
    g_assert_cmphex(rd(&c, CH_FMSG_CRC(0)), ==, crc4(d, 6) << 16);
    ts = rd(&c, CH_FMSG_TS(0));
    /*
     * 1 us time stamp clock: 1 ms less the pulses of 3 us ticks after
     * the calibration pulse, 21 + 93 + 12 + CRC
     */
    g_assert_cmpuint(ts, ==, 1000 - 3 * (126 + crc4(d, 6)));
    g_assert_cmpuint(ts, <=, 1000);
    /* All three read with FAST_CLR: the message is gone */
    g_assert_cmphex(rd(&c, FMSG_RDY), ==, 0);
    g_assert_false(qtest_get_irq(c.qts, IRQ_FAST));
    stop(&c);
}

static void test_errors(void)
{
    static const uint8_t d[6] = { 0xA, 0xB, 0xC, 0xD, 0xE, 0xF };
    Ctx c;

    start(&c);
    qtest_irq_intercept_out_named(c.qts, SRX0_PATH, "sysbus-irq");
    setup(&c, GBL_FAST_CLR, CFG_RESET | ST_FMSG_CRC_ERR);

    send_msg(&c, 56, 0, d, 1, 0);
    wait_for(&c, CH_STATUS(0), ST_FMSG_CRC_ERR);
    g_assert_true(qtest_get_irq(c.qts, IRQ_ERR));
    g_assert_cmphex(rd(&c, FMSG_RDY), ==, 0);
    wr(&c, CH_STATUS(0), ST_FMSG_CRC_ERR);
    g_assert_cmphex(rd(&c, CH_STATUS(0)), ==, 0);
    g_assert_false(qtest_get_irq(c.qts, IRQ_ERR));

    /* 40 ticks against 56: 29% short, outside 20% (CAL_RNG 0) */
    send_msg(&c, 40, 0, d, 0, 0);
    wait_for(&c, CH_STATUS(0), ST_CAL_LEN_ERR);
    /* A nibble of 30 ticks, beyond 27.5 */
    send_msg(&c, 56, 0, d, 0, 1);
    wait_for(&c, CH_STATUS(0), ST_NIB_VAL_ERR);
    g_assert_cmphex(rd(&c, FMSG_RDY), ==, 0);
    g_assert_false(qtest_get_irq(c.qts, IRQ_ERR));
    stop(&c);
}

static void test_slow(void)
{
    static const uint8_t d[6] = { 0 };
    /* Short serial message: ID 0x5, data 0xA7 */
    uint8_t nib[3] = { 0x5, 0xA, 0x7 };
    uint16_t bit2 = 0x5A70 | crc4(nib, 3);
    Ctx c;
    int i;

    start(&c);
    qtest_irq_intercept_out_named(c.qts, SRX0_PATH, "sysbus-irq");
    setup(&c, GBL_FAST_CLR, CFG_RESET);
    wr(&c, SRDY_IE, 1);
    qtest_clock_step(c.qts, 1000000);
    for (i = 0; i < 16; i++) {
        uint8_t scn = (i == 0 ? 8 : 0) | ((bit2 >> (15 - i)) & 1) << 2;

        send_msg(&c, 56, scn, d, 0, 0);
    }
    wait_for(&c, SMSG_RDY, 1);
    g_assert_true(qtest_get_irq(c.qts, IRQ_SLOW));
    g_assert_cmphex(rd(&c, CH_SMSG_BIT3(0)), ==, 0);
    g_assert_cmphex(rd(&c, CH_SMSG_BIT2(0)), ==,
                    ((uint32_t)crc4(nib, 3) << 16) | 0x5A7);
    g_assert_cmpuint(rd(&c, CH_SMSG_TS(0)), >, 0);
    g_assert_cmphex(rd(&c, SMSG_RDY), ==, 0);
    g_assert_false(qtest_get_irq(c.qts, IRQ_SLOW));
    stop(&c);
}

static void test_fifo_overflow(void)
{
    static const uint8_t d[6] = { 7, 7, 7, 7, 7, 7 };
    Ctx c;
    int i;

    start(&c);
    qtest_irq_intercept_out_named(c.qts, SRX0_PATH, "dma-req");
    wr(&c, FDMA_CTRL, 1);
    setup(&c, GBL_FAST_CLR | GBL_FIFO_EN | GBL_FIFOWM(2), CFG_RESET);

    send_msg(&c, 56, 1, d, 0, 0);
    settle(&c);
    g_assert_false(qtest_get_irq(c.qts, 0));
    for (i = 2; i <= 5; i++) {
        send_msg(&c, 56, i, d, 0, 0);
    }
    wait_for(&c, GBL_STATUS, GBL_FMFO);
    g_assert_true(qtest_get_irq(c.qts, 0));
    /* DMA channels do not set F_RDY or overflow the channel */
    g_assert_cmphex(rd(&c, FMSG_RDY), ==, 0);
    g_assert_cmphex(rd(&c, CH_STATUS(0)) & ST_FMSG_OFLW, ==, 0);

    /* Four entries: 1, 2, 3, then 5 over 4 */
    for (i = 0; i < 4; i++) {
        static const uint8_t scn[4] = { 1, 2, 3, 5 };

        g_assert_cmphex(rd(&c, DMA_FMSG_DATA), ==,
                        ((uint32_t)scn[i] << 24) | 0x777777);
        g_assert_cmphex(rd(&c, DMA_FMSG_DATA), ==, crc4(d, 6) << 16);
        rd(&c, DMA_FMSG_DATA);
    }
    g_assert_false(qtest_get_irq(c.qts, 0));
    wr(&c, GBL_STATUS, GBL_FMFO);
    g_assert_cmphex(rd(&c, GBL_STATUS), ==, 0);
    /* Empty: underflow */
    rd(&c, DMA_FMSG_DATA);
    g_assert_cmphex(rd(&c, GBL_STATUS), ==, 0x200);
    stop(&c);
}

int main(int argc, char **argv)
{
    int ret;

    g_test_init(&argc, &argv, NULL);
    make_boot_image();
    qtest_add_func("mpc5744p-srx/reset", test_reset);
    qtest_add_func("mpc5744p-srx/fast", test_fast);
    qtest_add_func("mpc5744p-srx/errors", test_errors);
    qtest_add_func("mpc5744p-srx/slow", test_slow);
    qtest_add_func("mpc5744p-srx/fifo-overflow", test_fifo_overflow);
    ret = g_test_run();
    unlink(boot_image);
    g_free(boot_image);
    return ret;
}
