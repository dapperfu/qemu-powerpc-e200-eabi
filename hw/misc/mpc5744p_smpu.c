/*
 * MPC5744P System Memory Protection Unit (SMPU_0)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * this is not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * Registers (MPC5744PRM 20.2; 32-bit accesses only, anything else, a
 * reserved offset, a write to a read-only register or a user mode access
 * is an error termination):
 *   0x000 CESR0      R/W  MERR (w1c), HRL 1, GVLD; reset 0x0000_8002
 *                         (20.2.1)
 *   0x004 CESR1      R    MEOVR, NRGD 4 (16 descriptors); reset
 *                         0x0000_8004 (20.2.2)
 *   0x100 EARn       R    error address, master n = 0..15 (20.2.3)
 *   0x104 EDRn       R    EACD, EATTR, ERW, EMN; reset 0x0000_0080
 *                         (20.2.4)
 *   0x400 RGDn_WORD0 R/W  SRTADDR; a write clears VLD (20.2.5)
 *   0x404 RGDn_WORD1 R/W  ENDADDR; a write clears VLD (20.2.6)
 *   0x408 RGDn_WORD2 R/W  MnP r/w permissions; a write clears VLD
 *                         (20.2.7)
 *   0x40C RGDn_WORD3 R/W  RO, CI, VLD (20.2.8)
 * With RO set, writes to that descriptor are ignored without error.
 *
 * Enforcement (20.3): the device is an IOMMU in front of the system bus,
 * as hw/misc/tz-mpc.c is. The SoC routes a bus master's address space
 * through the "upstream" region (sysbus mmio 1) and the device passes
 * accesses on to the "downstream" link. While CESR0[GVLD] is 0 everything
 * passes. Otherwise an access passes if it hits a valid descriptor that
 * grants it (start <= address <= end, first byte only); if it hits
 * nothing, or no hit grants it, it ends in MEMTX_ERROR and the master's
 * EARn/EDRn and CESR0[MERR] bit are set, or CESR1[MEOVR] if MERR was
 * already set.
 *
 * The IOMMU works per target page. A page that lies wholly inside or
 * outside every valid descriptor and is granted read and write goes
 * straight to the downstream bus. Any other page (partly covered, or
 * read-only, or denied) goes through a "checked" region that checks each
 * access exactly and forwards the granted ones, so byte-granular regions
 * are honoured at a speed cost. Every register write that can change a
 * decision sends an IOMMU unmap of the whole space, which makes TCG flush
 * its TLB, so no mapping outlives a change of the descriptors or GVLD.
 *
 * Masters: the IOMMU index is the logical master number (7.4.3.4). A
 * transaction with attrs.requester_id = n and attrs.unspecified = 0 is
 * master n, e.g. eDMA would set requester_id 2. The PowerPC core issues
 * MEMTXATTRS_UNSPECIFIED, which is taken as master 0 (the core).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/bswap.h"
#include "qapi/error.h"
#include "hw/misc/mpc5744p_smpu.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"

#define A_CESR0         0x000
#define A_CESR1         0x004
#define A_EAR0          0x100
#define A_EDR_END       0x180
#define A_RGD0          0x400
#define A_RGD_END       0x500

#define CESR_RSVD1      0x00008000u     /* bit 16, reads 1 */
#define CESR0_HRL       (1u << 1)       /* reset value 0x8002 */
#define CESR0_GVLD      1u
#define CESR1_NRGD      4u

#define EDR_RSVD1       0x00000080u     /* bit 24, reads 1 */
#define EDR_EACD_SHIFT  8
#define EDR_EATTR_SUPER (1u << 6)
#define EDR_EATTR_DATA  (1u << 5)
#define EDR_ERW         (1u << 4)

#define W3_RO           (1u << 3)
#define W3_CI           (1u << 1)
#define W3_VLD          1u
#define W3_MASK         (W3_RO | W3_CI | W3_VLD)

#define SMPU_SPACE      (UINT64_C(1) << 32)

static bool smpu_rgd_hit(MPC5744PSMPUState *s, unsigned n, uint32_t addr)
{
    return (s->rgd[n][3] & W3_VLD) &&
           addr >= s->rgd[n][0] && addr <= s->rgd[n][1];
}

/* MnP: r at value bit 31 - 2n, w at value bit 30 - 2n (20.2.7) */
static bool smpu_rgd_grants(MPC5744PSMPUState *s, unsigned n,
                            unsigned master, bool is_write)
{
    unsigned bit = 31 - 2 * master - (is_write ? 1 : 0);

    return s->rgd[n][2] & (1u << bit);
}

/*
 * The final evaluation (20.3.2). Returns true if the access is allowed;
 * otherwise *eacd has bit (23 - n) set for each descriptor n that was
 * hit and denied the access.
 */
static bool smpu_evaluate(MPC5744PSMPUState *s, unsigned master,
                          uint32_t addr, bool is_write, uint32_t *eacd)
{
    unsigned n;

    *eacd = 0;
    if (!s->gvld) {
        return true;
    }
    for (n = 0; n < MPC5744P_SMPU_NUM_RGD; n++) {
        if (!smpu_rgd_hit(s, n, addr)) {
            continue;
        }
        if (smpu_rgd_grants(s, n, master, is_write)) {
            return true;
        }
        *eacd |= 1u << (23 - n);
    }
    return false;
}

static void smpu_capture(MPC5744PSMPUState *s, unsigned master,
                         uint32_t addr, bool is_write, MemTxAttrs attrs,
                         uint32_t eacd)
{
    uint16_t bit = 0x8000 >> master;

    if (s->merr & bit) {
        s->meovr |= bit;
        return;
    }
    s->merr |= bit;
    s->ear[master] = addr;
    /*
     * Instruction fetches cannot be told from data reads here, so EATTR
     * always says data access.
     */
    s->edr[master] = (eacd << EDR_EACD_SHIFT) | EDR_RSVD1 |
                     (attrs.user ? 0 : EDR_EATTR_SUPER) | EDR_EATTR_DATA |
                     (is_write ? EDR_ERW : 0) | (master & 0xf);
}

static unsigned smpu_attrs_to_master(MemTxAttrs attrs)
{
    if (attrs.unspecified) {
        return MPC5744P_MASTER_CORE;
    }
    return attrs.requester_id & 0xf;
}

/* Drop every cached translation, in TCG's TLBs and elsewhere */
static void smpu_flush(MPC5744PSMPUState *s)
{
    IOMMUTLBEvent event = {
        .type = IOMMU_NOTIFIER_UNMAP,
        .entry = {
            .target_as = &s->downstream_as,
            .iova = 0,
            .translated_addr = 0,
            .addr_mask = SMPU_SPACE - 1,
            .perm = IOMMU_NONE,
        },
    };
    int idx;

    if (!s->downstream) {
        return;         /* not realized */
    }
    for (idx = 0; idx <= MPC5744P_SMPU_IDX_UNCHECKED; idx++) {
        memory_region_notify_iommu(&s->upstream, idx, event);
    }
}

/* Registers */

static MemTxResult smpu_read(void *opaque, hwaddr addr, uint64_t *data,
                             unsigned size, MemTxAttrs attrs)
{
    MPC5744PSMPUState *s = opaque;

    if (attrs.user) {
        return MEMTX_ERROR;
    }
    if (addr == A_CESR0) {
        *data = ((uint32_t)s->merr << 16) | CESR_RSVD1 | CESR0_HRL |
                (s->gvld ? CESR0_GVLD : 0);
    } else if (addr == A_CESR1) {
        *data = ((uint32_t)s->meovr << 16) | CESR_RSVD1 | CESR1_NRGD;
    } else if (addr >= A_EAR0 && addr < A_EDR_END) {
        unsigned m = (addr - A_EAR0) / 8;

        *data = (addr & 4) ? s->edr[m] : s->ear[m];
    } else if (addr >= A_RGD0 && addr < A_RGD_END) {
        *data = s->rgd[(addr - A_RGD0) / 16][(addr / 4) & 3];
    } else {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-smpu: read of reserved "
                      "offset 0x%" HWADDR_PRIx "\n", addr);
        return MEMTX_ERROR;
    }
    return MEMTX_OK;
}

static void smpu_write_rgd(MPC5744PSMPUState *s, hwaddr addr, uint32_t val)
{
    unsigned n = (addr - A_RGD0) / 16;
    unsigned w = (addr / 4) & 3;

    if (s->rgd[n][3] & W3_RO) {
        return;         /* ignored, error-free termination (20.2.8) */
    }
    if (w == 3) {
        s->rgd[n][3] = val & W3_MASK;
        if (val & W3_CI) {
            qemu_log_mask(LOG_UNIMP, "mpc5744p-smpu: RGD%u CI stored, "
                          "cacheability not modelled\n", n);
        }
    } else {
        s->rgd[n][w] = val;
        s->rgd[n][3] &= ~W3_VLD;
    }
    smpu_flush(s);
}

static MemTxResult smpu_write(void *opaque, hwaddr addr, uint64_t data,
                              unsigned size, MemTxAttrs attrs)
{
    MPC5744PSMPUState *s = opaque;
    uint32_t val = data;

    if (attrs.user) {
        return MEMTX_ERROR;
    }
    if (addr == A_CESR0) {
        bool gvld = val & CESR0_GVLD;

        s->merr &= ~(val >> 16);
        if (gvld != s->gvld) {
            s->gvld = gvld;
            smpu_flush(s);
        }
    } else if (addr >= A_RGD0 && addr < A_RGD_END) {
        smpu_write_rgd(s, addr, val);
    } else {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-smpu: write to read-only "
                      "or reserved offset 0x%" HWADDR_PRIx "\n", addr);
        return MEMTX_ERROR;
    }
    return MEMTX_OK;
}

static const MemoryRegionOps smpu_ops = {
    .read_with_attrs = smpu_read,
    .write_with_attrs = smpu_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
    .impl = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

/* Accesses on pages that need a check of each access */

static MemTxResult smpu_checked_read(void *opaque, hwaddr addr,
                                     uint64_t *data, unsigned size,
                                     MemTxAttrs attrs)
{
    MPC5744PSMPUState *s = opaque;
    unsigned master = smpu_attrs_to_master(attrs);
    uint8_t buf[8];
    uint32_t eacd;
    MemTxResult r;

    if (!smpu_evaluate(s, master, addr, false, &eacd)) {
        smpu_capture(s, master, addr, false, attrs, eacd);
        *data = 0;
        return MEMTX_ERROR;
    }
    r = address_space_read(&s->downstream_as, addr, attrs, buf, size);
    *data = ldn_be_p(buf, size);
    return r;
}

static MemTxResult smpu_checked_write(void *opaque, hwaddr addr,
                                      uint64_t data, unsigned size,
                                      MemTxAttrs attrs)
{
    MPC5744PSMPUState *s = opaque;
    unsigned master = smpu_attrs_to_master(attrs);
    uint8_t buf[8];
    uint32_t eacd;

    if (!smpu_evaluate(s, master, addr, true, &eacd)) {
        smpu_capture(s, master, addr, true, attrs, eacd);
        return MEMTX_ERROR;
    }
    stn_be_p(buf, size, data);
    return address_space_write(&s->downstream_as, addr, attrs, buf, size);
}

static const MemoryRegionOps smpu_checked_ops = {
    .read_with_attrs = smpu_checked_read,
    .write_with_attrs = smpu_checked_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 8,
        .unaligned = true,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 8,
        .unaligned = true,
    },
};

/* The IOMMU */

/* Does a descriptor boundary fall inside the page, not at its start? */
static bool smpu_page_split(MPC5744PSMPUState *s, uint32_t page,
                            uint32_t mask)
{
    unsigned n;

    for (n = 0; n < MPC5744P_SMPU_NUM_RGD; n++) {
        uint32_t start = s->rgd[n][0];
        uint32_t end = s->rgd[n][1];

        if (!(s->rgd[n][3] & W3_VLD) || end < start) {
            continue;
        }
        if ((start & ~mask) == page && (start & mask)) {
            return true;
        }
        if (end != UINT32_MAX && ((end + 1) & ~mask) == page &&
            ((end + 1) & mask)) {
            return true;
        }
    }
    return false;
}

static IOMMUTLBEntry smpu_translate(IOMMUMemoryRegion *iommu, hwaddr addr,
                                   IOMMUAccessFlags flags, int iommu_idx)
{
    MPC5744PSMPUState *s = container_of(iommu, MPC5744PSMPUState, upstream);
    hwaddr mask = memory_region_iommu_get_min_page_size(iommu) - 1;
    uint32_t page = addr & ~mask;
    uint32_t eacd;
    bool direct;

    if (!s->gvld || iommu_idx >= MPC5744P_SMPU_IDX_UNCHECKED) {
        direct = true;
    } else if (smpu_page_split(s, page, mask)) {
        direct = false;
    } else {
        direct = smpu_evaluate(s, iommu_idx, page, false, &eacd) &&
                 smpu_evaluate(s, iommu_idx, page, true, &eacd);
    }

    return (IOMMUTLBEntry) {
        .target_as = direct ? &s->downstream_as : &s->checked_as,
        .iova = page,
        .translated_addr = page,
        .addr_mask = mask,
        .perm = IOMMU_RW,
    };
}

static int smpu_attrs_to_index(IOMMUMemoryRegion *iommu, MemTxAttrs attrs)
{
    return smpu_attrs_to_master(attrs);
}

static int smpu_num_indexes(IOMMUMemoryRegion *iommu)
{
    return MPC5744P_SMPU_IDX_UNCHECKED + 1;
}

/* Device */

static void smpu_reset(DeviceState *dev)
{
    MPC5744PSMPUState *s = MPC5744P_SMPU(dev);
    unsigned m;

    s->merr = 0;
    s->meovr = 0;
    s->gvld = false;
    for (m = 0; m < MPC5744P_SMPU_NUM_MASTERS; m++) {
        s->ear[m] = 0;
        s->edr[m] = EDR_RSVD1;
    }
    memset(s->rgd, 0, sizeof(s->rgd));
    smpu_flush(s);
}

static void smpu_init(Object *obj)
{
    MPC5744PSMPUState *s = MPC5744P_SMPU(obj);

    memory_region_init_io(&s->mmio, obj, &smpu_ops, s, TYPE_MPC5744P_SMPU,
                          MPC5744P_SMPU_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
}

static void smpu_realize(DeviceState *dev, Error **errp)
{
    MPC5744PSMPUState *s = MPC5744P_SMPU(dev);
    Object *obj = OBJECT(dev);

    if (!s->downstream) {
        error_setg(errp, "SMPU 'downstream' link not set");
        return;
    }

    memory_region_init_iommu(&s->upstream, sizeof(s->upstream),
                             TYPE_MPC5744P_SMPU_IOMMU_MEMORY_REGION,
                             obj, "mpc5744p-smpu-upstream", SMPU_SPACE);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), MEMORY_REGION(&s->upstream));

    memory_region_init_io(&s->checked_io, obj, &smpu_checked_ops, s,
                          "mpc5744p-smpu-checked", SMPU_SPACE);
    address_space_init(&s->downstream_as, s->downstream,
                       "mpc5744p-smpu-downstream");
    address_space_init(&s->checked_as, &s->checked_io,
                       "mpc5744p-smpu-checked");
}

static const VMStateDescription vmstate_smpu = {
    .name = TYPE_MPC5744P_SMPU,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(merr, MPC5744PSMPUState),
        VMSTATE_UINT16(meovr, MPC5744PSMPUState),
        VMSTATE_BOOL(gvld, MPC5744PSMPUState),
        VMSTATE_UINT32_ARRAY(ear, MPC5744PSMPUState,
                             MPC5744P_SMPU_NUM_MASTERS),
        VMSTATE_UINT32_ARRAY(edr, MPC5744PSMPUState,
                             MPC5744P_SMPU_NUM_MASTERS),
        VMSTATE_UINT32_2DARRAY(rgd, MPC5744PSMPUState,
                               MPC5744P_SMPU_NUM_RGD, 4),
        VMSTATE_END_OF_LIST()
    },
};

static const Property smpu_properties[] = {
    DEFINE_PROP_LINK("downstream", MPC5744PSMPUState, downstream,
                     TYPE_MEMORY_REGION, MemoryRegion *),
};

static void smpu_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->desc = "MPC5744P system memory protection unit (e200 fork)";
    dc->realize = smpu_realize;
    dc->vmsd = &vmstate_smpu;
    device_class_set_legacy_reset(dc, smpu_reset);
    device_class_set_props(dc, smpu_properties);
}

static void smpu_iommu_class_init(ObjectClass *klass, const void *data)
{
    IOMMUMemoryRegionClass *imrc = IOMMU_MEMORY_REGION_CLASS(klass);

    imrc->translate = smpu_translate;
    imrc->attrs_to_index = smpu_attrs_to_index;
    imrc->num_indexes = smpu_num_indexes;
}

static const TypeInfo smpu_types[] = {
    {
        .name          = TYPE_MPC5744P_SMPU,
        .parent        = TYPE_SYS_BUS_DEVICE,
        .instance_size = sizeof(MPC5744PSMPUState),
        .instance_init = smpu_init,
        .class_init    = smpu_class_init,
    }, {
        .name          = TYPE_MPC5744P_SMPU_IOMMU_MEMORY_REGION,
        .parent        = TYPE_IOMMU_MEMORY_REGION,
        .class_init    = smpu_iommu_class_init,
    },
};

DEFINE_TYPES(smpu_types)
