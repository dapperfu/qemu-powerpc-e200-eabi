/*
 * MPC5744P Serial Interprocessor Interface (SIPI_0)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * D14.
 *
 * Reference: MPC5744PRM Rev. 6 chapter 47 (frames 47.6.2, transfers 47.7
 * and 47.8, modes 47.10, errors 47.11, interrupts 47.13, registers 47.15)
 * and Table 7-16 for the interrupt vectors.
 *
 * What is modelled:
 *   - all registers, their reset values and the "Initialization mode
 *     only" and "write once" rules; 8-, 16- and 32-bit register accesses;
 *   - initiator: a write of CARn sends the request that CCRn selects (ID
 *     request, 8/16/32-bit read or write, or on channel 2 with ST a
 *     streaming write of CDR2_0..7); writing CCRn[TC] sends a trigger
 *     command. Each request gets the next transaction ID of the common
 *     pool and sets CSRn[CB] until its reply, which sets CSRn[ACKR] or
 *     CSRn[RAR] (with the data in CDRn), or ERR[ACKEn] for an ACK - Fault
 *     or a reply of the wrong kind, or ERR[TIDEn] for the wrong ID;
 *   - the response timeout of CTORn, counted on the virtual clock: TOR
 *     ticks of the clock-frequency property divided by MCR[PRSCLR], so a
 *     slow host gives the timeout the chip would. After a timeout the
 *     channel is free again, but a late reply still lands (47.11.1);
 *   - target (MCR[TEN]): requests from the peer are carried out on the
 *     system address space, as the SIPI's AHB master would, and answered;
 *     a bus error gives ACK - Fault. Trigger commands set SR[TEn]; ID
 *     requests answer the chip-id property; streaming writes go to ACR,
 *     which moves by MCR[AID] and reloads from ARR when it reaches MAXCR,
 *     setting SR[MCR] (47.15.33);
 *   - frames with a bad SIPI CRC set SR[GCRCE] and get no answer, so the
 *     initiator times out (47.11.2);
 *   - the seven interrupt outputs, and a DMA request per channel.
 *
 * Not modelled: DMA transfers themselves (dma-req is a level: DEN set and
 * the channel free), freeze and halt, the transmit state machine of
 * SR[STATE] (always IDLE: frames leave at once), the "streaming without
 * ACK" mode, and transmit priority between channels (each request goes out
 * when it is made).
 *
 * The link: SIPI sends and receives only while LFAST ("lfast" link) has
 * the link up, which needs a peer on the chardev (see mpc5744p_lfast.c).
 *
 * The peer: frames travel on the chardev (property "chardev", or else the
 * chardev with id "sipi0") in the framed protocol of e200_busproto.h, bus
 * type E200_BUSPROTO_ZIPWIRE, channel = SIPI channel 0-3. For example
 *
 *   -chardev socket,id=sipi0,path=/tmp/sipi.sock,server=on,wait=off
 *
 * and tests/e200/zipwire_peer.py at the other end, as either initiator or
 * target. Two QEMUs connect with one as server and the other as client.
 * The payload is the SIPI frame itself (Figures 47-4 to 47-8), big-endian:
 *
 *   u16 header   bits 15-13 transaction ID, 12-8 command, 3-1 channel
 *                code (Table 47-2: code table II, channel | 4, unless
 *                MCR[CHNSB] selects table I)
 *   u32 address  read and write requests
 *   u32 data     write requests and read answers; 8- and 16-bit data is
 *                repeated over the word (Figure 47-13). Eight words for a
 *                streaming write
 *   u16 CRC      CRC-16-CCITT, seed FFFFh, over the fields before it; it
 *                matches the examples of 47.6.2.9.1
 *
 * Commands (Table 47-1): 00h-02h read 8/16/32 bits, 04h-06h write with
 * ACK, 08h ACK - OK, 09h ACK - Fault (the NACK), 0Ah read answer, 0Ch
 * trigger, 12h ID request, 17h streaming write. The address of a read or
 * write is the CARn value; for 8- and 16-bit transfers its low bits pick
 * the byte or halfword as in 47.7.2. The timestamp of a frame is the
 * sender's virtual time; the model sets it and ignores the peer's.
 *
 * Error injection from the peer: a frame whose busproto CRC is bad is
 * dropped by the framing (the initiator times out); a SIPI CRC that does
 * not match sets SR[GCRCE]; ACK - Fault sets ERR[ACKEn].
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qapi/error.h"
#include "chardev/char.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/qdev-properties-system.h"
#include "hw/net/mpc5744p_sipi.h"
#include "migration/vmstate.h"
#include "system/address-spaces.h"
#include "system/memory.h"

/* Channel register offsets, from the channel's base */
#define CH_CCR      0x00
#define CH_CSR      0x04
#define CH_CIR      0x0C
#define CH_CTOR     0x10
#define CH_CCRC     0x14
#define CH_CAR      0x18
#define CH_CDR      0x1C

#define A_MCR       0x9C
#define A_SR        0xA0
#define A_MAXCR     0xA4
#define A_ARR       0xA8
#define A_ACR       0xAC
#define A_ERR       0xB0

#define CCR_TC      0x00010000u
#define CCR_WL_SHIFT 6
#define CCR_WL      0x000000C0u
#define CCR_CHEN    0x00000020u
#define CCR_ST      0x00000010u
#define CCR_IDT     0x00000008u
#define CCR_RRT     0x00000004u
#define CCR_WRT     0x00000002u
#define CCR_DEN     0x00000001u
#define CCR_CMD     (CCR_TC | CCR_WL | CCR_ST | CCR_IDT | CCR_RRT | CCR_WRT)

#define CSR_RAR     0x00000080u
#define CSR_TID_SHIFT 4
#define CSR_TID     0x00000070u
#define CSR_ACKR    0x00000008u
#define CSR_CB      0x00000004u

#define CIR_WAIE    0x00000020u
#define CIR_RAIE    0x00000010u
#define CIR_TCIE    0x00000008u
#define CIR_TOIE    0x00000004u
#define CIR_TIDIE   0x00000002u
#define CIR_ACKIE   0x00000001u

#define CTOR_TOR    0x000000FFu

#define MCR_FRZ     0x80000000u
#define MCR_HALT    0x20000000u
#define MCR_PRSCLR_SHIFT 16
#define MCR_PRSCLR  0x07FF0000u
#define MCR_AID_SHIFT 14
#define MCR_AID     0x0000C000u
#define MCR_CRCIE   0x00000400u
#define MCR_MCRIE   0x00000200u
#define MCR_CHNSB   0x00000010u
#define MCR_TEN     0x00000008u
#define MCR_INIT    0x00000004u
#define MCR_MOEN    0x00000002u
#define MCR_SR      0x00000001u
#define MCR_RESET   (0x040u << MCR_PRSCLR_SHIFT)

#define SR_FRZACK   0x80000000u
#define SR_GCRCE    0x00000400u
#define SR_MCR      0x00000200u
#define SR_TE_SHIFT 4
#define SR_TE       0x000000F0u

#define ADDR_MASK   0xFFFFFFFCu     /* MAXCR, ARR, ACR */

/* ERR: bits of channel n at 8 * n */
#define ERR_TOE     0x4u
#define ERR_TIDE    0x2u
#define ERR_ACKE    0x1u
#define ERR_ALL     0x07070707u

/* Header commands (Table 47-1) */
#define CMD_READ8       0x00
#define CMD_READ16      0x01
#define CMD_READ32      0x02
#define CMD_WRITE8      0x04
#define CMD_WRITE16     0x05
#define CMD_WRITE32     0x06
#define CMD_ACK_OK      0x08
#define CMD_ACK_FAULT   0x09
#define CMD_READ_ANSWER 0x0A
#define CMD_TRIGGER     0x0C
#define CMD_ID_REQUEST  0x12
#define CMD_STREAM      0x17

#define SIPI_MAX_FRAME  (2 + 4 * MPC5744P_SIPI_CH2_WORDS + 2)

static const hwaddr sipi_ch_base[MPC5744P_SIPI_NUM_CH] = {
    0x00, 0x20, 0x40, 0x7C,
};

static bool sipi_normal(MPC5744PSIPIState *s)
{
    return (s->mcr & (MCR_MOEN | MCR_INIT)) == MCR_MOEN;
}

static void sipi_update(MPC5744PSIPIState *s)
{
    bool err1 = false;
    bool trig = false;
    int n;

    for (n = 0; n < MPC5744P_SIPI_NUM_CH; n++) {
        MPC5744PSIPIChannel *ch = &s->ch[n];
        uint32_t err = s->err >> (8 * n);

        qemu_set_irq(s->irq[MPC5744P_SIPI_IRQ_CH0 + n],
                     ((ch->cir & CIR_RAIE) && (ch->csr & CSR_RAR)) ||
                     ((ch->cir & CIR_WAIE) && (ch->csr & CSR_ACKR)));
        err1 |= ((ch->cir & CIR_TOIE) && (err & ERR_TOE)) ||
                ((ch->cir & CIR_TIDIE) && (err & ERR_TIDE)) ||
                ((ch->cir & CIR_ACKIE) && (err & ERR_ACKE));
        trig |= (ch->cir & CIR_TCIE) && (s->sr & (1u << (SR_TE_SHIFT + n)));
        qemu_set_irq(s->dma_req[n], (ch->ccr & (CCR_DEN | CCR_CHEN)) ==
                     (CCR_DEN | CCR_CHEN) && !(ch->csr & CSR_CB));
    }
    qemu_set_irq(s->irq[MPC5744P_SIPI_IRQ_ERR1], err1);
    qemu_set_irq(s->irq[MPC5744P_SIPI_IRQ_ERR2],
                 ((s->mcr & MCR_CRCIE) && (s->sr & SR_GCRCE)) ||
                 ((s->mcr & MCR_MCRIE) && (s->sr & SR_MCR)));
    qemu_set_irq(s->irq[MPC5744P_SIPI_IRQ_TRIGGER], trig);
}

static uint8_t sipi_ch_code(MPC5744PSIPIState *s, int n)
{
    return (s->mcr & MCR_CHNSB) ? n : n | 4;
}

static bool sipi_link_up(MPC5744PSIPIState *s)
{
    if (s->lfast) {
        return mpc5744p_lfast_link_up(s->lfast);
    }
    return qemu_chr_fe_backend_open(&s->chr);
}

/* Send one SIPI frame: @buf holds the fields before the CRC */
static void sipi_send(MPC5744PSIPIState *s, int n, uint8_t *buf,
                      size_t len)
{
    E200BusProtoFrame f = {
        .type = E200_BUSPROTO_ZIPWIRE,
        .channel = n,
        .time_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL),
        .len = len + 2,
    };
    uint8_t out[E200_BUSPROTO_MAX_FRAME];
    size_t out_len;

    stw_be_p(buf + len, e200_busproto_crc16(buf, len));
    if (s->lfast ? !mpc5744p_lfast_data_tx(s->lfast) : !sipi_link_up(s)) {
        return;             /* lost: the initiator will time out */
    }
    memcpy(f.payload, buf, len + 2);
    out_len = e200_busproto_encode(&f, out);
    qemu_chr_fe_write_all(&s->chr, out, out_len);
}

static void sipi_end_transfer(MPC5744PSIPIState *s, int n)
{
    MPC5744PSIPIChannel *ch = &s->ch[n];

    ch->awaiting = false;
    ch->csr &= ~CSR_CB;
    ch->ccr &= ~CCR_TC;
    timer_del(ch->timer);
}

static void sipi_abort_all(MPC5744PSIPIState *s)
{
    int n;

    for (n = 0; n < MPC5744P_SIPI_NUM_CH; n++) {
        sipi_end_transfer(s, n);
    }
}

static void sipi_timeout(void *opaque)
{
    MPC5744PSIPIChannel *ch = opaque;
    MPC5744PSIPIState *s = ch->sipi;
    int n = ch->index;

    s->err |= ERR_TOE << (8 * n);
    /* The channel is free again; a late reply still lands (47.11.1) */
    ch->csr &= ~CSR_CB;
    ch->ccr &= ~CCR_TC;
    sipi_update(s);
}

static uint64_t sipi_timeout_ns(MPC5744PSIPIState *s, int n)
{
    uint64_t prsclr = (s->mcr & MCR_PRSCLR) >> MCR_PRSCLR_SHIFT;

    return muldiv64((s->ch[n].ctor & CTOR_TOR) * prsclr,
                    NANOSECONDS_PER_SECOND, s->clock_hz);
}

/* Data of an 8- or 16-bit transfer, repeated over the word (Fig. 47-13) */
static uint32_t sipi_replicate(uint32_t data, int size)
{
    switch (size) {
    case 1:
        return (data & 0xFF) * 0x01010101u;
    case 2:
        return (data & 0xFFFF) * 0x00010001u;
    default:
        return data;
    }
}

/* Start the request of channel @n: @cmd one of the CMD_* requests */
static void sipi_start(MPC5744PSIPIState *s, int n, uint8_t cmd)
{
    MPC5744PSIPIChannel *ch = &s->ch[n];
    uint8_t buf[SIPI_MAX_FRAME];
    uint8_t tid = s->next_tid;
    size_t len = 2;
    uint64_t ns;
    int i;

    if (!sipi_normal(s) || !(s->mcr & MCR_TEN) || !(ch->ccr & CCR_CHEN)) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_sipi: channel %d request "
                      "needs MCR[MOEN, TEN], normal mode and CCR[CHEN]\n",
                      n);
        ch->ccr &= ~CCR_TC;
        return;
    }
    if (ch->csr & CSR_CB) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mpc5744p_sipi: channel %d is busy\n", n);
        return;
    }
    s->next_tid = (tid + 1) & 7;

    stw_be_p(buf, tid << 13 | cmd << 8 | sipi_ch_code(s, n) << 1);
    switch (cmd) {
    case CMD_READ8 ... CMD_READ32:
        stl_be_p(buf + len, ch->car);
        len += 4;
        break;
    case CMD_WRITE8 ... CMD_WRITE32:
        stl_be_p(buf + len, ch->car);
        stl_be_p(buf + len + 4,
                 sipi_replicate(ch->cdr[0], 1 << (cmd - CMD_WRITE8)));
        len += 8;
        break;
    case CMD_STREAM:
        for (i = 0; i < MPC5744P_SIPI_CH2_WORDS; i++) {
            stl_be_p(buf + len, ch->cdr[i]);
            len += 4;
        }
        break;
    default:
        break;
    }

    ch->cmd = cmd;
    ch->awaiting = true;
    ch->csr = (ch->csr & ~CSR_TID) | tid << CSR_TID_SHIFT | CSR_CB;
    ns = sipi_timeout_ns(s, n);
    if (ns) {
        timer_mod(ch->timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + ns);
    } else {
        timer_del(ch->timer);
    }
    sipi_send(s, n, buf, len);
}

/* CARn written: the request CCRn selects (IDT before RRT before WRT) */
static void sipi_car_written(MPC5744PSIPIState *s, int n)
{
    MPC5744PSIPIChannel *ch = &s->ch[n];
    int wl = (ch->ccr & CCR_WL) >> CCR_WL_SHIFT;

    if (ch->ccr & CCR_DEN) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p_sipi: DMA mode\n");
    }
    if (ch->ccr & CCR_IDT) {
        sipi_start(s, n, CMD_ID_REQUEST);
        return;
    }
    if (!(ch->ccr & (CCR_RRT | CCR_WRT))) {
        return;             /* only a new address */
    }
    if (wl == 3) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mpc5744p_sipi: channel %d CCR[WL] = 11b\n", n);
        return;
    }
    if (ch->ccr & CCR_RRT) {
        sipi_start(s, n, CMD_READ8 + wl);
    } else if (ch->ccr & CCR_ST) {
        sipi_start(s, n, CMD_STREAM);
    } else {
        sipi_start(s, n, CMD_WRITE8 + wl);
    }
}

/* Target side ---------------------------------------------------------- */

/* An access of @size bytes at @addr, @data the big-endian word lane */
static MemTxResult sipi_target_rw(hwaddr addr, int size, uint32_t *data,
                                  bool is_write)
{
    uint8_t word[4];
    hwaddr a = addr & ~(hwaddr)(size == 4 ? 3 : size == 2 ? 1 : 0);
    int lane = a & 3;
    MemTxResult r;

    stl_be_p(word, *data);
    r = address_space_rw(&address_space_memory, a, MEMTXATTRS_UNSPECIFIED,
                         word + lane, size, is_write);
    if (!is_write) {
        memmove(word, word + lane, size);
        *data = sipi_replicate(size == 4 ? ldl_be_p(word) :
                               size == 2 ? lduw_be_p(word) : word[0], size);
    }
    return r;
}

/* Streaming write: eight words at ACR (47.7.3.2, 47.15.33) */
static MemTxResult sipi_target_stream(MPC5744PSIPIState *s,
                                      const uint8_t *data)
{
    MemTxResult r = MEMTX_OK;
    int i;

    for (i = 0; i < MPC5744P_SIPI_CH2_WORDS; i++) {
        uint32_t word = ldl_be_p(data + 4 * i);

        r |= sipi_target_rw(s->acr, 4, &word, true);
        if (s->acr == s->maxcr) {
            s->sr |= SR_MCR;
            s->acr = s->arr;
        } else if (((s->mcr & MCR_AID) >> MCR_AID_SHIFT) == 1) {
            s->acr = (s->acr + 4) & ADDR_MASK;
        } else if (((s->mcr & MCR_AID) >> MCR_AID_SHIFT) == 2) {
            s->acr = (s->acr - 4) & ADDR_MASK;
        }
    }
    return r;
}

static void sipi_target(MPC5744PSIPIState *s, int n, uint16_t hdr,
                        const uint8_t *p)
{
    uint8_t cmd = (hdr >> 8) & 0x1F;
    uint8_t buf[2 + 4 + 2];
    uint8_t reply = CMD_ACK_OK;
    uint32_t data = 0;
    size_t len = 2;
    MemTxResult r = MEMTX_OK;

    if (!sipi_normal(s) || !(s->mcr & MCR_TEN)) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_sipi: request on channel "
                      "%d while the target is disabled\n", n);
        return;
    }
    switch (cmd) {
    case CMD_READ8 ... CMD_READ32:
        r = sipi_target_rw(ldl_be_p(p), 1 << cmd, &data, false);
        reply = CMD_READ_ANSWER;
        break;
    case CMD_WRITE8 ... CMD_WRITE32:
        data = ldl_be_p(p + 4);
        r = sipi_target_rw(ldl_be_p(p), 1 << (cmd - CMD_WRITE8), &data,
                           true);
        break;
    case CMD_TRIGGER:
        s->sr |= 1u << (SR_TE_SHIFT + n);
        break;
    case CMD_ID_REQUEST:
        data = s->chip_id;
        reply = CMD_READ_ANSWER;
        break;
    case CMD_STREAM:
        if (n != 2) {
            qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_sipi: streaming write "
                          "on channel %d\n", n);
            r = MEMTX_ERROR;
            break;
        }
        r = sipi_target_stream(s, p);
        break;
    }
    if (r != MEMTX_OK) {
        reply = CMD_ACK_FAULT;
    }
    stw_be_p(buf, (hdr & 0xE00F) | reply << 8);
    if (reply == CMD_READ_ANSWER) {
        stl_be_p(buf + 2, data);
        len += 4;
    }
    sipi_send(s, n, buf, len);
}

/* Initiator side: the reply to our request on channel @n */
static void sipi_reply(MPC5744PSIPIState *s, int n, uint16_t hdr,
                       const uint8_t *p)
{
    MPC5744PSIPIChannel *ch = &s->ch[n];
    uint8_t cmd = (hdr >> 8) & 0x1F;
    uint8_t tid = hdr >> 13;
    bool wants_data = ch->cmd <= CMD_READ32 || ch->cmd == CMD_ID_REQUEST;

    if (!ch->awaiting) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_sipi: unexpected reply on "
                      "channel %d\n", n);
        return;
    }
    if (tid != (ch->csr & CSR_TID) >> CSR_TID_SHIFT) {
        s->err |= ERR_TIDE << (8 * n);
    } else if (cmd == CMD_READ_ANSWER && wants_data) {
        ch->cdr[0] = ldl_be_p(p);
        ch->csr |= CSR_RAR;
    } else if (cmd == CMD_ACK_OK && !wants_data) {
        ch->csr |= CSR_ACKR;
    } else {
        s->err |= ERR_ACKE << (8 * n);
    }
    sipi_end_transfer(s, n);
}

static int sipi_frame_len(uint8_t cmd)
{
    switch (cmd) {
    case CMD_READ8 ... CMD_READ32:
    case CMD_READ_ANSWER:
        return 8;
    case CMD_WRITE8 ... CMD_WRITE32:
        return 12;
    case CMD_ACK_OK:
    case CMD_ACK_FAULT:
    case CMD_TRIGGER:
    case CMD_ID_REQUEST:
        return 4;
    case CMD_STREAM:
        return SIPI_MAX_FRAME;
    default:
        return -1;
    }
}

static void sipi_receive_frame(MPC5744PSIPIState *s, E200BusProtoFrame *f)
{
    uint16_t hdr, crc;
    uint8_t cmd, code;
    int n;

    if (f->type != E200_BUSPROTO_ZIPWIRE || f->len < 4) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_sipi: dropped a frame of "
                      "bus type %d, %d bytes\n", f->type, f->len);
        return;
    }
    if (s->lfast && !mpc5744p_lfast_data_rx(s->lfast)) {
        return;             /* the receiver is off */
    }
    hdr = lduw_be_p(f->payload);
    cmd = (hdr >> 8) & 0x1F;
    code = (hdr >> 1) & 7;
    n = (s->mcr & MCR_CHNSB) ? code : code ^ 4;
    if (n >= MPC5744P_SIPI_NUM_CH || sipi_frame_len(cmd) != f->len) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_sipi: dropped a frame "
                      "with header 0x%04x, %d bytes\n", hdr, f->len);
        return;
    }
    if (n != f->channel) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_sipi: frame for channel %d "
                      "framed as channel %d\n", n, f->channel);
    }
    crc = lduw_be_p(f->payload + f->len - 2);
    if (cmd == CMD_ACK_OK || cmd == CMD_ACK_FAULT ||
        cmd == CMD_READ_ANSWER) {
        s->ch[n].ccrc = (s->ch[n].ccrc & 0xFFFF) | (uint32_t)crc << 16;
    } else {
        s->ch[n].ccrc = (s->ch[n].ccrc & 0xFFFF0000u) | crc;
    }
    if (e200_busproto_crc16(f->payload, f->len - 2) != crc) {
        s->sr |= SR_GCRCE;
        return;
    }
    if (cmd == CMD_ACK_OK || cmd == CMD_ACK_FAULT ||
        cmd == CMD_READ_ANSWER) {
        sipi_reply(s, n, hdr, f->payload + 2);
    } else {
        sipi_target(s, n, hdr, f->payload + 2);
    }
}

static int sipi_can_receive(void *opaque)
{
    return E200_BUSPROTO_MAX_FRAME;
}

static void sipi_receive(void *opaque, const uint8_t *buf, int size)
{
    MPC5744PSIPIState *s = opaque;
    E200BusProtoFrame f;
    int i;

    for (i = 0; i < size; i++) {
        int r = e200_busproto_rx_byte(&s->rx, buf[i], &f);

        if (r < 0) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "mpc5744p_sipi: dropped a frame with a bad CRC\n");
        } else if (r > 0) {
            sipi_receive_frame(s, &f);
            sipi_update(s);
        }
    }
}

static void sipi_event(void *opaque, QEMUChrEvent event)
{
    MPC5744PSIPIState *s = opaque;

    if (event == CHR_EVENT_OPENED || event == CHR_EVENT_CLOSED) {
        s->rx.fill = 0;
        if (s->lfast) {
            mpc5744p_lfast_set_peer(s->lfast, event == CHR_EVENT_OPENED);
        }
    }
}

/* Registers ------------------------------------------------------------ */

/* The channel of @addr, with the offset from its base in @off */
static int sipi_channel(hwaddr addr, hwaddr *off)
{
    int n;

    for (n = MPC5744P_SIPI_NUM_CH - 1; n >= 0; n--) {
        if (addr >= sipi_ch_base[n]) {
            *off = addr - sipi_ch_base[n];
            if (*off == 0x08 || *off >= CH_CDR + 4 *
                (n == 2 ? MPC5744P_SIPI_CH2_WORDS : 1)) {
                return -1;
            }
            return n;
        }
    }
    return -1;
}

static bool sipi_read32(MPC5744PSIPIState *s, hwaddr addr, uint32_t *val)
{
    MPC5744PSIPIChannel *ch;
    hwaddr off;
    int n;

    switch (addr) {
    case A_MCR:
        *val = s->mcr;
        return true;
    case A_SR:
        *val = s->sr | (((s->mcr & (MCR_FRZ | MCR_HALT)) ==
                         (MCR_FRZ | MCR_HALT)) ? SR_FRZACK : 0);
        return true;
    case A_MAXCR:
        *val = s->maxcr;
        return true;
    case A_ARR:
        *val = s->arr;
        return true;
    case A_ACR:
        *val = s->acr;
        return true;
    case A_ERR:
        *val = s->err;
        return true;
    }
    n = sipi_channel(addr, &off);
    if (n < 0 || addr >= A_MCR) {
        return false;
    }
    ch = &s->ch[n];
    switch (off) {
    case CH_CCR:
        *val = ch->ccr;
        break;
    case CH_CSR:
        *val = ch->csr;
        break;
    case CH_CIR:
        *val = ch->cir;
        break;
    case CH_CTOR:
        *val = ch->ctor;
        break;
    case CH_CCRC:
        *val = ch->ccrc;
        break;
    case CH_CAR:
        *val = ch->car;
        break;
    default:
        *val = ch->cdr[(off - CH_CDR) / 4];
        break;
    }
    return true;
}

static void sipi_soft_reset(MPC5744PSIPIState *s)
{
    int n;

    sipi_abort_all(s);
    for (n = 0; n < MPC5744P_SIPI_NUM_CH; n++) {
        s->ch[n].csr = 0;
    }
    s->sr = 0;
    s->err = 0;
}

static void sipi_write_mcr(MPC5744PSIPIState *s, uint32_t val)
{
    uint32_t mask = MCR_MOEN;
    uint32_t prsclr = (val & MCR_PRSCLR) >> MCR_PRSCLR_SHIFT;

    if (s->mcr & MCR_MOEN) {
        mask |= MCR_FRZ | MCR_HALT | MCR_CRCIE | MCR_MCRIE | MCR_TEN |
                MCR_INIT;
    }
    if (s->mcr & MCR_INIT) {
        mask |= MCR_AID;
        if (prsclr == 0x40 || prsclr == 0x80 || prsclr == 0x100 ||
            prsclr == 0x200 || prsclr == 0x400) {
            mask |= MCR_PRSCLR;
        }
    }
    if (!s->chnsb_locked) {
        mask |= MCR_CHNSB;
        s->chnsb_locked = true;
    }
    if ((val & (MCR_MOEN | MCR_INIT)) == (MCR_MOEN | MCR_INIT) &&
        !(s->mcr & MCR_MOEN)) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_sipi: MCR[MOEN] and "
                      "MCR[INIT] set together\n");
    }
    if ((val & MCR_HALT) && (s->mcr & MCR_MOEN)) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p_sipi: halt and freeze mode\n");
    }
    s->mcr = (s->mcr & ~mask) | (val & mask);
    if (val & MCR_SR) {
        sipi_soft_reset(s);
    }
    if (!sipi_normal(s)) {
        /* Module disable or initialization mode stop all transfers */
        sipi_abort_all(s);
    }
}

static void sipi_write_ccr(MPC5744PSIPIState *s, int n, uint32_t val)
{
    MPC5744PSIPIChannel *ch = &s->ch[n];
    uint32_t mask = 0;
    uint32_t old = ch->ccr;

    if (s->mcr & MCR_INIT) {
        mask |= CCR_CHEN | CCR_DEN;
    }
    if (!(ch->csr & CSR_CB)) {
        mask |= CCR_CMD;
    } else if ((val ^ ch->ccr) & CCR_CMD) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_sipi: channel %d command "
                      "changed while busy\n", n);
    }
    ch->ccr = (ch->ccr & ~mask) | (val & mask);
    /* Priority of the request types: IDT, then RRT, then WRT */
    if (ch->ccr & CCR_IDT) {
        ch->ccr &= ~(CCR_RRT | CCR_WRT);
    } else if (ch->ccr & CCR_RRT) {
        ch->ccr &= ~CCR_WRT;
    }
    if (n != 2 || !(ch->ccr & CCR_WRT)) {
        ch->ccr &= ~CCR_ST;
    }
    if ((ch->ccr & CCR_TC) && !(old & CCR_TC)) {
        sipi_start(s, n, CMD_TRIGGER);
    }
}

static void sipi_write32(MPC5744PSIPIState *s, hwaddr addr, uint32_t val,
                         uint32_t w1c)
{
    MPC5744PSIPIChannel *ch;
    hwaddr off;
    int n;

    switch (addr) {
    case A_MCR:
        sipi_write_mcr(s, val);
        return;
    case A_SR:
        s->sr &= ~(w1c & (SR_GCRCE | SR_MCR | SR_TE));
        return;
    case A_MAXCR:
        s->maxcr = val & ADDR_MASK;
        return;
    case A_ARR:
        if (s->mcr & MCR_INIT) {
            s->arr = val & ADDR_MASK;
        } else {
            qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_sipi: ARR is writable "
                          "only in initialization mode\n");
        }
        return;
    case A_ACR:
        s->acr = val & ADDR_MASK;
        return;
    case A_ERR:
        s->err &= ~(w1c & ERR_ALL);
        return;
    }
    n = sipi_channel(addr, &off);
    if (n < 0 || addr >= A_MCR) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_sipi: bad write offset 0x%"
                      HWADDR_PRIx "\n", addr);
        return;
    }
    ch = &s->ch[n];
    switch (off) {
    case CH_CCR:
        sipi_write_ccr(s, n, val);
        break;
    case CH_CSR:
        ch->csr &= ~(w1c & (CSR_RAR | CSR_ACKR));
        break;
    case CH_CIR:
        ch->cir = val & 0x3F;
        break;
    case CH_CTOR:
        if (s->mcr & MCR_INIT) {
            ch->ctor = val & CTOR_TOR;
        } else {
            qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_sipi: CTOR%d is "
                          "writable only in initialization mode\n", n);
        }
        break;
    case CH_CCRC:
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mpc5744p_sipi: CCRC%d is read-only\n", n);
        break;
    case CH_CAR:
        ch->car = val;
        sipi_car_written(s, n);
        break;
    default:
        ch->cdr[(off - CH_CDR) / 4] = val;
        break;
    }
}

static uint64_t sipi_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PSIPIState *s = opaque;
    unsigned shift = (4 - (addr & 3) - size) * 8;
    uint32_t val;

    if (!sipi_read32(s, addr & ~3, &val)) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_sipi: bad read offset 0x%"
                      HWADDR_PRIx "\n", addr);
        return 0;
    }
    return extract32(val, shift, size * 8);
}

static void sipi_write(void *opaque, hwaddr addr, uint64_t val64,
                       unsigned size)
{
    MPC5744PSIPIState *s = opaque;
    unsigned shift = (4 - (addr & 3) - size) * 8;
    uint32_t old = 0;

    /* Narrow writes merge with the rest of the register */
    if (size < 4 && !sipi_read32(s, addr & ~3, &old)) {
        old = 0;
    }
    sipi_write32(s, addr & ~3, deposit32(old, shift, size * 8, val64),
                 deposit32(0, shift, size * 8, val64));
    sipi_update(s);
}

static const MemoryRegionOps sipi_ops = {
    .read = sipi_read,
    .write = sipi_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void sipi_reset(DeviceState *dev)
{
    MPC5744PSIPIState *s = MPC5744P_SIPI(dev);
    int n;

    for (n = 0; n < MPC5744P_SIPI_NUM_CH; n++) {
        MPC5744PSIPIChannel *ch = &s->ch[n];

        timer_del(ch->timer);
        ch->ccr = 0;
        ch->csr = 0;
        ch->cir = 0;
        ch->ctor = CTOR_TOR;
        ch->ccrc = 0;
        ch->car = 0;
        memset(ch->cdr, 0, sizeof(ch->cdr));
        ch->cmd = 0;
        ch->awaiting = false;
    }
    s->mcr = MCR_RESET;
    s->sr = 0;
    s->maxcr = ADDR_MASK;
    s->arr = 0;
    s->acr = 0;
    s->err = 0;
    s->chnsb_locked = false;
    s->next_tid = 0;
    sipi_update(s);
}

static void sipi_init(Object *obj)
{
    MPC5744PSIPIState *s = MPC5744P_SIPI(obj);
    int i;

    memory_region_init_io(&s->mmio, obj, &sipi_ops, s, "mpc5744p-sipi",
                          MPC5744P_SIPI_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    for (i = 0; i < MPC5744P_SIPI_NUM_IRQS; i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq[i]);
    }
    qdev_init_gpio_out_named(DEVICE(obj), s->dma_req, MPC5744P_SIPI_DMA_REQ,
                             MPC5744P_SIPI_NUM_CH);
}

static void sipi_realize(DeviceState *dev, Error **errp)
{
    MPC5744PSIPIState *s = MPC5744P_SIPI(dev);
    int n;

    if (!s->clock_hz) {
        error_setg(errp, "mpc5744p-sipi: clock-frequency must not be 0");
        return;
    }
    if (!qemu_chr_fe_backend_connected(&s->chr)) {
        Chardev *chr = qemu_chr_find(MPC5744P_SIPI_DEFAULT_CHARDEV);

        if (chr && !qemu_chr_fe_init(&s->chr, chr, errp)) {
            return;
        }
    }
    for (n = 0; n < MPC5744P_SIPI_NUM_CH; n++) {
        s->ch[n].sipi = s;
        s->ch[n].index = n;
        s->ch[n].timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, sipi_timeout,
                                      &s->ch[n]);
    }
    qemu_chr_fe_set_handlers(&s->chr, sipi_can_receive, sipi_receive,
                             sipi_event, NULL, s, NULL, true);
    if (s->lfast) {
        mpc5744p_lfast_set_peer(s->lfast, qemu_chr_fe_backend_open(&s->chr));
    }
}

static const Property sipi_properties[] = {
    DEFINE_PROP_CHR("chardev", MPC5744PSIPIState, chr),
    DEFINE_PROP_LINK("lfast", MPC5744PSIPIState, lfast, TYPE_MPC5744P_LFAST,
                     MPC5744PLFastState *),
    /* PBRIDGE clock: 50 MHz maximum (MPC5744PRM 2.9, clock table) */
    DEFINE_PROP_UINT32("clock-frequency", MPC5744PSIPIState, clock_hz,
                       50000000),
    /* JTAG ID of maskset 1N65H (MPC5744PRM 2.7.1) */
    DEFINE_PROP_UINT32("chip-id", MPC5744PSIPIState, chip_id, 0x19B4501D),
};

static const VMStateDescription vmstate_sipi_channel = {
    .name = "mpc5744p-sipi-channel",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(ccr, MPC5744PSIPIChannel),
        VMSTATE_UINT32(csr, MPC5744PSIPIChannel),
        VMSTATE_UINT32(cir, MPC5744PSIPIChannel),
        VMSTATE_UINT32(ctor, MPC5744PSIPIChannel),
        VMSTATE_UINT32(ccrc, MPC5744PSIPIChannel),
        VMSTATE_UINT32(car, MPC5744PSIPIChannel),
        VMSTATE_UINT32_ARRAY(cdr, MPC5744PSIPIChannel,
                             MPC5744P_SIPI_CH2_WORDS),
        VMSTATE_UINT8(cmd, MPC5744PSIPIChannel),
        VMSTATE_BOOL(awaiting, MPC5744PSIPIChannel),
        VMSTATE_TIMER_PTR(timer, MPC5744PSIPIChannel),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_sipi = {
    .name = "mpc5744p-sipi",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_STRUCT_ARRAY(ch, MPC5744PSIPIState, MPC5744P_SIPI_NUM_CH, 1,
                             vmstate_sipi_channel, MPC5744PSIPIChannel),
        VMSTATE_UINT32(mcr, MPC5744PSIPIState),
        VMSTATE_UINT32(sr, MPC5744PSIPIState),
        VMSTATE_UINT32(maxcr, MPC5744PSIPIState),
        VMSTATE_UINT32(arr, MPC5744PSIPIState),
        VMSTATE_UINT32(acr, MPC5744PSIPIState),
        VMSTATE_UINT32(err, MPC5744PSIPIState),
        VMSTATE_BOOL(chnsb_locked, MPC5744PSIPIState),
        VMSTATE_UINT8(next_tid, MPC5744PSIPIState),
        VMSTATE_END_OF_LIST()
    },
};

static void sipi_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);

    dc->desc = "MPC5744P SIPI (e200 fork)";
    dc->realize = sipi_realize;
    dc->vmsd = &vmstate_sipi;
    device_class_set_legacy_reset(dc, sipi_reset);
    device_class_set_props(dc, sipi_properties);
}

static const TypeInfo sipi_info = {
    .name          = TYPE_MPC5744P_SIPI,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PSIPIState),
    .instance_init = sipi_init,
    .class_init    = sipi_class_init,
};

static void sipi_register_types(void)
{
    type_register_static(&sipi_info);
}

type_init(sipi_register_types)
