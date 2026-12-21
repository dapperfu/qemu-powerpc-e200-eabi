/*
 * MPC5744P Enhanced Direct Memory Access controller (eDMA)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU.
 *
 * MPC5744PRM Rev. 6 chapter 22: DMA_0, 32 channels in two groups of 16.
 * Modelled:
 *   - the control and status registers of 22.3.1-22.3.17, with the
 *     one-byte set/clear registers at 0x18-0x1F written one byte at a
 *     time or as words;
 *   - the 32-byte TCDs (22.3.18-22.3.32): minor loops of NBYTES with
 *     SSIZE/DSIZE accesses, SOFF/DOFF, SMOD/DMOD, the minor loop offsets
 *     of CR[EMLM], CITER/BITER, SLAST/DLAST, the major and minor channel
 *     links, scatter/gather, DREQ, INTHALF and INTMAJOR;
 *   - fixed and round-robin arbitration of groups and channels
 *     (CR[ERGA]/[ERCA], GRPnPRI, DCHPRIn), HALT and HOE;
 *   - the configuration errors of 22.4.2 (SAE, SOE, DAE, DOE, NCE, SGE,
 *     GPE, CPE), source and destination bus errors (SBE, DBE), ERR, EEI
 *     and the combined error interrupt; the channel interrupts (INT).
 *
 * A minor loop runs whole, in no time, from a bottom half. So nothing is
 * ever executing when software looks: ACTIVE always reads 0, CR[CX] and
 * CR[ECX] find no channel to cancel and clear at once, and channel
 * preemption (DCHPRIn[ECP]/[DPA]) never has a minor loop to suspend; the
 * bits are kept. CSR[BWC] stalls have no effect. At most
 * EDMA_MINOR_LOOPS_PER_RUN minor loops run in a row; then the engine
 * waits 1 us of virtual time, so that an always-on request cannot hold
 * the vCPU off.
 *
 * Not modelled, LOG_UNIMP: master ID replication (DCHMIDn[EMI]; PAL is
 * captured, MID reads 0), the debug-mode stall (CR[EDBG]), a 4 GB minor
 * loop (NBYTES = 0), ECC of the TCD RAM (ES[UCE] never sets). See the
 * plan's Open items for the cases MPC5744PRM leaves open.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "qemu/bitops.h"
#include "qemu/log.h"
#include "qemu/main-loop.h"
#include "qemu/module.h"
#include "hw/dma/mpc5744p_edma.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "system/dma.h"

#define EDMA_MINOR_LOOPS_PER_RUN    256

#define A_CR        0x00
#define A_ES        0x04
#define A_ERQ       0x0C
#define A_EEI       0x14
#define A_SET_CLR0  0x18    /* SERQ, CERQ, SEEI, CEEI */
#define A_SET_CLR1  0x1C    /* CINT, CERR, SSRT, CDNE */
#define A_INT       0x24
#define A_ERR       0x2C
#define A_HRS       0x34
#define A_DCHPRI    0x100
#define A_DCHMID    0x140
#define A_TCD       0x1000
#define A_TCD_END   (A_TCD + MPC5744P_EDMA_NUM_CH * MPC5744P_EDMA_TCD_SIZE)

#define CR_ECX      BIT(16)
#define CR_CX       BIT(17)
#define CR_GRP1PRI  BIT(10)
#define CR_GRP0PRI  BIT(8)
#define CR_EMLM     BIT(7)
#define CR_CLM      BIT(6)
#define CR_HALT     BIT(5)
#define CR_HOE      BIT(4)
#define CR_ERGA     BIT(3)
#define CR_ERCA     BIT(2)
#define CR_EDBG     BIT(1)
#define CR_RW       (CR_GRP1PRI | CR_GRP0PRI | CR_EMLM | CR_CLM | CR_HALT | \
                     CR_HOE | CR_ERGA | CR_ERCA | CR_EDBG)
#define CR_RESET    CR_GRP1PRI

#define ES_VLD      BIT(31)
#define ES_ECX      BIT(16)
#define ES_GPE      BIT(15)
#define ES_CPE      BIT(14)
#define ES_ERRCHN_SHIFT 8
#define ES_SAE      BIT(7)
#define ES_SOE      BIT(6)
#define ES_DAE      BIT(5)
#define ES_DOE      BIT(4)
#define ES_NCE      BIT(3)
#define ES_SGE      BIT(2)
#define ES_SBE      BIT(1)
#define ES_DBE      BIT(0)

/* The set/clear byte registers */
#define SC_NOP      0x80
#define SC_ALL      0x40
#define SC_CH       0x1f

#define DCHPRI_ECP      0x80
#define DCHPRI_DPA      0x40
#define DCHPRI_GRPPRI   0x30
#define DCHPRI_CHPRI    0x0f

#define DCHMID_EMI      0x80
#define DCHMID_PAL      0x40

/* TCD offsets (22.3.18-22.3.32) */
#define TCD_SADDR       0x00
#define TCD_ATTR        0x04
#define TCD_SOFF        0x06
#define TCD_NBYTES      0x08
#define TCD_SLAST       0x0C
#define TCD_DADDR       0x10
#define TCD_CITER       0x14
#define TCD_DOFF        0x16
#define TCD_DLAST_SGA   0x18
#define TCD_BITER       0x1C
#define TCD_CSR         0x1E

#define NBYTES_SMLOE    BIT(31)
#define NBYTES_DMLOE    BIT(30)

#define ITER_ELINK      0x8000
#define ITER_LINKCH(x)  (((x) >> 9) & 0x1f)

#define CSR_MAJORLINKCH(x) (((x) >> 8) & 0x1f)
#define CSR_DONE        0x0080
#define CSR_ACTIVE      0x0040
#define CSR_MAJORELINK  0x0020
#define CSR_ESG         0x0010
#define CSR_DREQ        0x0008
#define CSR_INTHALF     0x0004
#define CSR_INTMAJOR    0x0002
#define CSR_START       0x0001

static uint8_t *tcd_p(MPC5744PEDMAState *s, int ch, unsigned off)
{
    return &s->tcd[ch][off];
}

static uint32_t tcd_l(MPC5744PEDMAState *s, int ch, unsigned off)
{
    return ldl_be_p(tcd_p(s, ch, off));
}

static uint16_t tcd_w(MPC5744PEDMAState *s, int ch, unsigned off)
{
    return lduw_be_p(tcd_p(s, ch, off));
}

static void tcd_set_l(MPC5744PEDMAState *s, int ch, unsigned off,
                      uint32_t v)
{
    stl_be_p(tcd_p(s, ch, off), v);
}

static void tcd_set_w(MPC5744PEDMAState *s, int ch, unsigned off,
                      uint16_t v)
{
    stw_be_p(tcd_p(s, ch, off), v);
}

static void edma_update_irq(MPC5744PEDMAState *s)
{
    int ch;

    for (ch = 0; ch < MPC5744P_EDMA_NUM_CH; ch++) {
        qemu_set_irq(s->irq[ch], extract32(s->intr, ch, 1));
    }
    qemu_set_irq(s->irq_err, !!(s->err & s->eei));
}

static void edma_kick(MPC5744PEDMAState *s)
{
    qemu_bh_schedule(s->bh);
}

/*
 * Record an error (22.4.2): ES holds the last one. @ch < 0 for the
 * priority errors, which have no channel and set no ERR bit.
 */
static void edma_error(MPC5744PEDMAState *s, int ch, uint32_t bits)
{
    if (ch >= 0) {
        s->err |= BIT(ch);
        bits |= ch << ES_ERRCHN_SHIFT;
        tcd_set_w(s, ch, TCD_CSR, tcd_w(s, ch, TCD_CSR) & ~CSR_ACTIVE);
    }
    s->es = ES_VLD | bits;
    if (s->cr & CR_HOE) {
        s->cr |= CR_HALT;
    }
    edma_update_irq(s);
}

/* Transfer sizes in bytes of ATTR[SSIZE]/[DSIZE]; 0 for a reserved one */
static unsigned edma_size(unsigned code)
{
    switch (code) {
    case 0:
        return 1;
    case 1:
        return 2;
    case 2:
        return 4;
    case 3:
        return 8;
    case 5:
        return 32;
    default:
        return 0;
    }
}

/* addr + off, with the upper bits frozen above the low @mod bits */
static uint32_t edma_next(uint32_t addr, int32_t off, unsigned mod)
{
    uint32_t next = addr + off;

    if (mod) {
        uint32_t mask = MAKE_64BIT_MASK(0, mod);

        next = (addr & ~mask) | (next & mask);
    }
    return next;
}

/* The channels requesting service: START, or an enabled hardware request */
static uint32_t edma_pending(MPC5744PEDMAState *s)
{
    uint32_t start = 0;
    int ch;

    for (ch = 0; ch < MPC5744P_EDMA_NUM_CH; ch++) {
        if (tcd_w(s, ch, TCD_CSR) & CSR_START) {
            start |= BIT(ch);
        }
    }
    return start | (s->erq & s->hreq);
}

static unsigned edma_grppri(MPC5744PEDMAState *s, int group)
{
    return !!(s->cr & (group ? CR_GRP1PRI : CR_GRP0PRI));
}

/* Pick the next channel among @pending (22.3.1); -1 for none */
static int edma_arbitrate(MPC5744PEDMAState *s, uint32_t pending)
{
    uint16_t grp_pend[2] = { pending & 0xffff, pending >> 16 };
    int group, ch, best, i;

    if (!grp_pend[0]) {
        group = 1;
    } else if (!grp_pend[1]) {
        group = 0;
    } else if (s->cr & CR_ERGA) {
        /* Cycled through from high to low group number */
        group = s->rr_group ? 0 : 1;
    } else {
        if (edma_grppri(s, 0) == edma_grppri(s, 1)) {
            qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-edma: group priorities "
                          "not unique\n");
            edma_error(s, -1, ES_GPE);
            if (s->cr & CR_HALT) {
                return -1;
            }
        }
        group = edma_grppri(s, 1) > edma_grppri(s, 0);
    }
    s->rr_group = group;

    if (s->cr & CR_ERCA) {
        /* From high to low channel number, after the last one served */
        for (i = 1; i <= 16; i++) {
            ch = (s->rr_ch[group] - i) & 0xf;
            if (grp_pend[group] & BIT(ch)) {
                s->rr_ch[group] = ch;
                return group * 16 + ch;
            }
        }
        return -1;
    }

    /* Fixed: the priorities within the group must be unique */
    for (ch = 0; ch < 16; ch++) {
        for (i = ch + 1; i < 16; i++) {
            if ((s->dchpri[group * 16 + ch] & DCHPRI_CHPRI) ==
                (s->dchpri[group * 16 + i] & DCHPRI_CHPRI)) {
                qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-edma: channel "
                              "priorities of group %d not unique\n", group);
                edma_error(s, -1, ES_CPE);
                if (s->cr & CR_HALT) {
                    return -1;
                }
                goto checked;
            }
        }
    }
checked:
    best = -1;
    for (ch = 15; ch >= 0; ch--) {
        if ((grp_pend[group] & BIT(ch)) &&
            (best < 0 || (s->dchpri[group * 16 + ch] & DCHPRI_CHPRI) >
                         (s->dchpri[group * 16 + best] & DCHPRI_CHPRI))) {
            best = ch;
        }
    }
    return group * 16 + best;
}

static void edma_link(MPC5744PEDMAState *s, int ch)
{
    tcd_set_w(s, ch, TCD_CSR, tcd_w(s, ch, TCD_CSR) | CSR_START);
}

/* Scatter/gather: load the next TCD from DLAST_SGA (22.3.29) */
static bool edma_scatter_gather(MPC5744PEDMAState *s, int ch)
{
    uint32_t sga = tcd_l(s, ch, TCD_DLAST_SGA);
    uint8_t buf[MPC5744P_EDMA_TCD_SIZE];

    if (sga & 31) {
        edma_error(s, ch, ES_SGE);
        return false;
    }
    if (dma_memory_read(&s->dma_as, sga, buf, sizeof(buf),
                        MEMTXATTRS_UNSPECIFIED) != MEMTX_OK) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p-edma: bus error loading a TCD "
                      "at 0x%08" PRIx32 ": error not reported\n", sga);
        return false;
    }
    memcpy(s->tcd[ch], buf, sizeof(buf));
    return true;
}

/* One minor loop of @ch; true when it ran to its end without error */
static bool edma_service(MPC5744PEDMAState *s, int ch)
{
    uint16_t csr = tcd_w(s, ch, TCD_CSR);
    uint16_t attr = tcd_w(s, ch, TCD_ATTR);
    uint32_t saddr = tcd_l(s, ch, TCD_SADDR);
    uint32_t daddr = tcd_l(s, ch, TCD_DADDR);
    int16_t soff = tcd_w(s, ch, TCD_SOFF);
    int16_t doff = tcd_w(s, ch, TCD_DOFF);
    uint32_t word2 = tcd_l(s, ch, TCD_NBYTES);
    uint16_t citer = tcd_w(s, ch, TCD_CITER);
    uint16_t biter = tcd_w(s, ch, TCD_BITER);
    unsigned smod = extract32(attr, 11, 5);
    unsigned dmod = extract32(attr, 3, 5);
    unsigned ssz = edma_size(extract32(attr, 8, 3));
    unsigned dsz = edma_size(extract32(attr, 0, 3));
    uint16_t cmask = (citer & ITER_ELINK) ? 0x01ff : 0x7fff;
    uint32_t nbytes, done, es = 0;
    int32_t mloff = 0;
    uint8_t buf[64];
    unsigned fill = 0;
    unsigned count;

    /* Activation: START clears, ACTIVE sets, DONE clears (22.3.32) */
    csr = (csr & ~(CSR_START | CSR_DONE)) | CSR_ACTIVE;
    tcd_set_w(s, ch, TCD_CSR, csr);

    if ((s->cr & CR_EMLM) && (word2 & (NBYTES_SMLOE | NBYTES_DMLOE))) {
        nbytes = extract32(word2, 0, 10);
        mloff = sextract32(word2, 10, 20);
    } else if (s->cr & CR_EMLM) {
        nbytes = extract32(word2, 0, 30);
    } else {
        nbytes = word2;
    }

    if (!ssz || !dsz) {
        /* "A configuration error" (22.3.19), with no ES bit named */
        qemu_log_mask(LOG_UNIMP, "mpc5744p-edma: channel %d: reserved "
                      "SSIZE/DSIZE; recorded without an ES cause bit\n", ch);
        edma_error(s, ch, 0);
        return false;
    }
    if (nbytes == 0) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p-edma: channel %d: NBYTES = 0 "
                      "(4 GB minor loop) not modelled\n", ch);
        tcd_set_w(s, ch, TCD_CSR, csr & ~CSR_ACTIVE);
        return false;
    }

    /* Configuration errors, reported as the channel activates (22.4.2) */
    es |= (saddr % ssz) ? ES_SAE : 0;
    es |= (soff % (int)ssz) ? ES_SOE : 0;
    es |= (daddr % dsz) ? ES_DAE : 0;
    es |= (doff % (int)dsz) ? ES_DOE : 0;
    if ((nbytes % ssz) || (nbytes % dsz) || !(citer & cmask) ||
        ((citer ^ biter) & ITER_ELINK)) {
        es |= ES_NCE;
    }
    if (es) {
        edma_error(s, ch, es);
        return false;
    }

    /* The minor loop: SSIZE reads and DSIZE writes through a buffer */
    for (done = 0; done < nbytes; done += ssz) {
        if (dma_memory_read(&s->dma_as, saddr, buf + fill, ssz,
                            MEMTXATTRS_UNSPECIFIED) != MEMTX_OK) {
            es = ES_SBE;
            break;
        }
        saddr = edma_next(saddr, soff, smod);
        fill += ssz;
        while (fill >= dsz) {
            if (dma_memory_write(&s->dma_as, daddr, buf, dsz,
                                 MEMTXATTRS_UNSPECIFIED) != MEMTX_OK) {
                es = ES_DBE;
                break;
            }
            daddr = edma_next(daddr, doff, dmod);
            fill -= dsz;
            memmove(buf, buf + dsz, fill);
        }
        if (es) {
            break;
        }
    }
    if (es) {
        /* The TCD keeps the addresses at the fault (22.4.2) */
        tcd_set_l(s, ch, TCD_SADDR, saddr);
        tcd_set_l(s, ch, TCD_DADDR, daddr);
        edma_error(s, ch, es);
        return false;
    }

    count = (citer & cmask) - 1;
    csr &= ~CSR_ACTIVE;
    if (count) {
        /* Minor loop complete: offsets, then CITER (22.3.1, 22.3.26) */
        if (mloff) {
            if (word2 & NBYTES_SMLOE) {
                saddr += mloff;
            }
            if (word2 & NBYTES_DMLOE) {
                daddr += mloff;
            }
        }
        tcd_set_l(s, ch, TCD_SADDR, saddr);
        tcd_set_l(s, ch, TCD_DADDR, daddr);
        tcd_set_w(s, ch, TCD_CITER, (citer & ~cmask) | count);
        tcd_set_w(s, ch, TCD_CSR, csr);
        if ((csr & CSR_INTHALF) && count == ((biter & cmask) >> 1)) {
            s->intr |= BIT(ch);
        }
        if (citer & ITER_ELINK) {
            edma_link(s, ITER_LINKCH(citer));
        }
        return true;
    }

    /* Major loop complete */
    saddr += tcd_l(s, ch, TCD_SLAST);
    if (!(csr & CSR_ESG)) {
        daddr += tcd_l(s, ch, TCD_DLAST_SGA);
    }
    tcd_set_l(s, ch, TCD_SADDR, saddr);
    tcd_set_l(s, ch, TCD_DADDR, daddr);
    tcd_set_w(s, ch, TCD_CITER, biter);
    tcd_set_w(s, ch, TCD_CSR, csr | CSR_DONE);
    if ((csr & CSR_INTHALF) && ((biter & cmask) >> 1) == 0) {
        s->intr |= BIT(ch);
    }
    if (csr & CSR_INTMAJOR) {
        s->intr |= BIT(ch);
    }
    if (csr & CSR_DREQ) {
        s->erq &= ~BIT(ch);
    }
    if (csr & CSR_ESG) {
        if (!edma_scatter_gather(s, ch)) {
            return false;
        }
    }
    if (csr & CSR_MAJORELINK) {
        edma_link(s, CSR_MAJORLINKCH(csr));
    }
    return true;
}

static void edma_run(void *opaque)
{
    MPC5744PEDMAState *s = opaque;
    uint32_t pending;
    int n, ch;

    if (s->running) {
        return;
    }
    s->running = true;
    for (n = 0; n < EDMA_MINOR_LOOPS_PER_RUN; n++) {
        bool hw;

        if (s->cr & CR_HALT) {
            break;
        }
        pending = edma_pending(s);
        if (!pending) {
            break;
        }
        ch = edma_arbitrate(s, pending);
        if (ch < 0) {
            break;
        }
        hw = !(tcd_w(s, ch, TCD_CSR) & CSR_START);
        edma_service(s, ch);
        edma_update_irq(s);
        if (hw) {
            /* The source sees its request served (and may drop it) */
            qemu_irq_pulse(s->ack[ch]);
        }
    }
    s->running = false;
    if (n == EDMA_MINOR_LOOPS_PER_RUN && !(s->cr & CR_HALT) &&
        edma_pending(s)) {
        timer_mod(&s->timer,
                  qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + 1000);
    }
}

static void edma_timer_cb(void *opaque)
{
    edma_run(opaque);
}

static void edma_req_in(void *opaque, int n, int level)
{
    MPC5744PEDMAState *s = opaque;

    s->hreq = deposit32(s->hreq, n, 1, !!level);
    if (level && (s->erq & BIT(n))) {
        edma_kick(s);
    }
}

static uint32_t edma_read32(MPC5744PEDMAState *s, hwaddr reg)
{
    switch (reg) {
    case A_CR:
        return s->cr;
    case A_ES:
        return s->es;
    case A_ERQ:
        return s->erq;
    case A_EEI:
        return s->eei;
    case A_SET_CLR0:
    case A_SET_CLR1:
        return 0;
    case A_INT:
        return s->intr;
    case A_ERR:
        return s->err;
    case A_HRS:
        return s->hreq & s->erq;
    }
    g_assert_not_reached();
}

/* One byte of the set/clear registers at 0x18-0x1F */
static void edma_set_clear(MPC5744PEDMAState *s, hwaddr addr, uint8_t v)
{
    uint32_t bits = (v & SC_ALL) ? UINT32_MAX : BIT(v & SC_CH);
    int ch;

    if (v & SC_NOP) {
        return;
    }
    switch (addr) {
    case 0x18:  /* SERQ */
        s->erq |= bits;
        break;
    case 0x19:  /* CERQ */
        s->erq &= ~bits;
        break;
    case 0x1A:  /* SEEI */
        s->eei |= bits;
        break;
    case 0x1B:  /* CEEI */
        s->eei &= ~bits;
        break;
    case 0x1C:  /* CINT */
        s->intr &= ~bits;
        break;
    case 0x1D:  /* CERR */
        s->err &= ~bits;
        if (!s->err) {
            s->es &= ~ES_VLD;
        }
        break;
    case 0x1E:  /* SSRT */
    case 0x1F:  /* CDNE */
        for (ch = 0; ch < MPC5744P_EDMA_NUM_CH; ch++) {
            uint16_t csr = tcd_w(s, ch, TCD_CSR);

            if (bits & BIT(ch)) {
                csr = addr == 0x1E ? csr | CSR_START : csr & ~CSR_DONE;
                tcd_set_w(s, ch, TCD_CSR, csr);
            }
        }
        break;
    }
}

static void edma_write32(MPC5744PEDMAState *s, hwaddr reg, uint32_t val,
                         uint32_t mask)
{
    int i;

    switch (reg) {
    case A_CR:
        val = (s->cr & ~mask) | (val & mask);
        if (val & CR_EDBG) {
            qemu_log_mask(LOG_UNIMP, "mpc5744p-edma: CR[EDBG] debug stall "
                          "not modelled\n");
        }
        /* CX/ECX: no channel is ever executing here; they clear at once */
        s->cr = val & CR_RW;
        break;
    case A_ES:
    case A_HRS:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-edma: write to read-only "
                      "register 0x%" HWADDR_PRIx "\n", reg);
        break;
    case A_ERQ:
        s->erq = (s->erq & ~mask) | (val & mask);
        break;
    case A_EEI:
        s->eei = (s->eei & ~mask) | (val & mask);
        break;
    case A_SET_CLR0:
    case A_SET_CLR1:
        for (i = 0; i < 4; i++) {
            if (mask & (0xff000000u >> (8 * i))) {
                edma_set_clear(s, reg + i, val >> (24 - 8 * i));
            }
        }
        break;
    case A_INT:
        s->intr &= ~(val & mask);
        break;
    case A_ERR:
        s->err &= ~(val & mask);
        if (!s->err) {
            s->es &= ~ES_VLD;
        }
        break;
    default:
        g_assert_not_reached();
    }
    edma_update_irq(s);
    edma_kick(s);
}

static bool edma_reg32_valid(hwaddr reg)
{
    switch (reg) {
    case A_CR:
    case A_ES:
    case A_ERQ:
    case A_EEI:
    case A_SET_CLR0:
    case A_SET_CLR1:
    case A_INT:
    case A_ERR:
    case A_HRS:
        return true;
    }
    return false;
}

static uint8_t edma_read_byte(MPC5744PEDMAState *s, hwaddr addr)
{
    if (addr >= A_TCD) {
        return s->tcd[(addr - A_TCD) / 32][(addr - A_TCD) % 32];
    }
    if (addr >= A_DCHMID) {
        return s->dchmid[addr - A_DCHMID];
    }
    /* DCHPRIn[GRPPRI] reads the group's priority from CR */
    return (s->dchpri[addr - A_DCHPRI] & ~DCHPRI_GRPPRI) |
           (edma_grppri(s, (addr - A_DCHPRI) / 16) << 4);
}

static void edma_write_tcd(MPC5744PEDMAState *s, hwaddr addr, uint64_t val,
                           unsigned size, MemTxAttrs attrs)
{
    unsigned ch = (addr - A_TCD) / 32;
    unsigned off = (addr - A_TCD) % 32;
    uint16_t old_csr = tcd_w(s, ch, TCD_CSR);
    unsigned i;

    for (i = 0; i < size; i++) {
        s->tcd[ch][off + i] = val >> (8 * (size - 1 - i));
    }
    if (off + size > TCD_CSR) {
        uint16_t csr = tcd_w(s, ch, TCD_CSR);

        /* ACTIVE belongs to the engine */
        csr = (csr & ~CSR_ACTIVE) | (old_csr & CSR_ACTIVE);
        /* MAJORELINK and ESG are forced to 0 while DONE is set */
        if (old_csr & CSR_DONE) {
            csr &= ~(CSR_MAJORELINK | CSR_ESG);
        }
        tcd_set_w(s, ch, TCD_CSR, csr);
        /* The writer's protection level (22.3.17) */
        if (off + size > TCD_CSR + 1) {
            s->dchmid[ch] = (s->dchmid[ch] & ~DCHMID_PAL) |
                            (attrs.user ? 0 : DCHMID_PAL);
        }
        if (csr & CSR_START) {
            edma_kick(s);
        }
    }
}

static MemTxResult edma_read(void *opaque, hwaddr addr, uint64_t *data,
                             unsigned size, MemTxAttrs attrs)
{
    MPC5744PEDMAState *s = opaque;
    hwaddr reg = addr & ~3;
    uint64_t val = 0;
    unsigned i;

    if (addr < A_DCHPRI) {
        if (!edma_reg32_valid(reg)) {
            goto bad;
        }
        val = edma_read32(s, reg);
        val >>= 8 * (4 - size - (addr & 3));
        *data = val & MAKE_64BIT_MASK(0, size * 8);
        return MEMTX_OK;
    }
    if ((addr >= A_DCHPRI + MPC5744P_EDMA_NUM_CH && addr < A_DCHMID) ||
        (addr >= A_DCHMID + MPC5744P_EDMA_NUM_CH && addr < A_TCD) ||
        addr >= A_TCD_END) {
        goto bad;
    }
    for (i = 0; i < size; i++) {
        val = (val << 8) | edma_read_byte(s, addr + i);
    }
    *data = val;
    return MEMTX_OK;

bad:
    qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-edma: read of reserved offset "
                  "0x%" HWADDR_PRIx "\n", addr);
    return MEMTX_ERROR;
}

static MemTxResult edma_write(void *opaque, hwaddr addr, uint64_t val,
                              unsigned size, MemTxAttrs attrs)
{
    MPC5744PEDMAState *s = opaque;
    hwaddr reg = addr & ~3;
    unsigned i;

    if (addr < A_DCHPRI) {
        unsigned shift = 8 * (4 - size - (addr & 3));

        if (!edma_reg32_valid(reg)) {
            goto bad;
        }
        edma_write32(s, reg, val << shift,
                     MAKE_64BIT_MASK(0, size * 8) << shift);
        return MEMTX_OK;
    }
    if (addr >= A_TCD && addr < A_TCD_END) {
        edma_write_tcd(s, addr, val, size, attrs);
        return MEMTX_OK;
    }
    for (i = 0; i < size; i++) {
        hwaddr a = addr + i;
        uint8_t v = val >> (8 * (size - 1 - i));

        if (a >= A_DCHPRI && a < A_DCHPRI + MPC5744P_EDMA_NUM_CH) {
            s->dchpri[a - A_DCHPRI] = v & ~DCHPRI_GRPPRI;
        } else if (a >= A_DCHMID && a < A_DCHMID + MPC5744P_EDMA_NUM_CH) {
            if (v & DCHMID_EMI) {
                qemu_log_mask(LOG_UNIMP, "mpc5744p-edma: master ID "
                              "replication (DCHMID[EMI]) not modelled\n");
            }
            s->dchmid[a - A_DCHMID] = (s->dchmid[a - A_DCHMID] &
                                       ~DCHMID_EMI) | (v & DCHMID_EMI);
        } else {
            goto bad;
        }
    }
    return MEMTX_OK;

bad:
    qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-edma: write of reserved offset "
                  "0x%" HWADDR_PRIx "\n", addr);
    return MEMTX_ERROR;
}

static const MemoryRegionOps edma_ops = {
    .read_with_attrs = edma_read,
    .write_with_attrs = edma_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void edma_reset_hold(Object *obj, ResetType type)
{
    MPC5744PEDMAState *s = MPC5744P_EDMA(obj);
    int ch;

    timer_del(&s->timer);
    s->cr = CR_RESET;
    s->es = 0;
    s->erq = 0;
    s->eei = 0;
    s->intr = 0;
    s->err = 0;
    s->rr_group = 0;
    s->rr_ch[0] = s->rr_ch[1] = 0;
    for (ch = 0; ch < MPC5744P_EDMA_NUM_CH; ch++) {
        /* CHPRI resets to the channel number within its group */
        s->dchpri[ch] = ch & DCHPRI_CHPRI;
        s->dchmid[ch] = 0;
    }
    memset(s->tcd, 0, sizeof(s->tcd));
}

static void edma_reset_exit(Object *obj, ResetType type)
{
    edma_update_irq(MPC5744P_EDMA(obj));
}

static void edma_init(Object *obj)
{
    MPC5744PEDMAState *s = MPC5744P_EDMA(obj);
    DeviceState *dev = DEVICE(obj);
    int i;

    memory_region_init_io(&s->mmio, obj, &edma_ops, s, TYPE_MPC5744P_EDMA,
                          MPC5744P_EDMA_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    for (i = 0; i < MPC5744P_EDMA_NUM_CH; i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq[i]);
    }
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq_err);
    qdev_init_gpio_in_named(dev, edma_req_in, MPC5744P_EDMA_DMA_REQ,
                            MPC5744P_EDMA_NUM_CH);
    qdev_init_gpio_out_named(dev, s->ack, MPC5744P_EDMA_DMA_ACK,
                             MPC5744P_EDMA_NUM_CH);
    timer_init_ns(&s->timer, QEMU_CLOCK_VIRTUAL, edma_timer_cb, s);
}

static void edma_realize(DeviceState *dev, Error **errp)
{
    MPC5744PEDMAState *s = MPC5744P_EDMA(dev);

    if (!s->dma_mr) {
        error_setg(errp, "the dma-mr link is not set");
        return;
    }
    address_space_init(&s->dma_as, s->dma_mr, "mpc5744p-edma");
    s->bh = qemu_bh_new_guarded(edma_run, s, &dev->mem_reentrancy_guard);
}

static const Property edma_properties[] = {
    DEFINE_PROP_LINK("dma-mr", MPC5744PEDMAState, dma_mr,
                     TYPE_MEMORY_REGION, MemoryRegion *),
};

static int edma_post_load(void *opaque, int version_id)
{
    edma_kick(opaque);
    return 0;
}

static const VMStateDescription vmstate_edma = {
    .name = TYPE_MPC5744P_EDMA,
    .version_id = 1,
    .minimum_version_id = 1,
    .post_load = edma_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(cr, MPC5744PEDMAState),
        VMSTATE_UINT32(es, MPC5744PEDMAState),
        VMSTATE_UINT32(erq, MPC5744PEDMAState),
        VMSTATE_UINT32(eei, MPC5744PEDMAState),
        VMSTATE_UINT32(intr, MPC5744PEDMAState),
        VMSTATE_UINT32(err, MPC5744PEDMAState),
        VMSTATE_UINT32(hreq, MPC5744PEDMAState),
        VMSTATE_UINT8_ARRAY(dchpri, MPC5744PEDMAState, MPC5744P_EDMA_NUM_CH),
        VMSTATE_UINT8_ARRAY(dchmid, MPC5744PEDMAState, MPC5744P_EDMA_NUM_CH),
        VMSTATE_UINT8_2DARRAY(tcd, MPC5744PEDMAState, MPC5744P_EDMA_NUM_CH,
                              MPC5744P_EDMA_TCD_SIZE),
        VMSTATE_UINT8(rr_group, MPC5744PEDMAState),
        VMSTATE_UINT8_ARRAY(rr_ch, MPC5744PEDMAState, 2),
        VMSTATE_TIMER(timer, MPC5744PEDMAState),
        VMSTATE_END_OF_LIST()
    },
};

static void edma_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);
    ResettableClass *rc = RESETTABLE_CLASS(oc);

    dc->desc = "MPC5744P eDMA (e200 fork)";
    dc->realize = edma_realize;
    dc->vmsd = &vmstate_edma;
    rc->phases.hold = edma_reset_hold;
    rc->phases.exit = edma_reset_exit;
    device_class_set_props(dc, edma_properties);
}

static const TypeInfo edma_info = {
    .name = TYPE_MPC5744P_EDMA,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PEDMAState),
    .instance_init = edma_init,
    .class_init = edma_class_init,
};

static void edma_register_types(void)
{
    type_register_static(&edma_info);
}

type_init(edma_register_types)
