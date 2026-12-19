/*
 * MPC5744P platform configuration registers: PFLASH, PRAMC, PCM,
 * PBRIDGE_0/1 and XBAR
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q6 (fidelity R).
 *
 * Reference: reference/MPC5744PRM.pdf, Rev. 6, 06/2016:
 *   PFLASH   31.4 (memory map and 31.4.1-31.4.8)
 *   PRAMC    30.2.1
 *   PCM      7.3.1-7.3.3
 *   PBRIDGE  19.2.1-19.2.3; reset values from Table 7-15, PBRIDGE_0 is
 *            "PBRIDGE A" and PBRIDGE_1 "PBRIDGE B" (Tables 7-13/7-14)
 *   XBAR     17.2.1-17.2.2; slave ports 1, 3 and 6 are not connected and
 *            have no PRS/CRS (7.4.3.2), PRS resets to 0x03200010 and
 *            CRS to 0 (7.4.3.3), the masters are M0, M1, M5 and M6
 *            (Figure 7-1)
 *
 * These modules set up arbitration, prefetching, wait states, bus
 * gaskets and access protection: things that change timing or that
 * QEMU's bus does not check. They are register files: each register
 * keeps its reset value, its writable fields take what is written and
 * its read-only fields (named or reserved) stay as they reset. Fields
 * described only as "reserved", without saying they are read-only,
 * are treated as read-only as well.
 *
 * Behaviour that the manual gives and that is modelled:
 *   - XBAR: 32-bit accesses only, and an access to a location with no
 *     register, of any size, ends in a bus error (17.2). Once CRSn[RO]
 *     is set, writes to PRSn and CRSn are bus errors and change nothing
 *     until a reset. A PRSn write that gives a master a priority above 3
 *     (fewer than five masters) or gives two masters the same priority
 *     is a bus error and leaves PRSn as it was (17.2.1).
 *   - PFLASH: PFCR3[BFEN_LOCK] makes PFCR1[P0_BFEN] read-only (31.4.2;
 *     the manual says PFCR2, which this chip does not have). A write to
 *     any word of calibration remap descriptor n clears PFCRDE[CRDnEN]
 *     (31.4.6-31.4.8).
 *
 * Not modelled, and logged as LOG_UNIMP when software changes them:
 * PBRIDGE access control (MPRA, PACR, OPACR), PFLASH access protection
 * (PFAPR) and calibration remapping (PFCRCR[GRMEN] with a valid
 * descriptor). The check of a descriptor's logical start address
 * (31.4.6) is not modelled either: every address is accepted. The
 * supervisor-mode-only rule of these registers is not checked.
 *
 * Other offsets of the PFLASH, PRAMC, PCM and PBRIDGE slots read as
 * zero and ignore writes, logged as guest errors.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/bitops.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/misc/mpc5744p_platform.h"
#include "migration/vmstate.h"
#include "trace.h"

typedef enum {
    PLATFORM_PFLASH,
    PLATFORM_PRAMC,
    PLATFORM_PCM,
    PLATFORM_PBRIDGE,
    PLATFORM_XBAR,
} PlatformKind;

typedef struct {
    hwaddr addr;
    uint32_t reset;
    uint32_t rw;            /* bits that keep a written value */
} PlatformReg;

struct MPC5744PPlatformClass {
    SysBusDeviceClass parent_class;

    PlatformKind kind;
    const char *name;
    const PlatformReg *regs;
    int nregs;
};

typedef struct {
    PlatformKind kind;
    const char *name;
    const PlatformReg *regs;
    int nregs;
} PlatformInfo;

/* PFLASH (31.4) */
#define A_PFCR1         0x000
#define A_PFCR3         0x008
#define A_PFAPR         0x00C
#define A_PFCRCR        0x010
#define A_PFCRDE        0x014
#define A_PFCRD(n)      (0x100 + 0x10 * (n))
#define PFCR1_P0_BFEN   0x00000001
#define PFCR3_BFEN_LOCK 0x00010000
#define PFCRCR_GRMEN    0x00000001
#define PFLASH_NUM_CRD  8

static const PlatformReg pflash_regs[] = {
    { A_PFCR1,  0x00000601, 0xFFFFEF57 },
    { A_PFCR3,  0x00000000, 0xC0010000 },
    { A_PFAPR,  0xFFFFFFFF, 0xFFFFFFFF },
    { A_PFCRCR, 0x00000000, 0x00000111 },
    { A_PFCRDE, 0x00000000, 0xFF000000 },
    { A_PFCRD(0) + 0, 0, 0xFFFFFFF0 },
    { A_PFCRD(0) + 4, 0, 0xFFFFFFF0 },
    { A_PFCRD(0) + 8, 0, 0xFFFF001F },
    { A_PFCRD(1) + 0, 0, 0xFFFFFFF0 },
    { A_PFCRD(1) + 4, 0, 0xFFFFFFF0 },
    { A_PFCRD(1) + 8, 0, 0xFFFF001F },
    { A_PFCRD(2) + 0, 0, 0xFFFFFFF0 },
    { A_PFCRD(2) + 4, 0, 0xFFFFFFF0 },
    { A_PFCRD(2) + 8, 0, 0xFFFF001F },
    { A_PFCRD(3) + 0, 0, 0xFFFFFFF0 },
    { A_PFCRD(3) + 4, 0, 0xFFFFFFF0 },
    { A_PFCRD(3) + 8, 0, 0xFFFF001F },
    { A_PFCRD(4) + 0, 0, 0xFFFFFFF0 },
    { A_PFCRD(4) + 4, 0, 0xFFFFFFF0 },
    { A_PFCRD(4) + 8, 0, 0xFFFF001F },
    { A_PFCRD(5) + 0, 0, 0xFFFFFFF0 },
    { A_PFCRD(5) + 4, 0, 0xFFFFFFF0 },
    { A_PFCRD(5) + 8, 0, 0xFFFF001F },
    { A_PFCRD(6) + 0, 0, 0xFFFFFFF0 },
    { A_PFCRD(6) + 4, 0, 0xFFFFFFF0 },
    { A_PFCRD(6) + 8, 0, 0xFFFF001F },
    { A_PFCRD(7) + 0, 0, 0xFFFFFFF0 },
    { A_PFCRD(7) + 4, 0, 0xFFFFFFF0 },
    { A_PFCRD(7) + 8, 0, 0xFFFF001F },
};

/* PRAMC_PRCR1 (30.2.1): PRI, P1_BO_DIS, P0_BO_DIS, FT_DIS */
static const PlatformReg pramc_regs[] = {
    { 0x000, 0x00000200, 0x000003C1 },
};

/* PCM_IAHB_BE1-3 (7.3.1-7.3.3) */
static const PlatformReg pcm_regs[] = {
    { 0x004, 0x00070707, 0x00030000 },
    { 0x008, 0x00070707, 0x00000300 },
    { 0x00C, 0x00000707, 0x00000707 },
};

/*
 * PBRIDGE (19.2, Table 7-15). MPRA has fields for masters 0, 2, 3, 4
 * and 5; each PACR and OPACR nibble has SP, WP and TP. There is no
 * PACRE at 0x110.
 */
#define A_MPRA          0x000
#define MPRA_RW         0x70777700
#define PACR_RW         0x77777777
#define OPACR_RESET     0x44444444

static const PlatformReg pbridge_a_regs[] = {
    { A_MPRA, 0x70000000, MPRA_RW },
    { 0x100, 0x54004040, PACR_RW },
    { 0x104, 0x40444400, PACR_RW },
    { 0x108, 0x40004000, PACR_RW },
    { 0x10C, 0x00400004, PACR_RW },
    { 0x114, 0x40004000, PACR_RW },
    { 0x118, 0x00000000, PACR_RW },
    { 0x11C, 0x00000000, PACR_RW },
    { 0x140, OPACR_RESET, PACR_RW },
    { 0x144, OPACR_RESET, PACR_RW },
    { 0x148, OPACR_RESET, PACR_RW },
    { 0x14C, OPACR_RESET, PACR_RW },
    { 0x150, OPACR_RESET, PACR_RW },
    { 0x154, OPACR_RESET, PACR_RW },
    { 0x158, OPACR_RESET, PACR_RW },
    { 0x15C, OPACR_RESET, PACR_RW },
    { 0x160, OPACR_RESET, PACR_RW },
    { 0x164, OPACR_RESET, PACR_RW },
    { 0x168, OPACR_RESET, PACR_RW },
    { 0x16C, OPACR_RESET, PACR_RW },
    { 0x170, OPACR_RESET, PACR_RW },
    { 0x174, OPACR_RESET, PACR_RW },
    { 0x178, OPACR_RESET, PACR_RW },
    { 0x17C, OPACR_RESET, PACR_RW },
    { 0x180, OPACR_RESET, PACR_RW },
    { 0x184, OPACR_RESET, PACR_RW },
    { 0x188, OPACR_RESET, PACR_RW },
    { 0x18C, OPACR_RESET, PACR_RW },
    { 0x190, OPACR_RESET, PACR_RW },
    { 0x194, OPACR_RESET, PACR_RW },
    { 0x198, OPACR_RESET, PACR_RW },
    { 0x19C, OPACR_RESET, PACR_RW },
    { 0x1A0, OPACR_RESET, PACR_RW },
    { 0x1A4, OPACR_RESET, PACR_RW },
    { 0x1A8, OPACR_RESET, PACR_RW },
    { 0x1AC, OPACR_RESET, PACR_RW },
    { 0x1B0, OPACR_RESET, PACR_RW },
    { 0x1B4, OPACR_RESET, PACR_RW },
    { 0x1B8, OPACR_RESET, PACR_RW },
    { 0x1BC, OPACR_RESET, PACR_RW },
};

static const PlatformReg pbridge_b_regs[] = {
    { A_MPRA, 0x70000000, MPRA_RW },
    { 0x100, 0x50000000, PACR_RW },
    { 0x104, 0x00000000, PACR_RW },
    { 0x108, 0x00000000, PACR_RW },
    { 0x10C, 0x00000000, PACR_RW },
    { 0x114, 0x00000000, PACR_RW },
    { 0x118, 0x00000000, PACR_RW },
    { 0x11C, 0x00000000, PACR_RW },
    { 0x140, OPACR_RESET, PACR_RW },
    { 0x144, OPACR_RESET, PACR_RW },
    { 0x148, OPACR_RESET, PACR_RW },
    { 0x14C, OPACR_RESET, PACR_RW },
    { 0x150, OPACR_RESET, PACR_RW },
    { 0x154, OPACR_RESET, PACR_RW },
    { 0x158, OPACR_RESET, PACR_RW },
    { 0x15C, OPACR_RESET, PACR_RW },
    { 0x160, OPACR_RESET, PACR_RW },
    { 0x164, OPACR_RESET, PACR_RW },
    { 0x168, OPACR_RESET, PACR_RW },
    { 0x16C, OPACR_RESET, PACR_RW },
    { 0x170, OPACR_RESET, PACR_RW },
    { 0x174, OPACR_RESET, PACR_RW },
    { 0x178, OPACR_RESET, PACR_RW },
    { 0x17C, OPACR_RESET, PACR_RW },
    { 0x180, OPACR_RESET, PACR_RW },
    { 0x184, OPACR_RESET, PACR_RW },
    { 0x188, OPACR_RESET, PACR_RW },
    { 0x18C, OPACR_RESET, PACR_RW },
    { 0x190, OPACR_RESET, PACR_RW },
    { 0x194, OPACR_RESET, PACR_RW },
    { 0x198, OPACR_RESET, PACR_RW },
    { 0x19C, OPACR_RESET, PACR_RW },
    { 0x1A0, OPACR_RESET, PACR_RW },
    { 0x1A4, OPACR_RESET, PACR_RW },
    { 0x1A8, OPACR_RESET, PACR_RW },
    { 0x1AC, OPACR_RESET, PACR_RW },
    { 0x1B0, OPACR_RESET, PACR_RW },
    { 0x1B4, OPACR_RESET, PACR_RW },
    { 0x1B8, OPACR_RESET, PACR_RW },
    { 0x1BC, OPACR_RESET, PACR_RW },
};

/* XBAR (17.2, 7.4.3) */
#define XBAR_PRS(n)     (0x100 * (n))
#define XBAR_CRS(n)     (0x100 * (n) + 0x10)
#define PRS_RESET       0x03200010
#define PRS_RW          0x07700077
#define CRS_RW          0xC0630337
#define CRS_RO          0x80000000
#define XBAR_MAX_PRIO   3

static const PlatformReg xbar_regs[] = {
    { XBAR_PRS(0), PRS_RESET, PRS_RW },
    { XBAR_CRS(0), 0, CRS_RW },
    { XBAR_PRS(2), PRS_RESET, PRS_RW },
    { XBAR_CRS(2), 0, CRS_RW },
    { XBAR_PRS(4), PRS_RESET, PRS_RW },
    { XBAR_CRS(4), 0, CRS_RW },
    { XBAR_PRS(5), PRS_RESET, PRS_RW },
    { XBAR_CRS(5), 0, CRS_RW },
    { XBAR_PRS(7), PRS_RESET, PRS_RW },
    { XBAR_CRS(7), 0, CRS_RW },
};

/* The priority fields of the masters present: M0, M1, M5 and M6 */
static const int xbar_master_shift[] = { 0, 4, 20, 24 };

static const PlatformReg *platform_find(MPC5744PPlatformClass *pc,
                                        hwaddr addr)
{
    int i;

    for (i = 0; i < pc->nregs; i++) {
        if (pc->regs[i].addr == addr) {
            return &pc->regs[i];
        }
    }
    return NULL;
}

static bool xbar_prs_valid(uint32_t val)
{
    unsigned seen = 0;
    int i;

    for (i = 0; i < ARRAY_SIZE(xbar_master_shift); i++) {
        unsigned prio = extract32(val, xbar_master_shift[i], 3);

        if (prio > XBAR_MAX_PRIO || (seen & BIT(prio))) {
            return false;
        }
        seen |= BIT(prio);
    }
    return true;
}

/* Check a write to XBAR; false makes it a bus error */
static bool xbar_write_ok(MPC5744PPlatformState *s, hwaddr addr,
                          uint32_t val)
{
    hwaddr slave = addr & ~0xFF;

    if (s->regs[(slave + 0x10) / 4] & CRS_RO) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-xbar: slave port %d is "
                      "read-only (CRS[RO])\n", (int)(slave >> 8));
        return false;
    }
    if (!(addr & 0x10) && !xbar_prs_valid(val)) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-xbar: PRS%d 0x%08" PRIx32
                      " gives a master an invalid or shared priority\n",
                      (int)(slave >> 8), val);
        return false;
    }
    return true;
}

static void pflash_written(MPC5744PPlatformState *s, hwaddr addr,
                           uint32_t old)
{
    uint32_t *de = &s->regs[A_PFCRDE / 4];

    if (addr >= A_PFCRD(0) && addr < A_PFCRD(PFLASH_NUM_CRD)) {
        *de &= ~(0x80000000u >> ((addr - A_PFCRD(0)) / 0x10));
    }
    if (addr == A_PFCR1 && (s->regs[A_PFCR3 / 4] & PFCR3_BFEN_LOCK)) {
        s->regs[A_PFCR1 / 4] = (s->regs[A_PFCR1 / 4] & ~PFCR1_P0_BFEN) |
                               (old & PFCR1_P0_BFEN);
    }
    if (addr == A_PFAPR && s->regs[A_PFAPR / 4] != old) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p-pflash: PFAPR access "
                      "protection is not enforced\n");
    }
    if ((addr == A_PFCRCR || addr == A_PFCRDE) &&
        (s->regs[A_PFCRCR / 4] & PFCRCR_GRMEN) && *de) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p-pflash: calibration remapping "
                      "is not modelled\n");
    }
}

static MemTxResult platform_read(void *opaque, hwaddr addr, uint64_t *data,
                                 unsigned size, MemTxAttrs attrs)
{
    MPC5744PPlatformState *s = opaque;
    MPC5744PPlatformClass *pc = MPC5744P_PLATFORM_REGS_GET_CLASS(s);
    const PlatformReg *r = platform_find(pc, addr & ~3);
    uint32_t val = 0;

    if (pc->kind == PLATFORM_XBAR && (size != 4 || !r)) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: bus error reading offset 0x%"
                      HWADDR_PRIx " size %u\n", pc->name, addr, size);
        return MEMTX_ERROR;
    }
    if (r) {
        val = s->regs[r->addr / 4];
    } else {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: read of reserved offset 0x%"
                      HWADDR_PRIx "\n", pc->name, addr);
    }
    *data = extract32(val, (4 - size - (addr & 3)) * 8, size * 8);
    trace_mpc5744p_platform_read(pc->name, addr, *data, size);
    return MEMTX_OK;
}

static MemTxResult platform_write(void *opaque, hwaddr addr, uint64_t data,
                                  unsigned size, MemTxAttrs attrs)
{
    MPC5744PPlatformState *s = opaque;
    MPC5744PPlatformClass *pc = MPC5744P_PLATFORM_REGS_GET_CLASS(s);
    const PlatformReg *r = platform_find(pc, addr & ~3);
    uint32_t bytes, val, old, *reg;

    trace_mpc5744p_platform_write(pc->name, addr, data, size);
    if (pc->kind == PLATFORM_XBAR && (size != 4 || !r)) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: bus error writing offset 0x%"
                      HWADDR_PRIx " size %u\n", pc->name, addr, size);
        return MEMTX_ERROR;
    }
    if (!r) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: write to reserved offset 0x%"
                      HWADDR_PRIx "\n", pc->name, addr);
        return MEMTX_OK;
    }
    reg = &s->regs[r->addr / 4];
    old = *reg;
    bytes = deposit32(0, (4 - size - (addr & 3)) * 8, size * 8, ~0u);
    val = deposit32(old, (4 - size - (addr & 3)) * 8, size * 8, data);
    if (pc->kind == PLATFORM_XBAR && !xbar_write_ok(s, r->addr, val)) {
        return MEMTX_ERROR;
    }
    *reg = (old & ~(bytes & r->rw)) | (val & bytes & r->rw);

    switch (pc->kind) {
    case PLATFORM_PFLASH:
        pflash_written(s, r->addr, old);
        break;
    case PLATFORM_PBRIDGE:
        if (*reg != old) {
            qemu_log_mask(LOG_UNIMP, "%s: access control is not enforced "
                          "(offset 0x%03" HWADDR_PRIx ")\n", pc->name,
                          r->addr);
        }
        break;
    default:
        break;
    }
    return MEMTX_OK;
}

static const MemoryRegionOps platform_ops = {
    .read_with_attrs = platform_read,
    .write_with_attrs = platform_write,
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

static void platform_reset_hold(Object *obj, ResetType type)
{
    MPC5744PPlatformState *s = MPC5744P_PLATFORM_REGS(obj);
    MPC5744PPlatformClass *pc = MPC5744P_PLATFORM_REGS_GET_CLASS(s);
    int i;

    memset(s->regs, 0, sizeof(s->regs));
    for (i = 0; i < pc->nregs; i++) {
        s->regs[pc->regs[i].addr / 4] = pc->regs[i].reset;
    }
}

static void platform_init(Object *obj)
{
    MPC5744PPlatformState *s = MPC5744P_PLATFORM_REGS(obj);
    MPC5744PPlatformClass *pc = MPC5744P_PLATFORM_REGS_GET_CLASS(s);

    memory_region_init_io(&s->mmio, obj, &platform_ops, s, pc->name,
                          MPC5744P_PLATFORM_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
}

static const VMStateDescription vmstate_platform = {
    .name = TYPE_MPC5744P_PLATFORM_REGS,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(regs, MPC5744PPlatformState,
                             MPC5744P_PLATFORM_REGS_SIZE / 4),
        VMSTATE_END_OF_LIST()
    },
};

static void platform_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->vmsd = &vmstate_platform;
    rc->phases.hold = platform_reset_hold;
}

static void platform_subclass_init(ObjectClass *klass, const void *data)
{
    MPC5744PPlatformClass *pc = MPC5744P_PLATFORM_REGS_CLASS(klass);
    const PlatformInfo *info = data;
    DeviceClass *dc = DEVICE_CLASS(klass);

    pc->kind = info->kind;
    pc->name = info->name;
    pc->regs = info->regs;
    pc->nregs = info->nregs;
    dc->desc = info->name;
}

#define PLATFORM_INFO(k, n, r) \
    { .kind = (k), .name = (n), .regs = (r), .nregs = ARRAY_SIZE(r) }

static const PlatformInfo pflash_info =
    PLATFORM_INFO(PLATFORM_PFLASH, TYPE_MPC5744P_PFLASH_REGS, pflash_regs);
static const PlatformInfo pramc_info =
    PLATFORM_INFO(PLATFORM_PRAMC, TYPE_MPC5744P_PRAMC, pramc_regs);
static const PlatformInfo pcm_info =
    PLATFORM_INFO(PLATFORM_PCM, TYPE_MPC5744P_PCM, pcm_regs);
static const PlatformInfo pbridge_a_info =
    PLATFORM_INFO(PLATFORM_PBRIDGE, TYPE_MPC5744P_PBRIDGE_A, pbridge_a_regs);
static const PlatformInfo pbridge_b_info =
    PLATFORM_INFO(PLATFORM_PBRIDGE, TYPE_MPC5744P_PBRIDGE_B, pbridge_b_regs);
static const PlatformInfo xbar_info =
    PLATFORM_INFO(PLATFORM_XBAR, TYPE_MPC5744P_XBAR, xbar_regs);

#define PLATFORM_TYPE(info) {                       \
        .name = (info).name,                        \
        .parent = TYPE_MPC5744P_PLATFORM_REGS,      \
        .class_init = platform_subclass_init,       \
        .class_data = &(info),                      \
    }

static const TypeInfo platform_types[] = {
    {
        .name = TYPE_MPC5744P_PLATFORM_REGS,
        .parent = TYPE_SYS_BUS_DEVICE,
        .instance_size = sizeof(MPC5744PPlatformState),
        .instance_init = platform_init,
        .class_size = sizeof(MPC5744PPlatformClass),
        .class_init = platform_class_init,
        .abstract = true,
    },
    PLATFORM_TYPE(pflash_info),
    PLATFORM_TYPE(pramc_info),
    PLATFORM_TYPE(pcm_info),
    PLATFORM_TYPE(pbridge_a_info),
    PLATFORM_TYPE(pbridge_b_info),
    PLATFORM_TYPE(xbar_info),
};

DEFINE_TYPES(platform_types)
