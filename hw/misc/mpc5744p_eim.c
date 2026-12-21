/*
 * MPC5744P Error Injection Module (EIM)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * Registers (MPC5744PRM 24.2; 32-bit accesses only):
 *   0x000 EIMCR          GEIEN (24.2.1)
 *   0x004 EICHEN         EICH0EN (24.2.2)
 *   0x100 EICHD0_WORD0   CHKBIT_MASK, bits 0-7 (24.2.3)
 *   0x104 EICHD0_WORD1   B0_3DATA_MASK (24.2.4)
 *   0x108 EICHD0_WORD2   B4_7DATA_MASK (24.2.5)
 * A write to any EICHD0_WORDn clears EICH0EN. Other offsets and other
 * access sizes read as zero and ignore writes; the chip ends them with a
 * transfer error (24.2).
 *
 * The one channel injects into the DMA RAM ECC (7.4.9), which the MEMU
 * reports as peripheral RAM (Table 7-31, PERIPH_RAM_OFLW0 bit 5).
 *
 * Deviation: QEMU RAM has no ECC and DMA RAM reads are not intercepted,
 * so no data or check bits are inverted. The model gives the effect that
 * software can see instead: when the channel becomes enabled (GEIEN and
 * EICH0EN both set) and its masks flip at least one bit, it reports one
 * error to the MEMU at once, as the first read of the DMA RAM would. One
 * flipped bit is a correctable error, more than one uncorrectable (the
 * SEC-DED code, 24.1.1). The address is 0, since there is no read to give
 * one, and the bad bit is 0xFF, as for every ECC (non-BIST) report. The
 * MEMU drops reports identical to a valid entry, so one report stands
 * for the repeated reads of the real channel.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/core/qdev-properties.h"
#include "hw/misc/mpc5744p_eim.h"
#include "migration/vmstate.h"

#define A_EIMCR         0x000
#define A_EICHEN        0x004
#define A_WORD0         0x100
#define A_WORD2         0x108

#define EIMCR_GEIEN     (1u << 0)
#define EICHEN_EICH0EN  (1u << 31)
#define WORD0_MASK      0xFF000000u

static bool eim_active(MPC5744PEIMState *s)
{
    return (s->eimcr & EIMCR_GEIEN) && (s->eichen & EICHEN_EICH0EN);
}

static void eim_inject(MPC5744PEIMState *s)
{
    unsigned bits = ctpop32(s->word[0]) + ctpop32(s->word[1]) +
                    ctpop32(s->word[2]);

    if (bits == 0) {
        return;
    }
    if (!s->memu) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p-eim: no MEMU linked, injected "
                      "error not reported\n");
        return;
    }
    mpc5744p_memu_report(s->memu, MPC5744P_MEMU_PERIPH_RAM, bits > 1,
                         0, 0xFF);
}

static uint64_t eim_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PEIMState *s = opaque;

    if (size != 4) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-eim: %u-byte read at 0x%"
                      HWADDR_PRIx "\n", size, addr);
        return 0;
    }
    switch (addr) {
    case A_EIMCR:
        return s->eimcr;
    case A_EICHEN:
        return s->eichen;
    case A_WORD0 ... A_WORD2:
        return s->word[(addr - A_WORD0) / 4];
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-eim: read from reserved "
                      "offset 0x%" HWADDR_PRIx "\n", addr);
        return 0;
    }
}

static void eim_write(void *opaque, hwaddr addr, uint64_t val,
                      unsigned size)
{
    MPC5744PEIMState *s = opaque;
    bool was_active = eim_active(s);

    if (size != 4) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-eim: %u-byte write at 0x%"
                      HWADDR_PRIx "\n", size, addr);
        return;
    }
    switch (addr) {
    case A_EIMCR:
        s->eimcr = val & EIMCR_GEIEN;
        break;
    case A_EICHEN:
        s->eichen = val & EICHEN_EICH0EN;
        break;
    case A_WORD0 ... A_WORD2:
        s->word[(addr - A_WORD0) / 4] = addr == A_WORD0 ? val & WORD0_MASK
                                                        : val;
        s->eichen &= ~EICHEN_EICH0EN;
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-eim: write to reserved "
                      "offset 0x%" HWADDR_PRIx "\n", addr);
        return;
    }
    if (!was_active && eim_active(s)) {
        eim_inject(s);
    }
}

static const MemoryRegionOps eim_ops = {
    .read = eim_read,
    .write = eim_write,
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

static void eim_reset(DeviceState *dev)
{
    MPC5744PEIMState *s = MPC5744P_EIM(dev);

    /* EICHEN is cleared by power-on reset only; QEMU's reset is one */
    s->eimcr = 0;
    s->eichen = 0;
    memset(s->word, 0, sizeof(s->word));
}

static void eim_init(Object *obj)
{
    MPC5744PEIMState *s = MPC5744P_EIM(obj);

    memory_region_init_io(&s->mmio, obj, &eim_ops, s, TYPE_MPC5744P_EIM,
                          MPC5744P_EIM_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
}

static const Property eim_properties[] = {
    DEFINE_PROP_LINK("memu", MPC5744PEIMState, memu, TYPE_MPC5744P_MEMU,
                     MPC5744PMEMUState *),
};

static const VMStateDescription vmstate_eim = {
    .name = TYPE_MPC5744P_EIM,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(eimcr, MPC5744PEIMState),
        VMSTATE_UINT32(eichen, MPC5744PEIMState),
        VMSTATE_UINT32_ARRAY(word, MPC5744PEIMState, 3),
        VMSTATE_END_OF_LIST()
    },
};

static void eim_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->desc = "MPC5744P error injection module (e200 fork)";
    dc->vmsd = &vmstate_eim;
    device_class_set_legacy_reset(dc, eim_reset);
    device_class_set_props(dc, eim_properties);
}

static const TypeInfo eim_info = {
    .name          = TYPE_MPC5744P_EIM,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PEIMState),
    .instance_init = eim_init,
    .class_init    = eim_class_init,
};

static void eim_register_types(void)
{
    type_register_static(&eim_info);
}

type_init(eim_register_types)
