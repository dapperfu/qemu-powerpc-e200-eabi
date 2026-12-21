/*
 * MPC5744P Power Control Unit (MC_PCU) and Power Management Controller
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q6 (fidelity R).
 *
 * Reference: reference/MPC5744PRM.pdf, Rev. 6, 06/2016, chapter 58 (MC_PCU:
 * PCONF0 0x000 reads 0x000005FF, PSTAT 0x040 reads 0x00000001; both
 * read-only) and chapter 57 (PMC at +0x400; the registers, reset values
 * and fields of the memory map and 57.2.1-57.2.14).
 *
 * A register file: read-only registers keep their reset values, the
 * writable fields of each register take what is written and the reserved
 * bits read 0. The supplies are always good and the temperature in range,
 * so no event flag ever sets and the write-1-to-clear registers (ESR_0,
 * ESR_TD, VD_UTST[ST_DONE]) read 0. Writes that would act on the analog
 * part - PMCCR, FIR (fault injection into the FCCU) and the voltage
 * detector self test of VD_UTST - are stored where the register keeps a
 * value and logged as LOG_UNIMP.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/bitops.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/misc/mpc5744p_pcu.h"
#include "migration/vmstate.h"
#include "trace.h"

#define A_PCONF0        0x000
#define A_PSTAT         0x040
#define PCONF0_VALUE    0x000005FFu
#define PSTAT_VALUE     0x00000001u

/* PMC registers, as offsets from the PMC base */
#define A_PMCSR     0x000
#define A_RSSR      0x004
#define A_PMCCR     0x008
#define A_IER       0x010
#define A_ESR_0     0x020
#define A_REE_0     0x030
#define A_RES_0     0x040
#define A_FIR       0x070
#define A_ESR_TD    0x100
#define A_REE_TD    0x104
#define A_RES_TD    0x108
#define A_CTL_TD    0x10C
#define A_STTW      0x13C
#define A_VD_UTST   0x140

typedef struct {
    hwaddr addr;
    uint32_t reset;
    uint32_t rw;            /* bits that keep a written value */
    bool unimp;             /* a write acts on the analog part */
} PMCReg;

static const PMCReg pmc_regs[] = {
    { A_PMCSR,   0x00000002, 0 },
    { A_RSSR,    0x00000000, 0 },
    { A_PMCCR,   0x00000002, 0x80000003, true },
    { A_IER,     0x00000000, 0xBF007C98 },
    { A_ESR_0,   0x00000000, 0 },
    { A_REE_0,   0x00007C98, 0x00007C98 },
    { A_RES_0,   0x00000000, 0x00007C98 },
    { A_FIR,     0x00000000, 0, true },
    { A_ESR_TD,  0x00000000, 0 },
    { A_REE_TD,  0x00000000, 0x00000D0D },
    { A_RES_TD,  0x00000000, 0x00000D0D },
    { A_CTL_TD,  0x00000303, 0x00007F7F },
    { A_STTW,    0x0000007F, 0x00000FFF },
    { A_VD_UTST, 0x00000000, 0x000000FF, true },
};

static const PMCReg *pmc_find(hwaddr addr)
{
    int i;

    for (i = 0; i < ARRAY_SIZE(pmc_regs); i++) {
        if (pmc_regs[i].addr == addr) {
            return &pmc_regs[i];
        }
    }
    return NULL;
}

static uint64_t pcu_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PPCUState *s = opaque;
    hwaddr a = addr & ~3;
    uint32_t val = 0;

    if (a == A_PCONF0) {
        val = PCONF0_VALUE;
    } else if (a == A_PSTAT) {
        val = PSTAT_VALUE;
    } else if (a >= MPC5744P_PMC_OFFSET &&
               a < MPC5744P_PMC_OFFSET + MPC5744P_PMC_SIZE) {
        val = s->pmc[(a - MPC5744P_PMC_OFFSET) / 4];
    }
    val = extract32(val, (4 - size - (addr & 3)) * 8, size * 8);
    trace_mpc5744p_pcu_read(addr, val, size);
    return val;
}

static void pcu_write(void *opaque, hwaddr addr, uint64_t data,
                      unsigned size)
{
    MPC5744PPCUState *s = opaque;
    hwaddr a = addr & ~3;
    const PMCReg *r = NULL;
    uint32_t bytes, val, *reg;

    trace_mpc5744p_pcu_write(addr, data, size);
    if (a >= MPC5744P_PMC_OFFSET) {
        r = pmc_find(a - MPC5744P_PMC_OFFSET);
    }
    if (!r) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-pcu: write to read-only "
                      "or reserved offset 0x%" HWADDR_PRIx "\n", addr);
        return;
    }
    bytes = deposit32(0, (4 - size - (addr & 3)) * 8, size * 8, ~0u);
    val = deposit32(0, (4 - size - (addr & 3)) * 8, size * 8, data);
    reg = &s->pmc[r->addr / 4];
    *reg = (*reg & ~(bytes & r->rw)) | (val & r->rw);
    if (r->unimp && (val & bytes)) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p-pcu: PMC register 0x%03"
                      HWADDR_PRIx " acts on the power supplies, which are "
                      "not modelled\n", r->addr);
    }
}

static const MemoryRegionOps pcu_ops = {
    .read = pcu_read,
    .write = pcu_write,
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

static void pcu_reset_hold(Object *obj, ResetType type)
{
    MPC5744PPCUState *s = MPC5744P_PCU(obj);
    int i;

    memset(s->pmc, 0, sizeof(s->pmc));
    for (i = 0; i < ARRAY_SIZE(pmc_regs); i++) {
        s->pmc[pmc_regs[i].addr / 4] = pmc_regs[i].reset;
    }
}

static void pcu_init(Object *obj)
{
    MPC5744PPCUState *s = MPC5744P_PCU(obj);

    memory_region_init_io(&s->mmio, obj, &pcu_ops, s, TYPE_MPC5744P_PCU,
                          MPC5744P_PCU_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
}

static const VMStateDescription vmstate_pcu = {
    .name = TYPE_MPC5744P_PCU,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(pmc, MPC5744PPCUState, MPC5744P_PMC_SIZE / 4),
        VMSTATE_END_OF_LIST()
    },
};

static void pcu_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "MPC5744P MC_PCU and PMC (e200 fork)";
    dc->vmsd = &vmstate_pcu;
    rc->phases.hold = pcu_reset_hold;
}

static const TypeInfo pcu_info = {
    .name          = TYPE_MPC5744P_PCU,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PPCUState),
    .instance_init = pcu_init,
    .class_init    = pcu_class_init,
};

static void pcu_register_types(void)
{
    type_register_static(&pcu_info);
}

type_init(pcu_register_types)
