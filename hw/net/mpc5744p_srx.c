/*
 * MPC5744P SENT receiver (SRX, SAE J2716)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md.
 * Reference: MPC5744PRM Rev. 6 chapter 51; section 7.10.5 gives two
 * channels per module and a fast message FIFO of four.
 *
 * There is no pin-level model: the sensor is a peer on the chardev
 * "chardev", speaking the framed protocol of include/hw/net/e200_busproto.h
 * with bus type E200_BUSPROTO_SENT and the SRX channel (0 or 1) as the
 * frame's channel. When "chardev" is not set, the device takes the
 * chardev whose id is "chardev-id-default"; the SoC sets that to "srx0"
 * for SRX_0 and "srx1" for SRX_1, so that
 *
 *   -chardev socket,id=srx0,path=/tmp/sent0,server=on,wait=off
 *
 * attaches SRX_0. tests/e200/sent_peer.py is a sensor for that socket.
 *
 * The payload of a SENT frame is one message as the sensor puts it on
 * the wire, all fields big-endian:
 *
 *   u32  tick     the sensor's clock tick, in ns
 *   u8   n        number of pulses that follow
 *   u16  pulse[n] widths in sensor ticks: calibration (56 nominal),
 *                 status and communication nibble, the data nibbles,
 *                 CRC nibble, then the pause pulse if the sensor sends one
 *
 * A nibble of value v is 12 + v ticks. The receiver decodes the pulses as
 * the hardware does (51.4.5, 51.4.7): the calibration pulse is measured
 * against 56 ticks of the programmed receiver clock (PRSC protocol clock
 * cycles) within 20% or 25% (CHn_CONFIG[CAL_RNG]), the measured tick then
 * scales the other pulses, and the number of pulses, nibble values,
 * successive calibration pulses, CRC and pause pulse ratio are checked.
 * The message is complete when the frame arrives; the time stamp is that
 * of the end of the calibration pulse, worked back from the arrival time.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qapi/error.h"
#include "chardev/char.h"
#include "hw/net/mpc5744p_srx.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-clock.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/qdev-properties-system.h"
#include "migration/vmstate.h"

/* Registers (51.3) */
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
#define DMA_FMSG_CRC    0x44
#define DMA_FMSG_TS     0x48
#define DMA_SMSG_BIT3   0x50
#define DMA_SMSG_BIT2   0x54
#define DMA_SMSG_TS     0x58
#define CH_CTRL_BASE    0x60    /* CLK_CTRL, STATUS, CONFIG; 16 apart */
#define CH_CTRL_STRIDE  0x10
#define CH_MSG_BASE     0x160   /* FMSG DATA, CRC, TS, SMSG BIT3, BIT2, TS */
#define CH_MSG_STRIDE   0x18

/* GBL_CTRL (51.3.1) */
#define GBL_TSPRSC_SHIFT    24
#define GBL_FIFOWM_SHIFT    16
#define GBL_FIFOWM_MASK     0x1f
#define GBL_FIFO_EN         (1u << 6)
#define GBL_FAST_CLR        (1u << 4)
#define GBL_DBG_FRZ         (1u << 2)
#define GBL_SENT_EN         (1u << 0)
#define GBL_CTRL_RESET      0x00010010
#define GBL_CTRL_WMASK      0xFF1F0055

/* GBL_STATUS (51.3.3) */
#define GBL_FMFO            (1u << 10)
#define GBL_FMDU            (1u << 9)
#define GBL_SMDU            (1u << 8)

#define CH_MASK             ((1u << MPC5744P_SRX_NUM_CH) - 1)

/* DATA_CTRL1 (51.3.6): NIBBCHn in bits 30-28 and 26-24 */
#define DATA_CTRL1_RESET    0x11000000
#define DATA_CTRL1_WMASK    0x77000000
#define NIBB_SHIFT(n)       (28 - 4 * (n))

/* CHn_CLK_CTRL (51.3.17) */
#define CLK_CM_PRSC_SHIFT   16
#define CLK_COMP_EN         (1u << 15)
#define CLK_PRSC_MASK       0x3fff
#define CLK_CTRL_RESET      0x00008000

/* CHn_STATUS (51.3.18); the interrupt enables of CHn_CONFIG match */
#define ST_BUS_IDLE         (1u << 31)
#define ST_CAL_RESYNC       (1u << 27)
#define ST_CAL_20_25        (1u << 26)
#define ST_SMSG_OFLW        (1u << 25)
#define ST_FMSG_OFLW        (1u << 24)
#define ST_PP_DIAG_ERR      (1u << 22)
#define ST_CAL_LEN_ERR      (1u << 21)
#define ST_CAL_DIAG_ERR     (1u << 20)
#define ST_NIB_VAL_ERR      (1u << 19)
#define ST_SMSG_CRC_ERR     (1u << 18)
#define ST_FMSG_CRC_ERR     (1u << 17)
#define ST_NUM_EDGES_ERR    (1u << 16)
#define ST_IRQ_MASK         0x0F7F0000
#define ST_W1C_MASK         (ST_BUS_IDLE | ST_IRQ_MASK)

/* CHn_CONFIG (51.3.19) */
#define CFG_BUS_IDLE_CNT    0xF0000000
#define CFG_FCRC_CHK_OFF    (1u << 23)
#define CFG_DCHNG_INT       (1u << 15)
#define CFG_CAL_RNG         (1u << 14)
#define CFG_PP_CHKSEL       (1u << 13)
#define CFG_FCRC_TYPE       (1u << 12)
#define CFG_FCRC_SC_EN      (1u << 11)
#define CFG_SCRC_TYPE       (1u << 10)
#define CFG_PAUSE_EN        (1u << 9)
#define CFG_SUCC_CAL_CHK    (1u << 8)
#define CFG_RESET           0x00000104

/* Message words (51.3.11-51.3.16) */
#define MSG_CHNUM_SHIFT     28
#define SMSG_TYPE           (1u << 27)
#define SMSG_CFG            (1u << 10)
#define SMSG_CRC_SHIFT      16

#define SENT_CAL_TICKS      56
#define SENT_MAX_PULSES     (1 + 1 + 6 + 1 + 1)

enum { IRQ_FAST, IRQ_SLOW, IRQ_ERR };
enum { DMA_FAST, DMA_SLOW };

/* SAE J2716 CRC-4 (x^4 + x^3 + x^2 + 1, seed 5) over @n nibbles */
static uint8_t srx_crc4(const uint8_t *nib, int n, bool legacy)
{
    static const uint8_t tab[16] = {
        0, 13, 7, 10, 14, 3, 9, 4, 1, 12, 6, 11, 15, 2, 8, 5,
    };
    uint8_t crc = 5;
    int i;

    for (i = 0; i < n; i++) {
        crc = nib[i] ^ tab[crc];
    }
    if (!legacy) {
        crc = tab[crc];     /* the extra zero nibble */
    }
    return crc;
}

/*
 * SAE J2716 CRC-6 of the enhanced serial message (x^6 + x^4 + x^3 + 1,
 * seed 0x15) over @nbits bits, MSB first, augmented by six zero bits
 */
static uint8_t srx_crc6(uint32_t bits, int nbits)
{
    uint8_t crc = 0x15;
    int i;

    for (i = nbits - 1; i >= -6; i--) {
        int in = i >= 0 ? (bits >> i) & 1 : 0;
        int fb = (crc >> 5) & 1;

        crc = ((crc << 1) | in) & 0x3f;
        if (fb) {
            crc ^= 0x19;
        }
    }
    return crc;
}

static bool srx_ch_enabled(MPC5744PSRXState *s, int n)
{
    return (s->gbl_ctrl & GBL_SENT_EN) && (s->chnl_en & BIT(n));
}

static uint32_t srx_fmsg_rdy(MPC5744PSRXState *s)
{
    uint32_t v = 0;
    int n;

    for (n = 0; n < MPC5744P_SRX_NUM_CH; n++) {
        if (s->ch[n].fast.count && !(s->fdma_ctrl & BIT(n))) {
            v |= BIT(n);
        }
    }
    return v;
}

static uint32_t srx_smsg_rdy(MPC5744PSRXState *s)
{
    uint32_t v = 0;
    int n;

    for (n = 0; n < MPC5744P_SRX_NUM_CH; n++) {
        if (s->ch[n].slow.count && !(s->sdma_ctrl & BIT(n))) {
            v |= BIT(n);
        }
    }
    return v;
}

static void srx_update(MPC5744PSRXState *s)
{
    uint32_t frdy = srx_fmsg_rdy(s), srdy = srx_smsg_rdy(s);
    bool fdma = false, sdma = false;
    int n;

    for (n = 0; n < MPC5744P_SRX_NUM_CH; n++) {
        MPC5744PSRXChannel *ch = &s->ch[n];

        qemu_set_irq(s->irq[3 * n + IRQ_FAST],
                     !!(frdy & s->frdy_ie & BIT(n)));
        qemu_set_irq(s->irq[3 * n + IRQ_SLOW],
                     !!(srdy & s->srdy_ie & BIT(n)));
        qemu_set_irq(s->irq[3 * n + IRQ_ERR],
                     !!(ch->status & ch->config & ST_IRQ_MASK));
        if ((s->fdma_ctrl & BIT(n)) && ch->fast.count) {
            fdma = true;
        }
        if ((s->sdma_ctrl & BIT(n)) && ch->slow.count) {
            sdma = true;
        }
    }
    if (s->gbl_ctrl & GBL_FIFO_EN) {
        uint32_t wm = (s->gbl_ctrl >> GBL_FIFOWM_SHIFT) & GBL_FIFOWM_MASK;

        fdma = wm && s->fifo_count >= wm;
    }
    qemu_set_irq(s->dma_req[DMA_FAST], fdma);
    qemu_set_irq(s->dma_req[DMA_SLOW], sdma);
}

/* The time stamp counter (51.4.8) at virtual time @ns */
static uint32_t srx_timestamp(MPC5744PSRXState *s, int64_t ns)
{
    uint64_t div = (s->gbl_ctrl >> GBL_TSPRSC_SHIFT) + 1;

    if (!clock_get_hz(s->clk) || ns < 0) {
        return 0;
    }
    return clock_ns_to_ticks(s->clk, ns) / div;
}

/* Store @m; returns false when the queue was full (51.4.4) */
static bool srx_queue_push(MPC5744PSRXQueue *q, const MPC5744PSRXMsg *m,
                           bool overwrite)
{
    if (q->count < MPC5744P_SRX_BUF_DEPTH) {
        q->msg[q->count++] = *m;
        return true;
    }
    if (overwrite) {
        /* The message being read out, msg[0], is kept */
        q->msg[q->count - 1] = *m;
    }
    return false;
}

static void srx_queue_pop(MPC5744PSRXQueue *q)
{
    q->read_mask = 0;
    if (!q->count) {
        return;
    }
    /* The registers keep showing the last message once all are read */
    if (q->count > 1) {
        memmove(&q->msg[0], &q->msg[1],
                (q->count - 1) * sizeof(MPC5744PSRXMsg));
    }
    q->count--;
}

/* An error ends the message and any serial message in progress (51.4.7) */
static void srx_error(MPC5744PSRXState *s, int n, uint32_t bit)
{
    MPC5744PSRXChannel *ch = &s->ch[n];

    ch->status |= bit;
    ch->snum = 0;
}

static void srx_store_slow(MPC5744PSRXState *s, int n, uint32_t bit3,
                           uint32_t bit2, uint32_t ts)
{
    MPC5744PSRXMsg m = { { bit3, bit2, ts } };

    if (!srx_queue_push(&s->ch[n].slow, &m, false)) {
        /* Reception halts until the buffers are read (51.4.4.2) */
        s->ch[n].status |= ST_SMSG_OFLW;
    }
}

/* Serial message state machine: one status nibble (51.4.2.3, J2716) */
static void srx_serial_nibble(MPC5744PSRXState *s, int n, uint8_t scn,
                              uint32_t ts)
{
    MPC5744PSRXChannel *ch = &s->ch[n];
    uint32_t chnum = (uint32_t)n << MSG_CHNUM_SHIFT;

    ch->sbit3 = ((ch->sbit3 << 1) | ((scn >> 3) & 1)) & 0x3ffff;
    ch->sbit2 = ((ch->sbit2 << 1) | ((scn >> 2) & 1)) & 0x3ffff;
    if (ch->snum < 18) {
        ch->snum++;
    }

    /*
     * Enhanced: bit 3 of 18 messages is 1111110 C xxxx 0 xxxx 0, bit 2
     * carries CRC[5:0] then data[11:0]. Message k is bit 18 - k here.
     */
    if (ch->snum >= 18 && (ch->sbit3 & 0x3F821) == 0x3F000) {
        bool c = ch->sbit3 & BIT(10);
        uint32_t f1 = (ch->sbit3 >> 6) & 0xf, f2 = (ch->sbit3 >> 1) & 0xf;
        uint32_t crc = (ch->sbit2 >> 12) & 0x3f, data = ch->sbit2 & 0xfff;
        uint32_t bits = 0;
        int k;

        /* Bits 2 and 3 of messages 7 to 18, in that order */
        for (k = 11; k >= 0; k--) {
            bits = (bits << 2) | (((ch->sbit2 >> k) & 1) << 1) |
                   ((ch->sbit3 >> k) & 1);
        }
        ch->snum = 0;
        if (srx_crc6(bits, 24) != crc) {
            ch->status |= ST_SMSG_CRC_ERR;
            return;
        }
        srx_store_slow(s, n, chnum | SMSG_TYPE | (c ? SMSG_CFG : 0) |
                       (f1 << 6) | (f2 << 1),
                       (crc << SMSG_CRC_SHIFT) | data, ts);
        return;
    }

    /* Short: bit 3 is 1 then fifteen 0s, bit 2 is ID, data, CRC */
    if (ch->snum >= 16 && (ch->sbit3 & 0xffff) == 0x8000) {
        uint32_t v = ch->sbit2 & 0xffff;
        uint8_t nib[3] = { v >> 12, (v >> 8) & 0xf, (v >> 4) & 0xf };
        bool legacy = ch->config & CFG_SCRC_TYPE;

        ch->snum = 0;
        if (srx_crc4(nib, 3, legacy) != (v & 0xf)) {
            ch->status |= ST_SMSG_CRC_ERR;
            return;
        }
        srx_store_slow(s, n, chnum,
                       ((v & 0xf) << SMSG_CRC_SHIFT) | (v >> 4), ts);
    }
}

static void srx_store_fast(MPC5744PSRXState *s, int n,
                           const MPC5744PSRXMsg *m)
{
    MPC5744PSRXChannel *ch = &s->ch[n];

    if ((s->fdma_ctrl & BIT(n)) && (s->gbl_ctrl & GBL_FIFO_EN)) {
        if (s->fifo_count < MPC5744P_SRX_FIFO_DEPTH) {
            s->fifo[s->fifo_count++] = *m;
        } else {
            /* The newest overwrites the last stored (51.4.4.1) */
            s->fifo[MPC5744P_SRX_FIFO_DEPTH - 1] = *m;
            s->gbl_status |= GBL_FMFO;
        }
        return;
    }
    if (!srx_queue_push(&ch->fast, m, true)) {
        ch->status |= ST_FMSG_OFLW;
    }
}

/* Decode one message of @np pulses of @tick_ns each, received at @now */
static void srx_receive_msg(MPC5744PSRXState *s, int n, uint32_t tick_ns,
                            const uint16_t *pulse, int np, int64_t now)
{
    MPC5744PSRXChannel *ch = &s->ch[n];
    uint32_t prsc = ch->clk_ctrl & CLK_PRSC_MASK;
    int nnib = (s->data_ctrl1 >> NIBB_SHIFT(n)) & 7;
    bool pause = ch->config & CFG_PAUSE_EN;
    uint64_t rx_tick, nominal, cal, dev, total, rest;
    uint8_t nib[1 + 6 + 1];
    MPC5744PSRXMsg m;
    uint32_t data;
    int i;

    if (!srx_ch_enabled(s, n)) {
        return;
    }
    rx_tick = clock_ticks_to_ns(s->clk, prsc);
    if (!prsc || !rx_tick) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mpc5744p-srx: channel %d has no receiver clock\n", n);
        return;
    }
    if (nnib < 1 || nnib > 6) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mpc5744p-srx: channel %d: NIBBCH %d is invalid\n",
                      n, nnib);
        return;
    }
    if (ch->config & CFG_BUS_IDLE_CNT) {
        qemu_log_mask(LOG_UNIMP,
                      "mpc5744p-srx: bus idle diagnostic not modelled\n");
    }

    /* Calibration pulse length (51.4.7.1, CAL_RNG) */
    cal = (uint64_t)pulse[0] * tick_ns;
    nominal = SENT_CAL_TICKS * rx_tick;
    dev = cal > nominal ? cal - nominal : nominal - cal;
    if (dev * 4 > nominal ||
        (dev * 5 > nominal && !(ch->config & CFG_CAL_RNG))) {
        srx_error(s, n, ST_CAL_LEN_ERR);
        return;
    }
    if (dev * 5 > nominal) {
        ch->status |= ST_CAL_20_25;
    }
    ch->clk_ctrl &= ~(0x7fffu << CLK_CM_PRSC_SHIFT);
    ch->clk_ctrl |= (ch->clk_ctrl & CLK_COMP_EN ?
                     MIN(DIV_ROUND_UP(prsc * cal, nominal), 0x7fff) : prsc)
                    << CLK_CM_PRSC_SHIFT;

    /* Number of edges (51.4.7.3): status, data, CRC and pause */
    if (np - 1 != 1 + nnib + 1 + pause) {
        if (ch->config & CFG_SUCC_CAL_CHK) {
            srx_error(s, n, ST_NUM_EDGES_ERR);
        } else {
            qemu_log_mask(LOG_UNIMP, "mpc5744p-srx: channel %d: wrong "
                          "number of pulses with option 2, dropped\n", n);
            ch->snum = 0;
        }
        return;
    }

    /* Successive calibration pulses (51.4.7.2) */
    if (!(pause && (ch->config & CFG_PP_CHKSEL)) && ch->last_cal_ns) {
        uint64_t last = ch->last_cal_ns;
        uint64_t d = cal > last ? cal - last : last - cal;

        ch->last_cal_ns = cal;
        if (d * 64 > last) {
            if (ch->config & CFG_SUCC_CAL_CHK) {
                srx_error(s, n, ST_CAL_DIAG_ERR);
                return;
            }
            /* Option 2: the third error in a row resynchronises */
            ch->status |= ST_CAL_DIAG_ERR;
            if (++ch->cal_errs < 3) {
                ch->snum = 0;
                return;
            }
            ch->status |= ST_CAL_RESYNC;
        }
        ch->cal_errs = 0;
    }
    ch->last_cal_ns = cal;

    /* Nibble values: 11.5 to 27.5 measured ticks (51.4.7.4) */
    for (i = 0; i < nnib + 2; i++) {
        uint32_t x16 = pulse[1 + i] * SENT_CAL_TICKS * 16 / pulse[0];

        if (x16 < 184 || x16 >= 440) {
            srx_error(s, n, ST_NIB_VAL_ERR);
            return;
        }
        nib[i] = (x16 - 184) / 16;
    }

    /* CRC (51.4.7.5) */
    if (!(ch->config & CFG_FCRC_CHK_OFF)) {
        bool sc = ch->config & CFG_FCRC_SC_EN;
        uint8_t crc = srx_crc4(nib + !sc, nnib + sc,
                               ch->config & CFG_FCRC_TYPE);

        if (crc != nib[nnib + 1]) {
            srx_error(s, n, ST_FMSG_CRC_ERR);
            return;
        }
    }

    /* Pause pulse ratio (51.4.7.6): flags only */
    total = 0;
    for (i = 0; i < np; i++) {
        total += pulse[i];
    }
    if (pause) {
        uint32_t ratio = ((uint64_t)pulse[0] << 24) / total;
        uint32_t last = ch->last_pp_ratio;

        if (last && (uint64_t)(ratio > last ? ratio - last : last - ratio)
                    * 64 > last) {
            ch->status |= ST_PP_DIAG_ERR;
        }
        ch->last_pp_ratio = ratio;
    }

    rest = (total - pulse[0]) * tick_ns;
    m.w[2] = srx_timestamp(s, now - rest);
    data = 0;
    for (i = 0; i < nnib; i++) {
        data |= (uint32_t)nib[1 + i] << (20 - 4 * i);
    }
    m.w[0] = ((uint32_t)n << MSG_CHNUM_SHIFT) | ((uint32_t)nib[0] << 24) |
             data;
    m.w[1] = (uint32_t)nib[nnib + 1] << 16;

    /* The serial message completes with the time of this message */
    srx_serial_nibble(s, n, nib[0], m.w[2]);

    if ((ch->config & CFG_DCHNG_INT) && ch->have_last_data &&
        ch->last_data == data) {
        return;
    }
    ch->last_data = data;
    ch->have_last_data = true;
    srx_store_fast(s, n, &m);
}

static void srx_frame(MPC5744PSRXState *s, const E200BusProtoFrame *f)
{
    uint16_t pulse[SENT_MAX_PULSES];
    uint32_t tick;
    int np, i;

    if (f->type != E200_BUSPROTO_SENT) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mpc5744p-srx: frame of bus type %d dropped\n",
                      f->type);
        return;
    }
    if (f->channel >= MPC5744P_SRX_NUM_CH || f->len < 5) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mpc5744p-srx: bad SENT frame (channel %d, %d bytes)\n",
                      f->channel, f->len);
        return;
    }
    tick = ldl_be_p(f->payload);
    np = f->payload[4];
    if (np < 2 || np > SENT_MAX_PULSES || f->len != 5 + 2 * np || !tick) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mpc5744p-srx: bad SENT message (%d pulses)\n", np);
        return;
    }
    for (i = 0; i < np; i++) {
        pulse[i] = lduw_be_p(f->payload + 5 + 2 * i);
    }
    if (!pulse[0]) {
        return;
    }
    srx_receive_msg(s, f->channel, tick, pulse, np,
                    qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL));
    srx_update(s);
}

static int srx_can_receive(void *opaque)
{
    return E200_BUSPROTO_MAX_FRAME;
}

static void srx_receive(void *opaque, const uint8_t *buf, int size)
{
    MPC5744PSRXState *s = opaque;
    E200BusProtoFrame f;
    int i;

    for (i = 0; i < size; i++) {
        int r = e200_busproto_rx_byte(&s->rx, buf[i], &f);

        if (r > 0) {
            srx_frame(s, &f);
        } else if (r < 0) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "mpc5744p-srx: bad frame from the peer\n");
        }
    }
}

/* A word of the head message of @q, read by the CPU */
static uint32_t srx_queue_read(MPC5744PSRXState *s, MPC5744PSRXQueue *q,
                               int word)
{
    uint32_t v = q->msg[0].w[word];

    if (q->count) {
        q->read_mask |= BIT(word);
        if (q->read_mask == 7 && (s->gbl_ctrl & GBL_FAST_CLR)) {
            srx_queue_pop(q);
        }
    }
    return v;
}

/*
 * The DMA register sets without FIFO: a round robin over the channels
 * with DMA enabled that stays on a channel until its message is read
 * (51.4.2.2)
 */
static uint32_t srx_dma_read(MPC5744PSRXState *s, bool slow, int word)
{
    uint32_t en = slow ? s->sdma_ctrl : s->fdma_ctrl;
    uint32_t *rr = slow ? &s->sdma_rr : &s->fdma_rr;
    int i;

    for (i = 0; i < MPC5744P_SRX_NUM_CH; i++) {
        int n = (*rr + i) % MPC5744P_SRX_NUM_CH;
        MPC5744PSRXQueue *q = slow ? &s->ch[n].slow : &s->ch[n].fast;
        uint32_t v;

        if (!(en & BIT(n)) || !q->count) {
            continue;
        }
        *rr = n;
        v = q->msg[0].w[word];
        q->read_mask |= BIT(word);
        if (q->read_mask == 7) {
            srx_queue_pop(q);
            *rr = (n + 1) % MPC5744P_SRX_NUM_CH;
        }
        return v;
    }
    s->gbl_status |= slow ? GBL_SMDU : GBL_FMDU;
    return 0;
}

static uint32_t srx_fifo_read(MPC5744PSRXState *s)
{
    uint32_t v;

    if (!s->fifo_count) {
        s->gbl_status |= GBL_FMDU;
        return 0;
    }
    v = s->fifo[0].w[s->fifo_word++];
    if (s->fifo_word == 3) {
        s->fifo_word = 0;
        s->fifo_count--;
        memmove(&s->fifo[0], &s->fifo[1],
                s->fifo_count * sizeof(MPC5744PSRXMsg));
    }
    return v;
}

static uint64_t srx_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PSRXState *s = opaque;
    uint32_t v = 0;

    switch (addr) {
    case GBL_CTRL:
        v = s->gbl_ctrl;
        break;
    case CHNL_EN:
        v = s->chnl_en;
        break;
    case GBL_STATUS:
        v = s->gbl_status;
        break;
    case FMSG_RDY:
        v = srx_fmsg_rdy(s);
        break;
    case SMSG_RDY:
        v = srx_smsg_rdy(s);
        break;
    case DATA_CTRL1:
        v = s->data_ctrl1;
        break;
    case FDMA_CTRL:
        v = s->fdma_ctrl;
        break;
    case SDMA_CTRL:
        v = s->sdma_ctrl;
        break;
    case FRDY_IE:
        v = s->frdy_ie;
        break;
    case SRDY_IE:
        v = s->srdy_ie;
        break;
    case DMA_FMSG_DATA:
        v = s->gbl_ctrl & GBL_FIFO_EN ? srx_fifo_read(s)
                                      : srx_dma_read(s, false, 0);
        break;
    case DMA_FMSG_CRC:
    case DMA_FMSG_TS:
        if (s->gbl_ctrl & GBL_FIFO_EN) {
            /* "Reading this register will generate an access error" */
            qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-srx: read of 0x%"
                          HWADDR_PRIx " with the FIFO enabled\n", addr);
            break;
        }
        v = srx_dma_read(s, false, (addr - DMA_FMSG_DATA) / 4);
        break;
    case DMA_SMSG_BIT3:
    case DMA_SMSG_BIT2:
    case DMA_SMSG_TS:
        v = srx_dma_read(s, true, (addr - DMA_SMSG_BIT3) / 4);
        break;
    case CH_CTRL_BASE ... CH_CTRL_BASE + MPC5744P_SRX_NUM_CH *
                          CH_CTRL_STRIDE - 1: {
        MPC5744PSRXChannel *ch = &s->ch[(addr - CH_CTRL_BASE) /
                                        CH_CTRL_STRIDE];

        switch (addr & (CH_CTRL_STRIDE - 1)) {
        case 0x0:
            v = ch->clk_ctrl;
            break;
        case 0x4:
            v = ch->status;
            break;
        case 0x8:
            v = ch->config;
            break;
        default:
            goto bad;
        }
        break;
    }
    case CH_MSG_BASE ... CH_MSG_BASE + MPC5744P_SRX_NUM_CH *
                         CH_MSG_STRIDE - 1: {
        MPC5744PSRXChannel *ch = &s->ch[(addr - CH_MSG_BASE) /
                                        CH_MSG_STRIDE];
        int word = (addr - CH_MSG_BASE) % CH_MSG_STRIDE / 4;

        v = word < 3 ? srx_queue_read(s, &ch->fast, word)
                     : srx_queue_read(s, &ch->slow, word - 3);
        break;
    }
    default:
    bad:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-srx: bad read at 0x%"
                      HWADDR_PRIx "\n", addr);
        return 0;
    }
    srx_update(s);
    return v;
}

static void srx_ch_write(MPC5744PSRXState *s, int n, hwaddr off,
                         uint32_t val)
{
    MPC5744PSRXChannel *ch = &s->ch[n];
    bool locked = s->chnl_en & BIT(n);

    switch (off) {
    case 0x0:
        if (locked) {
            qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-srx: CH%d_CLK_CTRL "
                          "written while the channel is enabled\n", n);
            return;
        }
        ch->clk_ctrl = (ch->clk_ctrl & ~(CLK_COMP_EN | CLK_PRSC_MASK)) |
                       (val & (CLK_COMP_EN | CLK_PRSC_MASK));
        break;
    case 0x4:
        ch->status &= ~(val & ST_W1C_MASK);
        break;
    case 0x8:
        /* Enabled, only the interrupt enables can change (51.3.2) */
        if (locked) {
            ch->config = (ch->config & ~ST_IRQ_MASK) | (val & ST_IRQ_MASK);
        } else {
            ch->config = val;
        }
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-srx: bad write at 0x%"
                      HWADDR_PRIx "\n", CH_CTRL_BASE + n * CH_CTRL_STRIDE +
                      off);
    }
}

static void srx_write(void *opaque, hwaddr addr, uint64_t val64,
                      unsigned size)
{
    MPC5744PSRXState *s = opaque;
    uint32_t val = val64;
    int n;

    switch (addr) {
    case GBL_CTRL:
        s->gbl_ctrl = val & GBL_CTRL_WMASK;
        if ((s->gbl_ctrl & GBL_FIFO_EN) &&
            !((s->gbl_ctrl >> GBL_FIFOWM_SHIFT) & GBL_FIFOWM_MASK)) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "mpc5744p-srx: FIFOWM 0 is invalid\n");
        }
        if (s->gbl_ctrl & GBL_DBG_FRZ) {
            qemu_log_mask(LOG_UNIMP, "mpc5744p-srx: DBG_FRZ not modelled\n");
        }
        break;
    case CHNL_EN:
        s->chnl_en = val & CH_MASK;
        break;
    case GBL_STATUS:
        s->gbl_status &= ~(val & (GBL_FMFO | GBL_FMDU | GBL_SMDU));
        break;
    case FMSG_RDY:
    case SMSG_RDY:
        /* Write 1 to clear: the message is done with */
        for (n = 0; n < MPC5744P_SRX_NUM_CH; n++) {
            MPC5744PSRXChannel *ch = &s->ch[n];
            uint32_t dma = addr == FMSG_RDY ? s->fdma_ctrl : s->sdma_ctrl;

            if ((val & BIT(n)) && !(dma & BIT(n))) {
                srx_queue_pop(addr == FMSG_RDY ? &ch->fast : &ch->slow);
            }
        }
        break;
    case DATA_CTRL1: {
        uint32_t keep = 0;

        for (n = 0; n < MPC5744P_SRX_NUM_CH; n++) {
            if (s->chnl_en & BIT(n)) {
                keep |= 7u << NIBB_SHIFT(n);
            }
        }
        s->data_ctrl1 = (s->data_ctrl1 & keep) |
                        (val & DATA_CTRL1_WMASK & ~keep);
        break;
    }
    case FDMA_CTRL:
        /* Each bit is writable while its interrupt enable is 0 */
        s->fdma_ctrl = (s->fdma_ctrl & s->frdy_ie) |
                       (val & CH_MASK & ~s->frdy_ie);
        break;
    case SDMA_CTRL:
        s->sdma_ctrl = (s->sdma_ctrl & s->srdy_ie) |
                       (val & CH_MASK & ~s->srdy_ie);
        break;
    case FRDY_IE:
        s->frdy_ie = (s->frdy_ie & s->fdma_ctrl) |
                     (val & CH_MASK & ~s->fdma_ctrl);
        break;
    case SRDY_IE:
        s->srdy_ie = (s->srdy_ie & s->sdma_ctrl) |
                     (val & CH_MASK & ~s->sdma_ctrl);
        break;
    case CH_CTRL_BASE ... CH_CTRL_BASE + MPC5744P_SRX_NUM_CH *
                          CH_CTRL_STRIDE - 1:
        srx_ch_write(s, (addr - CH_CTRL_BASE) / CH_CTRL_STRIDE,
                     addr & (CH_CTRL_STRIDE - 1), val);
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-srx: bad write at 0x%"
                      HWADDR_PRIx "\n", addr);
        return;
    }
    srx_update(s);
}

static const MemoryRegionOps srx_ops = {
    .read = srx_read,
    .write = srx_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static void srx_reset_hold(Object *obj, ResetType type)
{
    MPC5744PSRXState *s = MPC5744P_SRX(obj);
    int n;

    s->gbl_ctrl = GBL_CTRL_RESET;
    s->chnl_en = 0;
    s->gbl_status = 0;
    s->data_ctrl1 = DATA_CTRL1_RESET;
    s->fdma_ctrl = 0;
    s->sdma_ctrl = 0;
    s->frdy_ie = 0;
    s->srdy_ie = 0;
    memset(s->ch, 0, sizeof(s->ch));
    for (n = 0; n < MPC5744P_SRX_NUM_CH; n++) {
        s->ch[n].clk_ctrl = CLK_CTRL_RESET;
        s->ch[n].config = CFG_RESET;
    }
    memset(s->fifo, 0, sizeof(s->fifo));
    s->fifo_count = 0;
    s->fifo_word = 0;
    s->fdma_rr = 0;
    s->sdma_rr = 0;
}

static void srx_reset_exit(Object *obj, ResetType type)
{
    srx_update(MPC5744P_SRX(obj));
}

static void srx_realize(DeviceState *dev, Error **errp)
{
    MPC5744PSRXState *s = MPC5744P_SRX(dev);

    if (!qemu_chr_fe_backend_connected(&s->chr) && s->chardev_id_default) {
        Chardev *chr = qemu_chr_find(s->chardev_id_default);

        if (chr && !qemu_chr_fe_init(&s->chr, chr, errp)) {
            return;
        }
    }
    qemu_chr_fe_set_handlers(&s->chr, srx_can_receive, srx_receive, NULL,
                             NULL, s, NULL, true);
}

static void srx_init(Object *obj)
{
    MPC5744PSRXState *s = MPC5744P_SRX(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);
    int i;

    memory_region_init_io(&s->iomem, obj, &srx_ops, s, TYPE_MPC5744P_SRX,
                          MPC5744P_SRX_MMIO_SIZE);
    sysbus_init_mmio(sbd, &s->iomem);
    for (i = 0; i < MPC5744P_SRX_NUM_IRQS; i++) {
        sysbus_init_irq(sbd, &s->irq[i]);
    }
    qdev_init_gpio_out_named(DEVICE(obj), s->dma_req, "dma-req", 2);
    s->clk = qdev_init_clock_in(DEVICE(obj), "clk", NULL, NULL, 0);
}

static const VMStateDescription srx_msg_vmstate = {
    .name = "mpc5744p-srx/msg",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(w, MPC5744PSRXMsg, 3),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription srx_queue_vmstate = {
    .name = "mpc5744p-srx/queue",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_STRUCT_ARRAY(msg, MPC5744PSRXQueue, MPC5744P_SRX_BUF_DEPTH,
                             1, srx_msg_vmstate, MPC5744PSRXMsg),
        VMSTATE_UINT32(count, MPC5744PSRXQueue),
        VMSTATE_UINT32(read_mask, MPC5744PSRXQueue),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription srx_ch_vmstate = {
    .name = "mpc5744p-srx/channel",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(clk_ctrl, MPC5744PSRXChannel),
        VMSTATE_UINT32(status, MPC5744PSRXChannel),
        VMSTATE_UINT32(config, MPC5744PSRXChannel),
        VMSTATE_STRUCT(fast, MPC5744PSRXChannel, 1, srx_queue_vmstate,
                       MPC5744PSRXQueue),
        VMSTATE_STRUCT(slow, MPC5744PSRXChannel, 1, srx_queue_vmstate,
                       MPC5744PSRXQueue),
        VMSTATE_UINT32(last_cal_ns, MPC5744PSRXChannel),
        VMSTATE_UINT32(last_pp_ratio, MPC5744PSRXChannel),
        VMSTATE_UINT32(last_data, MPC5744PSRXChannel),
        VMSTATE_BOOL(have_last_data, MPC5744PSRXChannel),
        VMSTATE_UINT32(cal_errs, MPC5744PSRXChannel),
        VMSTATE_UINT32(sbit3, MPC5744PSRXChannel),
        VMSTATE_UINT32(sbit2, MPC5744PSRXChannel),
        VMSTATE_UINT32(snum, MPC5744PSRXChannel),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription srx_vmstate = {
    .name = TYPE_MPC5744P_SRX,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(gbl_ctrl, MPC5744PSRXState),
        VMSTATE_UINT32(chnl_en, MPC5744PSRXState),
        VMSTATE_UINT32(gbl_status, MPC5744PSRXState),
        VMSTATE_UINT32(data_ctrl1, MPC5744PSRXState),
        VMSTATE_UINT32(fdma_ctrl, MPC5744PSRXState),
        VMSTATE_UINT32(sdma_ctrl, MPC5744PSRXState),
        VMSTATE_UINT32(frdy_ie, MPC5744PSRXState),
        VMSTATE_UINT32(srdy_ie, MPC5744PSRXState),
        VMSTATE_STRUCT_ARRAY(ch, MPC5744PSRXState, MPC5744P_SRX_NUM_CH, 1,
                             srx_ch_vmstate, MPC5744PSRXChannel),
        VMSTATE_STRUCT_ARRAY(fifo, MPC5744PSRXState,
                             MPC5744P_SRX_FIFO_DEPTH, 1, srx_msg_vmstate,
                             MPC5744PSRXMsg),
        VMSTATE_UINT32(fifo_count, MPC5744PSRXState),
        VMSTATE_UINT32(fifo_word, MPC5744PSRXState),
        VMSTATE_UINT32(fdma_rr, MPC5744PSRXState),
        VMSTATE_UINT32(sdma_rr, MPC5744PSRXState),
        VMSTATE_CLOCK(clk, MPC5744PSRXState),
        VMSTATE_END_OF_LIST()
    },
};

static const Property srx_properties[] = {
    DEFINE_PROP_CHR("chardev", MPC5744PSRXState, chr),
    DEFINE_PROP_STRING("chardev-id-default", MPC5744PSRXState,
                       chardev_id_default),
};

static void srx_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "MPC5744P SENT receiver (e200 fork)";
    dc->realize = srx_realize;
    dc->vmsd = &srx_vmstate;
    /* The SoC wires its clock and interrupts */
    dc->user_creatable = false;
    rc->phases.hold = srx_reset_hold;
    rc->phases.exit = srx_reset_exit;
    device_class_set_props(dc, srx_properties);
}

static const TypeInfo srx_info = {
    .name          = TYPE_MPC5744P_SRX,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PSRXState),
    .instance_init = srx_init,
    .class_init    = srx_class_init,
};

static void srx_register_types(void)
{
    type_register_static(&srx_info);
}

type_init(srx_register_types)
