/*
 * MPC5744P LVDS Fast Asynchronous Serial Transmission (LFAST_0)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * D14 ("LFAST as link state only").
 *
 * Reference: MPC5744PRM Rev. 6 chapter 48 (registers 48.6, start-up
 * 48.7.1, ICLC 48.7.6.3, interrupts 48.7.8, resets 48.9) and 7.10.2.
 *
 * LFAST carries the SIPI frames to the other chip. Here the SIPI frames go
 * over the SIPI's chardev, and LFAST only says whether the link is up and
 * keeps the status bits a driver polls on the way there:
 *
 *   - all registers, with their reset values and the "only writable when"
 *     rules of the register descriptions;
 *   - master start-up (48.7.1.1): ICR[SNDICLC] sends the ICLC frame at
 *     once (when the module, transmitter and Tx arbiter are enabled), clears
 *     itself and sets TISR[TXICLCF]. With a peer attached, ICLC 31h enables
 *     the slave's transmitter and ICLC 00h (ping) is answered with the
 *     expected PICR[PNGPYLD], setting PISR and RIISR[ICPSF]. Without a peer
 *     no answer comes, as on a board with nothing at the other end;
 *   - slave start-up (48.7.1.2): once the receiver is enabled and a peer is
 *     attached, the master's ICLC 31h and 00h are taken as received:
 *     RIISR[ICTEF] and MCR[TXEN], then RIISR[ICPRF] and, with PNGAUTO or
 *     PNGREQ, the ping response (TISR[TXPNGF]) as soon as TXARBD is 0;
 *   - PLLCR[SWPON]/[SWPOFF] set PLLLSR[PLDCR]/[PLLDIS] at once (the PLL is
 *     locked immediately), LCR's LD/LR switches set the LDPDS, LRPDS,
 *     LDSLPS and LRSLPS status bits, and GSR reflects SCR[TDR]/[RDR];
 *   - the five interrupt outputs, and the data frame flags (TXDTF, RXDF)
 *     for the frames the SIPI exchanges;
 *   - MCR[DRFRST] and the clearing of MCR[DRFEN] (Table 48-13).
 *
 * Not modelled: data rates and timing, the slave's response to rate change
 * ICLC frames, CTS mode, unsolicited frames, the loopback and clock test
 * modes; each logs LOG_UNIMP when software starts it.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/core/irq.h"
#include "hw/net/mpc5744p_lfast.h"
#include "migration/vmstate.h"

#define A_MCR       0x00
#define A_SCR       0x04
#define A_COCR      0x08
#define A_TMCR      0x0C
#define A_ALCR      0x10
#define A_RCDCR     0x14
#define A_SLCR      0x18
#define A_ICR       0x1C
#define A_PICR      0x20
#define A_RFCR      0x2C
#define A_TIER      0x30
#define A_RIER      0x34
#define A_RIIER     0x38
#define A_PLLCR     0x3C
#define A_LCR       0x40
#define A_UNSTCR    0x44
#define A_UNSTDR0   0x48
#define A_UNSTDR8   0x68
#define A_GSR       0x80
#define A_PISR      0x84
#define A_DFSR      0x94
#define A_TISR      0x98
#define A_RISR      0x9C
#define A_RIISR     0xA0
#define A_PLLLSR    0xA4
#define A_UNSRSR    0xA8
#define A_UNSRDR0   0xAC
#define A_UNSRDR8   0xCC

#define MCR_MSEN    0x80000000u
#define MCR_IPGDBG  0x01000000u
#define MCR_LSSEL   0x00010000u
#define MCR_DRFEN   0x00008000u
#define MCR_RXEN    0x00004000u
#define MCR_TXEN    0x00002000u
#define MCR_TXARBD  0x00000010u
#define MCR_CTSEN   0x00000008u
#define MCR_DRFRST  0x00000002u
#define MCR_DATAEN  0x00000001u

#define SCR_DRMD    0x00010000u
#define SCR_RDR     0x00000100u
#define SCR_TDR     0x00000001u

#define TMCR_CLKTST 0x02000000u
#define TMCR_LPON   0x01000000u
#define TMCR_LPMOD  0x00070000u
#define TMCR_LPFRMTH 0x0000FFFFu

#define ICR_ICLCSEQ 0x00020000u
#define ICR_SNDICLC 0x00010000u
#define ICR_ICLCPLD 0x000000FFu

#define PICR_PNGREQ  0x00010000u
#define PICR_PNGAUTO 0x00008000u
#define PICR_PNGPYLD 0x000000FFu

#define PLLCR_SWPOFF 0x00020000u
#define PLLCR_SWPON  0x00010000u
#define PLLCR_FBDIV_PREDIV 0x000000FFu

#define LCR_SWWKLD  0x00800000u
#define LCR_SWSLPLD 0x00400000u
#define LCR_SWWKLR  0x00200000u
#define LCR_SWSLPLR 0x00100000u
#define LCR_SWOFFLD 0x00080000u
#define LCR_SWONLD  0x00040000u
#define LCR_SWOFFLR 0x00020000u
#define LCR_SWONLR  0x00010000u
#define LCR_SW      0x00FF0000u
#define LCR_RW      0x0000F82Fu     /* LVRXOFF..LVLPEN, LVRXOP_*, LVTXOP.. */

#define UNSTCR_USNDRQ 0x00010000u

#define GSR_DUALMD  0x80000000u
#define GSR_LRMD    0x00040000u
#define GSR_LDSM    0x00020000u
#define GSR_DRSM    0x00010000u

#define TISR_TXIEF   0x00020000u
#define TISR_TXOVF   0x00010000u
#define TISR_TXPNGF  0x00000010u
#define TISR_TXUNSF  0x00000004u
#define TISR_TXICLCF 0x00000002u
#define TISR_TXDTF   0x00000001u
#define TISR_DONE   (TISR_TXPNGF | TISR_TXUNSF | TISR_TXICLCF | TISR_TXDTF)
#define TISR_EXC    (TISR_TXIEF | TISR_TXOVF)

#define RISR_EXC    0x00FF0000u
#define RISR_RXCTSF 0x00000008u
#define RISR_RXDF   0x00000004u
#define RISR_RXUNSF 0x00000002u
#define RISR_DONE   (RISR_RXCTSF | RISR_RXDF | RISR_RXUNSF)

#define RIISR_ICPFF 0x00002000u
#define RIISR_ICPSF 0x00001000u
#define RIISR_ICPRF 0x00000800u
#define RIISR_ICTEF 0x00000040u
#define RIISR_ALL   0x00003FFFu

#define PLLLSR_PLLDIS 0x00020000u
#define PLLLSR_PLDCR  0x00010000u
#define PLLLSR_LRSLPS 0x00000008u
#define PLLLSR_LDSLPS 0x00000004u
#define PLLLSR_LDPDS  0x00000002u
#define PLLLSR_LRPDS  0x00000001u

#define ICLC_PING       0x00
#define ICLC_TX_ENABLE  0x31
#define ICLC_TX_DISABLE 0x32

static void lfast_update_irq(MPC5744PLFastState *s)
{
    qemu_set_irq(s->irq[MPC5744P_LFAST_IRQ_TX],
                 !!(s->tisr & s->tier & TISR_DONE));
    qemu_set_irq(s->irq[MPC5744P_LFAST_IRQ_TX_EXC],
                 !!(s->tisr & s->tier & TISR_EXC));
    qemu_set_irq(s->irq[MPC5744P_LFAST_IRQ_RX],
                 !!(s->risr & s->rier & RISR_DONE));
    qemu_set_irq(s->irq[MPC5744P_LFAST_IRQ_RX_EXC],
                 !!(s->risr & s->rier & RISR_EXC));
    qemu_set_irq(s->irq[MPC5744P_LFAST_IRQ_ICLC],
                 !!(s->riisr & s->riier & RIISR_ALL));
}

static bool lfast_tx_ready(MPC5744PLFastState *s)
{
    return (s->mcr & (MCR_DRFEN | MCR_TXEN | MCR_TXARBD)) ==
           (MCR_DRFEN | MCR_TXEN);
}

/* Registers back to reset; MSEN stays locked (48.6.1) */
static void lfast_reset_regs(MPC5744PLFastState *s)
{
    s->mcr = MCR_TXARBD;
    s->scr = SCR_DRMD;
    s->cocr = 0x0000000E;
    s->tmcr = 0;
    s->alcr = 0;
    s->rcdcr = 0x000F0000;
    s->slcr = 0x12015F02;
    s->icr = 0;
    s->picr = 0x000080CA;
    s->rfcr = 0x000F0009;
    s->tier = 0;
    s->rier = 0;
    s->riier = 0;
    s->pllcr = 0x0000005C;
    s->lcr = 0x00005024;
    s->unstcr = 0;
    memset(s->unstdr, 0, sizeof(s->unstdr));
    s->pisr = 0;
    s->tisr = 0;
    s->risr = 0;
    s->riisr = 0;
    s->plllsr = 0x00020003;
    s->peer_tx_en = false;
    s->ping_pending = false;
}

/* MCR[DRFEN] cleared: Table 48-13 */
static void lfast_disable(MPC5744PLFastState *s)
{
    s->scr &= ~(SCR_RDR | SCR_TDR);
    s->tmcr &= ~(TMCR_CLKTST | TMCR_LPON);
    s->icr &= ~(ICR_ICLCSEQ | ICR_SNDICLC);
    s->picr &= ~PICR_PNGREQ;
    s->unstcr &= ~UNSTCR_USNDRQ;
    s->pisr = 0;
    s->tisr = 0;
    s->risr = 0;
    s->riisr = 0;
    s->peer_tx_en = false;
    s->ping_pending = false;
}

/* Send the pending ICLC frame of a master, and what the slave makes of it */
static void lfast_send_iclc(MPC5744PLFastState *s)
{
    uint8_t code = s->icr & ICR_ICLCPLD;

    s->icr &= ~ICR_SNDICLC;
    s->tisr |= TISR_TXICLCF;
    if (!s->peer) {
        return;
    }
    switch (code) {
    case ICLC_TX_ENABLE:
        s->peer_tx_en = true;
        break;
    case ICLC_TX_DISABLE:
        s->peer_tx_en = false;
        break;
    case ICLC_PING:
        /* The slave answers with the payload the master expects */
        if (s->peer_tx_en && (s->mcr & MCR_RXEN)) {
            s->pisr = s->picr & PICR_PNGPYLD;
            s->riisr |= RIISR_ICPSF;
        }
        break;
    default:
        /* PLL and rate changes: the link has no speed here */
        break;
    }
}

/* Run whatever the current state lets the module do */
static void lfast_service(MPC5744PLFastState *s)
{
    if (!(s->mcr & MCR_DRFEN)) {
        return;
    }
    if (s->mcr & MCR_MSEN) {
        if ((s->icr & ICR_SNDICLC) && lfast_tx_ready(s)) {
            lfast_send_iclc(s);
        }
    } else {
        /* The master's ICLC 31h and ping request, once we can hear it */
        if (s->peer && (s->mcr & MCR_RXEN) && !s->peer_tx_en) {
            s->peer_tx_en = true;
            s->mcr |= MCR_TXEN;
            s->plllsr &= ~PLLLSR_LDPDS;
            s->riisr |= RIISR_ICTEF | RIISR_ICPRF;
            s->ping_pending = !!(s->picr & PICR_PNGAUTO);
        }
        if ((s->ping_pending || (s->picr & PICR_PNGREQ)) &&
            lfast_tx_ready(s)) {
            s->ping_pending = false;
            s->picr &= ~PICR_PNGREQ;
            s->tisr |= TISR_TXPNGF;
        }
    }
}

bool mpc5744p_lfast_link_up(MPC5744PLFastState *s)
{
    const uint32_t on = MCR_DRFEN | MCR_RXEN | MCR_TXEN | MCR_DATAEN;

    return s->peer && s->peer_tx_en && (s->mcr & on) == on &&
           !(s->mcr & MCR_TXARBD) && !(s->icr & ICR_ICLCSEQ);
}

void mpc5744p_lfast_set_peer(MPC5744PLFastState *s, bool connected)
{
    s->peer = connected;
    if (!connected) {
        s->peer_tx_en = false;
    }
    lfast_service(s);
    lfast_update_irq(s);
}

bool mpc5744p_lfast_data_tx(MPC5744PLFastState *s)
{
    if (mpc5744p_lfast_link_up(s)) {
        s->tisr |= TISR_TXDTF;
        lfast_update_irq(s);
        return true;
    }
    if ((s->mcr & MCR_DRFEN) && !(s->mcr & MCR_TXEN)) {
        s->tisr |= TISR_TXIEF;
        lfast_update_irq(s);
    }
    return false;
}

bool mpc5744p_lfast_data_rx(MPC5744PLFastState *s)
{
    const uint32_t on = MCR_DRFEN | MCR_RXEN | MCR_DATAEN;

    if (!s->peer || (s->mcr & on) != on) {
        return false;
    }
    s->risr |= RISR_RXDF;
    lfast_update_irq(s);
    return true;
}

static uint64_t lfast_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PLFastState *s = opaque;

    switch (addr) {
    case A_MCR:
        return s->mcr;
    case A_SCR:
        return s->scr;
    case A_COCR:
        return s->cocr;
    case A_TMCR:
        return s->tmcr;
    case A_ALCR:
        return s->alcr;
    case A_RCDCR:
        return s->rcdcr;
    case A_SLCR:
        return s->slcr;
    case A_ICR:
        return s->icr;
    case A_PICR:
        return s->picr;
    case A_RFCR:
        return s->rfcr;
    case A_TIER:
        return s->tier;
    case A_RIER:
        return s->rier;
    case A_RIIER:
        return s->riier;
    case A_PLLCR:
        return s->pllcr;
    case A_LCR:
        return s->lcr;      /* the SW* bits read 0 */
    case A_UNSTCR:
        return s->unstcr;
    case A_UNSTDR0 ... A_UNSTDR8:
        if (addr & 3) {
            break;
        }
        return s->unstdr[(addr - A_UNSTDR0) / 4];
    case A_GSR:
        return GSR_DUALMD |
               ((s->mcr & MCR_RXEN) ? GSR_LRMD : 0) |
               ((s->scr & SCR_TDR) ? GSR_LDSM : 0) |
               ((s->scr & SCR_RDR) ? GSR_DRSM : 0);
    case A_PISR:
        return s->pisr;
    case A_DFSR:
        return 0;           /* frames do not wait in the FIFOs here */
    case A_TISR:
        return s->tisr;
    case A_RISR:
        return s->risr;
    case A_RIISR:
        return s->riisr;
    case A_PLLLSR:
        return s->plllsr;
    case A_UNSRSR:
    case A_UNSRDR0 ... A_UNSRDR8:
        if (addr & 3) {
            break;
        }
        return 0;           /* no unsolicited frame is ever received */
    default:
        break;
    }
    qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_lfast: bad read offset 0x%"
                  HWADDR_PRIx "\n", addr);
    return 0;
}

static void lfast_write_mcr(MPC5744PLFastState *s, uint32_t val)
{
    uint32_t mask = MCR_IPGDBG | MCR_LSSEL | MCR_DRFEN | MCR_RXEN |
                    MCR_TXEN | MCR_TXARBD | MCR_DATAEN;
    uint32_t old = s->mcr;

    if (val & MCR_DRFRST) {
        lfast_reset_regs(s);
        return;
    }
    if (!s->msen_locked) {
        mask |= MCR_MSEN;
        s->msen_locked = true;
    } else if ((val ^ s->mcr) & MCR_MSEN) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mpc5744p_lfast: MCR[MSEN] is writable only once\n");
    }
    if (!(s->mcr & MCR_DRFEN)) {
        mask |= MCR_CTSEN;
    }
    s->mcr = (s->mcr & ~mask) | (val & mask);

    if ((old & MCR_DRFEN) && !(s->mcr & MCR_DRFEN)) {
        lfast_disable(s);
    }
    if ((old ^ s->mcr) & MCR_TXEN) {
        if (s->mcr & MCR_TXEN) {
            s->plllsr &= ~PLLLSR_LDPDS;
        } else {
            s->plllsr |= PLLLSR_LDPDS;
        }
    }
    if ((old ^ s->mcr) & MCR_RXEN) {
        if (s->mcr & MCR_RXEN) {
            s->plllsr &= ~PLLLSR_LRPDS;
        } else {
            s->plllsr |= PLLLSR_LRPDS;
        }
    }
    if ((s->mcr & MCR_CTSEN) && !(old & MCR_CTSEN)) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p_lfast: CTS mode\n");
    }
}

static void lfast_write_lcr(MPC5744PLFastState *s, uint32_t val)
{
    s->lcr = (s->lcr & ~LCR_RW) | (val & LCR_RW);
    if (!(val & LCR_SW)) {
        return;
    }
    if (!(s->mcr & MCR_DRFEN)) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "mpc5744p_lfast: LCR switches need MCR[DRFEN]\n");
        return;
    }
    if (val & LCR_SWSLPLD) {
        s->plllsr |= PLLLSR_LDSLPS;
    }
    if (val & LCR_SWWKLD) {
        s->plllsr &= ~PLLLSR_LDSLPS;
    }
    if (val & LCR_SWSLPLR) {
        s->plllsr |= PLLLSR_LRSLPS;
    }
    if (val & LCR_SWWKLR) {
        s->plllsr &= ~PLLLSR_LRSLPS;
    }
    if (val & LCR_SWOFFLD) {
        s->plllsr |= PLLLSR_LDPDS;
    }
    if (val & LCR_SWONLD) {
        s->plllsr &= ~PLLLSR_LDPDS;
    }
    if (val & LCR_SWOFFLR) {
        s->plllsr |= PLLLSR_LRPDS;
    }
    if (val & LCR_SWONLR) {
        s->plllsr &= ~PLLLSR_LRPDS;
    }
}

static void lfast_ro(hwaddr addr)
{
    qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_lfast: write to read-only "
                  "offset 0x%" HWADDR_PRIx "\n", addr);
}

static void lfast_write(void *opaque, hwaddr addr, uint64_t val64,
                        unsigned size)
{
    MPC5744PLFastState *s = opaque;
    uint32_t val = val64;
    bool drfen = s->mcr & MCR_DRFEN;

    switch (addr) {
    case A_MCR:
        lfast_write_mcr(s, val);
        break;
    case A_SCR:
        s->scr = val & (SCR_DRMD | SCR_RDR | SCR_TDR);
        break;
    case A_COCR:
        if (s->mcr & MCR_RXEN) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "mpc5744p_lfast: COCR needs MCR[RXEN] = 0\n");
            break;
        }
        s->cocr = val & 0xFF00000Fu;
        break;
    case A_TMCR:
        if (s->tmcr & TMCR_LPON) {
            val = (val & ~(TMCR_LPMOD | TMCR_LPFRMTH)) |
                  (s->tmcr & (TMCR_LPMOD | TMCR_LPFRMTH));
        }
        s->tmcr = val & (TMCR_CLKTST | TMCR_LPON | TMCR_LPMOD |
                         TMCR_LPFRMTH);
        if (s->tmcr & (TMCR_CLKTST | TMCR_LPON)) {
            qemu_log_mask(LOG_UNIMP,
                          "mpc5744p_lfast: loopback and clock test modes\n");
        }
        break;
    case A_ALCR:
        if (!(s->tmcr & TMCR_LPON)) {
            s->alcr = val & 0x0001FFFFu;
        }
        break;
    case A_RCDCR:
        if (drfen) {
            s->rcdcr = val & 0x000F0000u;
        }
        break;
    case A_SLCR:
        if (!drfen) {
            s->slcr = val & 0xFF0FFF0Fu;
        }
        break;
    case A_ICR:
        if (s->icr & ICR_SNDICLC) {
            val = (val & ~ICR_ICLCPLD) | (s->icr & ICR_ICLCPLD);
        }
        /* SNDICLC is cleared by hardware only */
        s->icr = (val & (ICR_ICLCSEQ | ICR_SNDICLC | ICR_ICLCPLD)) |
                 (s->icr & ICR_SNDICLC);
        if ((s->icr & ICR_SNDICLC) && !(s->mcr & MCR_MSEN)) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "mpc5744p_lfast: only a master sends ICLC\n");
            s->icr &= ~ICR_SNDICLC;
        }
        break;
    case A_PICR:
        if (drfen) {
            val = (val & ~(PICR_PNGAUTO | PICR_PNGPYLD)) |
                  (s->picr & (PICR_PNGAUTO | PICR_PNGPYLD));
        }
        s->picr = (val & (PICR_PNGREQ | PICR_PNGAUTO | PICR_PNGPYLD)) |
                  (s->picr & PICR_PNGREQ);
        break;
    case A_RFCR:
        if (!drfen) {
            s->rfcr = val & 0x003F003Fu;
        }
        break;
    case A_TIER:
        s->tier = val & (TISR_EXC | TISR_DONE);
        break;
    case A_RIER:
        s->rier = val & (RISR_EXC | RISR_DONE);
        break;
    case A_RIIER:
        s->riier = val & RIISR_ALL;
        break;
    case A_PLLCR:
        if (val & PLLCR_SWPON) {
            s->plllsr = (s->plllsr & ~PLLLSR_PLLDIS) | PLLLSR_PLDCR;
        }
        if (val & PLLCR_SWPOFF) {
            s->plllsr = (s->plllsr & ~PLLLSR_PLDCR) | PLLLSR_PLLDIS;
        }
        if (drfen) {
            val = (val & ~PLLCR_FBDIV_PREDIV) |
                  (s->pllcr & PLLCR_FBDIV_PREDIV);
        }
        s->pllcr = val & 0xE000E7FFu;
        break;
    case A_LCR:
        lfast_write_lcr(s, val);
        break;
    case A_UNSTCR:
        if (val & UNSTCR_USNDRQ) {
            qemu_log_mask(LOG_UNIMP,
                          "mpc5744p_lfast: unsolicited frames\n");
        }
        if (s->unstcr & UNSTCR_USNDRQ) {
            val = (val & ~0x7Fu) | (s->unstcr & 0x7Fu);
        }
        s->unstcr = val & (UNSTCR_USNDRQ | 0x7Fu);
        break;
    case A_UNSTDR0 ... A_UNSTDR8:
        if (addr & 3) {
            goto bad;
        }
        s->unstdr[(addr - A_UNSTDR0) / 4] = val;
        break;
    case A_TISR:
        s->tisr &= ~(val & (TISR_EXC | TISR_DONE));
        break;
    case A_RISR:
        s->risr &= ~(val & (RISR_EXC | RISR_DONE));
        break;
    case A_RIISR:
        s->riisr &= ~(val & RIISR_ALL);
        break;
    case A_UNSRSR:
        break;              /* URXDV is w1c and never set */
    case A_GSR:
    case A_PISR:
    case A_DFSR:
    case A_PLLLSR:
    case A_UNSRDR0 ... A_UNSRDR8:
        lfast_ro(addr);
        break;
    default:
    bad:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p_lfast: bad write offset 0x%"
                      HWADDR_PRIx "\n", addr);
        break;
    }
    lfast_service(s);
    lfast_update_irq(s);
}

static const MemoryRegionOps lfast_ops = {
    .read = lfast_read,
    .write = lfast_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static void lfast_reset(DeviceState *dev)
{
    MPC5744PLFastState *s = MPC5744P_LFAST(dev);

    lfast_reset_regs(s);
    s->msen_locked = false;
    lfast_update_irq(s);
}

static bool lfast_get_peer(Object *obj, Error **errp)
{
    return MPC5744P_LFAST(obj)->peer;
}

static bool lfast_get_link_up(Object *obj, Error **errp)
{
    return mpc5744p_lfast_link_up(MPC5744P_LFAST(obj));
}

static void lfast_init(Object *obj)
{
    MPC5744PLFastState *s = MPC5744P_LFAST(obj);
    int i;

    memory_region_init_io(&s->mmio, obj, &lfast_ops, s, "mpc5744p-lfast",
                          MPC5744P_LFAST_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    for (i = 0; i < MPC5744P_LFAST_NUM_IRQS; i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq[i]);
    }
    /* Read-only, for tests and monitors */
    object_property_add_bool(obj, "peer", lfast_get_peer, NULL);
    object_property_add_bool(obj, "link-up", lfast_get_link_up, NULL);
}

static const VMStateDescription vmstate_lfast = {
    .name = "mpc5744p-lfast",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(peer, MPC5744PLFastState),
        VMSTATE_BOOL(peer_tx_en, MPC5744PLFastState),
        VMSTATE_BOOL(msen_locked, MPC5744PLFastState),
        VMSTATE_BOOL(ping_pending, MPC5744PLFastState),
        VMSTATE_UINT32(mcr, MPC5744PLFastState),
        VMSTATE_UINT32(scr, MPC5744PLFastState),
        VMSTATE_UINT32(cocr, MPC5744PLFastState),
        VMSTATE_UINT32(tmcr, MPC5744PLFastState),
        VMSTATE_UINT32(alcr, MPC5744PLFastState),
        VMSTATE_UINT32(rcdcr, MPC5744PLFastState),
        VMSTATE_UINT32(slcr, MPC5744PLFastState),
        VMSTATE_UINT32(icr, MPC5744PLFastState),
        VMSTATE_UINT32(picr, MPC5744PLFastState),
        VMSTATE_UINT32(rfcr, MPC5744PLFastState),
        VMSTATE_UINT32(tier, MPC5744PLFastState),
        VMSTATE_UINT32(rier, MPC5744PLFastState),
        VMSTATE_UINT32(riier, MPC5744PLFastState),
        VMSTATE_UINT32(pllcr, MPC5744PLFastState),
        VMSTATE_UINT32(lcr, MPC5744PLFastState),
        VMSTATE_UINT32(unstcr, MPC5744PLFastState),
        VMSTATE_UINT32_ARRAY(unstdr, MPC5744PLFastState,
                             MPC5744P_LFAST_NUM_UNS),
        VMSTATE_UINT32(pisr, MPC5744PLFastState),
        VMSTATE_UINT32(tisr, MPC5744PLFastState),
        VMSTATE_UINT32(risr, MPC5744PLFastState),
        VMSTATE_UINT32(riisr, MPC5744PLFastState),
        VMSTATE_UINT32(plllsr, MPC5744PLFastState),
        VMSTATE_END_OF_LIST()
    },
};

static void lfast_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);

    dc->desc = "MPC5744P LFAST (e200 fork)";
    dc->vmsd = &vmstate_lfast;
    device_class_set_legacy_reset(dc, lfast_reset);
}

static const TypeInfo lfast_info = {
    .name          = TYPE_MPC5744P_LFAST,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PLFastState),
    .instance_init = lfast_init,
    .class_init    = lfast_class_init,
};

static void lfast_register_types(void)
{
    type_register_static(&lfast_info);
}

type_init(lfast_register_types)
