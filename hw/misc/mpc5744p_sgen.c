/*
 * MPC5744P Sine Wave Generator (SGEN)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU.
 *
 * Reference: reference/MPC5744PRM.pdf
 * Revision: Rev. 6, 06/2016
 * Section: chapter 38 (38.3 registers, 38.4, 38.5), 7.8.3, Table 7-16
 *
 * Modelled: CTRL and STAT; CTRL[LDOS] loads IOFREQ into the generator
 * (QOM property "iofreq", read only) and clears itself; the amplitude
 * IOAMPL as millivolts of Table 38-1 (QOM property "amplitude-mv");
 * STAT[FERR] and a 0-to-1 change of STAT[PHERR] set SERR, which with
 * CTRL[SEMASK] raises sgen_error. Power-down (PDS) only keeps its value.
 *
 * Not modelled: the analog output itself, and the phase alignment to
 * SGEN_TRIG0/1 (CTRL[TRIG_EN], logged as LOG_UNIMP): the phase error that
 * would set SERR never happens.
 *
 * Open item: Equation 16 (the output frequency from IOFREQ and the input
 * clock) is a picture missing from the text of the manual, so the model
 * offers no output frequency.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qapi/error.h"
#include "qapi/qapi-builtin-type-infos.h"
#include "qapi/visitor.h"
#include "hw/core/irq.h"
#include "hw/misc/mpc5744p_sgen.h"
#include "migration/vmstate.h"

#define A_CTRL          0x0
#define A_STAT          0x4

#define CTRL_LDOS       0x80000000u
#define CTRL_IOAMPL(v)  (((v) >> 26) & 0xf)
#define CTRL_SEMASK     0x00800000u
#define CTRL_TRIG_EN    0x00040000u
#define CTRL_PDS        0x00010000u
#define CTRL_IOFREQ(v)  ((v) & 0xffff)
#define CTRL_MASK       0xbc8dffffu
#define CTRL_RESET      0x00010000u

#define STAT_SERR       0x00800000u
#define STAT_FERR       0x00080000u
#define STAT_PHERR      0x00040000u

/* Table 38-1: the amplitude for each IOAMPL, in millivolts */
static const uint16_t sgen_ampl_mv[16] = {
    423, 487, 550, 613, 675, 737, 797, 857,
    987, 1136, 1284, 1430, 1575, 1719, 1861, 2000,
};

static void sgen_update(MPC5744PSGENState *s)
{
    qemu_set_irq(s->irq, (s->stat & STAT_SERR) && (s->ctrl & CTRL_SEMASK));
}

static uint64_t sgen_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PSGENState *s = opaque;

    switch (addr) {
    case A_CTRL:
        return s->ctrl;
    case A_STAT:
        return s->stat;
    }
    qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-sgen: read of offset 0x%"
                  HWADDR_PRIx "\n", addr);
    return 0;
}

static void sgen_write(void *opaque, hwaddr addr, uint64_t val,
                       unsigned size)
{
    MPC5744PSGENState *s = opaque;

    switch (addr) {
    case A_CTRL:
        s->ctrl = val & CTRL_MASK;
        if (s->ctrl & CTRL_LDOS) {
            /* Loaded two clocks later; the model takes it at once */
            s->iofreq = CTRL_IOFREQ(s->ctrl);
            s->ctrl &= ~CTRL_LDOS;
        }
        if (s->ctrl & CTRL_TRIG_EN) {
            qemu_log_mask(LOG_UNIMP, "mpc5744p-sgen: the phase alignment "
                          "to SGEN_TRIG is not modelled\n");
        }
        break;
    case A_STAT:
        s->stat &= ~(val & STAT_SERR);
        if ((val & STAT_PHERR) && !(s->stat & STAT_PHERR)) {
            s->stat |= STAT_SERR;
        }
        s->stat = (s->stat & ~(STAT_FERR | STAT_PHERR)) |
                  (val & (STAT_FERR | STAT_PHERR));
        if (val & STAT_FERR) {
            s->stat |= STAT_SERR;
        }
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-sgen: write to offset 0x%"
                      HWADDR_PRIx "\n", addr);
        return;
    }
    sgen_update(s);
}

static const MemoryRegionOps sgen_ops = {
    .read = sgen_read,
    .write = sgen_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid.min_access_size = 4,
    .valid.max_access_size = 4,
};

static void sgen_trigger(void *opaque, int n, int level)
{
    /* Phase alignment is not modelled: nothing to do */
}

static void sgen_get_ampl(Object *obj, Visitor *v, const char *name,
                          void *opaque, Error **errp)
{
    MPC5744PSGENState *s = MPC5744P_SGEN(obj);
    uint16_t mv = sgen_ampl_mv[CTRL_IOAMPL(s->ctrl)];

    visit_type_uint16(v, name, &mv, errp);
}

static void sgen_get_iofreq(Object *obj, Visitor *v, const char *name,
                            void *opaque, Error **errp)
{
    MPC5744PSGENState *s = MPC5744P_SGEN(obj);

    visit_type_uint16(v, name, &s->iofreq, errp);
}

static void sgen_reset_enter(Object *obj, ResetType type)
{
    MPC5744PSGENState *s = MPC5744P_SGEN(obj);

    s->ctrl = CTRL_RESET;
    s->stat = 0;
    s->iofreq = 0;
}

static void sgen_reset_hold(Object *obj, ResetType type)
{
    sgen_update(MPC5744P_SGEN(obj));
}

static void sgen_init(Object *obj)
{
    MPC5744PSGENState *s = MPC5744P_SGEN(obj);

    memory_region_init_io(&s->mmio, obj, &sgen_ops, s, TYPE_MPC5744P_SGEN,
                          MPC5744P_SGEN_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq);
    qdev_init_gpio_in_named(DEVICE(obj), sgen_trigger,
                            MPC5744P_SGEN_TRIGGER, 2);
    object_property_add(obj, "amplitude-mv", "uint16", &uint16_type_info,
                        sgen_get_ampl,
                        NULL, NULL, NULL);
    object_property_add(obj, "iofreq", "uint16", &uint16_type_info,
                        sgen_get_iofreq,
                        NULL, NULL, NULL);
}

static const VMStateDescription vmstate_sgen = {
    .name = TYPE_MPC5744P_SGEN,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(ctrl, MPC5744PSGENState),
        VMSTATE_UINT32(stat, MPC5744PSGENState),
        VMSTATE_UINT16(iofreq, MPC5744PSGENState),
        VMSTATE_END_OF_LIST()
    }
};

static void sgen_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "MPC5744P SGEN (e200 fork)";
    dc->vmsd = &vmstate_sgen;
    rc->phases.enter = sgen_reset_enter;
    rc->phases.hold = sgen_reset_hold;
}

static const TypeInfo sgen_info = {
    .name          = TYPE_MPC5744P_SGEN,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PSGENState),
    .instance_init = sgen_init,
    .class_init    = sgen_class_init,
};

static void sgen_register_types(void)
{
    type_register_static(&sgen_info);
}

type_init(sgen_register_types)
