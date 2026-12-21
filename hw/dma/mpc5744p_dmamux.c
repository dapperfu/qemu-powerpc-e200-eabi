/*
 * MPC5744P DMA channel multiplexer (DMAMUX)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU.
 *
 * MPC5744PRM Rev. 6 chapter 23. Sixteen CHCFG registers each route one
 * source slot to an eDMA channel (DMAMUX_0 to channels 0-15, DMAMUX_1 to
 * 16-31, 7.4.8). Slots are GPIO inputs wired by the SoC from Tables 7-18
 * and 7-19; six slots from the "always-first" property on are always
 * requesting (23.4.3); slot 0 is never a source.
 *
 * Periodic trigger mode (CHCFG[TRIG], channels 0-3, 23.4.1): a trigger
 * seen while the source requests lets the request through; the eDMA's
 * acknowledge, or the source negating its request, closes the gate
 * again, so one trigger gives one service request (Figures 23-3/23-4).
 *
 * The eDMA's acknowledge of a channel is passed back to the slot the
 * channel routes, for the sources that wait for it (ADC).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/dma/mpc5744p_dmamux.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"

#define CHCFG_ENBL      0x80
#define CHCFG_TRIG      0x40
#define CHCFG_SOURCE    0x3f

static bool dmamux_slot_active(MPC5744PDMAMUXState *s, unsigned slot)
{
    if (slot == 0) {
        return false;
    }
    if (slot >= s->always_first &&
        slot < s->always_first + MPC5744P_DMAMUX_NUM_ALWAYS) {
        return true;
    }
    return s->slot_level & BIT_ULL(slot);
}

static void dmamux_update(MPC5744PDMAMUXState *s)
{
    int ch;

    for (ch = 0; ch < MPC5744P_DMAMUX_NUM_CH; ch++) {
        uint8_t cfg = s->chcfg[ch];
        bool req = (cfg & CHCFG_ENBL) &&
                   dmamux_slot_active(s, cfg & CHCFG_SOURCE);

        if (ch < MPC5744P_DMAMUX_NUM_TRIG && (cfg & CHCFG_TRIG)) {
            if (!req) {
                s->trig_armed[ch] = false;
            }
            req = req && s->trig_armed[ch];
        }
        qemu_set_irq(s->request[ch], req);
    }
}

static void dmamux_slot_in(void *opaque, int n, int level)
{
    MPC5744PDMAMUXState *s = opaque;

    if (level) {
        s->slot_level |= BIT_ULL(n);
    } else {
        s->slot_level &= ~BIT_ULL(n);
    }
    dmamux_update(s);
}

static void dmamux_trigger_in(void *opaque, int n, int level)
{
    MPC5744PDMAMUXState *s = opaque;
    uint8_t cfg = s->chcfg[n];

    /* A trigger with no request pending is ignored (Figure 23-4) */
    if (level && (cfg & CHCFG_ENBL) && (cfg & CHCFG_TRIG) &&
        dmamux_slot_active(s, cfg & CHCFG_SOURCE)) {
        s->trig_armed[n] = true;
        dmamux_update(s);
    }
}

static void dmamux_ack_in(void *opaque, int n, int level)
{
    MPC5744PDMAMUXState *s = opaque;
    uint8_t cfg = s->chcfg[n];

    if (!level || !(cfg & CHCFG_ENBL)) {
        return;
    }
    if (n < MPC5744P_DMAMUX_NUM_TRIG) {
        s->trig_armed[n] = false;
    }
    qemu_irq_pulse(s->slot_ack[cfg & CHCFG_SOURCE]);
    dmamux_update(s);
}

static uint64_t dmamux_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PDMAMUXState *s = opaque;
    uint64_t val = 0;
    unsigned i;

    for (i = 0; i < size; i++) {
        val = (val << 8) | s->chcfg[addr + i];
    }
    return val;
}

static void dmamux_write(void *opaque, hwaddr addr, uint64_t val,
                         unsigned size)
{
    MPC5744PDMAMUXState *s = opaque;
    unsigned i;

    for (i = 0; i < size; i++) {
        unsigned ch = addr + i;
        uint8_t v = val >> (8 * (size - 1 - i));
        int j;

        if (ch >= MPC5744P_DMAMUX_NUM_TRIG && (v & CHCFG_TRIG)) {
            /* TRIG exists on channels 0-3 only (23.1.2) */
            qemu_log_mask(LOG_GUEST_ERROR, "%s: CHCFG%u[TRIG] set on a "
                          "channel without triggering\n", __func__, ch);
            v &= ~CHCFG_TRIG;
        }
        if ((v & CHCFG_ENBL) && (v & CHCFG_SOURCE)) {
            for (j = 0; j < MPC5744P_DMAMUX_NUM_CH; j++) {
                if (j != ch && (s->chcfg[j] & CHCFG_SOURCE) ==
                    (v & CHCFG_SOURCE)) {
                    /* "Unpredictable behavior" (23.3.1 NOTE) */
                    qemu_log_mask(LOG_GUEST_ERROR, "%s: source %u routed "
                                  "to channels %u and %d\n", __func__,
                                  v & CHCFG_SOURCE, ch, j);
                }
            }
        }
        if (ch < MPC5744P_DMAMUX_NUM_TRIG && v != s->chcfg[ch]) {
            s->trig_armed[ch] = false;
        }
        s->chcfg[ch] = v;
    }
    dmamux_update(s);
}

static MemTxResult dmamux_read_with_attrs(void *opaque, hwaddr addr,
                                          uint64_t *data, unsigned size,
                                          MemTxAttrs attrs)
{
    if (addr + size > MPC5744P_DMAMUX_NUM_CH) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: reserved offset 0x%"
                      HWADDR_PRIx "\n", __func__, addr);
        return MEMTX_ERROR;
    }
    *data = dmamux_read(opaque, addr, size);
    return MEMTX_OK;
}

static MemTxResult dmamux_write_with_attrs(void *opaque, hwaddr addr,
                                           uint64_t data, unsigned size,
                                           MemTxAttrs attrs)
{
    if (addr + size > MPC5744P_DMAMUX_NUM_CH) {
        qemu_log_mask(LOG_GUEST_ERROR, "%s: reserved offset 0x%"
                      HWADDR_PRIx "\n", __func__, addr);
        return MEMTX_ERROR;
    }
    dmamux_write(opaque, addr, data, size);
    return MEMTX_OK;
}

static const MemoryRegionOps dmamux_ops = {
    .read_with_attrs = dmamux_read_with_attrs,
    .write_with_attrs = dmamux_write_with_attrs,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void dmamux_reset_hold(Object *obj, ResetType type)
{
    MPC5744PDMAMUXState *s = MPC5744P_DMAMUX(obj);

    memset(s->chcfg, 0, sizeof(s->chcfg));
    memset(s->trig_armed, 0, sizeof(s->trig_armed));
}

static void dmamux_reset_exit(Object *obj, ResetType type)
{
    dmamux_update(MPC5744P_DMAMUX(obj));
}

static void dmamux_init(Object *obj)
{
    MPC5744PDMAMUXState *s = MPC5744P_DMAMUX(obj);
    DeviceState *dev = DEVICE(obj);

    memory_region_init_io(&s->mmio, obj, &dmamux_ops, s,
                          TYPE_MPC5744P_DMAMUX, MPC5744P_DMAMUX_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    qdev_init_gpio_in_named(dev, dmamux_slot_in, MPC5744P_DMAMUX_SLOT,
                            MPC5744P_DMAMUX_NUM_SLOTS);
    qdev_init_gpio_in_named(dev, dmamux_trigger_in, MPC5744P_DMAMUX_TRIGGER,
                            MPC5744P_DMAMUX_NUM_TRIG);
    qdev_init_gpio_in_named(dev, dmamux_ack_in, MPC5744P_DMAMUX_ACK,
                            MPC5744P_DMAMUX_NUM_CH);
    qdev_init_gpio_out_named(dev, s->request, MPC5744P_DMAMUX_REQUEST,
                             MPC5744P_DMAMUX_NUM_CH);
    qdev_init_gpio_out_named(dev, s->slot_ack, MPC5744P_DMAMUX_SLOT_ACK,
                             MPC5744P_DMAMUX_NUM_SLOTS);
}

static void dmamux_realize(DeviceState *dev, Error **errp)
{
    MPC5744PDMAMUXState *s = MPC5744P_DMAMUX(dev);

    if (s->always_first == 0 || s->always_first +
        MPC5744P_DMAMUX_NUM_ALWAYS > MPC5744P_DMAMUX_NUM_SLOTS) {
        error_setg(errp, "always-first must be 1-%d",
                   MPC5744P_DMAMUX_NUM_SLOTS - MPC5744P_DMAMUX_NUM_ALWAYS);
    }
}

static const Property dmamux_properties[] = {
    DEFINE_PROP_UINT8("always-first", MPC5744PDMAMUXState, always_first, 28),
};

static const VMStateDescription vmstate_dmamux = {
    .name = TYPE_MPC5744P_DMAMUX,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8_ARRAY(chcfg, MPC5744PDMAMUXState,
                            MPC5744P_DMAMUX_NUM_CH),
        VMSTATE_UINT64(slot_level, MPC5744PDMAMUXState),
        VMSTATE_BOOL_ARRAY(trig_armed, MPC5744PDMAMUXState,
                           MPC5744P_DMAMUX_NUM_TRIG),
        VMSTATE_END_OF_LIST()
    },
};

static void dmamux_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);
    ResettableClass *rc = RESETTABLE_CLASS(oc);

    dc->desc = "MPC5744P DMA channel multiplexer (e200 fork)";
    dc->realize = dmamux_realize;
    dc->vmsd = &vmstate_dmamux;
    rc->phases.hold = dmamux_reset_hold;
    rc->phases.exit = dmamux_reset_exit;
    device_class_set_props(dc, dmamux_properties);
}

static const TypeInfo dmamux_info = {
    .name = TYPE_MPC5744P_DMAMUX,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PDMAMUXState),
    .instance_init = dmamux_init,
    .class_init = dmamux_class_init,
};

static void dmamux_register_types(void)
{
    type_register_static(&dmamux_info);
}

type_init(dmamux_register_types)
