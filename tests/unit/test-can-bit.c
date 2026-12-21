/*
 * Bit-level classic CAN node: unit test
 *
 * e200 fork only; not an upstream QEMU file
 * (docs/devel/code-provenance.rst).
 *
 * The nodes share a wired-AND bus and one bit clock: each step takes the
 * level of every node, puts their AND on the bus and has every node
 * sample it.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/net/can_bit.h"

#define NODES   3
#define TRACE   512

typedef struct Bus {
    CanBitNode node[NODES];
    /* A frame each node still has to send */
    const qemu_can_frame *pending[NODES];
    uint8_t level[TRACE][NODES];
    uint8_t bus[TRACE];
    /* Steps in which something other than a node holds the bus dominant */
    int jam_from, jam_to;
    int steps;
    /* What each node last received and how often it did */
    qemu_can_frame rx[NODES];
    int rx_count[NODES];
    int tx_count[NODES];
    int lost[NODES];
    CanBitError err[NODES];
    int err_count[NODES];
} Bus;

static void bus_init(Bus *b)
{
    int i;

    memset(b, 0, sizeof(*b));
    b->jam_from = b->jam_to = -1;
    for (i = 0; i < NODES; i++) {
        b->node[i].ack = true;
        b->node[i].error_flag = true;
        can_bit_reset(&b->node[i]);
    }
}

static void bus_step(Bus *b)
{
    bool sof = false;
    bool bus = true;
    int i;

    g_assert_cmpint(b->steps, <, TRACE);
    /* The owner's part: start a pending frame, follow another's SOF */
    for (i = 0; i < NODES; i++) {
        if (b->pending[i] && can_bit_idle(&b->node[i])) {
            can_bit_begin_tx(&b->node[i], b->pending[i]);
            sof = true;
        }
    }
    for (i = 0; sof && i < NODES; i++) {
        if (can_bit_idle(&b->node[i])) {
            can_bit_begin_rx(&b->node[i]);
        }
    }

    for (i = 0; i < NODES; i++) {
        b->level[b->steps][i] = can_bit_level(&b->node[i]);
        bus &= b->level[b->steps][i];
    }
    if (b->steps >= b->jam_from && b->steps < b->jam_to) {
        bus = false;
    }
    b->bus[b->steps] = bus;
    for (i = 0; i < NODES; i++) {
        switch (can_bit_sample(&b->node[i], bus)) {
        case CAN_BIT_EV_RX:
            b->rx[i] = *can_bit_frame(&b->node[i]);
            b->rx_count[i]++;
            break;
        case CAN_BIT_EV_TX:
            b->pending[i] = NULL;
            b->tx_count[i]++;
            break;
        case CAN_BIT_EV_ARB_LOST:
            b->lost[i]++;
            break;
        case CAN_BIT_EV_ERROR:
            b->err[i] = can_bit_error(&b->node[i]);
            b->err_count[i]++;
            break;
        default:
            break;
        }
    }
    b->steps++;
}

static void bus_run(Bus *b, int steps)
{
    while (steps--) {
        bus_step(b);
    }
}

static qemu_can_frame frame(uint32_t id, unsigned dlc, uint64_t data)
{
    qemu_can_frame f = { .can_id = id, .can_dlc = dlc };
    unsigned i;

    for (i = 0; i < dlc && !(id & QEMU_CAN_RTR_FLAG); i++) {
        f.data[i] = data >> (8 * (7 - i));
    }
    return f;
}

static size_t wire(const qemu_can_frame *f, uint8_t *out)
{
    uint8_t plain[CAN_BIT_MAX_PLAIN];

    return can_bit_stuff(plain, can_bit_encode(f, plain), out);
}

static void assert_same(const qemu_can_frame *a, const qemu_can_frame *b)
{
    g_assert_cmphex(a->can_id, ==, b->can_id);
    g_assert_cmpuint(a->can_dlc, ==, b->can_dlc);
    g_assert_cmpmem(a->data, 8, b->data, 8);
}

static const struct {
    uint32_t id;
    unsigned dlc;
    uint64_t data;
} samples[] = {
    { 0x000, 0, 0 },
    { 0x7ff, 8, 0xffffffffffffffffull },
    { 0x000, 8, 0 },
    { 0x123, 4, 0xdeadbeef00000000ull },
    { 0x555, 8, 0xaa55aa55aa55aa55ull },
    { 0x1fffffff | QEMU_CAN_EFF_FLAG, 1, 0xff00000000000000ull },
    { 0x00000000 | QEMU_CAN_EFF_FLAG, 1, 0 },
    { 0x18ff0001 | QEMU_CAN_EFF_FLAG, 8, 0x0102030405060708ull },
    { 0x321 | QEMU_CAN_RTR_FLAG, 4, 0 },
    { 0x12345678 | QEMU_CAN_EFF_FLAG | QEMU_CAN_RTR_FLAG, 0, 0 },
};

static void test_coding(void)
{
    uint8_t plain[CAN_BIT_MAX_PLAIN];
    uint8_t out[CAN_BIT_MAX_STUFFED];
    size_t i, j, n, m;

    for (i = 0; i < ARRAY_SIZE(samples); i++) {
        qemu_can_frame f = frame(samples[i].id, samples[i].dlc,
                                 samples[i].data);
        bool ext = f.can_id & QEMU_CAN_EFF_FLAG;
        bool rtr = f.can_id & QEMU_CAN_RTR_FLAG;

        n = can_bit_encode(&f, plain);
        g_assert_cmpuint(n, ==, (ext ? 39 : 19) +
                                (rtr ? 0 : 8 * f.can_dlc) + 15);
        g_assert_cmpuint(plain[0], ==, 0);
        /* A code word divides by the generator */
        g_assert_cmpuint(can_bit_crc15(plain, n), ==, 0);

        m = can_bit_stuff(plain, n, out);
        g_assert_cmpuint(m, <=, CAN_BIT_MAX_STUFFED);
        for (j = 0; j + 6 <= m; j++) {
            g_assert(memchr(&out[j], !out[j], 6));
        }
    }

    /* 0x555 with no data: the identifier alternates, then seven zeros */
    {
        qemu_can_frame f = frame(0x555, 0, 0);
        static const uint8_t head[19] = {
            0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0,
        };

        can_bit_encode(&f, plain);
        g_assert_cmpmem(plain, 19, head, 19);
    }
}

static void test_transfer(void)
{
    size_t i;

    for (i = 0; i < ARRAY_SIZE(samples); i++) {
        qemu_can_frame f = frame(samples[i].id, samples[i].dlc,
                                 samples[i].data);
        uint8_t bits[CAN_BIT_MAX_STUFFED];
        size_t len = wire(&f, bits);
        Bus b;
        size_t j;

        bus_init(&b);
        bus_run(&b, 11);
        g_assert(can_bit_idle(&b.node[0]));
        b.pending[0] = &f;
        bus_run(&b, len + 10 + 3);

        g_assert_cmpint(b.tx_count[0], ==, 1);
        g_assert_cmpint(b.rx_count[0], ==, 0);
        for (j = 1; j < NODES; j++) {
            g_assert_cmpint(b.rx_count[j], ==, 1);
            assert_same(&b.rx[j], &f);
            g_assert_cmpint(b.err_count[j], ==, 0);
        }
        /* CAN Tx of the sender: the stuffed bits, then ten recessive */
        for (j = 0; j < len + 10; j++) {
            g_assert_cmpuint(b.level[11 + j][0], ==, j < len ? bits[j] : 1);
        }
        /* The receivers drive the ACK slot and nothing else */
        for (j = 0; j < len + 10; j++) {
            g_assert_cmpuint(b.level[11 + j][1], ==, j != len + 1);
        }
        g_assert_cmpuint(b.bus[11 + len + 1], ==, 0);
        /* Free again after the intermission */
        g_assert(can_bit_idle(&b.node[0]));
        g_assert(can_bit_idle(&b.node[1]));
    }
}

static void test_arbitration(void)
{
    qemu_can_frame low = frame(0x100, 1, 0x2200000000000000ull);
    qemu_can_frame high = frame(0x200, 1, 0x1100000000000000ull);
    qemu_can_frame ext = frame(0x100 << 18 | QEMU_CAN_EFF_FLAG, 0, 0);
    Bus b;

    bus_init(&b);
    bus_run(&b, 11);
    b.pending[0] = &high;
    b.pending[1] = &low;
    b.pending[2] = &ext;
    bus_run(&b, 60);
    /* The standard frame beats the extended one with the same base */
    g_assert_cmpint(b.tx_count[1], ==, 1);
    g_assert_cmpint(b.lost[0], ==, 1);
    g_assert_cmpint(b.lost[2], ==, 1);
    assert_same(&b.rx[0], &low);
    assert_same(&b.rx[2], &low);

    bus_run(&b, 200);
    g_assert_cmpint(b.tx_count[0], ==, 1);
    g_assert_cmpint(b.tx_count[2], ==, 1);
    g_assert_cmpint(b.rx_count[1], ==, 2);
    /* The extended frame, with the lower identifier, went before 0x200 */
    assert_same(&b.rx[1], &high);
    g_assert_cmpint(b.err_count[0] + b.err_count[1] + b.err_count[2], ==, 0);
}

static void test_no_ack(void)
{
    qemu_can_frame f = frame(0x123, 1, 0x0100000000000000ull);
    Bus b;
    int i;

    bus_init(&b);
    for (i = 1; i < NODES; i++) {
        b.node[i].ack = false;
    }
    bus_run(&b, 11);
    b.pending[0] = &f;
    bus_run(&b, 60);
    g_assert_cmpint(b.tx_count[0], ==, 0);
    g_assert_cmpint(b.err_count[0], ==, 1);
    g_assert_cmpint(b.err[0], ==, CAN_BIT_ERR_ACK);
    /* The error flag of the sender spoils the frame for the others */
    g_assert_cmpint(b.rx_count[1], ==, 0);
    g_assert_cmpint(b.err[1], ==, CAN_BIT_ERR_FORM);

    /* It is sent again once the bus is free, and fails the same way */
    bus_run(&b, 80);
    g_assert_cmpint(b.err_count[0], ==, 2);
}

static void test_errors(void)
{
    qemu_can_frame f = frame(0x123, 2, 0xffff000000000000ull);
    uint8_t bits[CAN_BIT_MAX_STUFFED];
    size_t len = wire(&f, bits);
    Bus b;

    /* Dominant over a recessive data bit: bit error, then stuff error */
    bus_init(&b);
    bus_run(&b, 11);
    b.pending[0] = &f;
    b.jam_from = 11 + 24;
    b.jam_to = b.jam_from + 1;
    bus_run(&b, 26);
    g_assert_cmpint(b.err[0], ==, CAN_BIT_ERR_BIT1);
    g_assert_cmpint(b.err_count[1], ==, 0);
    bus_run(&b, 10);
    g_assert_cmpint(b.err[1], ==, CAN_BIT_ERR_STUFF);
    g_assert_cmpint(b.rx_count[1], ==, 0);
    /* All back on the bus, and the frame goes through */
    bus_run(&b, 120);
    g_assert_cmpint(b.tx_count[0], ==, 1);
    g_assert_cmpint(b.rx_count[1], ==, 1);
    assert_same(&b.rx[1], &f);

    /* Dominant in the CRC delimiter: form error for every node */
    bus_init(&b);
    bus_run(&b, 11);
    b.pending[0] = &f;
    b.jam_from = 11 + len;
    b.jam_to = b.jam_from + 1;
    bus_run(&b, len + 1);
    g_assert_cmpint(b.err[0], ==, CAN_BIT_ERR_FORM);
    g_assert_cmpint(b.err[1], ==, CAN_BIT_ERR_FORM);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/can-bit/coding", test_coding);
    g_test_add_func("/can-bit/transfer", test_transfer);
    g_test_add_func("/can-bit/arbitration", test_arbitration);
    g_test_add_func("/can-bit/no-ack", test_no_ack);
    g_test_add_func("/can-bit/errors", test_errors);
    return g_test_run();
}
