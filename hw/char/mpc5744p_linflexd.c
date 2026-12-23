/*
 * MPC5744P LINFlexD (LIN controller with UART mode)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU. Plan: plans/qemu-mpc5744p.md, Q2.
 *
 * Reference: MPC5744PRM Rev. 6, chapter 52 (register layouts 52.4,
 * UART mode 52.3.4, interrupts Table 52-19, soft reset Table 52-18) and
 * 7.10.6 (both instances are master/slave with 16 identifier filters, so
 * GCR..DMARXE sit at 0x8C..0x9C).
 *
 * What is modelled (Q2):
 *   - all registers with their reset values and writable fields, and the
 *     "Initialization mode only" write rules of LINCR1, UARTCR and GCR;
 *   - the operating modes (Sleep, Init, Normal) as seen in LINSR[LINS];
 *   - UART buffer mode: a write of DATA0 sends TDFL + 1 bytes from BDRL and
 *     sets UARTSR[DTF]; received bytes fill BDRM and set DRF and RMB after
 *     RDFL + 1 bytes, with the BOF/RBLM overrun rules;
 *   - loop back mode (LINCR1[LBKM]): transmitted bytes are also received,
 *     and the external RX line is ignored;
 *   - the BDRL/BDRM access rules of Tables 52-3 and 52-4 (IPS transfer
 *     error) and the RX, TX and error interrupt outputs.
 *   - LIN master and slave frames (52.3.2, 52.3.3): header and response
 *     in both directions, the identifier parity, the classic and enhanced
 *     checksum, the identifier filters, the response timeout and the bit
 *     error of a transmitter that cannot hear itself; extended frames of
 *     up to 64 bytes through BDR in pieces of eight, with DBEF and DBFF
 *     (52.3.5.2);
 *   - UART FIFO mode (TFBM, RFBM: four-byte FIFOs, TFF, RFE, RFNE, TFC,
 *     RFC) and the DMA requests of UART and LIN mode with the LIN Tx and
 *     Rx DMA state machines (52.3.5);
 *   - UART characters of 7, 8, 15 and 16 data bits, 12 with WLS in
 *     reception, with their parity and stop bits (GCR[STOP], UARTCR[SBUR])
 *     taking their time on the virtual clock;
 *   - the UART timeout counter (UARTPTO, UARTCTO, UARTSR[TO], NEF, DTU);
 *   - GCR bit order (TDFBM, RDFBM) and data inversion (TDLIS, RDLIS);
 *   - wakeup from Sleep mode on RX activity (WUF, LINCR1[AUTOWU]) and
 *     LINCR1[LASE] autosynchronisation (LINSR[AUTOSYNC_COMP]).
 *
 * The chardev carries the data bits of each character, so a parity or
 * framing error cannot arrive from it: UARTSR[PE] and FEF stay clear, and
 * an autosynchronisation measures the baud rate software set.
 *
 * A LIN frame travels over the chardev as the bytes a UART on the bus would
 * see: the break, then 0x55, the protected identifier, the data and the
 * checksum. The break is sent with the backend's break ioctl where it has
 * one (a host serial port) and as a 0x00 byte otherwise; it is received as
 * CHR_EVENT_BREAK or as a 0x00 byte while the bus is idle, which is how a
 * host serial port delivers it.
 *
 * LIN frames take their time on the virtual clock. The bytes of a frame
 * go to the chardev at once, but LINSR[DTF] is set only when the last of
 * them would have left, and reception takes one character time for each
 * byte. Software relies on both: a slave sets BIDR up between the header
 * and the response, and the NXP slave example clears HRF with a
 * read-modify-write of LINSR that would clear a DTF already set.
 *
 * UART characters take their time too: a byte leaves for the chardev
 * when its start bit would, DTF comes after the stop bits of the last
 * character, and the receiver takes one character per character time.
 * It holds incoming bytes in the chardev while a received frame waits
 * for software (UARTSR[DRF] set) or the Rx FIFO is full, instead of
 * overrunning as the chip would: a host on the other end of a socket has
 * no bit clock to keep to, so it is treated as a sender that waits.
 *
 * Pins (MPC5744PRM 16.2.11, 16.2.12, Tables 4-7 and 4-9): the bytes reach
 * the chardev only while the SIUL2 routes TXD to a pad (an MSCR selects
 * LINn TXD with OBE set, the "txd-routed" input), and bytes from the
 * chardev reach the receiver only while LINn RXD comes from a pad (its
 * IMCR selects a pad with IBE set, "rxd-routed"); otherwise they are lost,
 * as on the chip, and the frame is still sent or awaited inside the
 * module. A LIN transceiver ("echo") hears TXD on RXD only through both
 * pads, so a LIN master whose pins are not muxed sees a bit error. With
 * nothing on those inputs, as in a machine that does not wire the SIUL2,
 * both count as routed. The "txd" output gives the SIUL2 the level of TXD:
 * the recessive (high) level of an idle line (52.3.1.2, 52.3.2.1); the
 * bits of a frame are not rendered as pin edges, they go to the chardev.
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
#include "chardev/char-serial.h"
#include "hw/char/mpc5744p_linflexd.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-clock.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/qdev-properties-system.h"
#include "migration/vmstate.h"
#include "trace.h"

/* Register offsets (MPC5744PRM 52.4, master/slave layout) */
#define A_LINCR1    0x00
#define A_LINIER    0x04
#define A_LINSR     0x08
#define A_LINESR    0x0C
#define A_UARTCR    0x10
#define A_UARTSR    0x14
#define A_LINTCSR   0x18
#define A_LINOCR    0x1C
#define A_LINTOCR   0x20
#define A_LINFBRR   0x24
#define A_LINIBRR   0x28
#define A_LINCFR    0x2C
#define A_LINCR2    0x30
#define A_BIDR      0x34
#define A_BDRL      0x38
#define A_BDRM      0x3C
#define A_IFER      0x40
#define A_IFMI      0x44
#define A_IFMR      0x48
#define A_IFCR0     0x4C
#define A_IFCR15    0x88
#define A_GCR       0x8C
#define A_UARTPTO   0x90
#define A_UARTCTO   0x94
#define A_DMATXE    0x98
#define A_DMARXE    0x9C
#define A_LAST      0xA0    /* "Any access to A0 ... no transfer error" */

/*
 * Bit positions below are LSB-0; the RM numbers bits MSB-0, so RM bit n of
 * a 32-bit register is (1 << (31 - n)).
 */

/* LINCR1 (52.4.1) */
#define LINCR1_INIT     BIT(0)
#define LINCR1_SLEEP    BIT(1)
#define LINCR1_RBLM     BIT(2)
#define LINCR1_SSBL     BIT(3)
#define LINCR1_MME      BIT(4)
#define LINCR1_LBKM     BIT(5)
#define LINCR1_BF       BIT(7)
#define LINCR1_MBL      (0xfu << 8)
#define LINCR1_AUTOWU   BIT(12)
#define LINCR1_LASE     BIT(13)
#define LINCR1_CFD      BIT(14)
#define LINCR1_CCD      BIT(15)
#define LINCR1_MODE_BITS (LINCR1_INIT | LINCR1_SLEEP)
#define LINCR1_CONFIG   (LINCR1_RBLM | LINCR1_SSBL | LINCR1_MME | \
                         LINCR1_LBKM | LINCR1_BF | LINCR1_MBL | \
                         LINCR1_AUTOWU | LINCR1_LASE | LINCR1_CFD | \
                         LINCR1_CCD)
/* BF = 1 and SLEEP = 1; MME = 0 because generic slave = 1 (7.10.6) */
#define LINCR1_RESET    (LINCR1_BF | LINCR1_SLEEP)

/* LINIER (52.4.2) */
#define LINIER_HRIE     BIT(0)
#define LINIER_DTIE     BIT(1)
#define LINIER_DRIE     BIT(2)
#define LINIER_DBEIETOIE BIT(3)
#define LINIER_DBFIE    BIT(4)
#define LINIER_WUIE     BIT(5)
#define LINIER_LSIE     BIT(6)
#define LINIER_BOIE     BIT(7)
#define LINIER_FEIE     BIT(8)
#define LINIER_HEIE     BIT(11)
#define LINIER_CEIE     BIT(12)
#define LINIER_BEIE     BIT(13)
#define LINIER_OCIE     BIT(14)
#define LINIER_SZIE     BIT(15)
#define LINIER_MASK     0x0000F9FFu

/* LINSR (52.4.3) */
#define LINSR_HRF       BIT(0)
#define LINSR_DTF       BIT(1)
#define LINSR_DRF       BIT(2)
#define LINSR_DBEF      BIT(3)
#define LINSR_DBFF      BIT(4)
#define LINSR_WUF       BIT(5)
#define LINSR_RDI       BIT(6)
#define LINSR_RXBUSY    BIT(7)
#define LINSR_RMB       BIT(9)
#define LINSR_RDC_SHIFT 16
#define LINSR_AUTOSYNC  BIT(19)
#define LINSR_LINS_SHIFT 12
#define LINSR_W1C       0x0008033Fu

/* LINSR[LINS]; the LIN receiver keeps its state as one of these */
#define LINS_SLEEP      0x0
#define LINS_INIT       0x1
#define LINS_IDLE       0x2
#define LINS_SYNC       0x5     /* break seen, waiting for 0x55 */
#define LINS_ID         0x6     /* waiting for the identifier */
#define LINS_HEADER     0x7     /* header done, response not started */
#define LINS_DATA       0x8
#define LINS_CHECKSUM   0x9

/* LINESR (52.4.4) */
#define LINESR_NF       BIT(0)
#define LINESR_BOF      BIT(7)
#define LINESR_FEF      BIT(8)
#define LINESR_IDPEF    BIT(9)
#define LINESR_SDEF     BIT(10)
#define LINESR_SFEF     BIT(11)
#define LINESR_CEF      BIT(12)
#define LINESR_BEF      BIT(13)
#define LINESR_OCF      BIT(14)
#define LINESR_SZF      BIT(15)
#define LINESR_W1C      0x0000FF81u

/* UARTCR (52.4.5) */
#define UARTCR_UART     BIT(0)
#define UARTCR_WL0      BIT(1)
#define UARTCR_PCE      BIT(2)
#define UARTCR_PC0      BIT(3)
#define UARTCR_TXEN     BIT(4)
#define UARTCR_RXEN     BIT(5)
#define UARTCR_PC1      BIT(6)
#define UARTCR_WL1      BIT(7)
#define UARTCR_TFBM     BIT(8)
#define UARTCR_RFBM     BIT(9)
#define UARTCR_RDFL_SHIFT 10
#define UARTCR_TDFL_SHIFT 13
#define UARTCR_WLS      BIT(16)
#define UARTCR_SBUR(v)  (((v) >> 17) & 3)
#define UARTCR_DTU      BIT(19)
#define UARTCR_NEF(v)   (((v) >> 20) & 7)
#define UARTCR_RFC_SHIFT 10
#define UARTCR_TFC_SHIFT 13
#define UARTCR_FC_MASK  7u
#define UARTCR_MASK     0x007FFFFFu
#define UARTCR_ENABLES  (UARTCR_TXEN | UARTCR_RXEN)
#define UARTCR_CONFIG   (UARTCR_MASK & ~(UARTCR_UART | UARTCR_ENABLES))

/* UARTSR (52.4.6) */
#define UARTSR_NF       BIT(0)
#define UARTSR_DTF      BIT(1)     /* TFF in Tx FIFO mode */
#define UARTSR_DRF      BIT(2)     /* RFE in Rx FIFO mode */
#define UARTSR_TO       BIT(3)
#define UARTSR_RFNE     BIT(4)
#define UARTSR_WUF      BIT(5)
#define UARTSR_RDI      BIT(6)
#define UARTSR_BOF      BIT(7)
#define UARTSR_FEF      BIT(8)
#define UARTSR_RMB      BIT(9)
#define UARTSR_OCF      BIT(14)
#define UARTSR_SZF      BIT(15)
#define UARTSR_W1C      0x0000FFAFu

/* LINTCSR (52.4.7) */
#define LINTCSR_IOT     BIT(9)
#define LINTCSR_MODE    BIT(10)

/* LINTOCR (52.4.9) */
#define LINTOCR_HTO(v)  ((v) & 0x7f)
#define LINTOCR_RTO(v)  (((v) >> 8) & 0xf)

/* LINCR2 (52.4.13): TBDE, IOBE, IOPE and the self-clearing requests */
#define LINCR2_HTRQ     BIT(8)
#define LINCR2_ABRQ     BIT(9)
#define LINCR2_DTRQ     BIT(10)
#define LINCR2_DDRQ     BIT(11)
#define LINCR2_WURQ     BIT(12)
#define LINCR2_IOPE     BIT(13)
#define LINCR2_IOBE     BIT(14)
#define LINCR2_TBDE     BIT(15)
#define LINCR2_REQUESTS 0x00001F00u
#define LINCR2_CONFIG   (LINCR2_IOPE | LINCR2_IOBE | LINCR2_TBDE)
#define LINCR2_RESET    (LINCR2_IOPE | LINCR2_IOBE)

/* BIDR and IFCRn (52.4.14, 52.4.20) */
#define BIDR_ID         0x3fu
#define BIDR_CCS        BIT(8)
#define BIDR_DIR        BIT(9)
#define BIDR_DFL(v)     (((v) >> 10) & 0x3f)
#define BIDR_MASK       0x0000FF3Fu

#define LIN_SYNC_BYTE   0x55
#define LIN_MAX_DATA    8

/* GCR (52.4.21) */
#define GCR_SR          BIT(0)
#define GCR_STOP        BIT(1)
#define GCR_RDLIS       BIT(2)
#define GCR_TDLIS       BIT(3)
#define GCR_RDFBM       BIT(4)
#define GCR_TDFBM       BIT(5)
#define GCR_MASK        0x0000003Eu

/* Reset values that are not zero (52.4) */
#define LINTCSR_RESET   0x00000200u
#define LINOCR_RESET    0x0000FFFFu
#define LINTOCR_RESET   0x00000E2Cu     /* RTO = 0xE, HTO = 0x2C (slave) */
#define UARTPTO_RESET   0x00000FFFu

static bool linflexd_uart_mode(MPC5744PLinFlexDState *s)
{
    return s->uartcr & UARTCR_UART;
}

static bool linflexd_in_init(MPC5744PLinFlexDState *s)
{
    /* SLEEP takes priority over INIT (Figure 52-8) */
    return (s->lincr1 & LINCR1_MODE_BITS) == LINCR1_INIT;
}

static bool linflexd_in_normal(MPC5744PLinFlexDState *s)
{
    return !(s->lincr1 & LINCR1_MODE_BITS);
}

static unsigned linflexd_lins(MPC5744PLinFlexDState *s)
{
    if (s->lincr1 & LINCR1_SLEEP) {
        return LINS_SLEEP;
    }
    if (s->lincr1 & LINCR1_INIT) {
        return LINS_INIT;
    }
    if (!linflexd_uart_mode(s)) {
        return s->lin_state;
    }
    return s->rx_count ? LINS_DATA : LINS_IDLE;
}

/* Normal mode with UARTCR[UART] clear: the LIN state machine runs */
static bool linflexd_lin_mode(MPC5744PLinFlexDState *s)
{
    return linflexd_in_normal(s) && !linflexd_uart_mode(s);
}

/*
 * The transmitter hears itself: loop back mode (inside the module), or a
 * LIN transceiver, which can only hear TXD and answer on RXD through pads
 */
static bool linflexd_tx_readback(MPC5744PLinFlexDState *s)
{
    return (s->lincr1 & LINCR1_LBKM) ||
           (s->echo && s->tx_routed && s->rx_routed);
}

/*
 * The baud clock: the "clk" input where the SoC connects one (HALFSYS_CLK,
 * Figure 13-3), otherwise the "clock-frequency" property
 */
static uint64_t linflexd_clock_hz(MPC5744PLinFlexDState *s)
{
    return clock_has_source(s->clk) ? clock_get_hz(s->clk) : s->clock_hz;
}

/* One bit time; the baud rate is the clock over 16 * IBR + FBR (52.3.5) */
static int64_t linflexd_bit_ns(MPC5744PLinFlexDState *s)
{
    uint64_t hz = linflexd_clock_hz(s);

    if (!s->linibrr || !hz) {
        return 0;
    }
    return muldiv64(s->linibrr * 16 + s->linfbrr, NANOSECONDS_PER_SECOND, hz);
}

/* Bytes per UART buffer-mode frame, from TDFL or RDFL (x00 = 1 .. x11 = 4) */
static unsigned linflexd_tdfl_bytes(MPC5744PLinFlexDState *s)
{
    return ((s->uartcr >> UARTCR_TDFL_SHIFT) & 3) + 1;
}

static unsigned linflexd_rdfl_bytes(MPC5744PLinFlexDState *s)
{
    return ((s->uartcr >> UARTCR_RDFL_SHIFT) & 3) + 1;
}

/*
 * Data bits of a UART character (UARTCR[WL], 52.3.4.1 to 52.3.4.5): 7, 8,
 * 15 or 16, or 12 for the special word length, which only reception has
 */
static unsigned linflexd_data_bits(MPC5744PLinFlexDState *s, bool rx)
{
    if (rx && (s->uartcr & UARTCR_WLS)) {
        return 12;
    }
    switch (s->uartcr & (UARTCR_WL1 | UARTCR_WL0)) {
    case 0:
        return 7;
    case UARTCR_WL0:
        return 8;
    case UARTCR_WL1:
        return 15;
    default:
        return 16;
    }
}

/* Chardev bytes per character: two for halfword and 12-bit characters */
static unsigned linflexd_char_bytes(MPC5744PLinFlexDState *s, bool rx)
{
    return linflexd_data_bits(s, rx) > 8 ? 2 : 1;
}

/*
 * Bit times of one character on the line: start, data, parity (always
 * with WL0 = 0 and with WLS, else with PCE) and the stop bits, GCR[STOP]
 * for the transmitter and UARTCR[SBUR] for the receiver
 */
static unsigned linflexd_char_bits(MPC5744PLinFlexDState *s, bool rx)
{
    bool parity = (rx && (s->uartcr & UARTCR_WLS)) ||
                  !(s->uartcr & UARTCR_WL0) || (s->uartcr & UARTCR_PCE);
    unsigned stop = rx ? MIN(UARTCR_SBUR(s->uartcr) + 1, 3)
                       : ((s->gcr & GCR_STOP) ? 2 : 1);

    return 1 + linflexd_data_bits(s, rx) + parity + stop;
}

/*
 * GCR bit order and level inversion of the payload (52.4.21): the first
 * bit on the line is the MSB with xDFBM, and xDLIS inverts the data
 */
static uint16_t linflexd_payload(MPC5744PLinFlexDState *s, uint16_t v,
                                 unsigned bits, bool rx)
{
    uint16_t mask = MAKE_64BIT_MASK(0, bits);

    v &= mask;
    if (s->gcr & (rx ? GCR_RDFBM : GCR_TDFBM)) {
        v = revbit32(v) >> (32 - bits);
    }
    if (s->gcr & (rx ? GCR_RDLIS : GCR_TDLIS)) {
        v = ~v & mask;
    }
    return v;
}

/* Tx FIFO full: no room for one more character (UARTSR[TFF]) */
static bool linflexd_tff(MPC5744PLinFlexDState *s)
{
    return s->tx_count + linflexd_char_bytes(s, false) > sizeof(s->tx_queue);
}

static bool linflexd_uart_normal(MPC5744PLinFlexDState *s)
{
    return linflexd_in_normal(s) && linflexd_uart_mode(s);
}

/*
 * LIN DMA (52.3.5.3 to 52.3.5.6): a master uses channel 0, a slave the
 * channel of the filter that matched (IFMI - 1)
 */
static bool linflexd_lin_dma_on(MPC5744PLinFlexDState *s, uint32_t enables)
{
    if (!linflexd_lin_mode(s)) {
        return false;
    }
    if (s->lincr1 & LINCR1_MME) {
        return enables & 1;
    }
    return s->ifmi && (enables & BIT(s->ifmi - 1));
}

/* Data bytes of the frame BIDR describes: 1 to 64 (52.3.5.2) */
static unsigned linflexd_lin_len(MPC5744PLinFlexDState *s)
{
    return BIDR_DFL(s->bidr) + 1;
}

/* Figures 52-22 and 52-26: the Tx DMA state machine asks for a TCD */
static bool linflexd_lin_dma_tx_req(MPC5744PLinFlexDState *s)
{
    uint32_t sr = s->linsr;

    if (!linflexd_lin_dma_on(s, s->dmatxe) || (sr & (LINSR_DTF | LINSR_DRF))) {
        return false;
    }
    if ((sr & LINSR_DBEF) && s->lin_wait && s->lin_tx) {
        return true;
    }
    if (s->lincr1 & LINCR1_MME) {
        return s->lin_state == LINS_IDLE && !s->dma_rx_token;
    }
    return (sr & LINSR_HRF) && s->lin_state == LINS_HEADER;
}

/* Figures 52-24 and 52-28: the Rx DMA state machine has data to move */
static bool linflexd_lin_dma_rx_req(MPC5744PLinFlexDState *s)
{
    uint32_t sr = s->linsr;

    if (!linflexd_lin_dma_on(s, s->dmarxe)) {
        return false;
    }
    if ((s->lincr1 & LINCR1_MME) && !s->dma_rx_token) {
        return false;
    }
    return (sr & LINSR_DRF) ||
           ((sr & LINSR_DBFF) && (sr & LINSR_RMB) && s->lin_wait);
}

static void linflexd_update_dma(MPC5744PLinFlexDState *s)
{
    bool tx, rx;

    if (linflexd_uart_mode(s)) {
        /* 52.3.5.7, 52.3.5.8: FIFO not full (Tx), FIFO not empty (Rx) */
        tx = (s->uartcr & UARTCR_TFBM) && (s->dmatxe & 1) &&
             (s->uartcr & UARTCR_TXEN) && linflexd_uart_normal(s) &&
             !linflexd_tff(s);
        rx = (s->uartcr & UARTCR_RFBM) && (s->dmarxe & 1) &&
             linflexd_uart_normal(s) &&
             s->rx_fifo_count >= linflexd_char_bytes(s, true);
    } else {
        tx = linflexd_lin_dma_tx_req(s);
        rx = linflexd_lin_dma_rx_req(s);
    }
    qemu_set_irq(s->dma_tx, tx);
    qemu_set_irq(s->dma_rx, rx);
}

static void linflexd_update_irq(MPC5744PLinFlexDState *s)
{
    uint32_t ier = s->linier;
    bool rx, tx, err;

    if (linflexd_uart_mode(s)) {
        uint32_t sr = s->uartsr;

        rx = ((sr & UARTSR_DRF) && (ier & LINIER_DRIE)) ||
             ((sr & UARTSR_WUF) && (ier & LINIER_WUIE));
        tx = (sr & UARTSR_DTF) && (ier & LINIER_DTIE);
        err = ((sr & UARTSR_BOF) && (ier & LINIER_BOIE)) ||
              ((sr & UARTSR_FEF) && (ier & LINIER_FEIE)) ||
              ((sr & UARTSR_TO) && (ier & LINIER_DBEIETOIE)) ||
              ((sr & UARTSR_SZF) && (ier & LINIER_SZIE)) ||
              ((sr & UARTSR_OCF) && (ier & LINIER_OCIE));
    } else {
        uint32_t sr = s->linsr, esr = s->linesr;

        /* Table 52-19: HRF is a TX event after a TX filter match */
        bool hr = (sr & LINSR_HRF) && (ier & LINIER_HRIE);
        bool hr_tx = s->ifmi && (s->bidr & BIDR_DIR);

        rx = ((sr & LINSR_DRF) && (ier & LINIER_DRIE)) ||
             (hr && !hr_tx) ||
             ((sr & LINSR_WUF) && (ier & LINIER_WUIE)) ||
             ((sr & LINSR_DBFF) && (ier & LINIER_DBFIE));
        tx = ((sr & LINSR_DTF) && (ier & LINIER_DTIE)) ||
             (hr && hr_tx) ||
             ((sr & LINSR_DBEF) && (ier & LINIER_DBEIETOIE));
        err = ((esr & LINESR_SZF) && (ier & LINIER_SZIE)) ||
              ((esr & LINESR_OCF) && (ier & LINIER_OCIE)) ||
              ((esr & LINESR_BEF) && (ier & LINIER_BEIE)) ||
              ((esr & LINESR_CEF) && (ier & LINIER_CEIE)) ||
              ((esr & (LINESR_SFEF | LINESR_SDEF | LINESR_IDPEF)) &&
               (ier & LINIER_HEIE)) ||
              ((esr & LINESR_FEF) && (ier & LINIER_FEIE)) ||
              ((esr & LINESR_BOF) && (ier & LINIER_BOIE));
    }

    qemu_set_irq(s->irq[MPC5744P_LINFLEXD_IRQ_RX], rx);
    qemu_set_irq(s->irq[MPC5744P_LINFLEXD_IRQ_TX], tx);
    qemu_set_irq(s->irq[MPC5744P_LINFLEXD_IRQ_ERR], err);
    linflexd_update_dma(s);
}

/*
 * UART timeout counter (52.4.23): counts bit times from zero while
 * UARTCR[RXEN] is set; at UARTPTO it sets UARTSR[TO] and starts again.
 */
static bool linflexd_cto_active(MPC5744PLinFlexDState *s)
{
    return linflexd_uart_normal(s) && (s->uartcr & UARTCR_RXEN);
}

static void linflexd_cto_restart(MPC5744PLinFlexDState *s)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t bit = linflexd_bit_ns(s);

    s->cto_base = now;
    timer_del(s->cto_timer);
    if (!s->cto_running || !bit) {
        return;
    }
    if (!s->uartpto) {
        /* "A zero-value is forbidden, otherwise TO is immediately set" */
        s->uartsr |= UARTSR_TO;
        return;
    }
    timer_mod(s->cto_timer, now + bit * s->uartpto);
}

/* Starts or stops the counter when RXEN, UART or the mode changes */
static void linflexd_cto_update(MPC5744PLinFlexDState *s)
{
    bool active = linflexd_cto_active(s);

    if (active != s->cto_running) {
        s->cto_running = active;
        s->rx_frames = 0;
        linflexd_cto_restart(s);
    }
}

static uint32_t linflexd_cto(MPC5744PLinFlexDState *s)
{
    int64_t bit = linflexd_bit_ns(s);

    if (!s->cto_running || !bit) {
        return 0;
    }
    return MIN((qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) - s->cto_base) / bit,
               s->uartpto);
}

static void linflexd_cto_timer(void *opaque)
{
    MPC5744PLinFlexDState *s = opaque;

    if (!s->cto_running) {
        return;
    }
    s->uartsr |= UARTSR_TO;
    linflexd_cto_restart(s);
    linflexd_update_irq(s);
}

/* The UART receiver takes bytes, into its buffer or its Rx FIFO */
static bool linflexd_rx_enabled(MPC5744PLinFlexDState *s)
{
    return linflexd_uart_normal(s) && (s->uartcr & UARTCR_RXEN);
}

/* One byte of a character into the receive buffer (52.3.4.8) */
static void linflexd_rx_byte(MPC5744PLinFlexDState *s, uint8_t byte)
{
    unsigned n = linflexd_rdfl_bytes(s);
    unsigned i;

    s->rx_frame[s->rx_count++] = byte;
    if (s->rx_count < n) {
        return;
    }
    s->rx_count = 0;
    if (s->uartcr & UARTCR_DTU) {
        /* "When DRF is set and DTU bit = 1" the counter restarts */
        linflexd_cto_restart(s);
    }

    /* 52.4.6 BOF: a new frame while RMB is still set */
    if (s->uartsr & UARTSR_RMB) {
        s->uartsr |= UARTSR_BOF;
        if (s->lincr1 & LINCR1_RBLM) {
            /* Buffer locked: the new frame is discarded */
            linflexd_update_irq(s);
            return;
        }
    }
    for (i = 0; i < n; i++) {
        s->bdr[4 + i] = s->rx_frame[i];
    }
    s->uartsr |= UARTSR_DRF | UARTSR_RMB;
    linflexd_update_irq(s);
}

/*
 * A byte from the line in UART mode. Characters of 12 to 16 bits come as
 * two bytes, low byte first; the receiver applies GCR, counts the frame
 * for UARTCR[NEF] and puts it in the buffer or the Rx FIFO.
 */
static void linflexd_uart_rx(MPC5744PLinFlexDState *s, uint8_t byte)
{
    unsigned per = linflexd_char_bytes(s, true);
    unsigned nef = UARTCR_NEF(s->uartcr);
    uint16_t v;
    unsigned i;

    trace_mpc5744p_linflexd_rx(s->name, byte);
    s->rx_char[s->rx_char_n++] = byte;
    if (s->rx_char_n < per) {
        return;
    }
    s->rx_char_n = 0;
    v = s->rx_char[0] | (per == 2 ? s->rx_char[1] << 8 : 0);
    v = linflexd_payload(s, v, linflexd_data_bits(s, true), true);

    if ((s->uartcr & UARTCR_DTU) && nef && ++s->rx_frames >= nef) {
        /* NEF frames received: Disable Timeout restarts the counter */
        s->rx_frames = 0;
        linflexd_cto_restart(s);
    }
    if (s->uartcr & UARTCR_RFBM) {
        if (s->rx_fifo_count + per > sizeof(s->rx_fifo)) {
            s->uartsr |= UARTSR_BOF;    /* the FIFO overruns */
        } else {
            for (i = 0; i < per; i++) {
                s->rx_fifo[s->rx_fifo_count++] = v >> (8 * i);
            }
        }
        linflexd_update_irq(s);
        return;
    }
    for (i = 0; i < per; i++) {
        linflexd_rx_byte(s, v >> (8 * i));
    }
}

static void linflexd_send(MPC5744PLinFlexDState *s, const uint8_t *buf,
                          unsigned n)
{
    unsigned i;

    if (!s->tx_routed) {
        /* No pad carries TXD: the bytes never leave the chip */
        for (i = 0; i < n; i++) {
            trace_mpc5744p_linflexd_tx_unrouted(s->name, buf[i]);
        }
        return;
    }
    for (i = 0; i < n; i++) {
        trace_mpc5744p_linflexd_tx(s->name, buf[i]);
    }
    /* XXX blocks on a slow backend; S2 moves this to a timed transmitter */
    qemu_chr_fe_write_all(&s->chr, buf, n);
}

/*
 * The UART transmitter (52.3.4.7): one character at a time from the
 * queue, each taking its bit times on the virtual clock. In buffer mode
 * DTF is set when the last character of the frame has gone.
 */
static void linflexd_uart_tx_next(MPC5744PLinFlexDState *s)
{
    unsigned per = linflexd_char_bytes(s, false);
    unsigned bits = linflexd_data_bits(s, false);
    int64_t bit = linflexd_bit_ns(s);

    while (!s->tx_busy && s->tx_count >= per && linflexd_uart_normal(s) &&
           (s->uartcr & UARTCR_TXEN)) {
        uint16_t v = s->tx_queue[0] | (per == 2 ? s->tx_queue[1] << 8 : 0);
        uint8_t buf[2];
        unsigned i;

        memmove(s->tx_queue, s->tx_queue + per, sizeof(s->tx_queue) - per);
        s->tx_count -= per;
        v = linflexd_payload(s, v, bits, false);
        buf[0] = v;
        buf[1] = v >> 8;
        linflexd_send(s, buf, per);
        if (linflexd_tx_readback(s) && linflexd_rx_enabled(s)) {
            /*
             * Loop back: the receiver sees its own transmitter (52.3.2.2).
             * So it does through a LIN transceiver, which puts what it
             * sends back on RXD.
             */
            for (i = 0; i < per; i++) {
                linflexd_uart_rx(s, buf[i]);
            }
        }
        if (bit) {
            s->tx_busy = true;
            timer_mod(s->uart_tx_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                                        bit * linflexd_char_bits(s, false));
        }
    }
    if (s->tx_frame && !s->tx_busy && s->tx_count < per) {
        s->tx_frame = false;
        s->tx_count = 0;
        s->uartsr |= UARTSR_DTF;
    }
    linflexd_update_irq(s);
}

static void linflexd_uart_tx_timer(void *opaque)
{
    MPC5744PLinFlexDState *s = opaque;

    s->tx_busy = false;
    linflexd_uart_tx_next(s);
}

/*
 * A write of DATA0: in buffer mode it sends TDFL + 1 bytes (52.3.4.7), in
 * Tx FIFO mode it puts one character in the FIFO
 */
static void linflexd_uart_write_data(MPC5744PLinFlexDState *s)
{
    unsigned n;

    if (s->uartcr & UARTCR_TFBM) {
        n = linflexd_char_bytes(s, false);
        if (linflexd_tff(s)) {
            /* "If TFF bit is set and a write is performed ... erroneous" */
            qemu_log_mask(LOG_GUEST_ERROR, "%s: write to a full Tx FIFO "
                          "lost\n", s->name);
            return;
        }
    } else {
        if (!linflexd_uart_normal(s) || !(s->uartcr & UARTCR_TXEN)) {
            return;
        }
        if (s->tx_frame) {
            qemu_log_mask(LOG_GUEST_ERROR, "%s: DATA0 written while the "
                          "last frame is still being sent; ignored\n",
                          s->name);
            return;
        }
        n = linflexd_tdfl_bytes(s);
        s->tx_count = 0;
        s->tx_frame = true;
    }
    memcpy(s->tx_queue + s->tx_count, s->bdr, n);
    s->tx_count += n;
    linflexd_uart_tx_next(s);
}

/*
 * LIN frames (52.3.2 master, 52.3.3 slave)
 */

/* The identifier with its two parity bits (LIN 2.1, 2.3.1.3) */
static uint8_t linflexd_lin_pid(uint8_t id)
{
    uint8_t p0 = (id ^ (id >> 1) ^ (id >> 2) ^ (id >> 4)) & 1;
    uint8_t p1 = ~((id >> 1) ^ (id >> 3) ^ (id >> 4) ^ (id >> 5)) & 1;

    return (id & BIDR_ID) | (p0 << 6) | (p1 << 7);
}

/*
 * The checksum is the inverted sum with carry of the data, and of the
 * protected identifier too for the enhanced checksum (BIDR[CCS] = 0); it
 * is kept as a running sum, as an extended frame passes through BDR in
 * pieces. With LINCR1[CCD] software supplies it in LINCFR.
 */
static unsigned linflexd_lin_sum_start(MPC5744PLinFlexDState *s)
{
    return (s->bidr & BIDR_CCS) ? 0 : linflexd_lin_pid(s->bidr & BIDR_ID);
}

static unsigned linflexd_lin_sum_add(unsigned sum, const uint8_t *data,
                                     unsigned n)
{
    unsigned i;

    for (i = 0; i < n; i++) {
        sum += data[i];
        if (sum > 0xff) {
            sum -= 0xff;
        }
    }
    return sum;
}

static uint8_t linflexd_lin_sum_end(MPC5744PLinFlexDState *s, unsigned sum)
{
    return (s->lincr1 & LINCR1_CCD) ? s->lincfr : (uint8_t)~sum;
}

/* Bit times of one LIN character: start, eight bits, GCR[STOP] stops */
static unsigned linflexd_lin_char_bits(MPC5744PLinFlexDState *s)
{
    return (s->gcr & GCR_STOP) ? 11 : 10;
}

static void linflexd_lin_idle(MPC5744PLinFlexDState *s)
{
    s->lin_state = LINS_IDLE;
    s->lin_tx = false;
    s->lin_wait = false;
    s->lin_done = 0;
    s->lin_discard = false;
    s->rx_count = 0;
    s->lincr2 &= ~LINCR2_REQUESTS;
    timer_del(s->timeout_timer);
    timer_del(s->tx_timer);
}

/* 52.4.3: HRF still set at the end of a frame is reset by hardware */
static void linflexd_lin_end_frame(MPC5744PLinFlexDState *s)
{
    s->linsr &= ~LINSR_HRF;
    linflexd_lin_idle(s);
}

/*
 * The response has to end within RTO / 10 times its nominal length
 * (52.3.2.10). The model is lenient: it gives every byte that long, so
 * that a peer on the host side has not to keep up with the virtual clock
 * for a whole frame.
 */
static void linflexd_lin_arm_timeout(MPC5744PLinFlexDState *s, unsigned bits)
{
    int64_t bit = linflexd_bit_ns(s);

    if (!bit || (s->lintcsr & LINTCSR_MODE)) {
        timer_del(s->timeout_timer);
        return;
    }
    timer_mod(s->timeout_timer,
              qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + bit * bits);
}

static void linflexd_lin_arm_response_timeout(MPC5744PLinFlexDState *s)
{
    unsigned fields = linflexd_lin_len(s) + !(s->lincr1 & LINCR1_CFD);

    linflexd_lin_arm_timeout(s, LINTOCR_RTO(s->lintocr) * (fields + 1));
}

static void linflexd_lin_timeout(void *opaque)
{
    MPC5744PLinFlexDState *s = opaque;

    if (!linflexd_lin_mode(s) || s->lin_state == LINS_IDLE) {
        return;
    }
    s->linesr |= LINESR_OCF;
    if (s->lintcsr & LINTCSR_IOT) {
        linflexd_lin_end_frame(s);
    }
    linflexd_update_irq(s);
}

/*
 * A transmitter that does not read back what it sends sees a bit error on
 * the first dominant bit (52.3.2.5). Returns true if that ends the frame.
 */
static bool linflexd_lin_bit_error(MPC5744PLinFlexDState *s)
{
    if (linflexd_tx_readback(s)) {
        return false;
    }
    s->linesr |= LINESR_BEF;
    if (!(s->lincr2 & LINCR2_IOBE)) {
        return false;
    }
    linflexd_lin_end_frame(s);
    return true;
}

static void linflexd_lin_send_break(MPC5744PLinFlexDState *s)
{
    static const uint8_t zero;
    int on = 1;

    if (!s->tx_routed) {
        trace_mpc5744p_linflexd_break(s->name, "not sent: TXD not on a pad");
        return;
    }
    trace_mpc5744p_linflexd_break(s->name, "sent");
    if (qemu_chr_fe_ioctl(&s->chr, CHR_IOCTL_SERIAL_SET_BREAK, &on) < 0) {
        qemu_chr_fe_write_all(&s->chr, &zero, 1);
    }
}

/* The last bit of the response has gone out */
static void linflexd_lin_tx_done(void *opaque)
{
    MPC5744PLinFlexDState *s = opaque;
    bool loopback = (s->lincr1 & LINCR1_MME) && (s->lincr1 & LINCR1_LBKM);

    if (!s->lin_tx || s->lin_wait) {
        return;
    }
    if (s->lin_done < linflexd_lin_len(s)) {
        /* An extended frame: BDR is to be filled again (52.3.5.2 DBEF) */
        s->linsr |= LINSR_DBEF;
        s->lin_wait = true;
        linflexd_update_irq(s);
        return;
    }
    linflexd_lin_end_frame(s);
    s->linsr |= LINSR_DTF;
    if (linflexd_lin_dma_on(s, s->dmatxe)) {
        s->linsr &= ~LINSR_DTF;     /* Figures 52-22, 52-26: "Clear DTF" */
    }
    if (loopback) {
        /*
         * In loop back mode the master receives its own frame. The NXP
         * LIN master example for the board, built as a self test, waits
         * for HRF and then DRF after a transmit frame with BF = 1.
         */
        if (s->lincr1 & LINCR1_BF) {
            s->linsr |= LINSR_HRF;
        }
        s->linsr |= LINSR_DRF | LINSR_RMB;
    }
    linflexd_update_irq(s);
}

/*
 * Up to eight data bytes from BDR, and the checksum after the last of the
 * frame. @bits is what goes out before them: the header of a master.
 */
static void linflexd_lin_send_chunk(MPC5744PLinFlexDState *s, unsigned bits)
{
    unsigned total = linflexd_lin_len(s);
    unsigned n = MIN(total - s->lin_done, LIN_MAX_DATA);
    int64_t bit = linflexd_bit_ns(s);
    uint8_t buf[LIN_MAX_DATA + 1];
    unsigned i, len = n;

    s->lin_sum = linflexd_lin_sum_add(s->lin_sum, s->bdr, n);
    for (i = 0; i < n; i++) {
        buf[i] = linflexd_payload(s, s->bdr[i], 8, false);
    }
    s->lin_done += n;
    if (s->lin_done == total && !(s->lincr1 & LINCR1_CFD)) {
        buf[len] = linflexd_lin_sum_end(s, s->lin_sum);
        s->lincfr = buf[len];
        len++;
    }
    linflexd_send(s, buf, len);

    s->lin_state = LINS_DATA;
    s->lin_tx = true;
    s->lin_wait = false;
    s->lincr2 |= LINCR2_DTRQ;
    timer_del(s->timeout_timer);
    if (bit) {
        timer_mod(s->tx_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                  bit * (bits + linflexd_lin_char_bits(s) * len));
    } else {
        linflexd_lin_tx_done(s);
    }
}

/* The response of either a master or a slave, from its first byte */
static void linflexd_lin_send_response(MPC5744PLinFlexDState *s,
                                       unsigned bits)
{
    s->lin_done = 0;
    s->lin_sum = linflexd_lin_sum_start(s);
    linflexd_lin_send_chunk(s, bits);
}

/* LINCR2[HTRQ] in master mode: the header, and the response if DIR = 1 */
static void linflexd_lin_master_header(MPC5744PLinFlexDState *s)
{
    uint8_t hdr[2] = { LIN_SYNC_BYTE, linflexd_lin_pid(s->bidr & BIDR_ID) };

    linflexd_lin_send_break(s);
    if (linflexd_lin_bit_error(s)) {
        return;
    }
    linflexd_send(s, hdr, sizeof(hdr));
    s->ifmi = 0;

    if (!(s->bidr & BIDR_DIR)) {
        /* The response comes from a slave */
        s->lin_state = LINS_HEADER;
        s->rx_count = 0;
        linflexd_lin_arm_response_timeout(s);
        return;
    }
    /* A 13-bit break, its delimiter and two fields come first */
    s->lincr2 |= LINCR2_HTRQ;
    linflexd_lin_send_response(s, 14 + 2 * 10);
}

/* The first active filter that takes @id, or -1 (52.3.3.3) */
static int linflexd_lin_filter_match(MPC5744PLinFlexDState *s, uint8_t id)
{
    int i;

    for (i = 0; i < MPC5744P_LINFLEXD_NUM_FILTERS; i++) {
        uint32_t mask = BIDR_ID;

        if (!(s->ifer & BIT(i))) {
            continue;
        }
        if (s->ifmr & BIT(i / 2)) {
            /* Mask mode: filter 2n is the identifier, 2n + 1 its mask */
            if (i & 1) {
                continue;
            }
            mask = s->ifcr[i + 1] & BIDR_ID;
        }
        if (!((s->ifcr[i] ^ id) & mask)) {
            return i;
        }
    }
    return -1;
}

static void linflexd_lin_break_detected(MPC5744PLinFlexDState *s)
{
    trace_mpc5744p_linflexd_break(s->name, "received");
    linflexd_lin_end_frame(s);
    s->lin_state = LINS_SYNC;
    linflexd_lin_arm_timeout(s, LINTOCR_HTO(s->lintocr));
}

/* A slave has the identifier field (52.3.3.1, 52.3.3.2) */
static void linflexd_lin_header_received(MPC5744PLinFlexDState *s,
                                         uint8_t pid)
{
    uint8_t id = pid & BIDR_ID;
    int match;

    if (linflexd_lin_pid(id) != pid) {
        s->linesr |= LINESR_IDPEF;
        if (s->lincr2 & LINCR2_IOPE) {
            linflexd_lin_idle(s);
            return;
        }
    }

    match = linflexd_lin_filter_match(s, id);
    if (match >= 0) {
        /* The filter supplies DFL, DIR and CCS */
        s->ifmi = match + 1;
        s->bidr = (s->ifcr[match] & ~BIDR_ID) | id;
        if (s->bidr & BIDR_DIR) {
            s->linsr |= LINSR_HRF;
        }
    } else if (s->lincr1 & LINCR1_BF) {
        /* Software filters: it reads the identifier and sets BIDR up */
        s->ifmi = 0;
        s->bidr = (s->bidr & ~BIDR_ID) | id;
        s->linsr |= LINSR_HRF;
    } else {
        linflexd_lin_idle(s);
        return;
    }
    s->lin_state = LINS_HEADER;
    s->rx_count = 0;
    linflexd_lin_arm_response_timeout(s);
}

static void linflexd_lin_frame_received(MPC5744PLinFlexDState *s)
{
    unsigned n = s->rx_count;

    /* 52.4.4 BOF: a new frame while RMB is still set */
    if (s->linsr & LINSR_RMB) {
        s->linesr |= LINESR_BOF;
        if (s->lincr1 & LINCR1_RBLM) {
            linflexd_lin_end_frame(s);
            return;
        }
    }
    if (s->lin_discard) {
        /* A DMA frame with DDRQ: the response is not stored (Table 52-8) */
        linflexd_lin_end_frame(s);
        return;
    }
    memcpy(s->bdr, s->lin_data, n);
    s->lin_rdc = n ? n - 1 : 0;
    s->linsr |= LINSR_DRF | LINSR_RMB;
    linflexd_lin_end_frame(s);
}

static void linflexd_lin_rx_byte(MPC5744PLinFlexDState *s, uint8_t byte)
{
    bool master = s->lincr1 & LINCR1_MME;

    if (s->lin_tx) {
        /* Its own response, if a peer sends it back */
        trace_mpc5744p_linflexd_rx_drop(s->name, byte);
        return;
    }
    trace_mpc5744p_linflexd_rx(s->name, byte);
    switch (s->lin_state) {
    case LINS_IDLE:
        if (!master && !byte) {
            linflexd_lin_break_detected(s);
        }
        break;
    case LINS_SYNC:
        if (byte == LIN_SYNC_BYTE) {
            /*
             * With LINCR1[LASE] the slave measures the sync field; the
             * chardev carries bytes already at the nominal rate, so the
             * measurement finds the LINIBRR/LINFBRR software wrote.
             */
            s->autosync = s->lincr1 & LINCR1_LASE;
            s->lin_state = LINS_ID;
        } else if (byte) {
            /* A 0x00 here is the break again, or the rest of it */
            s->linesr |= LINESR_SFEF;
            linflexd_lin_idle(s);
        }
        break;
    case LINS_ID:
        linflexd_lin_header_received(s, byte);
        break;
    case LINS_HEADER:
    case LINS_DATA:
        if (s->bidr & BIDR_DIR) {
            /* This node is to answer; software has not asked for it yet */
            break;
        }
        if (!s->lin_done && !s->rx_count) {
            s->lin_sum = linflexd_lin_sum_start(s);
        }
        byte = linflexd_payload(s, byte, 8, true);
        s->lin_data[s->rx_count++] = byte;
        s->lin_sum = linflexd_lin_sum_add(s->lin_sum, &byte, 1);
        s->lin_state = LINS_DATA;
        if (s->lin_done + s->rx_count < linflexd_lin_len(s)) {
            if (s->rx_count == LIN_MAX_DATA) {
                /*
                 * An extended frame: eight bytes for software or DMA, with
                 * DBFF and RMB; reception holds until DBFF is cleared
                 */
                memcpy(s->bdr, s->lin_data, LIN_MAX_DATA);
                s->lin_rdc = LIN_MAX_DATA - 1;
                s->linsr |= LINSR_DBFF | LINSR_RMB;
                s->lin_done += LIN_MAX_DATA;
                s->rx_count = 0;
                s->lin_wait = true;
                timer_del(s->timeout_timer);
            } else {
                linflexd_lin_arm_response_timeout(s);
            }
        } else if (s->lincr1 & LINCR1_CFD) {
            linflexd_lin_frame_received(s);
        } else {
            s->lin_state = LINS_CHECKSUM;
            linflexd_lin_arm_response_timeout(s);
        }
        break;
    case LINS_CHECKSUM:
        if (!(s->lincr1 & LINCR1_CCD) &&
            byte != linflexd_lin_sum_end(s, s->lin_sum)) {
            s->lincfr = byte;
            s->linesr |= LINESR_CEF;
            linflexd_lin_end_frame(s);
            break;
        }
        s->lincfr = byte;
        linflexd_lin_frame_received(s);
        break;
    default:
        g_assert_not_reached();
    }
    linflexd_update_irq(s);
}

/* The self-clearing request bits of LINCR2 (52.4.13) */
static void linflexd_lin_requests(MPC5744PLinFlexDState *s, uint32_t req)
{
    bool master = s->lincr1 & LINCR1_MME;

    if (!linflexd_in_normal(s)) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: LINCR2 request 0x%04" PRIx32
                      " outside Normal mode ignored\n", s->name, req);
        return;
    }
    if (req & LINCR2_ABRQ) {
        /* Also aborts a wakeup; nothing lasts long enough in UART mode */
        if (!linflexd_uart_mode(s)) {
            linflexd_lin_end_frame(s);
        }
        linflexd_update_irq(s);
        return;
    }
    if (req & LINCR2_WURQ) {
        /* The wakeup character is DATA0; no bit error check */
        linflexd_send(s, s->bdr, 1);
    }
    if (linflexd_uart_mode(s)) {
        return;
    }
    if (req & LINCR2_DDRQ) {
        if (s->lin_state != LINS_IDLE) {
            linflexd_lin_end_frame(s);
        }
    } else if (req & LINCR2_HTRQ) {
        if (!master) {
            qemu_log_mask(LOG_GUEST_ERROR, "%s: LINCR2[HTRQ] in slave "
                          "mode\n", s->name);
        } else if (s->lin_state == LINS_IDLE) {
            linflexd_lin_master_header(s);
        }
    } else if (req & LINCR2_DTRQ) {
        /* "For the DTRQ to be effective, the HRF bit must be set" */
        if (!master && s->lin_state == LINS_HEADER &&
            (s->linsr & LINSR_HRF)) {
            if (!linflexd_lin_bit_error(s)) {
                linflexd_lin_send_response(s, 0);
            }
        } else {
            qemu_log_mask(LOG_GUEST_ERROR, "%s: LINCR2[DTRQ] without a "
                          "received header ignored\n", s->name);
        }
    }
    linflexd_update_irq(s);
}

/* The receiver takes one byte for each character time */
static void linflexd_rx_paced(MPC5744PLinFlexDState *s)
{
    int64_t bit = linflexd_bit_ns(s);
    int64_t t;

    if (!bit) {
        return;
    }
    if (linflexd_uart_mode(s)) {
        t = bit * linflexd_char_bits(s, true) / linflexd_char_bytes(s, true);
    } else {
        t = bit * linflexd_lin_char_bits(s);
    }
    s->rx_next = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + t;
    timer_mod(s->rx_timer, s->rx_next);
}

/*
 * Wakeup (52.3.2.10): a falling edge on RX in Sleep mode sets WUF; with
 * LINCR1[AUTOWU] the hardware also clears SLEEP. The byte that carried
 * the edge is the wakeup pulse and is not received.
 */
static void linflexd_wakeup(MPC5744PLinFlexDState *s)
{
    if (linflexd_uart_mode(s)) {
        s->uartsr |= UARTSR_WUF;
    } else {
        s->linsr |= LINSR_WUF;
    }
    if (s->lincr1 & LINCR1_AUTOWU) {
        s->lincr1 &= ~LINCR1_SLEEP;
        linflexd_cto_update(s);
        if (linflexd_in_normal(s)) {
            qemu_chr_fe_accept_input(&s->chr);
        }
    }
    linflexd_update_irq(s);
}

static void linflexd_rx_timer(void *opaque)
{
    MPC5744PLinFlexDState *s = opaque;

    qemu_chr_fe_accept_input(&s->chr);
}

/* Stops what is on the line and empties the queues and FIFOs */
static void linflexd_flush(MPC5744PLinFlexDState *s)
{
    s->tx_count = 0;
    s->tx_busy = false;
    s->tx_frame = false;
    s->rx_char_n = 0;
    s->rx_fifo_count = 0;
    s->dma_rx_token = false;
    timer_del(s->uart_tx_timer);
}

/*
 * Table 52-18: fields reset by GCR[SR] (the FSMs, FIFO pointers, counters
 * and status); LINSR[AUTOSYNC_COMP] stays
 */
static void linflexd_soft_reset(MPC5744PLinFlexDState *s)
{
    s->linsr = 0;
    s->linesr = 0;
    s->uartsr = 0;
    linflexd_flush(s);
    linflexd_lin_idle(s);
    linflexd_cto_restart(s);
}

/*
 * Entering Init mode aborts transfers and resets the LINSR flags (52.4.3);
 * UARTSR[DRF, DTF, RMB] mirror LINSR in Init mode (52.4.6).
 */
static void linflexd_enter_init(MPC5744PLinFlexDState *s)
{
    s->linsr = 0;
    s->uartsr &= ~(UARTSR_DRF | UARTSR_DTF | UARTSR_RMB);
    linflexd_flush(s);
    linflexd_lin_idle(s);
}

static void linflexd_reset(DeviceState *dev)
{
    MPC5744PLinFlexDState *s = MPC5744P_LINFLEXD(dev);

    s->lincr1 = LINCR1_RESET;
    s->linier = 0;
    s->linsr = 0;
    s->linesr = 0;
    s->uartcr = 0;
    s->uartsr = 0;
    s->lintcsr = LINTCSR_RESET;
    s->linocr = LINOCR_RESET;
    s->lintocr = LINTOCR_RESET;
    s->linfbrr = 0;
    s->linibrr = 0;
    s->lincfr = 0;
    s->lincr2 = LINCR2_RESET;
    s->bidr = 0;
    memset(s->bdr, 0, sizeof(s->bdr));
    s->ifer = 0;
    s->ifmr = 0;
    memset(s->ifcr, 0, sizeof(s->ifcr));
    s->gcr = 0;
    s->uartpto = UARTPTO_RESET;
    s->dmatxe = 0;
    s->dmarxe = 0;
    memset(s->rx_frame, 0, sizeof(s->rx_frame));
    memset(s->lin_data, 0, sizeof(s->lin_data));
    /* TXD idles recessive; tx_routed and rx_routed are the SIUL2's */
    qemu_set_irq(s->txd, 1);
    s->ifmi = 0;
    s->rx_next = 0;
    timer_del(s->rx_timer);
    linflexd_flush(s);
    s->cto_running = false;
    s->rx_frames = 0;
    timer_del(s->cto_timer);
    s->lin_rdc = 0;
    s->autosync = false;
    s->dma_ddrq = false;
    linflexd_lin_idle(s);
    linflexd_update_irq(s);
}

static int linflexd_can_receive(void *opaque)
{
    MPC5744PLinFlexDState *s = opaque;

    bool paced = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) >= s->rx_next;

    if (!s->rx_routed || (s->lincr1 & LINCR1_SLEEP)) {
        /* RXD comes from no pad: what arrives is lost; or it wakes */
        return 1;
    }
    if (linflexd_lin_mode(s) && !(s->lincr1 & LINCR1_LBKM)) {
        /* An extended frame waits for DBFF to be cleared */
        return paced && !(s->lin_wait && !s->lin_tx);
    }
    if (!linflexd_rx_enabled(s) || (s->lincr1 & LINCR1_LBKM)) {
        /* Bytes arriving now are lost, as on the chip */
        return 1;
    }
    if (!paced) {
        return 0;
    }
    if (s->uartcr & UARTCR_RFBM) {
        /* Hold the sender while the Rx FIFO has no room (see top) */
        return s->rx_char_n ||
               s->rx_fifo_count + linflexd_char_bytes(s, true) <=
               sizeof(s->rx_fifo);
    }
    if (s->uartsr & UARTSR_DRF) {
        /* Hold the rest until software takes the frame (see top) */
        return 0;
    }
    return 1;
}

static void linflexd_receive(void *opaque, const uint8_t *buf, int size)
{
    MPC5744PLinFlexDState *s = opaque;
    int i;

    for (i = 0; i < size; i++) {
        if (!s->rx_routed) {
            trace_mpc5744p_linflexd_rx_unrouted(s->name, buf[i]);
        } else if (s->lincr1 & LINCR1_SLEEP) {
            linflexd_wakeup(s);
        } else if (s->lincr1 & LINCR1_LBKM) {
            trace_mpc5744p_linflexd_rx_drop(s->name, buf[i]);
        } else if (linflexd_lin_mode(s)) {
            linflexd_lin_rx_byte(s, buf[i]);
            linflexd_rx_paced(s);
        } else if (linflexd_rx_enabled(s)) {
            linflexd_uart_rx(s, buf[i]);
            linflexd_rx_paced(s);
        } else {
            trace_mpc5744p_linflexd_rx_drop(s->name, buf[i]);
        }
    }
}

static void linflexd_event(void *opaque, QEMUChrEvent event)
{
    MPC5744PLinFlexDState *s = opaque;

    if (event == CHR_EVENT_BREAK && s->rx_routed &&
        (s->lincr1 & LINCR1_SLEEP)) {
        linflexd_wakeup(s);
        return;
    }
    /* A slave takes a break at any point of a frame (52.3.3.1) */
    if (event == CHR_EVENT_BREAK && s->rx_routed && linflexd_lin_mode(s) &&
        !(s->lincr1 & (LINCR1_MME | LINCR1_LBKM))) {
        linflexd_lin_break_detected(s);
        linflexd_update_irq(s);
    }
}

static uint32_t linflexd_bdr_word(MPC5744PLinFlexDState *s, unsigned first)
{
    return s->bdr[first] | (s->bdr[first + 1] << 8) |
           (s->bdr[first + 2] << 16) | ((uint32_t)s->bdr[first + 3] << 24);
}

static uint32_t linflexd_reg_read(MPC5744PLinFlexDState *s, hwaddr reg)
{
    switch (reg) {
    case A_LINCR1:
        return s->lincr1;
    case A_LINIER:
        return s->linier;
    case A_LINSR: {
        unsigned lins = linflexd_lins(s);
        uint32_t val = s->linsr | (lins << LINSR_LINS_SHIFT);

        if (!linflexd_uart_mode(s) && !s->lin_tx &&
            (lins == LINS_SYNC || lins == LINS_ID || lins == LINS_DATA ||
             lins == LINS_CHECKSUM)) {
            val |= LINSR_RXBUSY;
        }
        if (!linflexd_uart_mode(s)) {
            val |= (s->lin_rdc & 7) << LINSR_RDC_SHIFT;
            if ((s->lincr1 & LINCR1_LASE) && s->autosync) {
                val |= LINSR_AUTOSYNC;
            }
        }
        /* RDI: the RX line idles high */
        return val | LINSR_RDI;
    }
    case A_LINESR:
        return s->linesr;
    case A_UARTCR: {
        uint32_t val = s->uartcr;

        /* TFC and RFC: the FIFO entries, in place of TDFL and RDFL */
        if (val & UARTCR_TFBM) {
            val = deposit32(val, UARTCR_TFC_SHIFT, 3, s->tx_count);
        }
        if (val & UARTCR_RFBM) {
            val = deposit32(val, UARTCR_RFC_SHIFT, 3, s->rx_fifo_count);
        }
        return val;
    }
    case A_UARTSR: {
        uint32_t val = s->uartsr | UARTSR_RDI;

        if (s->uartcr & UARTCR_TFBM) {
            val = deposit32(val, 1, 1, linflexd_tff(s));            /* TFF */
        }
        if (s->uartcr & UARTCR_RFBM) {
            val = deposit32(val, 2, 1, !s->rx_fifo_count);          /* RFE */
            val = deposit32(val, 4, 1, !!s->rx_fifo_count);         /* RFNE */
        }
        return val;
    }
    case A_LINTCSR:
        return s->lintcsr;
    case A_LINOCR:
        return s->linocr;
    case A_LINTOCR:
        return s->lintocr;
    case A_LINFBRR:
        return s->linfbrr;
    case A_LINIBRR:
        return s->linibrr;
    case A_LINCFR:
        return s->lincfr;
    case A_LINCR2:
        return s->lincr2;
    case A_BIDR:
        return s->bidr;
    case A_BDRL:
        return linflexd_bdr_word(s, 0);
    case A_BDRM:
        return linflexd_bdr_word(s, 4);
    case A_IFER:
        return s->ifer;
    case A_IFMI:
        return s->ifmi;
    case A_IFMR:
        return s->ifmr;
    case A_IFCR0 ... A_IFCR15:
        return s->ifcr[(reg - A_IFCR0) / 4];
    case A_GCR:
        return s->gcr;          /* SR always reads 0 */
    case A_UARTPTO:
        return s->uartpto;
    case A_UARTCTO:
        return linflexd_cto(s);
    case A_DMATXE:
        return s->dmatxe;
    case A_DMARXE:
        return s->dmarxe;
    case A_LAST:
        return 0;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "%s: read of reserved offset 0x%"
                      HWADDR_PRIx "\n", s->name, reg);
        return 0;
    }
}

/*
 * Tables 52-3 and 52-4: which BDRL/BDRM accesses are IPS transfer errors
 * in UART mode. @bmask has the bytes of the access within the register.
 */
static bool linflexd_bdr_access_ok(MPC5744PLinFlexDState *s, hwaddr reg,
                                   uint32_t bmask, bool is_write)
{
    bool halfwords = s->uartcr & UARTCR_WL1;
    uint32_t fifo_ok = halfwords ? 0x0000ffff : 0x000000ff;

    if (!linflexd_uart_mode(s)) {
        return true;
    }
    if (reg == A_BDRL) {
        if (!(s->uartcr & UARTCR_TFBM)) {
            return true;
        }
        return is_write && bmask == fifo_ok;
    }
    /* BDRM */
    if (is_write) {
        return false;
    }
    if (!(s->uartcr & UARTCR_RFBM)) {
        return true;
    }
    return bmask == fifo_ok;
}

/* Byte @i of BDR (DATA0..7) is in an access to @reg covering @bmask */
static bool linflexd_bdr_byte_in(hwaddr reg, uint32_t bmask, unsigned i)
{
    return reg == (i < 4 ? A_BDRL : A_BDRM) &&
           (bmask & (0xffu << (8 * (i & 3))));
}

/*
 * The Tx DMA state machine sees its TCD complete with the write of the
 * last field it moves (Tables 52-9 and 52-12): BIDR for a master header
 * with no data from this node, else the last data byte of the piece.
 */
static void linflexd_lin_dma_tx_write(MPC5744PLinFlexDState *s, hwaddr reg,
                                      uint32_t bmask)
{
    unsigned total = linflexd_lin_len(s);
    bool done;

    if (!linflexd_lin_dma_tx_req(s)) {
        return;
    }
    if ((s->linsr & LINSR_DBEF) && s->lin_wait && s->lin_tx) {
        if (linflexd_bdr_byte_in(reg, bmask,
                                 MIN(total - s->lin_done, LIN_MAX_DATA) - 1)) {
            s->linsr &= ~LINSR_DBEF;
            linflexd_lin_send_chunk(s, 0);
        }
        return;
    }
    if (!(s->lincr1 & LINCR1_MME)) {
        if (linflexd_bdr_byte_in(reg, bmask, MIN(total, LIN_MAX_DATA) - 1)) {
            linflexd_lin_requests(s, LINCR2_DTRQ);
        }
        return;
    }
    if (s->bidr & BIDR_DIR) {
        done = linflexd_bdr_byte_in(reg, bmask, MIN(total, LIN_MAX_DATA) - 1);
    } else {
        done = reg == A_BIDR;
    }
    if (!done) {
        return;
    }
    if (!(s->bidr & BIDR_DIR)) {
        /* Slave to master: the Rx channel takes the data (Token_DMA_Rx) */
        s->dma_rx_token = !s->dma_ddrq;
    }
    linflexd_lin_master_header(s);
    s->lin_discard = !(s->bidr & BIDR_DIR) && s->dma_ddrq;
    linflexd_update_irq(s);
}

/* The Rx DMA state machine has read the last byte of BDR it was given */
static void linflexd_lin_dma_rx_read(MPC5744PLinFlexDState *s, hwaddr reg,
                                     uint32_t bmask)
{
    if (!linflexd_lin_dma_rx_req(s)) {
        return;
    }
    if ((s->linsr & LINSR_DBFF) && s->lin_wait && !s->lin_tx) {
        if (linflexd_bdr_byte_in(reg, bmask, LIN_MAX_DATA - 1)) {
            s->linsr &= ~(LINSR_DBFF | LINSR_RMB);
            s->lin_wait = false;
            linflexd_lin_arm_response_timeout(s);
            qemu_chr_fe_accept_input(&s->chr);
        }
    } else if (linflexd_bdr_byte_in(reg, bmask, s->lin_rdc)) {
        s->linsr &= ~(LINSR_DRF | LINSR_RMB);
        s->dma_rx_token = false;
    }
    linflexd_update_irq(s);
}

/* A read of BDRM in Rx FIFO mode takes the oldest character */
static uint32_t linflexd_rx_fifo_pop(MPC5744PLinFlexDState *s)
{
    unsigned per = linflexd_char_bytes(s, true);
    uint32_t val;

    if (s->rx_fifo_count < per) {
        return s->bdr[4] | (s->bdr[5] << 8);    /* empty: the last one */
    }
    val = s->rx_fifo[0] | (per == 2 ? s->rx_fifo[1] << 8 : 0);
    s->bdr[4] = val;
    s->bdr[5] = val >> 8;
    memmove(s->rx_fifo, s->rx_fifo + per, sizeof(s->rx_fifo) - per);
    s->rx_fifo_count -= per;
    qemu_chr_fe_accept_input(&s->chr);
    linflexd_update_irq(s);
    return val;
}

static MemTxResult linflexd_read(void *opaque, hwaddr addr, uint64_t *data,
                                 unsigned size, MemTxAttrs attrs)
{
    MPC5744PLinFlexDState *s = opaque;
    hwaddr reg = addr & ~3;
    unsigned shift = (4 - (addr & 3) - size) * 8;
    uint32_t bmask = MAKE_64BIT_MASK(shift, size * 8);
    uint32_t val;

    if ((reg == A_BDRL || reg == A_BDRM) &&
        !linflexd_bdr_access_ok(s, reg, bmask, false)) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: %u-byte read at 0x%" HWADDR_PRIx
                      " is an IPS transfer error in this UART mode\n",
                      s->name, size, addr);
        return MEMTX_ERROR;
    }
    if (reg == A_BDRM && linflexd_uart_mode(s) &&
        (s->uartcr & UARTCR_RFBM)) {
        val = linflexd_rx_fifo_pop(s);
    } else {
        val = linflexd_reg_read(s, reg);
    }
    *data = (val & bmask) >> shift;
    trace_mpc5744p_linflexd_read(s->name, addr, size, *data);
    if ((reg == A_BDRL || reg == A_BDRM) && !linflexd_uart_mode(s)) {
        linflexd_lin_dma_rx_read(s, reg, bmask);
    }
    return MEMTX_OK;
}

/* Merge the bytes of a narrow write into a register value */
static uint32_t merge(uint32_t old, uint32_t val, uint32_t bmask)
{
    return (old & ~bmask) | (val & bmask);
}

static void linflexd_write_lincr1(MPC5744PLinFlexDState *s, uint32_t nv)
{
    bool was_init = linflexd_in_init(s);
    bool was_normal = linflexd_in_normal(s);
    uint32_t old = s->lincr1;

    nv &= LINCR1_MODE_BITS | LINCR1_CONFIG;
    /*
     * 52.4.1: the configuration bits are "read-only in Normal mode". From
     * Sleep they are taken, so the NXP sequence that leaves Sleep and
     * enters Initialization in one write (0x00000311) configures the
     * module as it does on the chip.
     */
    if (was_normal) {
        if ((nv ^ old) & LINCR1_CONFIG) {
            qemu_log_mask(LOG_GUEST_ERROR, "%s: LINCR1 configuration bits "
                          "are read-only in Normal mode\n",
                          s->name);
        }
        nv = (nv & LINCR1_MODE_BITS) | (old & LINCR1_CONFIG);
    }
    s->lincr1 = nv;

    if (!was_init && linflexd_in_init(s)) {
        linflexd_enter_init(s);
    }
    if (!(nv & LINCR1_LASE)) {
        s->autosync = false;
    }
    linflexd_cto_update(s);
    if (!was_normal && linflexd_in_normal(s)) {
        qemu_chr_fe_accept_input(&s->chr);
        linflexd_uart_tx_next(s);
    }
    linflexd_update_irq(s);
}

static void linflexd_write_lincr2(MPC5744PLinFlexDState *s, uint32_t nv)
{
    uint32_t cfg = nv & LINCR2_CONFIG;

    if (!linflexd_in_init(s)) {
        if ((cfg ^ s->lincr2) & LINCR2_CONFIG) {
            qemu_log_mask(LOG_GUEST_ERROR, "%s: LINCR2 configuration bits "
                          "are read-only outside Initialization mode\n",
                          s->name);
        }
        cfg = s->lincr2 & LINCR2_CONFIG;
    }
    s->lincr2 = cfg | (s->lincr2 & LINCR2_REQUESTS);
    if (linflexd_lin_dma_tx_req(s) && (s->lincr1 & LINCR1_MME)) {
        /* The first field of a master Tx TCD (Table 52-8) */
        s->dma_ddrq = nv & LINCR2_DDRQ;
        return;
    }
    if (nv & LINCR2_REQUESTS) {
        linflexd_lin_requests(s, nv & LINCR2_REQUESTS);
    }
}

static void linflexd_write_uartcr(MPC5744PLinFlexDState *s, uint32_t nv)
{
    uint32_t old = s->uartcr;
    uint32_t res = old;
    uint32_t allowed = 0;

    nv &= UARTCR_MASK;
    if (linflexd_in_init(s)) {
        allowed |= UARTCR_UART;
        if (old & UARTCR_UART) {
            allowed |= UARTCR_CONFIG;
        }
    }
    if (old & UARTCR_UART) {
        allowed |= UARTCR_ENABLES;
    }
    if ((nv ^ old) & ~allowed) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: UARTCR write 0x%08" PRIx32
                      " ignored for bits 0x%08" PRIx32 " (Initialization "
                      "mode and UARTCR[UART] = 1 needed)\n",
                      s->name, nv, (nv ^ old) & ~allowed);
    }
    res = (old & ~allowed) | (nv & allowed);
    s->uartcr = res;

    if ((res & UARTCR_WLS) && (!(res & UARTCR_RFBM) ||
        (res & (UARTCR_WL1 | UARTCR_WL0)) != (UARTCR_WL1 | UARTCR_WL0))) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: UARTCR[WLS] needs Rx FIFO mode "
                      "and WL = 11 (52.4.5)\n", s->name);
    }
    if ((res ^ old) & (UARTCR_UART | UARTCR_TFBM | UARTCR_RFBM)) {
        linflexd_flush(s);
    }
    if ((res ^ old) & (UARTCR_UART | UARTCR_RXEN | UARTCR_RFBM)) {
        linflexd_lin_idle(s);
        qemu_chr_fe_accept_input(&s->chr);
    }
    linflexd_cto_update(s);
    if ((res ^ old) & UARTCR_TXEN) {
        linflexd_uart_tx_next(s);
    }
    linflexd_update_irq(s);
}

static void linflexd_write_gcr(MPC5744PLinFlexDState *s, uint32_t nv)
{
    if (!linflexd_in_init(s)) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: GCR is read-only outside "
                      "Initialization mode\n", s->name);
        return;
    }
    if (nv & GCR_SR) {
        linflexd_soft_reset(s);
    }
    s->gcr = nv & GCR_MASK;
    linflexd_update_irq(s);
}

static void linflexd_write_bdr(MPC5744PLinFlexDState *s, unsigned first,
                               uint32_t val, uint32_t bmask)
{
    unsigned i;

    for (i = 0; i < 4; i++) {
        if (bmask & (0xffu << (8 * i))) {
            s->bdr[first + i] = val >> (8 * i);
        }
    }
}

static MemTxResult linflexd_write(void *opaque, hwaddr addr, uint64_t data,
                                  unsigned size, MemTxAttrs attrs)
{
    MPC5744PLinFlexDState *s = opaque;
    hwaddr reg = addr & ~3;
    unsigned shift = (4 - (addr & 3) - size) * 8;
    uint32_t bmask = MAKE_64BIT_MASK(shift, size * 8);
    uint32_t val = (uint32_t)data << shift;

    trace_mpc5744p_linflexd_write(s->name, addr, size, data);

    if ((reg == A_BDRL || reg == A_BDRM) &&
        !linflexd_bdr_access_ok(s, reg, bmask, true)) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: %u-byte write at 0x%"
                      HWADDR_PRIx " is an IPS transfer error in this UART "
                      "mode\n", s->name, size, addr);
        return MEMTX_ERROR;
    }

    switch (reg) {
    case A_LINCR1:
        linflexd_write_lincr1(s, merge(s->lincr1, val, bmask));
        break;
    case A_LINIER:
        s->linier = merge(s->linier, val, bmask) & LINIER_MASK;
        linflexd_update_irq(s);
        break;
    case A_LINSR: {
        uint32_t clear = val & bmask & LINSR_W1C & s->linsr;

        s->linsr &= ~clear;
        if ((clear & LINSR_DBEF) && s->lin_wait && s->lin_tx) {
            /* Software has refilled BDR: the next piece goes */
            linflexd_lin_send_chunk(s, 0);
        }
        if ((clear & LINSR_DBFF) && s->lin_wait && !s->lin_tx) {
            /* Software has taken the eight bytes: reception goes on */
            s->lin_wait = false;
            linflexd_lin_arm_response_timeout(s);
            qemu_chr_fe_accept_input(&s->chr);
        }
        linflexd_update_irq(s);
        break;
    }
    case A_LINESR:
        s->linesr &= ~(val & bmask & LINESR_W1C);
        linflexd_update_irq(s);
        break;
    case A_UARTCR:
        linflexd_write_uartcr(s, merge(s->uartcr, val, bmask));
        break;
    case A_UARTSR: {
        uint32_t clear = val & bmask & UARTSR_W1C;

        s->uartsr &= ~clear;
        if (clear & UARTSR_DRF) {
            qemu_chr_fe_accept_input(&s->chr);
        }
        linflexd_update_irq(s);
        break;
    }
    case A_LINTCSR:
        s->lintcsr = merge(s->lintcsr, val, bmask) & 0x00000700u;
        break;
    case A_LINOCR:
        s->linocr = merge(s->linocr, val, bmask) & 0x0000FFFFu;
        break;
    case A_LINTOCR:
        s->lintocr = merge(s->lintocr, val, bmask) & 0x00000F7Fu;
        break;
    case A_LINFBRR:
        s->linfbrr = merge(s->linfbrr, val, bmask) & 0x0000000Fu;
        break;
    case A_LINIBRR:
        s->linibrr = merge(s->linibrr, val, bmask) & 0x000FFFFFu;
        break;
    case A_LINCFR:
        s->lincfr = merge(s->lincfr, val, bmask) & 0x000000FFu;
        break;
    case A_LINCR2:
        linflexd_write_lincr2(s, merge(s->lincr2, val, bmask));
        break;
    case A_BIDR:
        s->bidr = merge(s->bidr, val, bmask) & BIDR_MASK;
        linflexd_lin_dma_tx_write(s, reg, bmask);
        linflexd_update_irq(s);
        break;
    case A_BDRL:
        linflexd_write_bdr(s, 0, val, bmask);
        if (linflexd_uart_mode(s)) {
            if (bmask & 0xff) {
                linflexd_uart_write_data(s);
            }
        } else {
            linflexd_lin_dma_tx_write(s, reg, bmask);
        }
        break;
    case A_BDRM:
        linflexd_write_bdr(s, 4, val, bmask);   /* LIN mode only */
        linflexd_lin_dma_tx_write(s, reg, bmask);
        break;
    case A_IFER:
        s->ifer = merge(s->ifer, val, bmask) & 0x0000FFFFu;
        break;
    case A_IFMR:
        s->ifmr = merge(s->ifmr, val, bmask) & 0x000000FFu;
        break;
    case A_IFCR0 ... A_IFCR15: {
        unsigned i = (reg - A_IFCR0) / 4;

        s->ifcr[i] = merge(s->ifcr[i], val, bmask) & BIDR_MASK;
        break;
    }
    case A_GCR:
        linflexd_write_gcr(s, merge(s->gcr, val, bmask));
        break;
    case A_UARTPTO:
        s->uartpto = merge(s->uartpto, val, bmask) & 0x00000FFFu;
        linflexd_cto_restart(s);    /* "Whenever UARTPTO is written" */
        linflexd_update_irq(s);
        break;
    case A_DMATXE:
    case A_DMARXE: {
        uint32_t *r = reg == A_DMATXE ? &s->dmatxe : &s->dmarxe;

        *r = merge(*r, val, bmask) & 0x0000FFFFu;
        if (!(s->dmatxe & 1)) {
            s->dma_rx_token = false;    /* the Tx FSM goes to Idle */
        }
        linflexd_update_irq(s);
        break;
    }
    case A_IFMI:
    case A_UARTCTO:
        qemu_log_mask(LOG_GUEST_ERROR, "%s: write to read-only register "
                      "0x%" HWADDR_PRIx "\n", s->name, reg);
        break;
    case A_LAST:
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "%s: write of reserved offset 0x%"
                      HWADDR_PRIx "\n", s->name, reg);
        break;
    }
    return MEMTX_OK;
}

static const MemoryRegionOps linflexd_ops = {
    .read_with_attrs = linflexd_read,
    .write_with_attrs = linflexd_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
        .unaligned = false,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static const Property linflexd_properties[] = {
    DEFINE_PROP_CHR("chardev", MPC5744PLinFlexDState, chr),
    /* The baud clock when "clk" is not connected */
    DEFINE_PROP_UINT32("clock-frequency", MPC5744PLinFlexDState, clock_hz,
                       80000000),
    /* A LIN transceiver on the pins: what TXD sends comes back on RXD */
    DEFINE_PROP_BOOL("echo", MPC5744PLinFlexDState, echo, false),
};

static const VMStateDescription vmstate_linflexd = {
    .name = TYPE_MPC5744P_LINFLEXD,
    .version_id = 4,
    .minimum_version_id = 4,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(lincr1, MPC5744PLinFlexDState),
        VMSTATE_UINT32(linier, MPC5744PLinFlexDState),
        VMSTATE_UINT32(linsr, MPC5744PLinFlexDState),
        VMSTATE_UINT32(linesr, MPC5744PLinFlexDState),
        VMSTATE_UINT32(uartcr, MPC5744PLinFlexDState),
        VMSTATE_UINT32(uartsr, MPC5744PLinFlexDState),
        VMSTATE_UINT32(lintcsr, MPC5744PLinFlexDState),
        VMSTATE_UINT32(linocr, MPC5744PLinFlexDState),
        VMSTATE_UINT32(lintocr, MPC5744PLinFlexDState),
        VMSTATE_UINT32(linfbrr, MPC5744PLinFlexDState),
        VMSTATE_UINT32(linibrr, MPC5744PLinFlexDState),
        VMSTATE_UINT32(lincfr, MPC5744PLinFlexDState),
        VMSTATE_UINT32(lincr2, MPC5744PLinFlexDState),
        VMSTATE_UINT32(bidr, MPC5744PLinFlexDState),
        VMSTATE_UINT8_ARRAY(bdr, MPC5744PLinFlexDState, 8),
        VMSTATE_UINT32(ifer, MPC5744PLinFlexDState),
        VMSTATE_UINT32(ifmr, MPC5744PLinFlexDState),
        VMSTATE_UINT32_ARRAY(ifcr, MPC5744PLinFlexDState,
                             MPC5744P_LINFLEXD_NUM_FILTERS),
        VMSTATE_UINT32(gcr, MPC5744PLinFlexDState),
        VMSTATE_UINT32(uartpto, MPC5744PLinFlexDState),
        VMSTATE_UINT32(dmatxe, MPC5744PLinFlexDState),
        VMSTATE_UINT32(dmarxe, MPC5744PLinFlexDState),
        VMSTATE_UINT8_ARRAY(rx_frame, MPC5744PLinFlexDState, 4),
        VMSTATE_UINT32(rx_count, MPC5744PLinFlexDState),
        VMSTATE_UINT32(ifmi, MPC5744PLinFlexDState),
        VMSTATE_UINT32(lin_state, MPC5744PLinFlexDState),
        VMSTATE_UINT8_ARRAY(lin_data, MPC5744PLinFlexDState, 8),
        VMSTATE_BOOL(lin_tx, MPC5744PLinFlexDState),
        VMSTATE_TIMER_PTR(tx_timer, MPC5744PLinFlexDState),
        VMSTATE_INT64(rx_next, MPC5744PLinFlexDState),
        VMSTATE_TIMER_PTR(rx_timer, MPC5744PLinFlexDState),
        VMSTATE_TIMER_PTR(timeout_timer, MPC5744PLinFlexDState),
        VMSTATE_BOOL(tx_routed, MPC5744PLinFlexDState),
        VMSTATE_BOOL(rx_routed, MPC5744PLinFlexDState),
        VMSTATE_TIMER_PTR(uart_tx_timer, MPC5744PLinFlexDState),
        VMSTATE_TIMER_PTR(cto_timer, MPC5744PLinFlexDState),
        VMSTATE_UINT8_ARRAY(tx_queue, MPC5744PLinFlexDState, 4),
        VMSTATE_UINT32(tx_count, MPC5744PLinFlexDState),
        VMSTATE_BOOL(tx_busy, MPC5744PLinFlexDState),
        VMSTATE_BOOL(tx_frame, MPC5744PLinFlexDState),
        VMSTATE_UINT8_ARRAY(rx_char, MPC5744PLinFlexDState, 2),
        VMSTATE_UINT32(rx_char_n, MPC5744PLinFlexDState),
        VMSTATE_UINT8_ARRAY(rx_fifo, MPC5744PLinFlexDState, 4),
        VMSTATE_UINT32(rx_fifo_count, MPC5744PLinFlexDState),
        VMSTATE_BOOL(cto_running, MPC5744PLinFlexDState),
        VMSTATE_INT64(cto_base, MPC5744PLinFlexDState),
        VMSTATE_UINT32(rx_frames, MPC5744PLinFlexDState),
        VMSTATE_UINT32(lin_done, MPC5744PLinFlexDState),
        VMSTATE_UINT32(lin_sum, MPC5744PLinFlexDState),
        VMSTATE_BOOL(lin_wait, MPC5744PLinFlexDState),
        VMSTATE_UINT32(lin_rdc, MPC5744PLinFlexDState),
        VMSTATE_BOOL(autosync, MPC5744PLinFlexDState),
        VMSTATE_BOOL(lin_discard, MPC5744PLinFlexDState),
        VMSTATE_BOOL(dma_ddrq, MPC5744PLinFlexDState),
        VMSTATE_BOOL(dma_rx_token, MPC5744PLinFlexDState),
        VMSTATE_END_OF_LIST()
    },
};

static void linflexd_set_tx_routed(void *opaque, int n, int level)
{
    MPC5744PLinFlexDState *s = opaque;

    s->tx_routed = level;
}

static void linflexd_set_rx_routed(void *opaque, int n, int level)
{
    MPC5744PLinFlexDState *s = opaque;

    s->rx_routed = level;
    if (level) {
        qemu_chr_fe_accept_input(&s->chr);
    }
}

static void linflexd_init(Object *obj)
{
    MPC5744PLinFlexDState *s = MPC5744P_LINFLEXD(obj);
    int i;

    s->clk = qdev_init_clock_in(DEVICE(obj), "clk", NULL, NULL, 0);
    /* Routed until a SIUL2 says otherwise */
    s->tx_routed = true;
    s->rx_routed = true;
    qdev_init_gpio_out_named(DEVICE(obj), &s->txd, MPC5744P_LINFLEXD_TXD, 1);
    qdev_init_gpio_out_named(DEVICE(obj), &s->dma_tx,
                             MPC5744P_LINFLEXD_DMA_TX, 1);
    qdev_init_gpio_out_named(DEVICE(obj), &s->dma_rx,
                             MPC5744P_LINFLEXD_DMA_RX, 1);
    qdev_init_gpio_in_named(DEVICE(obj), linflexd_set_tx_routed,
                            MPC5744P_LINFLEXD_TXD_ROUTED, 1);
    qdev_init_gpio_in_named(DEVICE(obj), linflexd_set_rx_routed,
                            MPC5744P_LINFLEXD_RXD_ROUTED, 1);

    for (i = 0; i < MPC5744P_LINFLEXD_NUM_IRQS; i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq[i]);
    }
    memory_region_init_io(&s->mmio, obj, &linflexd_ops, s,
                          TYPE_MPC5744P_LINFLEXD, MPC5744P_LINFLEXD_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
}

static void linflexd_realize(DeviceState *dev, Error **errp)
{
    MPC5744PLinFlexDState *s = MPC5744P_LINFLEXD(dev);

    s->name = object_get_canonical_path_component(OBJECT(dev));
    if (!s->name) {
        s->name = TYPE_MPC5744P_LINFLEXD;
    }
    s->rx_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, linflexd_rx_timer, s);
    s->tx_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, linflexd_lin_tx_done, s);
    s->timeout_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, linflexd_lin_timeout,
                                    s);
    s->uart_tx_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, linflexd_uart_tx_timer,
                                    s);
    s->cto_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, linflexd_cto_timer, s);
    qemu_chr_fe_set_handlers(&s->chr, linflexd_can_receive, linflexd_receive,
                             linflexd_event, NULL, s, NULL, true);
}

static void linflexd_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->desc = "MPC5744P LINFlexD (LIN and UART buffer mode; e200 fork)";
    dc->realize = linflexd_realize;
    dc->vmsd = &vmstate_linflexd;
    device_class_set_legacy_reset(dc, linflexd_reset);
    device_class_set_props(dc, linflexd_properties);
}

static const TypeInfo linflexd_info = {
    .name          = TYPE_MPC5744P_LINFLEXD,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PLinFlexDState),
    .instance_init = linflexd_init,
    .class_init    = linflexd_class_init,
};

static void linflexd_register_types(void)
{
    type_register_static(&linflexd_info);
}

type_init(linflexd_register_types)
