/*
 * MPC5744P System Timer Module (STM)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU. Plan: plans/qemu-mpc5744p.md, Q7.
 *
 * Reference: MPC5744PRM Rev. 6 chapter 42:
 *   - STM_CR (0x00): CPS (bits 15:8, the counter clock is the module clock
 *     divided by CPS + 1), FRZ, TEN; STM_CNT (0x04), a 32-bit up counter
 *     that runs while TEN is set and that software can write;
 *   - four channels at 0x10 + 0x10 * n: CCR (CEN), CIR (CIF, write 1 to
 *     clear), CMP. An enabled channel sets CIF when STM_CNT equals its
 *     CMP; CIF is the channel's interrupt request.
 * The module clock is the "clk" input, PBRIDGEx_CLK on the MPC5744P
 * (7.9.1: the STM's "system clock" is PBRIDGEx_CLK); an STM whose "clk"
 * is not connected runs at its "clock-frequency" property instead. While
 * the clock is stopped CNT holds its value. Not modelled: CR[FRZ] (the
 * counter does not stop in debug mode).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/bitops.h"
#include "qemu/host-utils.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qapi/error.h"
#include "hw/timer/mpc5744p_stm.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-clock.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"

#define A_CR        0x00
#define A_CNT       0x04
#define A_CH0       0x10
#define A_CH_END    (A_CH0 + 0x10 * MPC5744P_STM_NUM_CHANNELS)
#define CH_CCR      0x0
#define CH_CIR      0x4
#define CH_CMP      0x8

#define CR_TEN      BIT(0)
#define CR_FRZ      BIT(1)
#define CR_CPS_SHIFT 8
#define CR_MASK     (0xff00 | CR_FRZ | CR_TEN)
#define CCR_CEN     BIT(0)
#define CIR_CIF     BIT(0)

static uint32_t stm_div(MPC5744PSTMState *s)
{
    return ((s->cr >> CR_CPS_SHIFT) & 0xff) + 1;
}

/*
 * The time @ticks take, rounded up: CNT has them all by then. The divider
 * goes with the ticks, because muldiv64() takes 32-bit factors.
 */
static uint64_t stm_tick_ns(MPC5744PSTMState *s, uint64_t ticks)
{
    return muldiv64_round_up(ticks * stm_div(s), NANOSECONDS_PER_SECOND,
                             s->clk_hz);
}

static uint32_t stm_count(MPC5744PSTMState *s, int64_t now)
{
    if (!(s->cr & CR_TEN) || !s->clk_hz) {
        return s->cnt;
    }
    return s->cnt + muldiv64(now - s->base_ns, s->clk_hz,
                             NANOSECONDS_PER_SECOND) / stm_div(s);
}

/* Take a snapshot of CNT now, so that CR or CNT can change */
static void stm_sync(MPC5744PSTMState *s, int64_t now)
{
    s->cnt = stm_count(s, now);
    s->base_ns = now;
}

static void stm_update_irq(MPC5744PSTMState *s, int n)
{
    qemu_set_irq(s->irq[n], (s->cir[n] & CIR_CIF) && (s->ccr[n] & CCR_CEN));
}

/* Virtual time at which channel n next matches, or -1 */
static int64_t stm_deadline(MPC5744PSTMState *s, int n, int64_t now)
{
    uint32_t cnt = stm_count(s, now);
    uint32_t delta = s->cmp[n] - cnt;
    uint64_t ticks;
    int64_t t;

    if (!(s->cr & CR_TEN) || !(s->ccr[n] & CCR_CEN) || !s->clk_hz) {
        return -1;
    }
    /* The tick that makes CNT == CMP; a match now was handled already */
    ticks = delta ? delta : (1ULL << 32);
    /* Start of the tick at which CNT reaches cnt + ticks */
    t = s->base_ns + stm_tick_ns(s, (uint64_t)(cnt - s->cnt) + ticks);
    return t;
}

static void stm_schedule(MPC5744PSTMState *s)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t next = -1;
    int n;

    for (n = 0; n < MPC5744P_STM_NUM_CHANNELS; n++) {
        int64_t t = stm_deadline(s, n, now);

        if (t >= 0 && (next < 0 || t < next)) {
            next = t;
        }
    }
    if (next < 0) {
        timer_del(s->timer);
    } else {
        timer_mod(s->timer, next);
    }
}

/*
 * Take the matches since the last snapshot. The timer fires late when the
 * virtual clock follows the host's, so CNT is past CMP by then, and the
 * guest may access the STM first: every CMP that CNT went through counts.
 */
static void stm_match(MPC5744PSTMState *s, int64_t now)
{
    uint32_t cnt = stm_count(s, now);
    uint32_t ticks = cnt - s->cnt;
    int n;

    if (!ticks) {
        return;
    }
    for (n = 0; n < MPC5744P_STM_NUM_CHANNELS; n++) {
        /* CMP is in (s->cnt, cnt], modulo 2^32 */
        if ((s->ccr[n] & CCR_CEN) && cnt - s->cmp[n] < ticks) {
            s->cir[n] |= CIR_CIF;
            stm_update_irq(s, n);
        }
    }
    /* A new snapshot, which keeps the part of a tick that has passed */
    s->base_ns += stm_tick_ns(s, ticks);
    s->cnt = cnt;
}

static void stm_timer_cb(void *opaque)
{
    MPC5744PSTMState *s = opaque;

    stm_match(s, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL));
    stm_schedule(s);
}

static uint64_t stm_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PSTMState *s = opaque;
    int n;

    if (addr == A_CR) {
        return s->cr;
    }
    if (addr == A_CNT) {
        return stm_count(s, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL));
    }
    if (addr < A_CH0 || addr >= A_CH_END) {
        return 0;
    }
    n = (addr - A_CH0) / 0x10;
    switch (addr & 0xf) {
    case CH_CCR:
        return s->ccr[n];
    case CH_CIR:
        stm_match(s, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL));
        return s->cir[n];
    case CH_CMP:
        return s->cmp[n];
    default:
        return 0;
    }
}

static void stm_write(void *opaque, hwaddr addr, uint64_t val, unsigned size)
{
    MPC5744PSTMState *s = opaque;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int n;

    stm_match(s, now);
    if (addr == A_CR) {
        stm_sync(s, now);
        s->cr = val & CR_MASK;
        if (val & CR_FRZ) {
            qemu_log_mask(LOG_UNIMP, "mpc5744p-stm: CR[FRZ] has no "
                          "effect\n");
        }
    } else if (addr == A_CNT) {
        s->cnt = val;
        s->base_ns = now;
    } else if (addr >= A_CH0 && addr < A_CH_END) {
        n = (addr - A_CH0) / 0x10;
        switch (addr & 0xf) {
        case CH_CCR:
            s->ccr[n] = val & CCR_CEN;
            break;
        case CH_CIR:
            s->cir[n] &= ~(val & CIR_CIF);
            break;
        case CH_CMP:
            s->cmp[n] = val;
            break;
        default:
            break;
        }
        stm_update_irq(s, n);
    }
    stm_schedule(s);
}

static const MemoryRegionOps stm_ops = {
    .read = stm_read,
    .write = stm_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static void stm_reset(DeviceState *dev)
{
    MPC5744PSTMState *s = MPC5744P_STM(dev);
    int n;

    s->cr = 0;
    s->cnt = 0;
    s->base_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    for (n = 0; n < MPC5744P_STM_NUM_CHANNELS; n++) {
        s->ccr[n] = 0;
        s->cir[n] = 0;
        s->cmp[n] = 0;
        stm_update_irq(s, n);
    }
    timer_del(s->timer);
}

static uint64_t stm_input_hz(MPC5744PSTMState *s)
{
    return clock_has_source(s->clk) ? clock_get_hz(s->clk) : s->freq_hz;
}

/* A new module clock: CNT keeps what it counted at the old one */
static void stm_clk_update(void *opaque, ClockEvent event)
{
    MPC5744PSTMState *s = opaque;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    stm_match(s, now);
    stm_sync(s, now);
    s->clk_hz = stm_input_hz(s);
    if (s->timer) {
        stm_schedule(s);
    }
}

static void stm_init(Object *obj)
{
    MPC5744PSTMState *s = MPC5744P_STM(obj);
    int n;

    memory_region_init_io(&s->mmio, obj, &stm_ops, s, TYPE_MPC5744P_STM,
                          MPC5744P_STM_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    s->clk = qdev_init_clock_in(DEVICE(obj), "clk", stm_clk_update, s,
                                ClockUpdate);
    for (n = 0; n < MPC5744P_STM_NUM_CHANNELS; n++) {
        sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq[n]);
    }
}

static void stm_realize(DeviceState *dev, Error **errp)
{
    MPC5744PSTMState *s = MPC5744P_STM(dev);

    if (!clock_has_source(s->clk) && s->freq_hz == 0) {
        error_setg(errp, "%s: clock-frequency must not be 0",
                   TYPE_MPC5744P_STM);
        return;
    }
    s->clk_hz = stm_input_hz(s);
    s->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, stm_timer_cb, s);
}

static const VMStateDescription vmstate_stm = {
    .name = TYPE_MPC5744P_STM,
    .version_id = 2,
    .minimum_version_id = 2,
    .fields = (const VMStateField[]) {
        VMSTATE_TIMER_PTR(timer, MPC5744PSTMState),
        VMSTATE_UINT32(cr, MPC5744PSTMState),
        VMSTATE_UINT32(cnt, MPC5744PSTMState),
        VMSTATE_INT64(base_ns, MPC5744PSTMState),
        VMSTATE_UINT64(clk_hz, MPC5744PSTMState),
        VMSTATE_UINT32_ARRAY(ccr, MPC5744PSTMState, MPC5744P_STM_NUM_CHANNELS),
        VMSTATE_UINT32_ARRAY(cir, MPC5744PSTMState, MPC5744P_STM_NUM_CHANNELS),
        VMSTATE_UINT32_ARRAY(cmp, MPC5744PSTMState, MPC5744P_STM_NUM_CHANNELS),
        VMSTATE_END_OF_LIST()
    },
};

static const Property stm_properties[] = {
    DEFINE_PROP_UINT32("clock-frequency", MPC5744PSTMState, freq_hz,
                       40000000),
};

static void stm_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->desc = "MPC5744P system timer module (e200 fork)";
    dc->realize = stm_realize;
    dc->vmsd = &vmstate_stm;
    device_class_set_legacy_reset(dc, stm_reset);
    device_class_set_props(dc, stm_properties);
}

static const TypeInfo stm_info = {
    .name          = TYPE_MPC5744P_STM,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PSTMState),
    .instance_init = stm_init,
    .class_init    = stm_class_init,
};

static void stm_register_types(void)
{
    type_register_static(&stm_info);
}

type_init(stm_register_types)
