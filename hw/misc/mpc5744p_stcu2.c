/*
 * MPC5744P Self-Test Control Unit (STCU2)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p);
 * not an upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU. Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * Registers (MPC5744PRM 70.3, 70.5; 8, 16 and 32-bit accesses):
 *   0x004 RUNSW           bit 31 (RUNSW) starts a shutdown self-test
 *   0x008 SKC         W   key1 0x753F924E then key2 0x8AC06DB1 (70.3.2)
 *   0x00C CFG, 0x014 WDG, 0x03C LBRMSW                     (70.3.3-5)
 *   0x100 + 0x40 n  LBn_CTRL, +0x04 LBn_PCS, +0x20 LBn_MISRELSW,
 *                   +0x24 LBn_MISREHSW, n = 0..3          (70.3.6-9)
 *   0x600 + 4 n     MBn_CTRL, n = 0..26                    (70.3.10)
 *   0x024 ERR_STAT        CFSF/NCFSF writable, the rest read-only
 *   0x02C LBS, 0x030 LBE, 0x034 LBSSW, 0x038 LBESW         (R)
 *   0x044 MBSL, 0x050 MBEL, 0x05C MBSLSW, 0x068 MBELSW     (R)
 * The configuration registers take writes only after the key sequence;
 * the chip ends a locked write, a wrong key, a write to a read-only
 * register or an access to an unmapped offset with a transfer error
 * (70.3), here a guest error log and no effect.
 *
 * Self-tests always pass, at once. QEMU has no gate-level logic and no
 * RAM arrays with faults for LBIST and MBIST to find, so every LBIST
 * MISR signature and every MBIST would match: the result is that of a
 * good chip. Reset therefore shows a finished, passed startup self-test
 * (LBS, LBE = 4 LBISTs, MBSL, MBEL = 27 MBISTs, ERR_STAT 0), and a write
 * of RUNSW after the keys completes a shutdown self-test at once with
 * every end and pass flag set (LBSSW, LBESW, MBSLSW, MBELSW) and no
 * error, then pulses "functional-reset" for the long functional reset
 * that follows it (70.6.3.3). The shutdown results survive a device
 * reset, as they survive that functional reset on the chip.
 *
 * Not modelled: the 4096-cycle write access watchdog, the LBIST/MBIST
 * watchdogs (WDG), and DCL_IPS0 at 0xFFC00104, which is outside this
 * block.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/core/irq.h"
#include "hw/misc/mpc5744p_stcu2.h"
#include "migration/vmstate.h"

#define A_RUNSW         0x004
#define A_SKC           0x008
#define A_CFG           0x00C
#define A_WDG           0x014
#define A_ERR_STAT      0x024
#define A_LBS           0x02C
#define A_LBE           0x030
#define A_LBSSW         0x034
#define A_LBESW         0x038
#define A_LBRMSW        0x03C
#define A_MBSL          0x044
#define A_MBEL          0x050
#define A_MBSLSW        0x05C
#define A_MBELSW        0x068
#define A_LB_BASE       0x100
#define A_MB_BASE       0x600

#define SKC_KEY1        0x753F924Eu
#define SKC_KEY2        0x8AC06DB1u

#define RUNSW_RUN       (1u << 0)

/* ERR_STAT (70.5.1) */
#define ERR_NCFSF       (1u << 8)
#define ERR_CFSF        (1u << 9)
#define ERR_SW_MASK     0x001B0000u     /* LOCKESW WDTOSW ENGESW INVPSW */
#define ERR_FSF_MASK    (ERR_CFSF | ERR_NCFSF)

#define LB_ALL          MAKE_64BIT_MASK(0, MPC5744P_STCU2_NUM_LBIST)
#define MB_ALL          MAKE_64BIT_MASK(0, MPC5744P_STCU2_NUM_MBIST)

enum {
    NCF_CTRL,
    NCF_CF,
    NCF_NCF,
};

/* The register at @off; *ro is set for the status registers */
static uint32_t *stcu2_reg(MPC5744PSTCU2State *s, hwaddr off, bool *ro)
{
    *ro = false;
    if (off >= A_LB_BASE &&
        off < A_LB_BASE + 0x40 * MPC5744P_STCU2_NUM_LBIST) {
        unsigned n = (off - A_LB_BASE) / 0x40;

        switch (off & 0x3F) {
        case 0x00:
            return &s->lb_ctrl[n];
        case 0x04:
            return &s->lb_pcs[n];
        case 0x20:
            return &s->lb_misrel[n];
        case 0x24:
            return &s->lb_misreh[n];
        }
        return NULL;
    }
    if (off >= A_MB_BASE && off < A_MB_BASE + 4 * MPC5744P_STCU2_NUM_MBIST) {
        return &s->mb_ctrl[(off - A_MB_BASE) / 4];
    }
    switch (off) {
    case A_RUNSW:
        return &s->runsw;
    case A_CFG:
        return &s->cfg;
    case A_WDG:
        return &s->wdg;
    case A_LBRMSW:
        return &s->lbrmsw;
    case A_ERR_STAT:
        return &s->err_stat;
    }
    *ro = true;
    switch (off) {
    case A_LBS:
        return &s->lbs;
    case A_LBE:
        return &s->lbe;
    case A_LBSSW:
        return &s->lbssw;
    case A_LBESW:
        return &s->lbesw;
    case A_MBSL:
        return &s->mbsl;
    case A_MBEL:
        return &s->mbel;
    case A_MBSLSW:
        return &s->mbslsw;
    case A_MBELSW:
        return &s->mbelsw;
    }
    return NULL;
}

static void stcu2_update(MPC5744PSTCU2State *s)
{
    qemu_set_irq(s->ncf[NCF_CTRL], 0);
    qemu_set_irq(s->ncf[NCF_CF], !!(s->err_stat & ERR_CFSF));
    qemu_set_irq(s->ncf[NCF_NCF], !!(s->err_stat & ERR_NCFSF));
}

/* A shutdown self-test: every BIST ends and passes (see the header) */
static void stcu2_run(MPC5744PSTCU2State *s)
{
    s->err_stat &= ~ERR_SW_MASK;
    s->lbssw = LB_ALL;
    s->lbesw = LB_ALL;
    s->mbslsw = MB_ALL;
    s->mbelsw = MB_ALL;
    s->runsw &= ~RUNSW_RUN;
    s->unlocked = false;
    s->key1 = false;
    stcu2_update(s);
    qemu_irq_pulse(s->functional_reset);
}

static void stcu2_skc(MPC5744PSTCU2State *s, uint32_t val)
{
    if (val == SKC_KEY1 && !s->key1) {
        s->key1 = true;
        s->unlocked = false;
        return;
    }
    if (val == SKC_KEY2 && (s->key1 || s->unlocked)) {
        /* key2 alone restarts the access watchdog (70.3.2) */
        s->key1 = false;
        s->unlocked = true;
        return;
    }
    qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-stcu2: wrong STCU_SKC key "
                  "0x%08" PRIx32 ", write access locked\n", val);
    s->key1 = false;
    s->unlocked = false;
}

static uint64_t stcu2_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PSTCU2State *s = opaque;
    unsigned shift = (4 - (addr & 3) - size) * 8;
    uint32_t *reg;
    bool ro;

    if ((addr & ~3) == A_SKC) {
        return 0;           /* not readable: reads 0 (70.3.2) */
    }
    reg = stcu2_reg(s, addr & ~3, &ro);
    if (!reg) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-stcu2: read from "
                      "unmapped offset 0x%" HWADDR_PRIx "\n", addr);
        return 0;
    }
    return (*reg >> shift) & MAKE_64BIT_MASK(0, size * 8);
}

static void stcu2_write(void *opaque, hwaddr addr, uint64_t val64,
                        unsigned size)
{
    MPC5744PSTCU2State *s = opaque;
    hwaddr off = addr & ~3;
    unsigned shift = (4 - (addr & 3) - size) * 8;
    uint32_t mask = MAKE_64BIT_MASK(0, size * 8) << shift;
    uint32_t val = (uint32_t)val64 << shift;
    uint32_t *reg;
    bool ro;

    if (off == A_SKC) {
        if (size != 4) {
            qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-stcu2: %u-byte "
                          "STCU_SKC write\n", size);
            s->key1 = false;
            s->unlocked = false;
            return;
        }
        stcu2_skc(s, val);
        return;
    }
    if (s->key1) {
        /* key1 and key2 must be consecutive */
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-stcu2: write between the "
                      "STCU_SKC keys, write access locked\n");
        s->key1 = false;
        s->unlocked = false;
        return;
    }

    reg = stcu2_reg(s, off, &ro);
    if (!reg || ro) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-stcu2: write to %s offset "
                      "0x%" HWADDR_PRIx "\n", reg ? "read-only" : "unmapped",
                      addr);
        return;
    }

    if (off == A_ERR_STAT) {
        /* CFSF/NCFSF are free; other bits must be written unchanged */
        if ((val ^ s->err_stat) & mask & ~ERR_FSF_MASK) {
            qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-stcu2: write changes "
                          "read-only STCU_ERR_STAT bits\n");
        }
        mask &= ERR_FSF_MASK;
        s->err_stat = (s->err_stat & ~mask) | (val & mask);
        stcu2_update(s);
        return;
    }

    if (!s->unlocked) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-stcu2: write to 0x%"
                      HWADDR_PRIx " without the STCU_SKC keys\n", addr);
        return;
    }
    *reg = (*reg & ~mask) | (val & mask);
    if (off == A_RUNSW && (s->runsw & RUNSW_RUN)) {
        stcu2_run(s);
    }
}

static const MemoryRegionOps stcu2_ops = {
    .read = stcu2_read,
    .write = stcu2_write,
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

static void stcu2_reset(DeviceState *dev)
{
    MPC5744PSTCU2State *s = MPC5744P_STCU2(dev);

    s->unlocked = false;
    s->key1 = false;
    s->runsw = 0;
    s->cfg = 0;
    s->wdg = 0;
    s->lbrmsw = 0;
    memset(s->lb_ctrl, 0, sizeof(s->lb_ctrl));
    memset(s->lb_pcs, 0, sizeof(s->lb_pcs));
    memset(s->lb_misrel, 0, sizeof(s->lb_misrel));
    memset(s->lb_misreh, 0, sizeof(s->lb_misreh));
    memset(s->mb_ctrl, 0, sizeof(s->mb_ctrl));

    /* The startup self-test has run and passed */
    s->err_stat &= ERR_SW_MASK;
    s->lbs = LB_ALL;
    s->lbe = LB_ALL;
    s->mbsl = MB_ALL;
    s->mbel = MB_ALL;
    /* LBSSW, LBESW, MBSLSW and MBELSW keep the last shutdown self-test */
    stcu2_update(s);
}

static void stcu2_init(Object *obj)
{
    MPC5744PSTCU2State *s = MPC5744P_STCU2(obj);

    memory_region_init_io(&s->mmio, obj, &stcu2_ops, s, TYPE_MPC5744P_STCU2,
                          MPC5744P_STCU2_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
    qdev_init_gpio_out_named(DEVICE(obj), s->ncf, MPC5744P_STCU2_NCF_NAME,
                             MPC5744P_STCU2_NUM_NCF);
    qdev_init_gpio_out_named(DEVICE(obj), &s->functional_reset,
                             MPC5744P_STCU2_RESET_NAME, 1);
}

static const VMStateDescription vmstate_stcu2 = {
    .name = TYPE_MPC5744P_STCU2,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(unlocked, MPC5744PSTCU2State),
        VMSTATE_BOOL(key1, MPC5744PSTCU2State),
        VMSTATE_UINT32(runsw, MPC5744PSTCU2State),
        VMSTATE_UINT32(cfg, MPC5744PSTCU2State),
        VMSTATE_UINT32(wdg, MPC5744PSTCU2State),
        VMSTATE_UINT32(lbrmsw, MPC5744PSTCU2State),
        VMSTATE_UINT32_ARRAY(lb_ctrl, MPC5744PSTCU2State,
                             MPC5744P_STCU2_NUM_LBIST),
        VMSTATE_UINT32_ARRAY(lb_pcs, MPC5744PSTCU2State,
                             MPC5744P_STCU2_NUM_LBIST),
        VMSTATE_UINT32_ARRAY(lb_misrel, MPC5744PSTCU2State,
                             MPC5744P_STCU2_NUM_LBIST),
        VMSTATE_UINT32_ARRAY(lb_misreh, MPC5744PSTCU2State,
                             MPC5744P_STCU2_NUM_LBIST),
        VMSTATE_UINT32_ARRAY(mb_ctrl, MPC5744PSTCU2State,
                             MPC5744P_STCU2_NUM_MBIST),
        VMSTATE_UINT32(err_stat, MPC5744PSTCU2State),
        VMSTATE_UINT32(lbs, MPC5744PSTCU2State),
        VMSTATE_UINT32(lbe, MPC5744PSTCU2State),
        VMSTATE_UINT32(lbssw, MPC5744PSTCU2State),
        VMSTATE_UINT32(lbesw, MPC5744PSTCU2State),
        VMSTATE_UINT32(mbsl, MPC5744PSTCU2State),
        VMSTATE_UINT32(mbel, MPC5744PSTCU2State),
        VMSTATE_UINT32(mbslsw, MPC5744PSTCU2State),
        VMSTATE_UINT32(mbelsw, MPC5744PSTCU2State),
        VMSTATE_END_OF_LIST()
    },
};

static void stcu2_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->desc = "MPC5744P self-test control unit (e200 fork)";
    dc->vmsd = &vmstate_stcu2;
    device_class_set_legacy_reset(dc, stcu2_reset);
}

static const TypeInfo stcu2_info = {
    .name          = TYPE_MPC5744P_STCU2,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PSTCU2State),
    .instance_init = stcu2_init,
    .class_init    = stcu2_class_init,
};

static void stcu2_register_types(void)
{
    type_register_static(&stcu2_info);
}

type_init(stcu2_register_types)
