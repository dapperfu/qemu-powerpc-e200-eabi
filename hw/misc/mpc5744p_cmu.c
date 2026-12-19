/*
 * MPC5744P Clock Monitor Unit (CMU)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q6.
 *
 * Reference: reference/MPC5744PRM.pdf, Rev. 6, 06/2016, chapter 26 (CSR
 * 0x00, FDR 0x04, HFREFR 0x08 reset 0xFFF, LFREFR 0x0C, ISR 0x10, MDR
 * 0x18) and 13.7.1 (CMU_0-4 on this chip: IRCOSC is the reference of
 * all, RCDIV resets to 11b, only CMU_0 has SFM, CKSEL1, FDR, MDR and
 * OLRI; Table 13-6 gives the monitored clocks).
 *
 * Modelled:
 *   - the frequency meter of CMU_0 (26.5.1): setting CSR[SFM] measures
 *     IRCOSC against XOSC for MDR[MD] IRCOSC cycles and loads FDR[FD] =
 *     f(XOSC) x MD / f(IRCOSC), with SFM then cleared. The result is
 *     there at once. Without XOSC there is no reference to count, and
 *     SFM stays set;
 *   - the CLKMN1 supervisor (26.5.3): with CSR[CME] set and the clock on,
 *     ISR[FHHI] sets when it is above HFREF / 16 x f(IRCOSC) / 4 and
 *     ISR[FLLI] below LFREF / 16 x f(IRCOSC) / 4;
 *   - the XOSC supervisor of CMU_0 (26.5.2): ISR[OLRI] sets while XOSC
 *     runs below f(IRCOSC) / 2^RCDIV;
 *   - the FHH, FLL and OLR events as GPIO lines, high while their ISR
 *     flag is set (the FCCU takes them; 26.1).
 * The clocks are exact, so the measured and monitored values carry none
 * of the tolerances of 26.5.3.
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
#include "hw/core/qdev-clock.h"
#include "hw/core/qdev-properties.h"
#include "hw/misc/mpc5744p_cmu.h"
#include "migration/vmstate.h"
#include "trace.h"

#define A_CSR       0x00
#define A_FDR       0x04
#define A_HFREFR    0x08
#define A_LFREFR    0x0C
#define A_ISR       0x10
#define A_MDR       0x18

#define CSR_SFM         0x00800000u
#define CSR_CKSEL1      0x00000300u
#define CSR_RCDIV(v)    extract32(v, 1, 2)
#define CSR_RCDIV_MASK  0x00000006u
#define CSR_CME         0x00000001u
#define CSR_RESET       0x00000006u     /* RCDIV 11b (13.7.1.2) */
#define REF_MASK        0x00000FFFu
#define HFREFR_RESET    0x00000FFFu
#define MDR_MASK        0x000FFFFFu
#define FDR_MASK        0x000FFFFFu
#define ISR_OLRI        0x1
#define ISR_FLLI        0x2
#define ISR_FHHI        0x4

static bool cmu_is_0(MPC5744PCMUState *s)
{
    return s->index == 0;
}

static void cmu_update(MPC5744PCMUState *s)
{
    uint64_t irc = clock_get_hz(s->ircosc);
    uint64_t mon = clock_get_hz(s->mon);
    uint64_t xosc = clock_get_hz(s->xosc);

    if (s->csr & CSR_SFM) {
        uint32_t md = s->mdr & MDR_MASK;

        if (xosc && irc) {
            s->fdr = muldiv64(xosc, md, irc) & FDR_MASK;
            s->csr &= ~CSR_SFM;
            trace_mpc5744p_cmu_measure(s->index, s->fdr);
        }
    }
    if ((s->csr & CSR_CME) && mon) {
        /* REF / 16 x (f(IRCOSC) / 4), in Hz x 64 */
        if (mon * 64 > (uint64_t)(s->hfrefr & REF_MASK) * irc) {
            s->isr |= ISR_FHHI;
        }
        if (mon * 64 < (uint64_t)(s->lfrefr & REF_MASK) * irc) {
            s->isr |= ISR_FLLI;
        }
    }
    if (cmu_is_0(s) && xosc &&
        xosc < (irc >> CSR_RCDIV(s->csr))) {
        s->isr |= ISR_OLRI;
    }
    qemu_set_irq(s->fhh, !!(s->isr & ISR_FHHI));
    qemu_set_irq(s->fll, !!(s->isr & ISR_FLLI));
    qemu_set_irq(s->olr, !!(s->isr & ISR_OLRI));
}

static uint32_t cmu_read32(MPC5744PCMUState *s, hwaddr addr)
{
    switch (addr) {
    case A_CSR:
        return s->csr;
    case A_FDR:
        return cmu_is_0(s) ? s->fdr : 0;
    case A_HFREFR:
        return s->hfrefr;
    case A_LFREFR:
        return s->lfrefr;
    case A_ISR:
        return s->isr;
    case A_MDR:
        return cmu_is_0(s) ? s->mdr : 0;
    }
    return 0;
}

static uint64_t cmu_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PCMUState *s = opaque;
    uint64_t val = cmu_read32(s, addr & ~3);

    trace_mpc5744p_cmu_read(s->index, addr, val);
    return val;
}

static void cmu_write(void *opaque, hwaddr addr, uint64_t val,
                      unsigned size)
{
    MPC5744PCMUState *s = opaque;
    uint32_t mask;

    trace_mpc5744p_cmu_write(s->index, addr, val);
    switch (addr) {
    case A_CSR:
        mask = CSR_RCDIV_MASK | CSR_CME;
        if (cmu_is_0(s)) {
            mask |= CSR_CKSEL1;
            /* SFM: "software can only set this bit" */
            s->csr |= val & CSR_SFM;
        }
        s->csr = (s->csr & ~mask) | (val & mask);
        break;
    case A_HFREFR:
        s->hfrefr = val & REF_MASK;
        break;
    case A_LFREFR:
        s->lfrefr = val & REF_MASK;
        break;
    case A_ISR:
        s->isr &= ~(val & (cmu_is_0(s) ? 7 : 6));
        break;
    case A_MDR:
        if (cmu_is_0(s)) {
            s->mdr = val & MDR_MASK;
            break;
        }
        /* fall through */
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-cmu: CMU_%u: write to "
                      "read-only or reserved offset 0x%02" HWADDR_PRIx "\n",
                      s->index, addr);
        return;
    }
    cmu_update(s);
}

static const MemoryRegionOps cmu_ops = {
    .read = cmu_read,
    .write = cmu_write,
    .endianness = DEVICE_BIG_ENDIAN,
    /* 32-bit only: the CMU rows of the RM register access-size table */
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static void cmu_clock_update(void *opaque, ClockEvent event)
{
    cmu_update(opaque);
}

static void cmu_reset_hold(Object *obj, ResetType type)
{
    MPC5744PCMUState *s = MPC5744P_CMU(obj);

    s->csr = CSR_RESET;
    s->fdr = 0;
    s->hfrefr = HFREFR_RESET;
    s->lfrefr = 0;
    s->isr = 0;
    s->mdr = 0;
}

static void cmu_reset_exit(Object *obj, ResetType type)
{
    cmu_update(MPC5744P_CMU(obj));
}

static void cmu_init(Object *obj)
{
    MPC5744PCMUState *s = MPC5744P_CMU(obj);
    DeviceState *dev = DEVICE(obj);

    memory_region_init_io(&s->mmio, obj, &cmu_ops, s, TYPE_MPC5744P_CMU,
                          MPC5744P_CMU_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    s->ircosc = qdev_init_clock_in(dev, "ircosc", cmu_clock_update, s,
                                   ClockUpdate);
    s->xosc = qdev_init_clock_in(dev, "xosc", cmu_clock_update, s,
                                 ClockUpdate);
    s->mon = qdev_init_clock_in(dev, "mon", cmu_clock_update, s,
                                ClockUpdate);
    qdev_init_gpio_out_named(dev, &s->fhh, "fhh", 1);
    qdev_init_gpio_out_named(dev, &s->fll, "fll", 1);
    qdev_init_gpio_out_named(dev, &s->olr, "olr", 1);
}

static const Property cmu_properties[] = {
    DEFINE_PROP_UINT32("index", MPC5744PCMUState, index, 0),
};

static const VMStateDescription vmstate_cmu = {
    .name = TYPE_MPC5744P_CMU,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(csr, MPC5744PCMUState),
        VMSTATE_UINT32(fdr, MPC5744PCMUState),
        VMSTATE_UINT32(hfrefr, MPC5744PCMUState),
        VMSTATE_UINT32(lfrefr, MPC5744PCMUState),
        VMSTATE_UINT32(isr, MPC5744PCMUState),
        VMSTATE_UINT32(mdr, MPC5744PCMUState),
        VMSTATE_CLOCK(ircosc, MPC5744PCMUState),
        VMSTATE_CLOCK(xosc, MPC5744PCMUState),
        VMSTATE_CLOCK(mon, MPC5744PCMUState),
        VMSTATE_END_OF_LIST()
    },
};

static void cmu_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "MPC5744P clock monitor unit (e200 fork)";
    dc->vmsd = &vmstate_cmu;
    device_class_set_props(dc, cmu_properties);
    rc->phases.hold = cmu_reset_hold;
    rc->phases.exit = cmu_reset_exit;
}

static const TypeInfo cmu_info = {
    .name          = TYPE_MPC5744P_CMU,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PCMUState),
    .instance_init = cmu_init,
    .class_init    = cmu_class_init,
};

static void cmu_register_types(void)
{
    type_register_static(&cmu_info);
}

type_init(cmu_register_types)
