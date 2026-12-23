/*
 * MPC5744P Memory Error Management Unit (MEMU)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * Registers (MPC5744PRM 68.6; 8, 16 and 32-bit accesses):
 *   0x000 CTRL                  SWR: clears ERR_FLAG and OFLWn (68.6.2)
 *   0x004 ERR_FLAG        w1c   CE, UCE, CEO, UCO, EBO per block (68.6.3)
 *   0x00C DEBUG                 force the flags towards the FCCU (68.6.4)
 *   0x020 SYS_RAM_CERR_STS/ADDRn, n = 0..9           (68.6.5, 68.6.6)
 *   0x070 SYS_RAM_UNCERR_STS, 0x074 _ADDR            (68.6.7, 68.6.8)
 *   0x078 SYS_RAM_OFLW0..2 w1c                       (68.6.9)
 *   0x620 PERIPH_RAM_CERR_STS/ADDRn, n = 0..1        (68.6.10, 68.6.11)
 *   0x630 PERIPH_RAM_UNCERR_STS, 0x634 _ADDR         (68.6.12, 68.6.13)
 *   0x638 PERIPH_RAM_OFLW0 w1c                       (68.6.14)
 *   0xC20 FLASH_CERR_STS/ADDRn, n = 0..19            (68.6.15, 68.6.16)
 *   0xCC0 FLASH_UNCERR_STS, 0xCC4 _ADDR              (68.6.17, 68.6.18)
 *   0xCC8 FLASH_OFLW0 w1c                            (68.6.19)
 * Reserved offsets read as zero and ignore writes; the chip ends them
 * with a transfer error (68.6.1).
 *
 * Error reports arrive through mpc5744p_memu_report() from the models
 * that detect them (EIM error injection so far). Each reporting block
 * drives three FCCU NCF lines (Table 7-33): correctable, uncorrectable
 * and the OR of its overflows, NCF[15..17] system RAM, NCF[18..20]
 * peripheral RAM, NCF[21..23] flash.
 *
 * Not modelled: the synchronizer, error sequencer and error buffer (no
 * concurrent errors arrive in QEMU, so EBO never sets by itself), and the
 * per-source OFLWn bits for a full reporting table, which need the error
 * source number that the callers do not pass.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/core/irq.h"
#include "hw/misc/mpc5744p_memu.h"
#include "migration/vmstate.h"

#define A_CTRL          0x000
#define A_ERR_FLAG      0x004
#define A_DEBUG         0x00C

#define CTRL_SWR        (1u << 15)

/* ERR_FLAG and DEBUG: five flags per block, at bit 8 * block_shift[] */
#define FLAG_EBO        (1u << 0)
#define FLAG_UCO        (1u << 1)
#define FLAG_CEO        (1u << 2)
#define FLAG_UCE        (1u << 3)
#define FLAG_CE         (1u << 4)
#define FLAG_OVF        (FLAG_EBO | FLAG_UCO | FLAG_CEO)
#define FLAG_MASK       0x001F1F1Fu

#define STS_VLD         (1u << 31)
#define STS_BAD_BIT     0xFFu

/* Per block: base offset, CE table size, OFLWn count, ERR_FLAG shift */
static const struct {
    hwaddr base;
    unsigned ce;
    unsigned oflw;
    unsigned shift;
} memu_block[MPC5744P_MEMU_NUM_SOURCES] = {
    [MPC5744P_MEMU_SYS_RAM] = {
        0x020, MPC5744P_MEMU_SYS_RAM_CE, 3, 0
    },
    [MPC5744P_MEMU_PERIPH_RAM] = {
        0x620, MPC5744P_MEMU_PERIPH_RAM_CE, 1, 16
    },
    [MPC5744P_MEMU_FLASH] = {
        0xC20, MPC5744P_MEMU_FLASH_CE, 1, 8
    },
};

typedef enum {
    MEMU_REG_NONE,
    MEMU_REG_CTRL,
    MEMU_REG_ERR_FLAG,
    MEMU_REG_DEBUG,
    MEMU_REG_CE_STS,
    MEMU_REG_CE_ADDR,
    MEMU_REG_UCE_STS,
    MEMU_REG_UCE_ADDR,
    MEMU_REG_OFLW,
} MEMURegKind;

static MEMURegKind memu_decode(hwaddr off, unsigned *src, unsigned *idx)
{
    unsigned b;

    switch (off) {
    case A_CTRL:
        return MEMU_REG_CTRL;
    case A_ERR_FLAG:
        return MEMU_REG_ERR_FLAG;
    case A_DEBUG:
        return MEMU_REG_DEBUG;
    }
    for (b = 0; b < MPC5744P_MEMU_NUM_SOURCES; b++) {
        hwaddr base = memu_block[b].base;
        hwaddr uce = base + 8 * memu_block[b].ce;

        *src = b;
        if (off >= base && off < uce) {
            *idx = (off - base) / 8;
            return (off & 4) ? MEMU_REG_CE_ADDR : MEMU_REG_CE_STS;
        }
        if (off == uce) {
            return MEMU_REG_UCE_STS;
        }
        if (off == uce + 4) {
            return MEMU_REG_UCE_ADDR;
        }
        if (off >= uce + 8 && off < uce + 8 + 4 * memu_block[b].oflw) {
            *idx = (off - uce - 8) / 4;
            return MEMU_REG_OFLW;
        }
    }
    return MEMU_REG_NONE;
}

static void memu_update(MPC5744PMEMUState *s)
{
    uint32_t out = s->err_flag | s->debug;
    unsigned b;

    for (b = 0; b < MPC5744P_MEMU_NUM_SOURCES; b++) {
        uint32_t f = out >> memu_block[b].shift;

        qemu_set_irq(s->ncf[3 * b + 0], !!(f & FLAG_CE));
        qemu_set_irq(s->ncf[3 * b + 1], !!(f & FLAG_UCE));
        qemu_set_irq(s->ncf[3 * b + 2], !!(f & FLAG_OVF));
    }
}

static void memu_flag(MPC5744PMEMUState *s, unsigned src, uint32_t flag)
{
    s->err_flag |= flag << memu_block[src].shift;
}

void mpc5744p_memu_report(MPC5744PMEMUState *s, MPC5744PMEMUSource src,
                          bool uncorrectable, uint32_t addr,
                          uint32_t syndrome)
{
    unsigned i, n;
    int free_slot = -1;

    assert(src < MPC5744P_MEMU_NUM_SOURCES);

    if (uncorrectable) {
        /* Figure 68-3: one entry; a duplicate is dropped */
        if (s->uce_sts[src] & STS_VLD) {
            if (s->uce_addr[src] != addr) {
                memu_flag(s, src, FLAG_UCO);
            }
        } else {
            s->uce_addr[src] = addr;
            s->uce_sts[src] = STS_VLD;
            memu_flag(s, src, FLAG_UCE);
        }
        memu_update(s);
        return;
    }

    syndrome &= STS_BAD_BIT;
    n = memu_block[src].ce;
    for (i = 0; i < n; i++) {
        uint32_t sts = s->ce_sts[src][i];

        if (!(sts & STS_VLD)) {
            if (free_slot < 0) {
                free_slot = i;
            }
        } else if (s->ce_addr[src][i] == addr &&
                   (sts & STS_BAD_BIT) == syndrome) {
            return;             /* not unique: dropped */
        }
    }
    if (free_slot < 0) {
        memu_flag(s, src, FLAG_CEO);
    } else {
        s->ce_addr[src][free_slot] = addr;
        s->ce_sts[src][free_slot] = STS_VLD | syndrome;
        memu_flag(s, src, FLAG_CE);
    }
    memu_update(s);
}

static uint32_t memu_read_reg(MPC5744PMEMUState *s, hwaddr off)
{
    unsigned src = 0, idx = 0;

    switch (memu_decode(off, &src, &idx)) {
    case MEMU_REG_CTRL:
        return 0;           /* SWR self-clears */
    case MEMU_REG_ERR_FLAG:
        return s->err_flag;
    case MEMU_REG_DEBUG:
        return s->debug;
    case MEMU_REG_CE_STS:
        return s->ce_sts[src][idx];
    case MEMU_REG_CE_ADDR:
        return s->ce_addr[src][idx];
    case MEMU_REG_UCE_STS:
        return s->uce_sts[src];
    case MEMU_REG_UCE_ADDR:
        return s->uce_addr[src];
    case MEMU_REG_OFLW:
        return s->oflw[src][idx];
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-memu: read from reserved "
                      "offset 0x%" HWADDR_PRIx "\n", off);
        return 0;
    }
}

/* @val is already in place and @mask selects the bytes written */
static void memu_write_reg(MPC5744PMEMUState *s, hwaddr off, uint32_t val,
                           uint32_t mask)
{
    unsigned src = 0, idx = 0;
    uint32_t old;

    switch (memu_decode(off, &src, &idx)) {
    case MEMU_REG_CTRL:
        if (val & mask & CTRL_SWR) {
            /* The reporting tables are kept (68.6.5 note) */
            s->err_flag = 0;
            memset(s->oflw, 0, sizeof(s->oflw));
        }
        break;
    case MEMU_REG_ERR_FLAG:
        s->err_flag &= ~(val & mask);
        break;
    case MEMU_REG_DEBUG:
        s->debug = ((s->debug & ~mask) | (val & mask)) & FLAG_MASK;
        break;
    case MEMU_REG_CE_STS:
        old = s->ce_sts[src][idx];
        s->ce_sts[src][idx] = ((old & ~mask) | (val & mask)) &
                              (STS_VLD | STS_BAD_BIT);
        if (!(old & STS_VLD) && (s->ce_sts[src][idx] & STS_VLD)) {
            memu_flag(s, src, FLAG_CE);     /* 68.7.1 */
        }
        break;
    case MEMU_REG_CE_ADDR:
        s->ce_addr[src][idx] = (s->ce_addr[src][idx] & ~mask) | (val & mask);
        break;
    case MEMU_REG_UCE_STS:
        old = s->uce_sts[src];
        s->uce_sts[src] = ((old & ~mask) | (val & mask)) & STS_VLD;
        if (!(old & STS_VLD) && (s->uce_sts[src] & STS_VLD)) {
            memu_flag(s, src, FLAG_UCE);
        }
        break;
    case MEMU_REG_UCE_ADDR:
        s->uce_addr[src] = (s->uce_addr[src] & ~mask) | (val & mask);
        break;
    case MEMU_REG_OFLW:
        s->oflw[src][idx] &= ~(val & mask);
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-memu: write to reserved "
                      "offset 0x%" HWADDR_PRIx "\n", off);
        return;
    }
    memu_update(s);
}

static uint64_t memu_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PMEMUState *s = opaque;
    unsigned shift = (4 - (addr & 3) - size) * 8;

    return (memu_read_reg(s, addr & ~3) >> shift) &
           MAKE_64BIT_MASK(0, size * 8);
}

static void memu_write(void *opaque, hwaddr addr, uint64_t val,
                       unsigned size)
{
    MPC5744PMEMUState *s = opaque;
    unsigned shift = (4 - (addr & 3) - size) * 8;
    uint32_t mask = MAKE_64BIT_MASK(0, size * 8) << shift;

    memu_write_reg(s, addr & ~3, (uint32_t)val << shift, mask);
}

static const MemoryRegionOps memu_ops = {
    .read = memu_read,
    .write = memu_write,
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

static void memu_reset(DeviceState *dev)
{
    MPC5744PMEMUState *s = MPC5744P_MEMU(dev);

    /* A QEMU reset is a power-on reset: the tables go too */
    s->err_flag = 0;
    s->debug = 0;
    memset(s->ce_sts, 0, sizeof(s->ce_sts));
    memset(s->ce_addr, 0, sizeof(s->ce_addr));
    memset(s->uce_sts, 0, sizeof(s->uce_sts));
    memset(s->uce_addr, 0, sizeof(s->uce_addr));
    memset(s->oflw, 0, sizeof(s->oflw));
    memu_update(s);
}

static void memu_init(Object *obj)
{
    MPC5744PMEMUState *s = MPC5744P_MEMU(obj);

    memory_region_init_io(&s->mmio, obj, &memu_ops, s, TYPE_MPC5744P_MEMU,
                          MPC5744P_MEMU_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    qdev_init_gpio_out_named(DEVICE(obj), s->ncf, MPC5744P_MEMU_NCF_NAME,
                             MPC5744P_MEMU_NUM_NCF);
}

static const VMStateDescription vmstate_memu = {
    .name = TYPE_MPC5744P_MEMU,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(err_flag, MPC5744PMEMUState),
        VMSTATE_UINT32(debug, MPC5744PMEMUState),
        VMSTATE_UINT32_2DARRAY(ce_sts, MPC5744PMEMUState,
                               MPC5744P_MEMU_NUM_SOURCES,
                               MPC5744P_MEMU_MAX_CE),
        VMSTATE_UINT32_2DARRAY(ce_addr, MPC5744PMEMUState,
                               MPC5744P_MEMU_NUM_SOURCES,
                               MPC5744P_MEMU_MAX_CE),
        VMSTATE_UINT32_ARRAY(uce_sts, MPC5744PMEMUState,
                             MPC5744P_MEMU_NUM_SOURCES),
        VMSTATE_UINT32_ARRAY(uce_addr, MPC5744PMEMUState,
                             MPC5744P_MEMU_NUM_SOURCES),
        VMSTATE_UINT32_2DARRAY(oflw, MPC5744PMEMUState,
                               MPC5744P_MEMU_NUM_SOURCES,
                               MPC5744P_MEMU_MAX_OFLW),
        VMSTATE_END_OF_LIST()
    },
};

static void memu_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->desc = "MPC5744P memory error management unit (e200 fork)";
    dc->vmsd = &vmstate_memu;
    device_class_set_legacy_reset(dc, memu_reset);
}

static const TypeInfo memu_info = {
    .name          = TYPE_MPC5744P_MEMU,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PMEMUState),
    .instance_init = memu_init,
    .class_init    = memu_class_init,
};

static void memu_register_types(void)
{
    type_register_static(&memu_info);
}

type_init(memu_register_types)
