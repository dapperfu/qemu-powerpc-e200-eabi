/*
 * MPC5744P FlexCAN
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU. Plan: plans/qemu-mpc5744p.md, Q8.
 *
 * Written for the big-endian register layout and the interrupt groups of
 * this chip instead of adapting hw/net/can/flexcan.c, which is tied to the
 * i.MX clock controller and has one interrupt output.
 *
 * Reference: MPC5744PRM Rev. 6 chapter 37:
 *   - CAN_MCR (0x00, resets to 0xD890000F): MDIS with LPMACK, FRZ and HALT
 *     with FRZACK, NOTRDY, SOFTRST, SRXDIS, IRMQ, MAXMB;
 *   - CAN_CTRL1, CAN_TIMER, CAN_RXMGMASK, CAN_RX14MASK, CAN_RX15MASK,
 *     CAN_ECR, CAN_ESR1, CAN_IMASK2/1, CAN_IFLAG2/1 (write 1 to clear),
 *     CAN_CTRL2, 64 message buffers at 0x80, CAN_RXIMR0-63 at 0x880;
 *   - transmission (37.4.2): CODE 0b1100 written to a buffer sends the
 *     frame; the buffer goes to 0b1000 and its flag is set;
 *   - reception (45.4.4): with MCR[IRMQ] = 1 a frame goes to the first
 *     matching buffer that is free to receive, empty or full and serviced,
 *     else to the last matching one; with IRMQ = 0, to the first matching
 *     one. A buffer written by the frame gets CODE 0b0010 if it was free,
 *     else 0b0110 (overrun, Table 45-6), the time stamp and its flag. The
 *     mask is CAN_RXIMRn with IRMQ = 1, else CAN_RX14MASK, CAN_RX15MASK or
 *     CAN_RXMGMASK;
 *   - buffer lock (45.4.6.3): reading the C/S word of a full or overrun
 *     buffer locks it; reading CAN_TIMER or the C/S word of another buffer
 *     unlocks it and marks it serviced, as does a write to its C/S word.
 *     A frame for a locked buffer waits in the serial message buffer and
 *     moves in at the unlock; a later one replaces it. Debugger reads
 *     neither lock nor unlock;
 *     With IRMQ = 0 reading an empty buffer locks it too;
 *   - self reception unless MCR[SRXDIS] = 1;
 *   - Rx FIFO (MCR[RFEN], 45.3.29, 45.4.7): six frames shown at MB0 with
 *     CAN_RXFIR[IDHIT], ID filter table formats A, B, C and D (MCR[IDAM])
 *     of 8 x (CTRL2[RFFN] + 1) elements, CAN_RXIMRn or CAN_RXFGMASK masks,
 *     IFLAG1 BUF5I (available, written 1 to pop), BUF6I (five frames),
 *     BUF7I (overflow), CTRL2[MRP] order against the mailboxes;
 *   - remote frames (45.4.8.1): CTRL2[RRS] = 0 answers from a mailbox
 *     with CODE 0b1010 (0b1110 while it sends), = 1 stores the request;
 *     a sent remote request mailbox becomes a receive one; CTRL2[EACEN];
 *   - abort (MCR[AEN], 45.4.6.1), local priority (MCR[LPRIOEN]), the
 *     internal arbitration order, CAN_ESR2 and CAN_CRCR;
 *   - fault confinement (45.3.8): TEC and RXERRCNT, error passive, bus
 *     off with recovery after 128 runs of 11 recessive bits (unless
 *     CTRL1[BOFFREC]), TWRNINT/RWRNINT with MCR[WRNEN], the bus off and
 *     warning interrupt (output 1);
 *   - loop-back (CTRL1[LPB]): frames go to the receiver only; listen-only
 *     (CTRL1[LOM]) sends nothing; CTRL1[TSYN];
 *   - memory error detection (45.4.13): MECR with its write protocol,
 *     injection by ERRIAR/ERRIDPR/ERRIPPR on host reads and on the
 *     transmit move-out, ERRSR, the report registers, bus errors on host
 *     non-correctable errors, NCEFAFRZ. Their interrupt joins the error
 *     output, as Table 7-22 has no ECC vector for FlexCAN.
 * Registers only Freeze mode may write (ECR, CTRL2, RXFGMASK, RXIMRn)
 * ignore other writes. The free running timer counts nominal bit times.
 *
 * Pins (MPC5744PRM 45.2, 16.2.11, 16.2.12, Tables 4-7 and 4-9): frames
 * go out only while the SIUL2 routes CAN Tx to a pad and CAN Rx from one
 * ("tx-routed", "rx-routed"); until then a buffer stays pending (CODE
 * 0b1100). With nothing on those inputs both count as routed. The "tx"
 * output gives the SIUL2 the level of CAN Tx, recessive (1, 45.2.2)
 * between frames; "rx" takes the level of CAN Rx.
 *
 * Two ways onto a bus:
 *   - with "canbus" linked to a can-bus, frames are whole: one is on the
 *     bus as soon as it is written, with no arbitration, bit timing or
 *     error. The same classic frames are also played as NRZ bits on CAN
 *     Tx and on "rx-bus", so a pad capture sees the bit stream. CTRL1
 *     still at its reset value 0 uses 500 kbit/s; after firmware writes
 *     CTRL1 the bit time is the CTRL1 timing. Frames on the bus while
 *     CAN Rx comes from no pad are lost to the controller; the pad bits
 *     still play;
 *   - without, the frames are bits on the pins (45.4.8.4): CTRL1
 *     PRESDIV, PROPSEG, PSEG1, PSEG2 and RJW give the bit time and the
 *     sample point from CAN_CLK, the oscillator (CLKSRC 0, "xosc-hz") or
 *     CAN_PLL_CLK (CLKSRC 1, "pll-hz"). hw/net/can/can_bit.c codes and
 *     decodes the frames. A falling edge on CAN Rx hard-synchronises an
 *     idle controller and resynchronises one in a frame, by RJW at most,
 *     while it sends recessive. The buffer with the lowest identifier goes
 *     first (the lowest number with CTRL1[LBUF]); a frame that loses
 *     arbitration or meets an error is sent again. ESR1 gives SYNCH,
 *     IDLE, TX, RX and the error bits, cleared by a read; ERRINT with
 *     CTRL1[ERRMSK] raises the error interrupt. CTRL1[LOM] keeps CAN Tx
 *     recessive, ACK slot included. Nothing outside the machine is
 *     needed: whatever drives CAN Rx is the rest of the bus.
 *     Errors drive the counters above; an error-passive node sends a
 *     recessive error flag; CTRL1[SMP] takes three samples one time
 *     quantum apart. A migrated controller joins the bus again after
 *     eleven recessive bits.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/bitops.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qemu/main-loop.h"
#include "qapi/error.h"
#include "hw/net/mpc5744p_flexcan.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "trace.h"

static void fc_drive(MPC5744PFlexCANState *s, bool level);

#define A_MCR       0x00
#define A_CTRL1     0x04
#define A_TIMER     0x08
#define A_RXMGMASK  0x10
#define A_RX14MASK  0x14
#define A_RX15MASK  0x18
#define A_ECR       0x1c
#define A_ESR1      0x20
#define A_IMASK2    0x24
#define A_IMASK1    0x28
#define A_IFLAG2    0x2c
#define A_IFLAG1    0x30
#define A_CTRL2     0x34
#define A_ESR2      0x38
#define A_CRCR      0x44
#define A_RXFGMASK  0x48
#define A_RXFIR     0x4c
#define A_MB        0x80
#define A_FIFO_TABLE 0xe0
#define A_MB_END    (A_MB + 16 * MPC5744P_FLEXCAN_NUM_MB)
#define A_RXIMR     0x880
#define A_RXIMR_END 0x980
#define A_MECR      0xae0
#define A_ERRIAR    0xae4
#define A_ERRIDPR   0xae8
#define A_ERRIPPR   0xaec
#define A_RERRAR    0xaf0
#define A_RERRDR    0xaf4
#define A_RERRSYNR  0xaf8
#define A_ERRSR     0xafc
#define A_END       0xb00

#define R(addr)     ((addr) / 4)

#define MCR_MDIS    BIT(31)
#define MCR_FRZ     BIT(30)
#define MCR_RFEN    BIT(29)
#define MCR_HALT    BIT(28)
#define MCR_NOTRDY  BIT(27)
#define MCR_SOFTRST BIT(25)
#define MCR_FRZACK  BIT(24)
#define MCR_LPMACK  BIT(20)
#define MCR_WRNEN   BIT(21)
#define MCR_SRXDIS  BIT(17)
#define MCR_IRMQ    BIT(16)
#define MCR_LPRIOEN BIT(13)
#define MCR_AEN     BIT(12)
#define MCR_IDAM_SHIFT 8
#define MCR_MAXMB   0x7f
#define MCR_RESET   0xd890000fu
#define MCR_RO      (MCR_NOTRDY | MCR_FRZACK | MCR_LPMACK | MCR_SOFTRST)

#define CS_CODE_SHIFT   24
#define CS_CODE_MASK    (0xfu << CS_CODE_SHIFT)
#define CS_SRR          BIT(22)
#define CS_IDE          BIT(21)
#define CS_RTR          BIT(20)
#define CS_DLC_SHIFT    16
#define CS_DLC_MASK     (0xfu << CS_DLC_SHIFT)
#define CS_TIMESTAMP    0xffffu

#define CODE_RX_EMPTY   0x4
#define CODE_RX_FULL    0x2
#define CODE_RX_OVERRUN 0x6
#define CODE_TX_INACT   0x8
#define CODE_TX_ABORT   0x9
#define CODE_TX_RANSWER 0xa
#define CODE_TX_DATA    0xc
#define CODE_TX_TANSWER 0xe

#define ID_EXT_MASK     0x1fffffffu
#define ID_STD_SHIFT    18


#define CTRL1_PRESDIV_SHIFT 24
#define CTRL1_RJW_SHIFT     22
#define CTRL1_PSEG1_SHIFT   19
#define CTRL1_PSEG2_SHIFT   16
#define CTRL1_BOFFMSK       BIT(15)
#define CTRL1_ERRMSK        BIT(14)
#define CTRL1_CLKSRC        BIT(13)
#define CTRL1_LPB           BIT(12)
#define CTRL1_TWRNMSK       BIT(11)
#define CTRL1_RWRNMSK       BIT(10)
#define CTRL1_SMP           BIT(7)
#define CTRL1_BOFFREC       BIT(6)
#define CTRL1_TSYN          BIT(5)
#define CTRL1_LBUF          BIT(4)
#define CTRL1_LOM           BIT(3)

#define CTRL2_ECRWRE        BIT(29)
#define CTRL2_RFFN_SHIFT    24
#define CTRL2_MRP           BIT(18)
#define CTRL2_RRS           BIT(17)
#define CTRL2_EACEN         BIT(16)
#define CTRL2_RESET         0x00800000u

#define ESR2_VPS            BIT(17)
#define ESR2_IMB            BIT(18)
#define ESR2_LPTM_SHIFT     16

#define MECR_ECRWRDIS       BIT(31)
#define MECR_HANCEI_MSK     BIT(19)
#define MECR_FANCEI_MSK     BIT(18)
#define MECR_CEI_MSK        BIT(16)
#define MECR_HAERRIE        BIT(15)
#define MECR_FAERRIE        BIT(14)
#define MECR_EXTERRIE       BIT(13)
#define MECR_RERRDIS        BIT(9)
#define MECR_ECCDIS         BIT(8)
#define MECR_NCEFAFRZ       BIT(7)
#define MECR_RESET          0x800c0080u
#define MECR_WRITABLE       0x800fe380u

#define ERRSR_HANCEIF       BIT(19)
#define ERRSR_FANCEIF       BIT(18)
#define ERRSR_CEIF          BIT(16)
#define ERRSR_HANCEIOF      BIT(3)
#define ERRSR_FANCEIOF      BIT(2)
#define ERRSR_CEIOF         BIT(0)

#define RERRAR_NCE          BIT(24)
#define RERRAR_SAID_SHIFT   16
#define SAID_TX_MOVE        0
#define SAID_HOST           4

#define ECR_TX(ecr)         ((ecr) & 0xff)
#define ECR_RX(ecr)         (((ecr) >> 8) & 0xff)

#define IFLAG_FIFO_AVAIL    BIT(5)
#define IFLAG_FIFO_WARN     BIT(6)
#define IFLAG_FIFO_OVF      BIT(7)

#define ESR1_SYNCH      BIT(18)
#define ESR1_TWRNINT    BIT(17)
#define ESR1_RWRNINT    BIT(16)
#define ESR1_TXWRN      BIT(9)
#define ESR1_RXWRN      BIT(8)
#define ESR1_FLTCONF_SHIFT 4
#define ESR1_FLTCONF    (3u << ESR1_FLTCONF_SHIFT)
#define ESR1_BOFFINT    BIT(2)
#define ESR1_WAKINT     BIT(0)
#define ESR1_BIT1ERR    BIT(15)
#define ESR1_BIT0ERR    BIT(14)
#define ESR1_ACKERR     BIT(13)
#define ESR1_CRCERR     BIT(12)
#define ESR1_FRMERR     BIT(11)
#define ESR1_STFERR     BIT(10)
#define ESR1_IDLE       BIT(7)
#define ESR1_TX         BIT(6)
#define ESR1_RX         BIT(3)
#define ESR1_ERRINT     BIT(1)
#define ESR1_ERRORS     (ESR1_BIT1ERR | ESR1_BIT0ERR | ESR1_ACKERR | \
                         ESR1_CRCERR | ESR1_FRMERR | ESR1_STFERR)
#define ESR1_STATE      (ESR1_SYNCH | ESR1_IDLE | ESR1_TX | ESR1_RX)
#define ESR1_W1C        (ESR1_TWRNINT | ESR1_RWRNINT | ESR1_BOFFINT | \
                         ESR1_ERRINT | ESR1_WAKINT)

enum {
    FLT_ACTIVE,
    FLT_PASSIVE,
    FLT_BUS_OFF,
};

enum {
    BIT_STOPPED,        /* bus idle with nothing to send: no clock */
    BIT_TO_SAMPLE,      /* the timer is at the sample point */
    BIT_TO_END,         /* the timer is at the end of the bit */
};

static uint32_t *fc_mb(MPC5744PFlexCANState *s, int n)
{
    return &s->regs[R(A_MB) + 4 * n];
}

static bool fc_running(MPC5744PFlexCANState *s)
{
    return !(s->regs[R(A_MCR)] & (MCR_NOTRDY | MCR_MDIS));
}

static int fc_num_mb(MPC5744PFlexCANState *s)
{
    return MIN((s->regs[R(A_MCR)] & MCR_MAXMB) + 1, MPC5744P_FLEXCAN_NUM_MB);
}

typedef struct FcBitTiming {
    int64_t tq;         /* time quantum */
    int64_t bit;
    int64_t sample;     /* bit start to sample point */
    int64_t rjw;        /* resynchronisation jump width */
} FcBitTiming;

/* CAN bit timing from CTRL1, in ns */
static FcBitTiming fc_bit_timing(MPC5744PFlexCANState *s)
{
    uint32_t ctrl1 = s->regs[R(A_CTRL1)];
    uint32_t hz = ctrl1 & CTRL1_CLKSRC ? s->pll_hz : s->xosc_hz;
    unsigned presdiv = (ctrl1 >> CTRL1_PRESDIV_SHIFT & 0xff) + 1;
    unsigned rjw = (ctrl1 >> CTRL1_RJW_SHIFT & 3) + 1;
    unsigned pseg1 = (ctrl1 >> CTRL1_PSEG1_SHIFT & 7) + 1;
    unsigned pseg2 = (ctrl1 >> CTRL1_PSEG2_SHIFT & 7) + 1;
    unsigned propseg = (ctrl1 & 7) + 1;
    unsigned sample_tq = 1 + propseg + pseg1;
    FcBitTiming t;

    t.tq = muldiv64(presdiv, NANOSECONDS_PER_SECOND, hz);
    t.bit = muldiv64(presdiv * (sample_tq + pseg2), NANOSECONDS_PER_SECOND,
                     hz);
    t.sample = muldiv64(presdiv * sample_tq, NANOSECONDS_PER_SECOND, hz);
    t.rjw = muldiv64(presdiv * MIN(rjw, pseg2), NANOSECONDS_PER_SECOND, hz);
    return t;
}

/*
 * Purpose: Play classic CAN NRZ on the pads while canbus keeps whole frames.
 * Rationale: With canbus linked the controller used to leave CAN Tx
 *   recessive, so a pad capture saw no bits. Whole frames still go to
 *   the host bus; the same frames are also serialized onto the pins.
 * Constraints: CAN FD is dropped. CTRL1 at reset uses 500 kbit/s.
 * Reference: plans/20261225_110320_qemu-sil-pad-fixes.md
 */
static int64_t fc_mirror_bit_ns(MPC5744PFlexCANState *s)
{
    if (s->regs[R(A_CTRL1)] == 0) {
        return 2000;
    }
    return MAX(fc_bit_timing(s).bit, 1);
}

static void fc_mirror_drive(MPC5744PFlexCANState *s, bool rec, bool tx)
{
    qemu_set_irq(s->rx_bus, rec);
    if (tx) {
        fc_drive(s, rec);
    }
}

static uint16_t fc_mirror_build(const qemu_can_frame *f, uint8_t *out)
{
    uint8_t plain[CAN_BIT_MAX_PLAIN];
    size_t nplain = can_bit_encode(f, plain);
    size_t n = can_bit_stuff(plain, nplain, out);
    int i;

    out[n++] = 1;   /* CRC delimiter */
    out[n++] = 0;   /* ACK slot: the can-bus already delivered the frame */
    out[n++] = 1;   /* ACK delimiter */
    for (i = 0; i < 7; i++) {
        out[n++] = 1;
    }
    for (i = 0; i < 3; i++) {
        out[n++] = 1;
    }
    return n;
}

static void fc_mirror_idle(MPC5744PFlexCANState *s)
{
    timer_del(s->mirror_timer);
    s->mirror_len = 0;
    s->mirror_pos = 0;
    s->mirror_count = 0;
    s->mirror_head = 0;
    s->mirror_driving_tx = false;
    fc_drive(s, true);
    qemu_set_irq(s->rx_bus, 1);
}

static void fc_mirror_start(MPC5744PFlexCANState *s)
{
    qemu_can_frame f;
    bool tx;

    if (!s->canbus || s->mirror_len || !s->mirror_count) {
        return;
    }
    f = s->mirror_q[s->mirror_head];
    tx = s->mirror_tx[s->mirror_head];
    s->mirror_head = (s->mirror_head + 1) % ARRAY_SIZE(s->mirror_q);
    s->mirror_count--;
    s->mirror_len = fc_mirror_build(&f, s->mirror_bits);
    s->mirror_pos = 0;
    s->mirror_driving_tx = tx;
    fc_mirror_drive(s, s->mirror_bits[0], tx);
    timer_mod_ns(s->mirror_timer,
                 qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + fc_mirror_bit_ns(s));
}

static void fc_mirror_timer(void *opaque)
{
    MPC5744PFlexCANState *s = opaque;

    s->mirror_pos++;
    if (s->mirror_pos >= s->mirror_len) {
        s->mirror_len = 0;
        s->mirror_driving_tx = false;
        fc_drive(s, true);
        qemu_set_irq(s->rx_bus, 1);
        fc_mirror_start(s);
        return;
    }
    fc_mirror_drive(s, s->mirror_bits[s->mirror_pos], s->mirror_driving_tx);
    timer_mod_ns(s->mirror_timer,
                 qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + fc_mirror_bit_ns(s));
}

static void fc_mirror_enqueue(MPC5744PFlexCANState *s,
                              const qemu_can_frame *f, bool transmitting)
{
    uint8_t slot;

    if (!s->canbus || (f->can_id & QEMU_CAN_ERR_FLAG) ||
        (f->flags & QEMU_CAN_FRMF_TYPE_FD)) {
        return;
    }
    if (s->mirror_count == ARRAY_SIZE(s->mirror_q)) {
        return;
    }
    slot = (s->mirror_head + s->mirror_count) % ARRAY_SIZE(s->mirror_q);
    s->mirror_q[slot] = *f;
    s->mirror_tx[slot] = transmitting;
    s->mirror_count++;
    fc_mirror_start(s);
}

/* Bit times since boot: the free running timer counts nominal bits */
static int64_t fc_ticks(MPC5744PFlexCANState *s)
{
    int64_t bit = fc_bit_timing(s).bit;

    return qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) / MAX(bit, 1);
}

static uint32_t fc_timer(MPC5744PFlexCANState *s)
{
    return (fc_ticks(s) - s->timer_base) & 0xffff;
}

static bool fc_frozen(MPC5744PFlexCANState *s)
{
    return s->regs[R(A_MCR)] & MCR_FRZACK;
}

static bool fc_fifo_on(MPC5744PFlexCANState *s)
{
    return s->regs[R(A_MCR)] & MCR_RFEN;
}

static unsigned fc_rffn(MPC5744PFlexCANState *s)
{
    return (s->regs[R(A_CTRL2)] >> CTRL2_RFFN_SHIFT) & 0xf;
}

/* The first mailbox; with the Rx FIFO, the ones after its filter table */
static int fc_first_mb(MPC5744PFlexCANState *s)
{
    return fc_fifo_on(s) ? 8 + 2 * fc_rffn(s) : 0;
}

static int fc_fltconf(MPC5744PFlexCANState *s)
{
    uint32_t f = (s->regs[R(A_ESR1)] & ESR1_FLTCONF) >> ESR1_FLTCONF_SHIFT;

    return f >= 2 ? FLT_BUS_OFF : f;
}

static bool fc_loopback(MPC5744PFlexCANState *s)
{
    return s->regs[R(A_CTRL1)] & CTRL1_LPB;
}

static void fc_update_irq(MPC5744PFlexCANState *s)
{
    static const uint64_t group[MPC5744P_FLEXCAN_NUM_IRQS - 2] = {
        0x000000000000000full, 0x00000000000000f0ull, 0x0000000000000f00ull,
        0x000000000000f000ull, 0x00000000ffff0000ull, 0x000000ff00000000ull,
        0x0000ff0000000000ull, 0x00ff000000000000ull, 0xff00000000000000ull,
    };
    uint64_t pending = ((uint64_t)s->regs[R(A_IFLAG2)] << 32 |
                        s->regs[R(A_IFLAG1)]) &
                       ((uint64_t)s->regs[R(A_IMASK2)] << 32 |
                        s->regs[R(A_IMASK1)]);
    int i;

    uint32_t esr1 = s->regs[R(A_ESR1)];
    uint32_t ctrl1 = s->regs[R(A_CTRL1)];
    uint32_t mecr = s->regs[R(A_MECR)];
    uint32_t errsr = s->regs[R(A_ERRSR)];
    bool ecc;

    /*
     * Purpose: Raise the memory error flags on a line the INTC has.
     * Rationale: Table 7-22 gives FlexCAN no separate ECC vector, so the
     *   flags join the error interrupt.
     * Reference: MPC5744PRM Rev. 6, 45.4.13.2, Table 7-22
     */
    ecc = ((errsr & ERRSR_HANCEIF) && (mecr & MECR_HANCEI_MSK)) ||
          ((errsr & ERRSR_FANCEIF) && (mecr & MECR_FANCEI_MSK)) ||
          ((errsr & ERRSR_CEIF) && (mecr & MECR_CEI_MSK));
    qemu_set_irq(s->irq[0], ecc || ((esr1 & ESR1_ERRINT) &&
                                    (ctrl1 & CTRL1_ERRMSK)));
    qemu_set_irq(s->irq[1], ((esr1 & ESR1_BOFFINT) && (ctrl1 & CTRL1_BOFFMSK)) ||
                            ((esr1 & ESR1_TWRNINT) && (ctrl1 & CTRL1_TWRNMSK)) ||
                            ((esr1 & ESR1_RWRNINT) && (ctrl1 & CTRL1_RWRNMSK)));
    for (i = 0; i < ARRAY_SIZE(group); i++) {
        qemu_set_irq(s->irq[2 + i], !!(pending & group[i]));
    }
}

static void fc_set_flag(MPC5744PFlexCANState *s, int n)
{
    s->regs[n < 32 ? R(A_IFLAG1) : R(A_IFLAG2)] |= 1u << (n & 31);
}

/* Write @f into receive buffer @n */
static void fc_move_in(MPC5744PFlexCANState *s, int n, const qemu_can_frame *f)
{
    bool ext = f->can_id & QEMU_CAN_EFF_FLAG;
    uint32_t id = ext ? f->can_id & QEMU_CAN_EFF_MASK
                      : (f->can_id & QEMU_CAN_SFF_MASK) << ID_STD_SHIFT;
    int dlc = MIN(f->can_dlc, 8);
    uint32_t *mb = fc_mb(s, n);
    uint32_t code = (mb[0] & CS_CODE_MASK) >> CS_CODE_SHIFT;

    /* Table 45-6: a frame into a buffer not yet serviced is an overrun */
    if (code == CODE_RX_EMPTY || (s->serviced & BIT_ULL(n))) {
        code = CODE_RX_FULL;
    } else {
        code = CODE_RX_OVERRUN;
    }
    s->serviced &= ~BIT_ULL(n);
    mb[0] = (code << CS_CODE_SHIFT) | (ext ? CS_IDE | CS_SRR : 0) |
            (f->can_id & QEMU_CAN_RTR_FLAG ? CS_RTR : 0) |
            (dlc << CS_DLC_SHIFT) | fc_timer(s);
    mb[1] = (mb[1] & ~ID_EXT_MASK) | id;
    mb[2] = ldl_be_p(&f->data[0]);
    mb[3] = ldl_be_p(&f->data[4]);
    fc_set_flag(s, n);
    trace_mpc5744p_flexcan_rx(n, f->can_id, dlc);
    /* CTRL1[TSYN] (45.3.2): a frame into the first mailbox resets the timer */
    if ((s->regs[R(A_CTRL1)] & CTRL1_TSYN) && n == fc_first_mb(s)) {
        s->timer_base = fc_ticks(s);
    }
}

/* Release the buffer lock; the buffer has been serviced (45.4.6.3) */
static void fc_unlock(MPC5744PFlexCANState *s)
{
    int n = s->locked_mb;

    if (n < 0) {
        return;
    }
    s->locked_mb = -1;
    s->serviced |= BIT_ULL(n);
    if (s->smb_pending) {
        s->smb_pending = false;
        fc_move_in(s, n, &s->smb);
    }
}

/* Put a frame in a matching receive mailbox; true when one took it */
static bool fc_rx_mb(MPC5744PFlexCANState *s, const qemu_can_frame *f,
                     int skip)
{
    bool ext = f->can_id & QEMU_CAN_EFF_FLAG;
    uint32_t id = ext ? f->can_id & QEMU_CAN_EFF_MASK
                      : (f->can_id & QEMU_CAN_SFF_MASK) << ID_STD_SHIFT;
    bool irmq = s->regs[R(A_MCR)] & MCR_IRMQ;
    int nmb = fc_num_mb(s);
    int target = -1;
    uint32_t *mb;
    uint32_t code;
    int i;

    bool eacen = s->regs[R(A_CTRL2)] & CTRL2_EACEN;
    bool rtr = f->can_id & QEMU_CAN_RTR_FLAG;

    for (i = fc_first_mb(s); i < nmb; i++) {
        uint32_t mask;

        mb = fc_mb(s, i);
        code = (mb[0] & CS_CODE_MASK) >> CS_CODE_SHIFT;
        if (i == skip || (code != CODE_RX_EMPTY && code != CODE_RX_FULL &&
                          code != CODE_RX_OVERRUN)) {
            continue;
        }
        if (!!(mb[0] & CS_IDE) != ext) {
            continue;
        }
        /*
         * Purpose: Honour CTRL2[EACEN] for remote frames stored with RRS.
         * Assumptions: the RTR bit is compared unmasked; the manual does
         *   not say which mask bit would apply to it.
         * Reference: MPC5744PRM Rev. 6, 45.3.14 (EACEN)
         */
        if (eacen && !!(mb[0] & CS_RTR) != rtr) {
            continue;
        }
        if (irmq) {
            mask = s->regs[R(A_RXIMR) + i];
        } else if (i == 14) {
            mask = s->regs[R(A_RX14MASK)];
        } else if (i == 15) {
            mask = s->regs[R(A_RX15MASK)];
        } else {
            mask = s->regs[R(A_RXMGMASK)];
        }
        mask &= ext ? ID_EXT_MASK : (0x7ffu << ID_STD_SHIFT);
        if ((mb[1] ^ id) & mask) {
            continue;
        }
        /* 45.4.4: without IRMQ the first match wins, free or not */
        target = i;
        if (!irmq || code == CODE_RX_EMPTY || (s->serviced & BIT_ULL(i))) {
            break;
        }
        /* Not free to receive: the last such match wins if none is free */
    }
    if (target < 0) {
        return false;
    }

    if (target == s->locked_mb) {
        /* Wait in the SMB for the unlock; a newer frame replaces it */
        s->smb = *f;
        s->smb_pending = true;
        return true;
    }
    fc_move_in(s, target, f);
    return true;
}

/* Show the oldest FIFO frame in the output (MB0 words) and RXFIR */
static void fc_fifo_output(MPC5744PFlexCANState *s)
{
    const qemu_can_frame *f = &s->fifo[s->fifo_head];
    bool ext = f->can_id & QEMU_CAN_EFF_FLAG;
    uint32_t *mb = fc_mb(s, 0);
    int dlc = MIN(f->can_dlc, 8);

    if (!s->fifo_count) {
        return;
    }
    mb[0] = (ext ? CS_IDE | CS_SRR : 0) |
            (f->can_id & QEMU_CAN_RTR_FLAG ? CS_RTR : 0) |
            (dlc << CS_DLC_SHIFT) | s->fifo_stamp[s->fifo_head];
    mb[1] = ext ? f->can_id & QEMU_CAN_EFF_MASK
                : (f->can_id & QEMU_CAN_SFF_MASK) << ID_STD_SHIFT;
    mb[2] = ldl_be_p(&f->data[0]);
    mb[3] = ldl_be_p(&f->data[4]);
    s->regs[R(A_RXFIR)] = s->fifo_idhit[s->fifo_head];
    s->regs[R(A_IFLAG1)] |= IFLAG_FIFO_AVAIL;
}

/* Does one acceptance filter half/byte match? @v and @m are aligned */
static bool fc_idaf(uint32_t v, uint32_t m, uint32_t frame)
{
    return !((v ^ frame) & m);
}

/*
 * The first acceptance filter of the Rx FIFO ID table that @f matches,
 * as IDHIT, or -1 (45.3.29, Table 45-10; masks 45.3.17, 45.3.19).
 */
static int fc_fifo_match(MPC5744PFlexCANState *s, const qemu_can_frame *f)
{
    bool ext = f->can_id & QEMU_CAN_EFF_FLAG;
    bool rtr = f->can_id & QEMU_CAN_RTR_FLAG;
    uint32_t id = ext ? f->can_id & QEMU_CAN_EFF_MASK
                      : f->can_id & QEMU_CAN_SFF_MASK;
    unsigned idam = (s->regs[R(A_MCR)] >> MCR_IDAM_SHIFT) & 3;
    bool irmq = s->regs[R(A_MCR)] & MCR_IRMQ;
    int words = (fc_num_mb(s) - 6) * 4;
    int nelem = MIN(8 * (fc_rffn(s) + 1), words);
    int nind = MIN(8 + 2 * fc_rffn(s), 32);
    uint32_t flags_a = (uint32_t)rtr << 31 | (uint32_t)ext << 30;
    uint32_t frame_a = flags_a | (ext ? id << 1 : id << 19);
    uint32_t frame_b = (uint32_t)rtr << 15 | (uint32_t)ext << 14 |
                       (ext ? (id >> 15) & 0x3fff : id << 3);
    uint32_t frame_c = ext ? id >> 21 : id >> 3;
    uint32_t idmask_a = ext ? 0x3ffffffeu : 0x3ff80000u;
    uint32_t idmask_b = ext ? 0x3fffu : 0x3ff8u;
    int i, k;

    for (i = 0; i < nelem; i++) {
        uint32_t e = s->regs[R(A_FIFO_TABLE) + i];
        uint32_t m = irmq && i < nind ? s->regs[R(A_RXIMR) + i]
                                      : s->regs[R(A_RXFGMASK)];

        switch (idam) {
        case 0:
            /* RTR and IDE select the frame type; the mask applies to them */
            if (fc_idaf(e, m & (0xc0000000u | idmask_a), frame_a)) {
                return i;
            }
            break;
        case 1:
            for (k = 0; k < 2; k++) {
                int sh = 16 * (1 - k);

                if (fc_idaf((e >> sh) & 0xffff,
                            (m >> sh) & (0xc000u | idmask_b), frame_b)) {
                    return 2 * i + k;
                }
            }
            break;
        case 2:
            /* Format C compares the 8 MSBs of the ID; remote frames pass */
            for (k = 0; k < 4; k++) {
                int sh = 24 - 8 * k;

                if (fc_idaf((e >> sh) & 0xff, (m >> sh) & 0xff, frame_c)) {
                    return 4 * i + k;
                }
            }
            break;
        default:
            return -1;      /* format D: all frames rejected */
        }
    }
    return -1;
}

/* Add @f to the Rx FIFO; false when it is full */
static bool fc_fifo_push(MPC5744PFlexCANState *s, const qemu_can_frame *f,
                         int idhit)
{
    int slot;

    if (s->fifo_count >= MPC5744P_FLEXCAN_FIFO_DEPTH) {
        return false;
    }
    slot = (s->fifo_head + s->fifo_count) % MPC5744P_FLEXCAN_FIFO_DEPTH;
    s->fifo[slot] = *f;
    s->fifo_idhit[slot] = idhit;
    s->fifo_stamp[slot] = fc_timer(s);
    s->fifo_count++;
    if (s->fifo_count == 5) {
        s->regs[R(A_IFLAG1)] |= IFLAG_FIFO_WARN;    /* almost full */
    }
    if (s->fifo_count == 1) {
        fc_fifo_output(s);
    }
    trace_mpc5744p_flexcan_rx(-1, f->can_id, f->can_dlc);
    return true;
}

/* CPU wrote 1 to IFLAG1[BUF5I]: the output frame is read, show the next */
static void fc_fifo_pop(MPC5744PFlexCANState *s)
{
    s->regs[R(A_IFLAG1)] &= ~IFLAG_FIFO_AVAIL;
    if (!s->fifo_count) {
        return;
    }
    s->fifo_head = (s->fifo_head + 1) % MPC5744P_FLEXCAN_FIFO_DEPTH;
    s->fifo_count--;
    fc_fifo_output(s);
}

/*
 * A remote request with CTRL2[RRS] = 0 (45.4.8.1): a transmit mailbox
 * with CODE 0b1010 and the same identifier, masks not used, answers it.
 */
static void fc_remote_request(MPC5744PFlexCANState *s,
                              const qemu_can_frame *f)
{
    bool ext = f->can_id & QEMU_CAN_EFF_FLAG;
    uint32_t id = ext ? f->can_id & QEMU_CAN_EFF_MASK
                      : (f->can_id & QEMU_CAN_SFF_MASK) << ID_STD_SHIFT;
    uint32_t idmask = ext ? ID_EXT_MASK : 0x7ffu << ID_STD_SHIFT;
    int nmb = fc_num_mb(s);
    int i;

    for (i = fc_first_mb(s); i < nmb; i++) {
        uint32_t *mb = fc_mb(s, i);

        if ((mb[0] & CS_CODE_MASK) >> CS_CODE_SHIFT == CODE_TX_RANSWER &&
            !!(mb[0] & CS_IDE) == ext && !((mb[1] ^ id) & idmask)) {
            mb[0] = (mb[0] & ~CS_CODE_MASK) |
                    (CODE_TX_TANSWER << CS_CODE_SHIFT);
            return;
        }
    }
}

/*
 * A frame from the bus, or one of ours with self reception: the Rx FIFO
 * and the mailboxes in the order of CTRL2[MRP] (45.4.7), and remote
 * requests by CTRL2[RRS] (45.4.8.1).
 */
static void fc_rx(MPC5744PFlexCANState *s, const qemu_can_frame *f, int skip)
{
    bool rtr = f->can_id & QEMU_CAN_RTR_FLAG;
    bool rrs = s->regs[R(A_CTRL2)] & CTRL2_RRS;
    bool mrp = s->regs[R(A_CTRL2)] & CTRL2_MRP;
    int idhit = fc_fifo_on(s) ? fc_fifo_match(s, f) : -1;
    bool to_mb = !rtr || rrs;

    if (rtr && !rrs && idhit < 0) {
        fc_remote_request(s, f);
        return;
    }
    if (mrp && to_mb && fc_rx_mb(s, f, skip)) {
        return;
    }
    if (idhit >= 0 && fc_fifo_push(s, f, idhit)) {
        return;
    }
    if (!mrp && to_mb && fc_rx_mb(s, f, skip)) {
        return;
    }
    if (idhit >= 0) {
        s->regs[R(A_IFLAG1)] |= IFLAG_FIFO_OVF;     /* lost: FIFO full */
    }
}

/*
 * Memory error detection and correction (45.4.13). The RAM holds no
 * parity: an error exists only where ERRIAR, ERRIDPR and ERRIPPR inject
 * one, in host reads (MECR[HAERRIE]) or in the transmit move-out
 * (MECR[FAERRIE]). Per byte, one flipped data or parity bit is corrected
 * (syndrome of Table 45-4); two or more are not.
 */

/* The RAM address of the word at memory map offset @addr, or -1 */
static int fc_ram_addr(hwaddr addr)
{
    switch (addr) {
    case A_RXFIR:
        return 0x500;
    case A_RXMGMASK:
        return 0x520;
    case A_RXFGMASK:
        return 0x524;
    case A_RX14MASK:
        return 0x528;
    case A_RX15MASK:
        return 0x52c;
    }
    if (addr >= A_MB && addr < A_MB_END) {
        return addr - A_MB;
    }
    if (addr >= A_RXIMR && addr < A_RXIMR_END) {
        return addr - 0x480;
    }
    return -1;
}

static const uint8_t fc_data_synd[8] = {
    0x1c, 0x16, 0x13, 0x19, 0x1a, 0x07, 0x15, 0x0e,
};

/*
 * Apply the injection to @val read from RAM address @ram by @said.
 * Returns 0 for no error, 1 corrected (@val unchanged), 2 not corrected
 * (@val holds the flipped data).
 */
static int fc_ecc_check(MPC5744PFlexCANState *s, int ram, int said,
                        uint32_t *val)
{
    uint32_t mecr = s->regs[R(A_MECR)];
    uint32_t inj = s->regs[R(A_ERRIAR)] & 0x3ffc;
    uint32_t dflip = s->regs[R(A_ERRIDPR)];
    uint32_t pflip = s->regs[R(A_ERRIPPR)];
    uint32_t enable = said == SAID_HOST ? MECR_HAERRIE : MECR_FAERRIE;
    uint32_t synr = 0;
    bool nce = false;
    int k, bit;
    uint32_t err_flag, err_ovf;

    if ((mecr & MECR_ECCDIS) || !(mecr & enable) || ram < 0) {
        return 0;
    }
    if (ram != inj && !(said != SAID_HOST && (mecr & MECR_EXTERRIE) &&
                        (ram ^ 4) == inj)) {
        return 0;
    }
    for (k = 0; k < 4; k++) {
        uint8_t d = dflip >> (8 * k);
        uint8_t p = (pflip >> (8 * k)) & 0x1f;
        uint8_t synd = 0;

        for (bit = 0; bit < 8; bit++) {
            synd ^= (d >> bit & 1) ? fc_data_synd[bit] : 0;
        }
        for (bit = 0; bit < 5; bit++) {
            synd ^= (p >> bit & 1) ? 1u << bit : 0;
        }
        if (ctpop8(d) + ctpop8(p) >= 2) {
            nce = true;
        }
        synr |= (0x80u | synd) << (8 * k);
    }
    if (!dflip && !pflip) {
        return 0;
    }
    if (said == SAID_HOST) {
        err_flag = nce ? ERRSR_HANCEIF : ERRSR_CEIF;
        err_ovf = nce ? ERRSR_HANCEIOF : ERRSR_CEIOF;
    } else {
        err_flag = nce ? ERRSR_FANCEIF : ERRSR_CEIF;
        err_ovf = nce ? ERRSR_FANCEIOF : ERRSR_CEIOF;
    }
    /* 45.4.13.3: a pending non-corrected report is kept */
    if (!(s->regs[R(A_ERRSR)] & (ERRSR_HANCEIF | ERRSR_FANCEIF)) &&
        !(mecr & MECR_RERRDIS)) {
        s->regs[R(A_RERRAR)] = (nce ? RERRAR_NCE : 0) |
                               (uint32_t)said << RERRAR_SAID_SHIFT | ram;
        s->regs[R(A_RERRDR)] = *val ^ dflip;
        s->regs[R(A_RERRSYNR)] = synr;
    }
    if (s->regs[R(A_ERRSR)] & err_flag) {
        s->regs[R(A_ERRSR)] |= err_ovf;
    }
    s->regs[R(A_ERRSR)] |= err_flag;
    if (nce) {
        *val ^= dflip;
        return 2;
    }
    return 1;
}

/*
 * MECR writes (45.4.13): a bus error unless CTRL2[ECRWRE] = 1; while
 * ECRWRDIS = 1 only ECRWRDIS itself changes.
 */
static MemTxResult fc_write_mecr(MPC5744PFlexCANState *s, uint32_t val)
{
    uint32_t *mecr = &s->regs[R(A_MECR)];

    if (!(s->regs[R(A_CTRL2)] & CTRL2_ECRWRE)) {
        return MEMTX_ERROR;
    }
    if (*mecr & MECR_ECRWRDIS) {
        *mecr = (*mecr & ~MECR_ECRWRDIS) | (val & MECR_ECRWRDIS);
    } else {
        *mecr = val & MECR_WRITABLE;
    }
    return MEMTX_OK;
}

/* The transmit move-out of buffer @n reads its words (SAID 0) */
static void fc_ecc_tx_move(MPC5744PFlexCANState *s, int n, qemu_can_frame *f)
{
    uint32_t w[2] = { ldl_be_p(&f->data[0]), ldl_be_p(&f->data[4]) };
    bool fatal = false;
    int i;

    for (i = 0; i < 2; i++) {
        if (fc_ecc_check(s, 16 * n + 8 + 4 * i, SAID_TX_MOVE, &w[i]) == 2) {
            fatal = true;
        }
    }
    stl_be_p(&f->data[0], w[0]);
    stl_be_p(&f->data[4], w[1]);
    if (fatal && (s->regs[R(A_MECR)] & MECR_NCEFAFRZ)) {
        /* MECR[NCEFAFRZ]: stop in Freeze mode */
        s->regs[R(A_MCR)] |= MCR_FRZ | MCR_HALT | MCR_FRZACK | MCR_NOTRDY;
    }
}

/* The frame in transmit buffer @n */
static void fc_mb_frame(MPC5744PFlexCANState *s, int n, qemu_can_frame *fp)
{
    uint32_t *mb = fc_mb(s, n);
    qemu_can_frame f = { 0 };
    int dlc = MIN((mb[0] & CS_DLC_MASK) >> CS_DLC_SHIFT, 8);

    if (mb[0] & CS_IDE) {
        f.can_id = (mb[1] & ID_EXT_MASK) | QEMU_CAN_EFF_FLAG;
    } else {
        f.can_id = (mb[1] >> ID_STD_SHIFT) & 0x7ff;
    }
    if (mb[0] & CS_RTR) {
        f.can_id |= QEMU_CAN_RTR_FLAG;
    }
    f.can_dlc = dlc;
    stl_be_p(&f.data[0], mb[2]);
    stl_be_p(&f.data[4], mb[3]);
    memset(&f.data[dlc], 0, 8 - dlc);
    *fp = f;
}

static bool fc_tx_code(uint32_t code)
{
    return code == CODE_TX_DATA || code == CODE_TX_TANSWER;
}

static void fc_fault_update(MPC5744PFlexCANState *s);
static void fc_boff_arm(MPC5744PFlexCANState *s);

/* Set the transmit error counter, keeping the receive one */
static void fc_set_tec(MPC5744PFlexCANState *s, unsigned tec)
{
    s->regs[R(A_ECR)] = (s->regs[R(A_ECR)] & ~0xffu) | MIN(tec, 0xff);
}

static void fc_set_rec(MPC5744PFlexCANState *s, unsigned rec)
{
    s->regs[R(A_ECR)] = (s->regs[R(A_ECR)] & ~0xff00u) | MIN(rec, 0xff) << 8;
}

/* A pending abort of buffer @n takes effect (45.4.6.1) */
static void fc_abort_done(MPC5744PFlexCANState *s, int n)
{
    uint32_t *mb = fc_mb(s, n);

    s->abort_pending &= ~BIT_ULL(n);
    mb[0] = (mb[0] & ~CS_CODE_MASK) | (CODE_TX_ABORT << CS_CODE_SHIFT);
    fc_set_flag(s, n);
}

/* Buffer @n has sent @f */
static void fc_tx_done(MPC5744PFlexCANState *s, int n, const qemu_can_frame *f)
{
    uint32_t *mb = fc_mb(s, n);
    uint32_t code = (mb[0] & CS_CODE_MASK) >> CS_CODE_SHIFT;
    uint8_t bits[CAN_BIT_MAX_PLAIN];
    size_t len = can_bit_encode(f, bits);
    int i;

    trace_mpc5744p_flexcan_tx(n, f->can_id, f->can_dlc);
    /*
     * 45.4.8.1: a remote request mailbox becomes a receive one with the
     * same ID; a remote answer goes back to waiting (0b1010)
     */
    if (code == CODE_TX_TANSWER) {
        code = CODE_TX_RANSWER;
    } else if (mb[0] & CS_RTR) {
        code = CODE_RX_EMPTY;
    } else {
        code = CODE_TX_INACT;
    }
    mb[0] = (mb[0] & ~(CS_CODE_MASK | CS_TIMESTAMP)) |
            (code << CS_CODE_SHIFT) | fc_timer(s);
    s->abort_pending &= ~BIT_ULL(n);
    fc_set_flag(s, n);
    /* CAN_CRCR: the CRC field is the last 15 bits the encoder gives */
    s->tx_crc = 0;
    for (i = len - 15; i < len; i++) {
        s->tx_crc = s->tx_crc << 1 | bits[i];
    }
    s->tx_crc_mb = n;
    /* ISO 11898-1 12.1.4: a frame sent without error decrements the TEC */
    if (ECR_TX(s->regs[R(A_ECR)])) {
        fc_set_tec(s, ECR_TX(s->regs[R(A_ECR)]) - 1);
        fc_fault_update(s);
    }
    /* Loop-back treats the frame as received whatever SRXDIS (45.4.10) */
    if (fc_loopback(s) || !(s->regs[R(A_MCR)] & MCR_SRXDIS)) {
        fc_rx(s, f, n);
    }
}

static void fc_tx(MPC5744PFlexCANState *s, int n)
{
    qemu_can_frame f;

    fc_mb_frame(s, n, &f);
    fc_ecc_tx_move(s, n, &f);
    if (!fc_loopback(s)) {
        can_bus_client_send(&s->bus_client, &f, 1);
    }
    if (s->canbus) {
        fc_mirror_enqueue(s, &f, true);
    }
    fc_tx_done(s, n, &f);
}

static bool fc_bits(MPC5744PFlexCANState *s)
{
    return !s->canbus;
}

static bool fc_on_bus(MPC5744PFlexCANState *s)
{
    return fc_running(s) && s->tx_routed && s->rx_routed &&
           fc_fltconf(s) != FLT_BUS_OFF;
}

/*
 * The arbitration value of buffer @n (45.4.5.1): the arbitration field as
 * it goes on the bus, the lower wins, after the local priority PRIO
 * (ID word bits 31-29) when MCR[LPRIOEN] = 1
 */
static uint64_t fc_arb_key(MPC5744PFlexCANState *s, int n)
{
    uint8_t bits[CAN_BIT_MAX_PLAIN];
    qemu_can_frame f;
    uint64_t key = 0;
    int i;

    fc_mb_frame(s, n, &f);
    can_bit_encode(&f, bits);
    if (s->regs[R(A_MCR)] & MCR_LPRIOEN) {
        key = fc_mb(s, n)[1] >> 29;
    }
    for (i = 1; i <= 32; i++) {
        key = key << 1 | bits[i];
    }
    return key;
}

/* The pending transmit buffer that wins the internal arbitration, or -1 */
static int fc_select_tx(MPC5744PFlexCANState *s)
{
    bool lbuf = s->regs[R(A_CTRL1)] & CTRL1_LBUF;
    uint64_t best_key = UINT64_MAX;
    int nmb = fc_num_mb(s);
    int best = -1;
    int i;

    for (i = fc_first_mb(s); i < nmb; i++) {
        uint64_t key;

        if (!fc_tx_code((fc_mb(s, i)[0] & CS_CODE_MASK) >> CS_CODE_SHIFT)) {
            continue;
        }
        if (lbuf) {
            return i;
        }
        key = fc_arb_key(s, i);
        if (key < best_key) {
            best_key = key;
            best = i;
        }
    }
    return best;
}

/* The buffer to send next on the pins, or -1 */
static int fc_next_tx(MPC5744PFlexCANState *s)
{
    if (!fc_on_bus(s) || (s->regs[R(A_CTRL1)] & CTRL1_LOM) ||
        fc_loopback(s)) {
        return -1;
    }
    return fc_select_tx(s);
}

static void fc_drive(MPC5744PFlexCANState *s, bool level)
{
    s->tx_level = level;
    qemu_set_irq(s->tx, level);
}

static void fc_bit_status(MPC5744PFlexCANState *s)
{
    uint32_t esr = s->regs[R(A_ESR1)] & ~ESR1_STATE;

    if (fc_running(s) && (can_bit_idle(&s->node) ||
                          can_bit_in_frame(&s->node))) {
        esr |= ESR1_SYNCH;
        if (can_bit_idle(&s->node)) {
            esr |= ESR1_IDLE;
        } else if (can_bit_transmitting(&s->node)) {
            esr |= ESR1_TX;
        } else {
            esr |= ESR1_RX;
        }
    }
    s->regs[R(A_ESR1)] = esr;
}

/* A bit starts at @now: put its level on CAN Tx, wait for the sample */
static void fc_bit_begin(MPC5744PFlexCANState *s, int64_t now)
{
    s->bit_start = now;
    if (can_bit_idle(&s->node) && s->tx_mb < 0) {
        s->tx_mb = fc_next_tx(s);
        if (s->tx_mb >= 0) {
            qemu_can_frame f;

            fc_mb_frame(s, s->tx_mb, &f);
            fc_ecc_tx_move(s, s->tx_mb, &f);
            can_bit_begin_tx(&s->node, &f);
        }
    }
    s->node.ack = !(s->regs[R(A_CTRL1)] & CTRL1_LOM);
    /* An error-passive node sends a passive (recessive) error flag */
    s->node.error_flag = fc_fltconf(s) == FLT_ACTIVE;
    fc_drive(s, can_bit_level(&s->node));
    s->bit_phase = BIT_TO_SAMPLE;
    timer_mod(s->bit_timer, now + fc_bit_timing(s).sample);
    fc_bit_status(s);
}

static const uint32_t fc_esr1_error[] = {
    [CAN_BIT_ERR_BIT0] = ESR1_BIT0ERR,
    [CAN_BIT_ERR_BIT1] = ESR1_BIT1ERR,
    [CAN_BIT_ERR_STUFF] = ESR1_STFERR,
    [CAN_BIT_ERR_CRC] = ESR1_CRCERR,
    [CAN_BIT_ERR_FORM] = ESR1_FRMERR,
    [CAN_BIT_ERR_ACK] = ESR1_ACKERR,
};

/* The level of CAN Rx at @t, from the last two edges */
static bool fc_rx_level_at(MPC5744PFlexCANState *s, int64_t t)
{
    if (t >= s->rx_edge_time[0]) {
        return s->rx_edge_level[0];
    }
    if (t >= s->rx_edge_time[1]) {
        return s->rx_edge_level[1];
    }
    return !s->rx_edge_level[1];
}

/*
 * The bus level at the sample point: CAN Rx, or with CTRL1[SMP] the
 * majority of three samples one time quantum apart (45.3.2)
 */
static bool fc_sample_bus(MPC5744PFlexCANState *s)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t tq = fc_bit_timing(s).tq;
    int votes;

    if (!s->rx_routed) {
        return true;
    }
    if (!(s->regs[R(A_CTRL1)] & CTRL1_SMP)) {
        return s->rx_level;
    }
    votes = fc_rx_level_at(s, now - 2 * tq) + fc_rx_level_at(s, now - tq) +
            s->rx_level;
    return votes >= 2;
}

/* The pending abort, if any, of the buffer that was on the bus */
static void fc_tx_failed(MPC5744PFlexCANState *s)
{
    if (s->tx_mb >= 0 && (s->abort_pending & BIT_ULL(s->tx_mb))) {
        fc_abort_done(s, s->tx_mb);
    }
    s->tx_mb = -1;
}

/*
 * ISO 11898-1 12.1.4 fault confinement, as 45.3.8 summarises it: a
 * transmitter adds 8 to the TEC (not for an ACK error while error
 * passive), a receiver adds 1 to the REC up to 128.
 */
static void fc_count_error(MPC5744PFlexCANState *s, bool transmitter,
                           CanBitError err)
{
    unsigned tec = ECR_TX(s->regs[R(A_ECR)]);
    unsigned rec = ECR_RX(s->regs[R(A_ECR)]);

    if (transmitter) {
        if (!(err == CAN_BIT_ERR_ACK && fc_fltconf(s) == FLT_PASSIVE)) {
            tec += 8;
        }
    } else if (rec < 128) {
        rec++;
    }
    if (tec > 255) {
        /* Bus off: TEC restarts at 0 and then counts recovery runs */
        s->regs[R(A_ESR1)] = (s->regs[R(A_ESR1)] & ~ESR1_FLTCONF) |
                             (2u << ESR1_FLTCONF_SHIFT) | ESR1_BOFFINT;
        tec = 0;
        s->boff_runs = 0;
        s->recessive_since = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        trace_mpc5744p_flexcan_bus_error(err);
        /* Off the bus: CAN Tx recessive, no frame in progress */
        timer_del(s->bit_timer);
        s->bit_phase = BIT_STOPPED;
        can_bit_reset(&s->node);
        fc_drive(s, true);
        fc_set_tec(s, tec);
        fc_set_rec(s, rec);
        fc_fault_update(s);
        fc_boff_arm(s);
        return;
    }
    fc_set_tec(s, tec);
    fc_set_rec(s, rec);
    fc_fault_update(s);
}

/* The sample point of the bit: CAN Rx is the bus */
static void fc_bit_sample(MPC5744PFlexCANState *s)
{
    bool bus = fc_sample_bus(s);
    bool transmitter = can_bit_transmitting(&s->node);
    qemu_can_frame f;
    unsigned rec;

    switch (can_bit_sample(&s->node, bus)) {
    case CAN_BIT_EV_RX:
        f = *can_bit_frame(&s->node);
        trace_mpc5744p_flexcan_bits_rx(f.can_id, f.can_dlc);
        /* A frame received intact: REC back below 128, or one less */
        rec = ECR_RX(s->regs[R(A_ECR)]);
        fc_set_rec(s, rec > 127 ? 119 : (rec ? rec - 1 : 0));
        fc_fault_update(s);
        fc_rx(s, &f, -1);
        break;
    case CAN_BIT_EV_TX:
        if (s->tx_mb >= 0) {
            fc_mb_frame(s, s->tx_mb, &f);
            fc_tx_done(s, s->tx_mb, &f);
        }
        s->tx_mb = -1;
        break;
    case CAN_BIT_EV_ARB_LOST:
        trace_mpc5744p_flexcan_arb_lost(s->tx_mb);
        fc_tx_failed(s);
        break;
    case CAN_BIT_EV_ERROR:
        trace_mpc5744p_flexcan_bus_error(can_bit_error(&s->node));
        s->regs[R(A_ESR1)] |= fc_esr1_error[can_bit_error(&s->node)] |
                              ESR1_ERRINT;
        fc_tx_failed(s);
        fc_count_error(s, transmitter, can_bit_error(&s->node));
        break;
    default:
        break;
    }
}

/*
 * ESR1 FLTCONF, TXWRN and RXWRN from the error counters (45.3.8, 45.3.9);
 * TWRNINT and RWRNINT on a rise to 96 when MCR[WRNEN] = 1.
 */
static void fc_fault_update(MPC5744PFlexCANState *s)
{
    uint32_t esr = s->regs[R(A_ESR1)];
    unsigned tec = ECR_TX(s->regs[R(A_ECR)]);
    unsigned rec = ECR_RX(s->regs[R(A_ECR)]);
    bool wrnen = s->regs[R(A_MCR)] & MCR_WRNEN;

    if (fc_fltconf(s) != FLT_BUS_OFF) {
        esr &= ~ESR1_FLTCONF;
        if (tec >= 128 || rec >= 128) {
            esr |= FLT_PASSIVE << ESR1_FLTCONF_SHIFT;
        }
        if (tec >= 96 && !(esr & ESR1_TXWRN) && wrnen) {
            esr |= ESR1_TWRNINT;
        }
    }
    if (rec >= 96 && !(esr & ESR1_RXWRN) && wrnen) {
        esr |= ESR1_RWRNINT;
    }
    esr = (esr & ~(ESR1_TXWRN | ESR1_RXWRN)) |
          (tec >= 96 && fc_fltconf(s) != FLT_BUS_OFF ? ESR1_TXWRN : 0) |
          (rec >= 96 ? ESR1_RXWRN : 0);
    s->regs[R(A_ESR1)] = esr;
}

static void fc_bits_update(MPC5744PFlexCANState *s);

/* 128 runs of 11 recessive bits end the bus-off state (45.3.8) */
static void fc_boff_arm(MPC5744PFlexCANState *s)
{
    int64_t run = 11 * fc_bit_timing(s).bit;

    if (fc_fltconf(s) != FLT_BUS_OFF ||
        (s->regs[R(A_CTRL1)] & CTRL1_BOFFREC) || !fc_running(s) ||
        (s->rx_routed && !s->rx_level)) {
        timer_del(s->boff_timer);
        return;
    }
    timer_mod(s->boff_timer,
              s->recessive_since + (128 - s->boff_runs) * run);
}

/* Count the complete recessive runs up to @now into TEC */
static void fc_boff_account(MPC5744PFlexCANState *s, int64_t now)
{
    int64_t run = 11 * fc_bit_timing(s).bit;

    if (fc_fltconf(s) != FLT_BUS_OFF ||
        (s->regs[R(A_CTRL1)] & CTRL1_BOFFREC)) {
        return;
    }
    s->boff_runs = MIN(128, s->boff_runs + (now - s->recessive_since) / run);
    fc_set_tec(s, s->boff_runs);
}

static void fc_boff_timer(void *opaque)
{
    MPC5744PFlexCANState *s = opaque;

    /* Recovered: error active with both counters at zero */
    s->regs[R(A_ESR1)] &= ~ESR1_FLTCONF;
    s->regs[R(A_ECR)] = 0;
    s->boff_runs = 0;
    fc_fault_update(s);
    fc_bits_update(s);
    fc_update_irq(s);
}

static void fc_bit_timer(void *opaque)
{
    MPC5744PFlexCANState *s = opaque;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    if (s->bit_phase == BIT_TO_END) {
        fc_bit_begin(s, now);
        return;
    }
    fc_bit_sample(s);
    if (fc_fltconf(s) == FLT_BUS_OFF) {
        fc_bit_status(s);
        fc_update_irq(s);
        return;
    }
    if (can_bit_idle(&s->node) && s->tx_mb < 0 && fc_next_tx(s) < 0) {
        /* Nothing to do until an edge on CAN Rx or a frame to send */
        s->bit_phase = BIT_STOPPED;
        fc_drive(s, true);
    } else {
        s->bit_phase = BIT_TO_END;
        timer_mod(s->bit_timer, s->bit_start + fc_bit_timing(s).bit);
    }
    fc_bit_status(s);
    fc_update_irq(s);
}

/* Start or stop the bit clock after a change of mode, pins or buffers */
static void fc_bits_update(MPC5744PFlexCANState *s)
{
    if (!fc_bits(s)) {
        return;
    }
    if (!fc_running(s) || fc_fltconf(s) == FLT_BUS_OFF || fc_loopback(s)) {
        if (s->bit_phase != BIT_STOPPED || !s->tx_level ||
            can_bit_idle(&s->node) || can_bit_in_frame(&s->node)) {
            timer_del(s->bit_timer);
            s->bit_phase = BIT_STOPPED;
            can_bit_reset(&s->node);
            s->tx_mb = -1;
            fc_drive(s, true);
            fc_bit_status(s);
        }
        return;
    }
    if (s->bit_phase == BIT_STOPPED &&
        (!can_bit_idle(&s->node) || fc_next_tx(s) >= 0)) {
        fc_bit_begin(s, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL));
    }
}

/*
 * A falling edge on CAN Rx (45.4.8.4, ISO 11898-1 bit synchronisation):
 * off a frame, the bit starts at the edge; in a frame, the bit is moved
 * toward the edge by RJW at most, unless this controller sent the
 * dominant level itself.
 */
static void fc_bit_edge(MPC5744PFlexCANState *s, int64_t now)
{
    FcBitTiming t;
    int64_t delta;

    if (!can_bit_in_frame(&s->node)) {
        if (can_bit_idle(&s->node)) {
            can_bit_begin_rx(&s->node);
        }
        fc_bit_begin(s, now);
        return;
    }
    if (!s->tx_level) {
        return;
    }
    t = fc_bit_timing(s);
    delta = now - s->bit_start;
    if (s->bit_phase == BIT_TO_SAMPLE) {
        /* Late: lengthen phase segment 1; an edge in SYNC_SEG is on time */
        if (delta > t.tq) {
            s->bit_start += MIN(delta - t.tq, t.rjw);
            timer_mod(s->bit_timer, s->bit_start + t.sample);
        }
    } else if (s->bit_phase == BIT_TO_END) {
        /* Early, for the next bit: shorten phase segment 2 */
        timer_mod(s->bit_timer,
                  s->bit_start + t.bit - MIN(t.bit - delta, t.rjw));
    }
}

/* Send what is waiting in the transmit buffers */
static void fc_tx_pending(MPC5744PFlexCANState *s)
{
    int n;
    int guard = 2 * MPC5744P_FLEXCAN_NUM_MB;

    if (!fc_running(s) || fc_fltconf(s) == FLT_BUS_OFF) {
        return;
    }
    if (!fc_loopback(s)) {
        if (fc_bits(s) || (s->regs[R(A_CTRL1)] & CTRL1_LOM)) {
            return;     /* the bit engine sends; listen-only sends nothing */
        }
        if (!s->tx_routed || !s->rx_routed) {
            /* Off the bus: no ACK, so the frames stay pending (see top) */
            trace_mpc5744p_flexcan_unrouted(s->tx_routed, s->rx_routed);
            return;
        }
    }
    if (s->sending) {
        return;     /* the outer call sends what this one would */
    }
    /* Whole frames go in the order of the internal arbitration */
    s->sending = true;
    while (guard-- > 0 && (n = fc_select_tx(s)) >= 0) {
        fc_tx(s, n);
    }
    s->sending = false;
}

static void fc_soft_reset(MPC5744PFlexCANState *s)
{
    /* The registers 37.4.9.1 lists as reset; buffers and masks stay */
    s->regs[R(A_MCR)] = MCR_RESET;
    s->regs[R(A_ECR)] = 0;
    s->regs[R(A_ESR1)] = 0;
    s->regs[R(A_IMASK1)] = 0;
    s->regs[R(A_IMASK2)] = 0;
    s->regs[R(A_IFLAG1)] = 0;
    s->regs[R(A_IFLAG2)] = 0;
    s->regs[R(A_CTRL2)] = CTRL2_RESET;
    s->regs[R(A_ESR2)] = 0;
    s->regs[R(A_CRCR)] = 0;
    s->fifo_count = 0;
    s->fifo_head = 0;
    s->abort_pending = 0;
    timer_del(s->boff_timer);
}

static void fc_write_mcr(MPC5744PFlexCANState *s, uint32_t val)
{
    uint32_t mcr;

    if (val & MCR_SOFTRST) {
        fc_soft_reset(s);
        return;
    }
    mcr = val & ~MCR_RO;
    if (mcr & MCR_MDIS) {
        mcr |= MCR_LPMACK | MCR_NOTRDY;
    } else if ((mcr & MCR_FRZ) && (mcr & MCR_HALT)) {
        mcr |= MCR_FRZACK | MCR_NOTRDY;
    }
    if ((mcr ^ s->regs[R(A_MCR)]) & MCR_RFEN) {
        /* 45.3.13: changing RFEN clears BUF7I-BUF0I; the FIFO empties */
        s->regs[R(A_IFLAG1)] &= ~0xffu;
        s->fifo_count = 0;
        s->fifo_head = 0;
    }
    s->regs[R(A_MCR)] = mcr;
    if (!fc_running(s)) {
        /* Freeze ends a frame in progress: its pending abort takes effect */
        int n;

        while (s->abort_pending) {
            n = ctz64(s->abort_pending);
            fc_abort_done(s, n);
        }
    }
    fc_boff_arm(s);
    fc_tx_pending(s);
}

/*
 * CAN_ESR2 (45.3.15): the lowest inactive mailbox, else the lowest
 * priority active transmit one (the highest number with LBUF)
 */
static uint32_t fc_esr2(MPC5744PFlexCANState *s)
{
    bool lbuf = s->regs[R(A_CTRL1)] & CTRL1_LBUF;
    int nmb = fc_num_mb(s);
    uint64_t worst = 0;
    int lptm = -1;
    int i;

    for (i = fc_first_mb(s); i < nmb; i++) {
        uint32_t code = (fc_mb(s, i)[0] & CS_CODE_MASK) >> CS_CODE_SHIFT;

        if (code == 0 || code == CODE_TX_INACT) {
            return ESR2_VPS | ESR2_IMB | (uint32_t)i << ESR2_LPTM_SHIFT;
        }
        if (fc_tx_code(code) && i != s->tx_mb) {
            uint64_t key = fc_arb_key(s, i);

            if (lbuf || lptm < 0 || key >= worst) {
                worst = key;
                lptm = i;
            }
        }
    }
    return lptm < 0 ? 0 : ESR2_VPS | (uint32_t)lptm << ESR2_LPTM_SHIFT;
}

static uint32_t fc_read32(MPC5744PFlexCANState *s, hwaddr addr)
{
    if (addr >= A_END) {
        return 0;
    }
    switch (addr) {
    case A_TIMER:
        return fc_timer(s);
    case A_ESR2:
        return fc_esr2(s);
    case A_CRCR:
        return (uint32_t)s->tx_crc_mb << 16 | s->tx_crc;
    case A_RXFIR:
        return fc_fifo_on(s) ? s->regs[R(addr)] : 0;
    }
    return s->regs[R(addr)];
}

/* The lock side effects of a CPU read of the word at @addr */
static void fc_read_lock(MPC5744PFlexCANState *s, hwaddr addr)
{
    int n;
    uint32_t code;

    if (addr == A_TIMER) {
        fc_unlock(s);
        return;
    }
    if (addr < A_MB || addr >= A_MB_END || (addr & 0xc) != 0) {
        return;
    }
    n = (addr - A_MB) / 16;
    if (n < fc_first_mb(s)) {
        return;     /* the Rx FIFO output and filter table do not lock */
    }
    if (n != s->locked_mb) {
        fc_unlock(s);
    }
    code = (*fc_mb(s, n) & CS_CODE_MASK) >> CS_CODE_SHIFT;
    /* With IRMQ = 0 an empty buffer locks too (45.4.6.3) */
    if (code == CODE_RX_FULL || code == CODE_RX_OVERRUN ||
        (code == CODE_RX_EMPTY && !(s->regs[R(A_MCR)] & MCR_IRMQ))) {
        s->locked_mb = n;
    }
}

/* A write to the C/S word of buffer @n; false when the write is blocked */
static bool fc_write_cs(MPC5744PFlexCANState *s, int n, uint32_t val)
{
    uint32_t *mb = fc_mb(s, n);
    uint32_t cur = (mb[0] & CS_CODE_MASK) >> CS_CODE_SHIFT;
    uint32_t code = (val & CS_CODE_MASK) >> CS_CODE_SHIFT;
    bool flag = (n < 32 ? s->regs[R(A_IFLAG1)] >> n
                        : s->regs[R(A_IFLAG2)] >> (n - 32)) & 1;

    if (s->regs[R(A_MCR)] & MCR_AEN) {
        /* 45.3.15 VPS note: a transmit buffer with its flag set is locked */
        if (cur >= CODE_TX_INACT && flag) {
            return false;
        }
        /* 45.4.6.1: abort of the frame on the bus waits for its end */
        if (code == CODE_TX_ABORT && fc_tx_code(cur)) {
            if (n == s->tx_mb) {
                s->abort_pending |= BIT_ULL(n);
                return false;
            }
            mb[0] = val;
            fc_set_flag(s, n);
            return false;
        }
    }
    /* A C/S write unlocks and cancels a pending move-in */
    if (n == s->locked_mb) {
        s->locked_mb = -1;
        s->smb_pending = false;
    }
    s->serviced &= ~BIT_ULL(n);
    return true;
}

/* The CAN_IFLAG1 write: with the Rx FIFO, BUF5I is the FIFO pop */
static void fc_write_iflag1(MPC5744PFlexCANState *s, uint32_t val)
{
    if (fc_fifo_on(s)) {
        val &= ~0x1fu;      /* BUF4TO0I are reserved */
        if (val & IFLAG_FIFO_AVAIL) {
            fc_fifo_pop(s);
            val &= ~IFLAG_FIFO_AVAIL;
        }
    }
    s->regs[R(A_IFLAG1)] &= ~val;
}

/* Registers only Freeze mode may write (45.3.8, 45.3.14, 45.3.17, 45.3.19) */
static bool fc_freeze_only(hwaddr addr)
{
    return addr == A_ECR || addr == A_CTRL2 || addr == A_RXFGMASK ||
           (addr >= A_RXIMR && addr < A_RXIMR_END);
}

static MemTxResult fc_write32(MPC5744PFlexCANState *s, hwaddr addr,
                              uint32_t val)
{
    MemTxResult res = MEMTX_OK;

    if (addr >= A_END) {
        return MEMTX_OK;
    }
    if (fc_freeze_only(addr) && !fc_frozen(s)) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-flexcan: write of 0x%03x "
                      "outside Freeze mode ignored\n", (unsigned)addr);
        return MEMTX_OK;
    }
    switch (addr) {
    case A_MCR:
        fc_write_mcr(s, val);
        break;
    case A_TIMER:
    case A_ESR2:
    case A_CRCR:
    case A_RXFIR:
    case A_RERRAR:
    case A_RERRDR:
    case A_RERRSYNR:
        break;
    case A_CTRL1:
        s->regs[R(addr)] = val;
        fc_boff_arm(s);
        fc_tx_pending(s);
        break;
    case A_ECR:
        s->regs[R(addr)] = val & 0xffff;
        fc_fault_update(s);
        break;
    case A_ESR1:
        s->regs[R(addr)] &= ~(val & ESR1_W1C);
        break;
    case A_IFLAG1:
        fc_write_iflag1(s, val);
        break;
    case A_IFLAG2:
    case A_ERRSR:
        s->regs[R(addr)] &= ~val;
        break;
    case A_MECR:
        res = fc_write_mecr(s, val);
        break;
    case A_ERRIAR:
        s->regs[R(addr)] = val & 0x3ffc;
        break;
    case A_ERRIPPR:
        s->regs[R(addr)] = val & 0x1f1f1f1fu;
        break;
    default:
        if (addr >= A_MB && addr < A_MB_END && (addr & 0xc) == 0 &&
            !fc_write_cs(s, (addr - A_MB) / 16, val)) {
            break;
        }
        s->regs[R(addr)] = val;
        if (addr >= A_MB && addr < A_MB_END && (addr & 0xc) == 0 &&
            fc_tx_code((val & CS_CODE_MASK) >> CS_CODE_SHIFT)) {
            fc_tx_pending(s);
        }
        break;
    }
    fc_bits_update(s);
    fc_update_irq(s);
    return res;
}

/* Write 1 to clear registers: a narrow write must not clear other bytes */
static bool fc_is_w1c(hwaddr addr)
{
    return addr == A_ESR1 || addr == A_IFLAG1 || addr == A_IFLAG2 ||
           addr == A_ERRSR;
}

static MemTxResult fc_read(void *opaque, hwaddr addr, uint64_t *data,
                           unsigned size, MemTxAttrs attrs)
{
    MPC5744PFlexCANState *s = opaque;
    uint32_t val = fc_read32(s, addr & ~3);
    unsigned shift = 8 * (4 - size - (addr & 3));
    MemTxResult res = MEMTX_OK;

    if (!attrs.debug) {
        if (fc_ecc_check(s, fc_ram_addr(addr & ~3), SAID_HOST, &val) == 2) {
            res = MEMTX_ERROR;  /* 45.4.13.2: a host NCE is a bus error */
        }
        if ((addr & ~3) == A_ESR1) {
            /* The error bits report what happened since the last read */
            s->regs[R(A_ESR1)] &= ~ESR1_ERRORS;
        }
        fc_read_lock(s, addr & ~3);
        fc_update_irq(s);
    }

    *data = (val >> shift) & MAKE_64BIT_MASK(0, 8 * size);
    return res;
}

static MemTxResult fc_write(void *opaque, hwaddr addr, uint64_t val,
                            unsigned size, MemTxAttrs attrs)
{
    MPC5744PFlexCANState *s = opaque;
    hwaddr reg = addr & ~3;

    if (size != 4) {
        unsigned shift = 8 * (4 - size - (addr & 3));
        uint32_t mask = MAKE_64BIT_MASK(0, 8 * size) << shift;
        uint32_t old = fc_is_w1c(reg) ? 0 : fc_read32(s, reg);

        val = (old & ~mask) | ((val << shift) & mask);
    }
    return fc_write32(s, reg, val);
}

static const MemoryRegionOps fc_ops = {
    .read_with_attrs = fc_read,
    .write_with_attrs = fc_write,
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

static bool fc_can_receive(CanBusClientState *client)
{
    MPC5744PFlexCANState *s = container_of(client, MPC5744PFlexCANState,
                                           bus_client);

    return fc_running(s);
}

static ssize_t fc_receive(CanBusClientState *client,
                          const qemu_can_frame *frames, size_t frames_cnt)
{
    MPC5744PFlexCANState *s = container_of(client, MPC5744PFlexCANState,
                                           bus_client);
    size_t i;

    if (!fc_running(s)) {
        return 0;
    }
    for (i = 0; i < frames_cnt; i++) {
        if (frames[i].can_id & QEMU_CAN_ERR_FLAG ||
            frames[i].flags & QEMU_CAN_FRMF_TYPE_FD) {
            continue;
        }
        if (fc_loopback(s)) {
            continue;   /* loop-back ignores the bus (45.4.10) */
        }
        fc_mirror_enqueue(s, &frames[i], false);
        if (!s->rx_routed) {
            /* CAN Rx comes from no pad: the frames are lost */
            continue;
        }
        fc_rx(s, &frames[i], -1);
    }
    /*
     * Purpose: Send remote answers after the request is complete.
     * Rationale: on the can-bus a frame reaches every node inside the
     *   sender's call, before the requesting mailbox has become the
     *   receive buffer for the answer (45.4.8.1); a bottom half sends the
     *   answer once that call has returned.
     */
    qemu_bh_schedule(s->answer_bh);
    fc_update_irq(s);
    return frames_cnt;
}

static void fc_answer_bh(void *opaque)
{
    MPC5744PFlexCANState *s = opaque;

    fc_tx_pending(s);
    fc_update_irq(s);
}

static CanBusClientInfo fc_bus_client_info = {
    .can_receive = fc_can_receive,
    .receive = fc_receive,
};

static void fc_reset(DeviceState *dev)
{
    MPC5744PFlexCANState *s = MPC5744P_FLEXCAN(dev);

    memset(s->regs, 0, sizeof(s->regs));
    s->regs[R(A_MCR)] = MCR_RESET;
    /* The global masks reset to all ones: every identifier bit compares */
    s->regs[R(A_RXMGMASK)] = 0xffffffffu;
    s->regs[R(A_RX14MASK)] = 0xffffffffu;
    s->regs[R(A_RX15MASK)] = 0xffffffffu;
    s->regs[R(A_RXFGMASK)] = 0xffffffffu;
    s->regs[R(A_CTRL2)] = CTRL2_RESET;
    s->regs[R(A_MECR)] = MECR_RESET;
    s->fifo_count = 0;
    s->fifo_head = 0;
    s->abort_pending = 0;
    s->boff_runs = 0;
    s->timer_base = 0;
    s->tx_crc = 0;
    s->tx_crc_mb = 0;
    timer_del(s->boff_timer);
    timer_del(s->bit_timer);
    s->bit_phase = BIT_STOPPED;
    can_bit_reset(&s->node);
    s->tx_mb = -1;
    s->locked_mb = -1;
    s->serviced = 0;
    s->smb_pending = false;
    fc_update_irq(s);
    /* CAN Tx is recessive between frames; the routing is the SIUL2's */
    fc_drive(s, true);
    if (s->mirror_timer) {
        fc_mirror_idle(s);
    }
}

static void fc_set_tx_routed(void *opaque, int n, int level)
{
    MPC5744PFlexCANState *s = opaque;

    s->tx_routed = level;
    fc_tx_pending(s);
    fc_bits_update(s);
    fc_update_irq(s);
}

static void fc_set_rx_routed(void *opaque, int n, int level)
{
    MPC5744PFlexCANState *s = opaque;

    s->rx_routed = level;
    fc_tx_pending(s);
    fc_bits_update(s);
    fc_update_irq(s);
}

static void fc_set_rx(void *opaque, int n, int level)
{
    MPC5744PFlexCANState *s = opaque;
    bool falling = s->rx_level && !level;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    if (!!level != s->rx_level) {
        s->rx_edge_time[1] = s->rx_edge_time[0];
        s->rx_edge_level[1] = s->rx_edge_level[0];
        s->rx_edge_time[0] = now;
        s->rx_edge_level[0] = level;
    }
    if (fc_fltconf(s) == FLT_BUS_OFF && s->rx_level != !!level) {
        if (falling) {
            fc_boff_account(s, now);
        } else {
            s->recessive_since = now;
        }
        s->rx_level = level;
        fc_boff_arm(s);
        fc_update_irq(s);
        return;
    }
    s->rx_level = level;
    if (falling && fc_bits(s) && fc_running(s) && s->rx_routed &&
        !fc_loopback(s)) {
        fc_bit_edge(s, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL));
        fc_update_irq(s);
    }
}

static void fc_init(Object *obj)
{
    MPC5744PFlexCANState *s = MPC5744P_FLEXCAN(obj);
    int i;

    memory_region_init_io(&s->mmio, obj, &fc_ops, s, TYPE_MPC5744P_FLEXCAN,
                          MPC5744P_FLEXCAN_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    for (i = 0; i < MPC5744P_FLEXCAN_NUM_IRQS; i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq[i]);
    }
    /* Routed until a SIUL2 says otherwise */
    s->tx_routed = true;
    s->rx_routed = true;
    s->rx_level = true;
    s->tx_mb = -1;
    s->node.error_flag = true;
    can_bit_reset(&s->node);
    s->bit_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, fc_bit_timer, s);
    s->mirror_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, fc_mirror_timer, s);
    s->boff_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, fc_boff_timer, s);
    s->answer_bh = qemu_bh_new(fc_answer_bh, s);
    s->rx_edge_level[0] = true;
    s->rx_edge_level[1] = true;
    qdev_init_gpio_out_named(DEVICE(obj), &s->tx, MPC5744P_FLEXCAN_TX, 1);
    qdev_init_gpio_out_named(DEVICE(obj), &s->rx_bus, MPC5744P_FLEXCAN_RX_BUS,
                             1);
    qemu_set_irq(s->rx_bus, 1);
    qdev_init_gpio_in_named(DEVICE(obj), fc_set_rx, MPC5744P_FLEXCAN_RX, 1);
    qdev_init_gpio_in_named(DEVICE(obj), fc_set_tx_routed,
                            MPC5744P_FLEXCAN_TX_ROUTED, 1);
    qdev_init_gpio_in_named(DEVICE(obj), fc_set_rx_routed,
                            MPC5744P_FLEXCAN_RX_ROUTED, 1);
}

static void fc_realize(DeviceState *dev, Error **errp)
{
    MPC5744PFlexCANState *s = MPC5744P_FLEXCAN(dev);

    if (s->canbus) {
        s->bus_client.info = &fc_bus_client_info;
        if (can_bus_insert_client(s->canbus, &s->bus_client) < 0) {
            error_setg(errp, "%s: cannot connect to the CAN bus",
                       TYPE_MPC5744P_FLEXCAN);
        }
    }
}

/* Off the frame in progress: join the bus again after 11 recessive bits */
static int fc_post_load(void *opaque, int version_id)
{
    MPC5744PFlexCANState *s = opaque;

    timer_del(s->bit_timer);
    s->bit_phase = BIT_STOPPED;
    can_bit_reset(&s->node);
    s->tx_mb = -1;
    s->tx_level = true;
    fc_mirror_idle(s);
    fc_boff_arm(s);
    fc_bits_update(s);
    return 0;
}

static const VMStateDescription vmstate_fc_frame = {
    .name = TYPE_MPC5744P_FLEXCAN "/frame",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(can_id, qemu_can_frame),
        VMSTATE_UINT8(can_dlc, qemu_can_frame),
        VMSTATE_UINT8(flags, qemu_can_frame),
        VMSTATE_BUFFER(data, qemu_can_frame),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_fc = {
    .name = TYPE_MPC5744P_FLEXCAN,
    .version_id = 5,
    .minimum_version_id = 5,
    .post_load = fc_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(regs, MPC5744PFlexCANState,
                             MPC5744P_FLEXCAN_NUM_REGS),
        VMSTATE_BOOL(tx_routed, MPC5744PFlexCANState),
        VMSTATE_BOOL(rx_routed, MPC5744PFlexCANState),
        VMSTATE_BOOL(rx_level, MPC5744PFlexCANState),
        VMSTATE_INT32(locked_mb, MPC5744PFlexCANState),
        VMSTATE_UINT64(serviced, MPC5744PFlexCANState),
        VMSTATE_BOOL(smb_pending, MPC5744PFlexCANState),
        VMSTATE_UINT32(smb.can_id, MPC5744PFlexCANState),
        VMSTATE_UINT8(smb.can_dlc, MPC5744PFlexCANState),
        VMSTATE_UINT8(smb.flags, MPC5744PFlexCANState),
        VMSTATE_BUFFER(smb.data, MPC5744PFlexCANState),
        VMSTATE_STRUCT_ARRAY(fifo, MPC5744PFlexCANState,
                             MPC5744P_FLEXCAN_FIFO_DEPTH, 0,
                             vmstate_fc_frame, qemu_can_frame),
        VMSTATE_UINT16_ARRAY(fifo_idhit, MPC5744PFlexCANState,
                             MPC5744P_FLEXCAN_FIFO_DEPTH),
        VMSTATE_UINT16_ARRAY(fifo_stamp, MPC5744PFlexCANState,
                             MPC5744P_FLEXCAN_FIFO_DEPTH),
        VMSTATE_UINT8(fifo_head, MPC5744PFlexCANState),
        VMSTATE_UINT8(fifo_count, MPC5744PFlexCANState),
        VMSTATE_UINT64(abort_pending, MPC5744PFlexCANState),
        VMSTATE_UINT32(boff_runs, MPC5744PFlexCANState),
        VMSTATE_INT64(recessive_since, MPC5744PFlexCANState),
        VMSTATE_INT64(timer_base, MPC5744PFlexCANState),
        VMSTATE_UINT16(tx_crc, MPC5744PFlexCANState),
        VMSTATE_UINT8(tx_crc_mb, MPC5744PFlexCANState),
        VMSTATE_END_OF_LIST()
    },
};

static const Property fc_properties[] = {
    DEFINE_PROP_LINK("canbus", MPC5744PFlexCANState, canbus, TYPE_CAN_BUS,
                     CanBusState *),
    /*
     * CAN_CLK sources (45.4.8.4): the board's 40 MHz crystal, and PLL0
     * PHI (200 MHz) divided by 4 as the STCU set-up selects it
     */
    DEFINE_PROP_UINT32("xosc-hz", MPC5744PFlexCANState, xosc_hz, 40000000),
    DEFINE_PROP_UINT32("pll-hz", MPC5744PFlexCANState, pll_hz, 50000000),
};

static void fc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->desc = "MPC5744P FlexCAN (e200 fork)";
    dc->realize = fc_realize;
    dc->vmsd = &vmstate_fc;
    device_class_set_legacy_reset(dc, fc_reset);
    device_class_set_props(dc, fc_properties);
}

static const TypeInfo fc_info = {
    .name          = TYPE_MPC5744P_FLEXCAN,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PFlexCANState),
    .instance_init = fc_init,
    .class_init    = fc_class_init,
};

static void fc_register_types(void)
{
    type_register_static(&fc_info);
}

type_init(fc_register_types)
