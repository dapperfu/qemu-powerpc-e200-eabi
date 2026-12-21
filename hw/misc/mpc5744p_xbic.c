/*
 * MPC5744P Crossbar Integrity Checker (XBIC_0, XBIC_1)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * this is not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * Registers (MPC5744PRM 18.5; 32-bit accesses only, anything else, a
 * reserved offset, a write to a read-only register or a user mode access
 * is an error termination):
 *   0x0 MCR  R/W  SE0-7, ME0-7 integrity check enables; reset
 *                 0xFFFF_0000 (18.5.1)
 *   0x4 EIR  R/W  EIE, SLV, MST, SYN error injection (18.5.2)
 *   0x8 ESR  R    VLD, DPSE0-7, DPME0-7, SLV, MST, SYN (18.5.3)
 *   0xC EAR  R    address of the transfer in error (18.5.4)
 * ESR and EAR are cleared only by reset.
 *
 * QEMU does not corrupt crossbar transfers, so the integrity check never
 * fails by itself. Error injection does: writing EIR with EIE set and a
 * non-zero SYN, while MCR enables the target slave port, records SLV, MST
 * and SYN in ESR with VLD set and pulses the "ncf" GPIO output, the fault
 * line to the FCCU (18.6). The model has no view of crossbar transfers,
 * so it reports one fault per such EIR write, as if the next targeted
 * transfer had happened, and EAR reads 0.
 *
 * XBIC_0 checks the logical masters and slaves 0, 2, 4, 5, 7; XBIC_1 the
 * DMA (M0), SIPI (M1) and ENET (M2) concentrator inputs and slave 0, the
 * crossbar M5 port (Addendum 2.4.1). All MCR bits are kept for both.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/core/irq.h"
#include "hw/misc/mpc5744p_xbic.h"
#include "migration/vmstate.h"

#define A_MCR           0x0
#define A_EIR           0x4
#define A_ESR           0x8
#define A_EAR           0xC

#define MCR_MASK        0xFFFF0000u
#define MCR_SE(n)       (0x80000000u >> (n))

#define EIR_EIE         0x80000000u
#define EIR_MASK        0x80007FFFu
#define EIR_SLV(v)      (((v) >> 12) & 7)
#define EIR_SYN(v)      ((v) & 0xFF)

#define ESR_VLD         0x80000000u
#define ESR_INFO_MASK   0x00007FFFu     /* SLV, MST, SYN as in EIR */

static void xbic_inject(MPC5744PXBICState *s)
{
    if (!(s->eir & EIR_EIE) || !EIR_SYN(s->eir)) {
        return;
    }
    if (!(s->mcr & MCR_SE(EIR_SLV(s->eir)))) {
        return;
    }
    s->esr = (s->esr & ~ESR_INFO_MASK) | ESR_VLD | (s->eir & ESR_INFO_MASK);
    s->ear = 0;
    qemu_log_mask(LOG_UNIMP, "mpc5744p-xbic: injected error reported "
                  "once, with EAR 0; no transfer is observed\n");
    qemu_irq_pulse(s->ncf);
}

static MemTxResult xbic_read(void *opaque, hwaddr addr, uint64_t *data,
                             unsigned size, MemTxAttrs attrs)
{
    MPC5744PXBICState *s = opaque;

    if (attrs.user) {
        return MEMTX_ERROR;
    }
    switch (addr) {
    case A_MCR:
        *data = s->mcr;
        break;
    case A_EIR:
        *data = s->eir;
        break;
    case A_ESR:
        *data = s->esr;
        break;
    case A_EAR:
        *data = s->ear;
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-xbic: read of reserved "
                      "offset 0x%" HWADDR_PRIx "\n", addr);
        return MEMTX_ERROR;
    }
    return MEMTX_OK;
}

static MemTxResult xbic_write(void *opaque, hwaddr addr, uint64_t data,
                              unsigned size, MemTxAttrs attrs)
{
    MPC5744PXBICState *s = opaque;

    if (attrs.user) {
        return MEMTX_ERROR;
    }
    switch (addr) {
    case A_MCR:
        s->mcr = data & MCR_MASK;
        break;
    case A_EIR:
        s->eir = data & EIR_MASK;
        xbic_inject(s);
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-xbic: write to read-only "
                      "or reserved offset 0x%" HWADDR_PRIx "\n", addr);
        return MEMTX_ERROR;
    }
    return MEMTX_OK;
}

static const MemoryRegionOps xbic_ops = {
    .read_with_attrs = xbic_read,
    .write_with_attrs = xbic_write,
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

static void xbic_reset(DeviceState *dev)
{
    MPC5744PXBICState *s = MPC5744P_XBIC(dev);

    s->mcr = MCR_MASK;
    s->eir = 0;
    s->esr = 0;
    s->ear = 0;
}

static void xbic_init(Object *obj)
{
    MPC5744PXBICState *s = MPC5744P_XBIC(obj);

    memory_region_init_io(&s->mmio, obj, &xbic_ops, s, TYPE_MPC5744P_XBIC,
                          MPC5744P_XBIC_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    qdev_init_gpio_out_named(DEVICE(obj), &s->ncf, "ncf", 1);
}

static const VMStateDescription vmstate_xbic = {
    .name = TYPE_MPC5744P_XBIC,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(mcr, MPC5744PXBICState),
        VMSTATE_UINT32(eir, MPC5744PXBICState),
        VMSTATE_UINT32(esr, MPC5744PXBICState),
        VMSTATE_UINT32(ear, MPC5744PXBICState),
        VMSTATE_END_OF_LIST()
    },
};

static void xbic_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->desc = "MPC5744P crossbar integrity checker (e200 fork)";
    dc->vmsd = &vmstate_xbic;
    device_class_set_legacy_reset(dc, xbic_reset);
}

static const TypeInfo xbic_info = {
    .name          = TYPE_MPC5744P_XBIC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PXBICState),
    .instance_init = xbic_init,
    .class_init    = xbic_class_init,
};

static void xbic_register_types(void)
{
    type_register_static(&xbic_info);
}

type_init(xbic_register_types)
