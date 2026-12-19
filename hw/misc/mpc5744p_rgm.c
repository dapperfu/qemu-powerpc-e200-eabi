/*
 * MPC5744P Reset Generation Module (MC_RGM)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q6.
 *
 * Reference: reference/MPC5744PRM.pdf, Rev. 6, 06/2016, chapter 54. Register
 * map of 54.3: DES 0x000 (reset 0x00000001), DERD 0x010, DBRE 0x030, FES
 * 0x300, FERD 0x310, FEAR 0x320, FBRE 0x330 (0x01800468), FESS 0x340
 * (0x00000040) and the byte-wide FRET 0x604 (0x0F) and DRET 0x608.
 *
 * Modelled:
 *   - the reset causes: DES[F_POR] at power-on (the first reset of the
 *     machine); DES[F_SOFT_DEST] and FES[F_SOFT_FUNC] from the MC_ME RESET
 *     requests; FES[F_FCCU_SOFT] and [F_FCCU_HARD] from the FCCU inputs; a
 *     reset with no source, such as system_reset from the monitor, is the
 *     RESET_B pin and sets FES[F_EXR]. The flags are kept over every reset
 *     but power-on and cleared by writing 1 (54.3.1, 54.3.4);
 *   - a 'functional' source disabled in FERD does not reset: it raises
 *     the alternate event of Table 54-2, a SAFE request to MC_ME or the
 *     vector 255 interrupt by FEAR, until its FES flag is cleared (54.4.5);
 *     a disabled 'destructive' source does nothing but set its flag;
 *   - DERD and FERD can be written once per byte (54.3.2, 54.3.5); FERD,
 *     FEAR, FBRE, FESS and FRET go back to their reset values on a
 *     'destructive' reset, DES and DERD only at power-on;
 *   - 'functional' reset escalation (54.4.6): with FRET non-zero, the
 *     FRET-th 'functional' or external reset since the last FRET write
 *     becomes 'destructive' and sets DES[F_EDR].
 * Not modelled: the reset phases and FESS short sequences (every reset is
 * QEMU's whole-machine reset, which keeps RAM), 'destructive' reset
 * escalation (DRET is stored and logged as LOG_UNIMP), RESET_B as an
 * output (FBRE), and the voltage, temperature, JTAG, STCU and flash
 * sources, which nothing in the model raises.
 *
 * The SWT: on this chip an SWT reset request is non-critical fault
 * NCF[14] of the FCCU (7.9.2), and the FCCU reaction to NCF[14], which
 * resets to "no reset reaction" (FCCU_NCFS_CFG0, 2.4.13), decides whether
 * it becomes a short (F_FCCU_SOFT) or long (F_FCCU_HARD) functional
 * reset. Until the FCCU is modelled, an SWT request is logged as
 * LOG_UNIMP and the reset that follows sets no flag (it is not counted
 * as an external reset either); see the plan's Open items.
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
#include "hw/misc/mpc5744p_rgm.h"
#include "migration/vmstate.h"
#include "system/runstate.h"
#include "trace.h"

#define A_DES       0x000
#define A_DERD      0x010
#define A_DBRE      0x030
#define A_FES       0x300
#define A_FERD      0x310
#define A_FEAR      0x320
#define A_FBRE      0x330
#define A_FESS      0x340
#define A_FRET      0x604
#define A_DRET      0x608

/* DES and DERD bits (54.3.1-54.3.2) */
#define DES_POR         0x00000001u
#define DES_SOFT_DEST   0x00000008u
#define DES_EDR         0x00000100u
#define DES_MASK        0x01800339u

/* FES and the registers that follow it (54.3.4-54.3.8) */
#define FES_EXR         0x00000001u
#define FES_SOFT_FUNC   0x00000008u
#define FES_FCCU_HARD   0x00000020u
#define FES_FCCU_SOFT   0x00000040u
#define FES_MASK        0x0180046Du
#define FERD_MASK       0x0180046Cu
#define FEAR_MASK       0x01800400u
#define FBRE_RESET      0x01800468u
#define FESS_RESET      0x00000040u
#define FRET_RESET      0x0F

static void rgm_update(MPC5744PRGMState *s)
{
    uint32_t alt = s->fes & s->ferd & FERD_MASK;

    qemu_set_irq(s->irq, !!(alt & s->fear));
    qemu_set_irq(s->safe_request, !!(alt & ~s->fear));
}

/* One more 'functional' or external reset (54.4.6) */
static void rgm_count_functional(MPC5744PRGMState *s)
{
    if (s->fret && ++s->func_count >= s->fret) {
        s->des |= DES_EDR;
        s->dest_pending = true;
    }
}

static void rgm_reset_request(MPC5744PRGMState *s)
{
    s->event_seen = true;
    qemu_system_reset_request(SHUTDOWN_CAUSE_GUEST_RESET);
}

static void rgm_functional(MPC5744PRGMState *s, uint32_t bit)
{
    s->fes |= bit;
    if (s->ferd & bit) {
        rgm_update(s);
        return;
    }
    rgm_count_functional(s);
    rgm_reset_request(s);
}

static void rgm_event(void *opaque, int n, int level)
{
    MPC5744PRGMState *s = opaque;

    if (!level) {
        return;
    }
    trace_mpc5744p_rgm_event(n);
    switch (n) {
    case MPC5744P_RGM_EV_SOFT_FUNC:
        rgm_functional(s, FES_SOFT_FUNC);
        break;
    case MPC5744P_RGM_EV_FCCU_SOFT:
        rgm_functional(s, FES_FCCU_SOFT);
        break;
    case MPC5744P_RGM_EV_FCCU_HARD:
        rgm_functional(s, FES_FCCU_HARD);
        break;
    case MPC5744P_RGM_EV_SOFT_DEST:
        s->des |= DES_SOFT_DEST;
        if (!(s->derd & DES_SOFT_DEST)) {
            s->dest_pending = true;
            rgm_reset_request(s);
        }
        break;
    case MPC5744P_RGM_EV_SWT:
        /* The SWT resets the machine itself through -action watchdog */
        s->event_seen = true;
        qemu_log_mask(LOG_UNIMP, "mpc5744p-rgm: SWT reset request: the "
                      "FCCU NCF[14] reaction that would choose the reset "
                      "flag is not modelled; no flag is set\n");
        break;
    }
}

static uint32_t rgm_read32(MPC5744PRGMState *s, hwaddr addr)
{
    switch (addr) {
    case A_DES:
        return s->des;
    case A_DERD:
        return s->derd;
    case A_DBRE:
        return 0;   /* every 'destructive' reset asserts RESET_B */
    case A_FES:
        return s->fes;
    case A_FERD:
        return s->ferd;
    case A_FEAR:
        return s->fear;
    case A_FBRE:
        return s->fbre;
    case A_FESS:
        return s->fess;
    case A_FRET:
        return s->fret << 24;
    case A_DRET:
        return s->dret << 24;
    }
    return 0;
}

static uint64_t rgm_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PRGMState *s = opaque;
    uint64_t val = extract32(rgm_read32(s, addr & ~3),
                             (4 - size - (addr & 3)) * 8, size * 8);

    trace_mpc5744p_rgm_read(addr, val, size);
    return val;
}

/* Write @val to the bytes of a write-once register not yet written */
static uint32_t rgm_write_once(uint32_t old, uint32_t val, uint32_t bytes,
                               uint8_t *written, uint32_t mask)
{
    int i;

    for (i = 0; i < 4; i++) {
        uint32_t b = 0xffu << (8 * i);

        if ((bytes & b) && !(*written & BIT(i))) {
            old = (old & ~(b & mask)) | (val & b & mask);
            *written |= BIT(i);
        }
    }
    return old;
}

static void rgm_write(void *opaque, hwaddr addr, uint64_t data,
                      unsigned size)
{
    MPC5744PRGMState *s = opaque;
    uint32_t bytes = deposit32(0, (4 - size - (addr & 3)) * 8, size * 8,
                               ~0u);
    uint32_t val = deposit32(0, (4 - size - (addr & 3)) * 8, size * 8,
                             data);

    trace_mpc5744p_rgm_write(addr, data, size);
    switch (addr & ~3) {
    case A_DES:
        s->des &= ~(val & DES_MASK);
        break;
    case A_DERD:
        s->derd = rgm_write_once(s->derd, val, bytes, &s->derd_written,
                                 DES_MASK);
        break;
    case A_FES:
        s->fes &= ~(val & FES_MASK);
        break;
    case A_FERD:
        s->ferd = rgm_write_once(s->ferd, val, bytes, &s->ferd_written,
                                 FERD_MASK);
        break;
    case A_FEAR:
        s->fear = (s->fear & ~(bytes & FEAR_MASK)) | (val & FEAR_MASK);
        break;
    case A_FBRE:
        s->fbre = (s->fbre & ~(bytes & FES_MASK)) | (val & FES_MASK);
        break;
    case A_FESS:
        s->fess = (s->fess & ~(bytes & FERD_MASK)) | (val & FERD_MASK);
        break;
    case A_FRET:
        if (bytes & 0xff000000u) {
            /* Any write resets the counter (54.3.9) */
            s->fret = (val >> 24) & 0xf;
            s->func_count = 0;
        }
        break;
    case A_DRET:
        if (bytes & 0xff000000u) {
            s->dret = (val >> 24) & 0xf;
            if (s->dret) {
                qemu_log_mask(LOG_UNIMP, "mpc5744p-rgm: 'destructive' "
                              "reset escalation is not modelled\n");
            }
        }
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-rgm: write to read-only "
                      "or reserved offset 0x%" HWADDR_PRIx "\n", addr);
        break;
    }
    rgm_update(s);
}

static const MemoryRegionOps rgm_ops = {
    .read = rgm_read,
    .write = rgm_write,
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

static void rgm_reset_hold(Object *obj, ResetType type)
{
    MPC5744PRGMState *s = MPC5744P_RGM(obj);

    if (!s->powered) {
        s->des = DES_POR;
        s->derd = 0;
        s->derd_written = 0;
        s->fes = 0;
        s->dret = 0;
        s->dest_pending = true;
        s->powered = true;
    } else if (!s->event_seen) {
        /* No source: the RESET_B pin */
        s->fes |= FES_EXR;
        rgm_count_functional(s);
    }
    if (s->dest_pending) {
        s->ferd = 0;
        s->ferd_written = 0;
        s->fear = 0;
        s->fbre = FBRE_RESET;
        s->fess = FESS_RESET;
        s->fret = FRET_RESET;
        s->func_count = 0;
    }
    s->event_seen = false;
    s->dest_pending = false;
}

static void rgm_reset_exit(Object *obj, ResetType type)
{
    rgm_update(MPC5744P_RGM(obj));
}

static void rgm_init(Object *obj)
{
    MPC5744PRGMState *s = MPC5744P_RGM(obj);

    memory_region_init_io(&s->mmio, obj, &rgm_ops, s, TYPE_MPC5744P_RGM,
                          MPC5744P_RGM_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq);
    qdev_init_gpio_in_named(DEVICE(obj), rgm_event, "event",
                            MPC5744P_RGM_NUM_EV);
    qdev_init_gpio_out_named(DEVICE(obj), &s->safe_request,
                             "safe-request", 1);
}

static const VMStateDescription vmstate_rgm = {
    .name = TYPE_MPC5744P_RGM,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(des, MPC5744PRGMState),
        VMSTATE_UINT32(derd, MPC5744PRGMState),
        VMSTATE_UINT32(fes, MPC5744PRGMState),
        VMSTATE_UINT32(ferd, MPC5744PRGMState),
        VMSTATE_UINT32(fear, MPC5744PRGMState),
        VMSTATE_UINT32(fbre, MPC5744PRGMState),
        VMSTATE_UINT32(fess, MPC5744PRGMState),
        VMSTATE_UINT8(fret, MPC5744PRGMState),
        VMSTATE_UINT8(dret, MPC5744PRGMState),
        VMSTATE_UINT8(derd_written, MPC5744PRGMState),
        VMSTATE_UINT8(ferd_written, MPC5744PRGMState),
        VMSTATE_UINT32(func_count, MPC5744PRGMState),
        VMSTATE_BOOL(powered, MPC5744PRGMState),
        VMSTATE_BOOL(event_seen, MPC5744PRGMState),
        VMSTATE_BOOL(dest_pending, MPC5744PRGMState),
        VMSTATE_END_OF_LIST()
    },
};

static void rgm_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "MPC5744P reset generation module (e200 fork)";
    dc->vmsd = &vmstate_rgm;
    rc->phases.hold = rgm_reset_hold;
    rc->phases.exit = rgm_reset_exit;
}

static const TypeInfo rgm_info = {
    .name          = TYPE_MPC5744P_RGM,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PRGMState),
    .instance_init = rgm_init,
    .class_init    = rgm_class_init,
};

static void rgm_register_types(void)
{
    type_register_static(&rgm_info);
}

type_init(rgm_register_types)
