/*
 * MPC5744P Wakeup Unit (WKPU)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q6-Q7.
 *
 * Reference: reference/MPC5744PRM.pdf, Rev. 6, 06/2016, chapter 72 (NSR
 * 0x00, NCR 0x08; 8-, 16- and 32-bit access; a completely reserved
 * register is a transfer error) and 7.14 (NCR resets to 0).
 *
 * Modelled: the one NMI input (72.5.1). An edge that NCR[NREE0] or
 * [NFEE0] enables sets NSR[NIF0]; NSR[NOVF0] takes the old NIF0 at each
 * event. While either flag is set and an edge is enabled, the request
 * goes to the destination of NCR[NDSS0] (NMI, critical interrupt or
 * machine check; 11 sends nothing) and, with NCR[NWRE0], as a system
 * wakeup. NCR[NLOCK0] locks NCR until reset. The glitch filter (NFE0)
 * keeps its value and filters nothing.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/bitops.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/core/irq.h"
#include "hw/misc/mpc5744p_wkpu.h"
#include "migration/vmstate.h"
#include "trace.h"

#define A_NSR       0x00
#define A_NCR       0x08

#define NSR_NIF0    0x80000000u
#define NSR_NOVF0   0x40000000u
#define NCR_NLOCK0  0x80000000u
#define NCR_NDSS0(v) extract32(v, 29, 2)
#define NCR_NWRE0   0x10000000u
#define NCR_NREE0   0x04000000u
#define NCR_NFEE0   0x02000000u
/* NLOCK0, NDSS0, NWRE0, NREE0, NFEE0 and NFE0; bit 4 is reserved */
#define NCR_MASK    0xF7000000u

static void wkpu_update(MPC5744PWKPUState *s)
{
    bool active = (s->nsr & (NSR_NIF0 | NSR_NOVF0)) &&
                  (s->ncr & (NCR_NREE0 | NCR_NFEE0));
    unsigned dss = NCR_NDSS0(s->ncr);

    qemu_set_irq(s->nmi, active && dss == 0);
    qemu_set_irq(s->critical, active && dss == 1);
    qemu_set_irq(s->mck, active && dss == 2);
    qemu_set_irq(s->wakeup, active && (s->ncr & NCR_NWRE0));
}

static void wkpu_pad(void *opaque, int n, int level)
{
    MPC5744PWKPUState *s = opaque;
    bool rise = level && !s->pad;
    bool fall = !level && s->pad;

    s->pad = level;
    if ((rise && (s->ncr & NCR_NREE0)) || (fall && (s->ncr & NCR_NFEE0))) {
        trace_mpc5744p_wkpu_nmi(level);
        if (s->nsr & NSR_NIF0) {
            s->nsr |= NSR_NOVF0;
        }
        s->nsr |= NSR_NIF0;
        wkpu_update(s);
    }
}

static MemTxResult wkpu_read(void *opaque, hwaddr addr, uint64_t *data,
                             unsigned size, MemTxAttrs attrs)
{
    MPC5744PWKPUState *s = opaque;
    uint32_t val;

    switch (addr & ~3) {
    case A_NSR:
        val = s->nsr;
        break;
    case A_NCR:
        val = s->ncr;
        break;
    default:
        return MEMTX_ERROR;
    }
    *data = extract32(val, (4 - size - (addr & 3)) * 8, size * 8);
    return MEMTX_OK;
}

static MemTxResult wkpu_write(void *opaque, hwaddr addr, uint64_t data,
                              unsigned size, MemTxAttrs attrs)
{
    MPC5744PWKPUState *s = opaque;
    uint32_t bytes = deposit32(0, (4 - size - (addr & 3)) * 8, size * 8,
                               ~0u);
    uint32_t val = deposit32(0, (4 - size - (addr & 3)) * 8, size * 8,
                             data);

    trace_mpc5744p_wkpu_write(addr, data, size);
    switch (addr & ~3) {
    case A_NSR:
        s->nsr &= ~(val & (NSR_NIF0 | NSR_NOVF0));
        break;
    case A_NCR:
        if (s->ncr & NCR_NLOCK0) {
            break;
        }
        s->ncr = (s->ncr & ~(bytes & (NCR_MASK))) | (val & (NCR_MASK));
        break;
    default:
        return MEMTX_ERROR;
    }
    wkpu_update(s);
    return MEMTX_OK;
}

static const MemoryRegionOps wkpu_ops = {
    .read_with_attrs = wkpu_read,
    .write_with_attrs = wkpu_write,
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

static void wkpu_reset_hold(Object *obj, ResetType type)
{
    MPC5744PWKPUState *s = MPC5744P_WKPU(obj);

    s->nsr = 0;
    s->ncr = 0;
}

static void wkpu_reset_exit(Object *obj, ResetType type)
{
    wkpu_update(MPC5744P_WKPU(obj));
}

static void wkpu_init(Object *obj)
{
    MPC5744PWKPUState *s = MPC5744P_WKPU(obj);
    DeviceState *dev = DEVICE(obj);

    memory_region_init_io(&s->mmio, obj, &wkpu_ops, s, TYPE_MPC5744P_WKPU,
                          MPC5744P_WKPU_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    qdev_init_gpio_in_named(dev, wkpu_pad, "nmi-pad", 1);
    qdev_init_gpio_out_named(dev, &s->nmi, "nmi", 1);
    qdev_init_gpio_out_named(dev, &s->critical, "critical", 1);
    qdev_init_gpio_out_named(dev, &s->mck, "machine-check", 1);
    qdev_init_gpio_out_named(dev, &s->wakeup, "wakeup", 1);
}

static const VMStateDescription vmstate_wkpu = {
    .name = TYPE_MPC5744P_WKPU,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(nsr, MPC5744PWKPUState),
        VMSTATE_UINT32(ncr, MPC5744PWKPUState),
        VMSTATE_BOOL(pad, MPC5744PWKPUState),
        VMSTATE_END_OF_LIST()
    },
};

static void wkpu_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "MPC5744P wakeup unit (e200 fork)";
    dc->vmsd = &vmstate_wkpu;
    rc->phases.hold = wkpu_reset_hold;
    rc->phases.exit = wkpu_reset_exit;
}

static const TypeInfo wkpu_info = {
    .name          = TYPE_MPC5744P_WKPU,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PWKPUState),
    .instance_init = wkpu_init,
    .class_init    = wkpu_class_init,
};

static void wkpu_register_types(void)
{
    type_register_static(&wkpu_info);
}

type_init(wkpu_register_types)
