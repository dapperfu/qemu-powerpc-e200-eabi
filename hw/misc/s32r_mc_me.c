/*
 * NXP S32R274/S32R372 Mode Entry Module (MC_ME)
 *
 * e200 fork only; not an upstream QEMU file and never to be submitted
 * there (docs/devel/code-provenance.rst). Architecture record:
 * plans/e200/arch/spc56el-spc58-s32r.md.
 *
 * The two chips have the same MC_ME, but the S32R372 has no core 1
 * (z4a): CCTL1 and CADDR1 are missing from its register map. The
 * "core-mask" property says which of cores 1-3 exist.
 *
 * Reference: S32R274RM Rev. 5.1 (2021-06), chapter 67, p. 3421-3542
 * (PDF 3431-3552); S32R372RM Rev. 3.2 (2018-11), chapter 57,
 * p. 2369-2478 (PDF 2377-2486). Section numbers below are those of
 * S32R274RM; the S32R372RM ones are the same with 57 for 67.
 *
 * This is not the MPC5748G MC_ME (hw/misc/mpc5748g_mc_me.c). The two
 * differ in their reset values (GS 0x3013_0010, ME 0x0000_801D), their
 * modes (TEST and HALT0 here, no STANDBY0), the PCTL range (PCTL0-255)
 * and in how a core is released:
 *   - a core whose CADDRn[RMC] is set is reset and starts at
 *     CADDRn[ADDR] on the next mode change that runs it (67.3.59);
 *   - a core enabled for the first time without RMC starts at the BAM
 *     (67.3.56-67.3.58);
 *   - a core disabled in a mode is "frozen with clock gated", so when a
 *     later mode runs it again without RMC it resumes where it was.
 *
 * Modelled:
 *   - mode changes by the two MCTL writes, KEY 0x5AF0 then 0xA50F with
 *     the same TARGET_MODE (67.3.2). A non-existing mode sets
 *     IMTS[S_NMA], a mode that ME disables IMTS[S_DMA], whatever the
 *     key; a target that is not legal from the current mode sets
 *     IMTS[S_MRI] (67.4.6.2). Each also sets IS[I_IMODE]. The legal
 *     targets are those of the mode descriptions (67.4.2.1-67.4.2.7):
 *     RESET and SAFE from any mode, DRUN from SAFE, TEST and RUN0-3,
 *     TEST from DRUN, RUN0-3 from DRUN, SAFE and RUN0-3, and HALT0 and
 *     STOP0 from RUN0-3;
 *   - SAFE, TEST, DRUN and RUN0-3 are entered at once: clocks, regulator
 *     and flash are always ready here, so GS[S_MTRANS] reads 0 and
 *     IS[I_MTC] is set. GS shows the configuration of the new mode;
 *   - RESET and the destructive RESET reset the machine;
 *   - the core release above, and CS showing the running cores
 *     (67.3.55);
 *   - the mode, peripheral and core configurations keep what is
 *     written, within their writable fields.
 * Not modelled, and reported as LOG_UNIMP or LOG_GUEST_ERROR: HALT0 and
 * STOP0 (the chip stays in its mode), the clock switching itself, the
 * peripheral clock gating (PS0-7 read 0), SAFE mode requests from
 * MC_RGM, the interrupt to the INTC (IS and IM keep their values only),
 * invalid mode configurations (IS[I_ICONF]), the transfer error on an
 * access to an unused register, and the user mode protection.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/bitops.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/core/qdev-properties.h"
#include "hw/misc/s32r_mc_me.h"
#include "migration/vmstate.h"
#include "system/runstate.h"

/* Register map (MC_ME memory map, p. 3423-3427 (PDF 3433-3437)) */
#define A_GS        0x000
#define A_MCTL      0x004
#define A_ME        0x008
#define A_IS        0x00C
#define A_IM        0x010
#define A_IMTS      0x014
#define A_DMTS      0x018
#define A_MC        0x020       /* mode n at A_MC + 4 * n */
#define A_MC_END    0x060
#define A_PS        0x060       /* PS0-7 */
#define A_RUN_PC    0x080
#define A_LP_PC     0x0A0
#define A_PCTL      0x0C0       /* PCTLn at A_PCTL + n */
#define A_PCTL_END  0x1C0
#define A_CS        0x1C0
#define A_CCTL01    0x1C4       /* CCTL0 (reserved) and CCTL1 */
#define A_CCTL23    0x1C8       /* CCTL2 and CCTL3 */
#define A_CADDR1    0x1E4       /* CADDRn at A_CADDR1 + 4 * (n - 1) */
#define A_CADDR_END 0x1F0

/* Reset values (memory map; 67.3.1, 67.3.2, 67.3.3) */
#define GS_RESET            0x30130010u
#define MCTL_RESET          0x3000A50Fu
#define ME_RESET            0x0000801Du
#define GS_MODE_SHIFT       28
/* GS fields that show the mode configuration (67.3.1, 67.3.11) */
#define GS_MC_MASK          0x009301FFu
/* Writable fields of TEST_MC, DRUN_MC, RUN0-3_MC, HALT0_MC, STOP0_MC */
#define MC_WMASK            0x709001FFu
#define MC_FIXED            0x00030000u
#define MC_RESET            0x00130010u
#define MC_SAFE_RESET       0x00930010u
#define MCTL_KEY            0x5AF0
#define MCTL_INVKEY         0xA50F
/* ME: RESET_FUNC, SAFE, DRUN, RUN0 and RESET_DEST are always on */
#define ME_WMASK            0x000085FFu
#define ME_ALWAYS           0x0000801Du
#define IS_MASK             0x3Fu
#define IS_I_IMODE          0x04u
#define IS_I_MTC            0x01u
#define IM_MASK             0x3Fu
#define IMTS_MASK           0x2Fu
#define IMTS_S_MRI          0x08u
#define IMTS_S_DMA          0x04u
#define IMTS_S_NMA          0x02u
#define CS_S_CORE(i)        (2u << (i))     /* MC_ME core i + 1 */
/*
 * CCTLn: bit m enables the core in mode m. The RESET, HALT0 and STOP0
 * bits are to be written with their reset value 0 (67.3.56).
 */
#define CCTL_WMASK          0x00FEu

static bool mc_me_mode_exists(unsigned mode)
{
    return mode <= S32R_MODE_HALT0 || mode == S32R_MODE_STOP0 ||
           mode == S32R_MODE_RESET_DEST;
}

static bool mc_me_mode_has_mc(unsigned mode)
{
    return mc_me_mode_exists(mode) && mode != S32R_MODE_RESET_DEST;
}

static bool mc_me_mode_is_run(unsigned mode)
{
    return mode >= S32R_MODE_RUN0 && mode <= S32R_MODE_RUN3;
}

static unsigned mc_me_mode(S32RMCMEState *s)
{
    return s->gs >> GS_MODE_SHIFT;
}

/* Legal targets from the current mode (67.4.2.1-67.4.2.7) */
static bool mc_me_legal(unsigned cur, unsigned target)
{
    switch (target) {
    case S32R_MODE_RESET:
    case S32R_MODE_RESET_DEST:
    case S32R_MODE_SAFE:
        return true;
    case S32R_MODE_DRUN:
        return cur == S32R_MODE_SAFE || cur == S32R_MODE_TEST ||
               mc_me_mode_is_run(cur);
    case S32R_MODE_TEST:
        return cur == S32R_MODE_DRUN;
    case S32R_MODE_HALT0:
    case S32R_MODE_STOP0:
        return mc_me_mode_is_run(cur);
    default:
        return cur == S32R_MODE_DRUN || cur == S32R_MODE_SAFE ||
               mc_me_mode_is_run(cur);
    }
}

static bool mc_me_core_exists(S32RMCMEState *s, int i)
{
    return s->core_mask & BIT(i);
}

static void mc_me_enter(S32RMCMEState *s, unsigned mode)
{
    int i;

    s->gs = (mode << GS_MODE_SHIFT) | (s->mc[mode] & GS_MC_MASK);
    s->is |= IS_I_MTC;

    for (i = 0; i < S32R_MC_ME_NUM_CORES; i++) {
        bool was = s->cs & CS_S_CORE(i);
        bool run = mc_me_core_exists(s, i) && (s->cctl[i] & BIT(mode));
        bool start = false;
        uint32_t addr = 0;

        if (run && (s->caddr[i] & S32R_MC_ME_CADDR_RMC)) {
            start = true;
            addr = s->caddr[i] & S32R_MC_ME_CADDR_ADDR;
            s->caddr[i] &= ~S32R_MC_ME_CADDR_RMC;
        } else if (run && !was && !s->started[i]) {
            qemu_log_mask(LOG_UNIMP, "s32r-mc-me: core %d enabled for the "
                          "first time without CADDR%d[RMC]: it starts at "
                          "the BAM, which is not modelled\n", i + 1, i + 1);
            start = true;
            addr = s->bam_addr;
        }
        if (start) {
            s->started[i] = true;
        }
        if (run) {
            s->cs |= CS_S_CORE(i);
        } else {
            s->cs &= ~CS_S_CORE(i);
        }
        if (s->core_ctl && (run != was || start)) {
            s->core_ctl(s->core_ctl_opaque, i, run, start, addr);
        }
    }
}

static void mc_me_invalid(S32RMCMEState *s, uint32_t imts)
{
    s->imts |= imts;
    s->is |= IS_I_IMODE;
    s->key_ok = false;
}

static void mc_me_request(S32RMCMEState *s, unsigned mode)
{
    switch (mode) {
    case S32R_MODE_RESET:
    case S32R_MODE_RESET_DEST:
        qemu_system_reset_request(SHUTDOWN_CAUSE_GUEST_RESET);
        break;
    case S32R_MODE_HALT0:
    case S32R_MODE_STOP0:
        qemu_log_mask(LOG_UNIMP, "s32r-mc-me: mode 0x%x (low power) is not "
                      "implemented; the chip stays in mode 0x%x\n",
                      mode, mc_me_mode(s));
        break;
    default:
        mc_me_enter(s, mode);
        break;
    }
}

static void mc_me_write_mctl(S32RMCMEState *s, uint32_t val)
{
    unsigned mode = val >> 28;
    uint16_t key = val & 0xffff;

    if (!mc_me_mode_exists(mode)) {
        mc_me_invalid(s, IMTS_S_NMA);
        return;
    }
    if (!(s->me & BIT(mode))) {
        mc_me_invalid(s, IMTS_S_DMA);
        return;
    }
    if (key == MCTL_KEY) {
        s->mctl = (val & 0xf0000000u) | MCTL_KEY;
        s->key_ok = true;
        return;
    }
    if (key == MCTL_INVKEY && s->key_ok && mode == s->mctl >> 28) {
        s->key_ok = false;
        if (!mc_me_legal(mc_me_mode(s), mode)) {
            mc_me_invalid(s, IMTS_S_MRI);
            return;
        }
        s->mctl = (val & 0xf0000000u) | MCTL_INVKEY;
        mc_me_request(s, mode);
        return;
    }
    /* Any other key: the write is ignored (67.3.2) */
    s->key_ok = false;
}

static uint32_t mc_me_read_cctl_pair(S32RMCMEState *s, int hi)
{
    uint32_t val = 0;

    /* hi is the MC_ME core of the upper halfword; CCTL0 reads 0 */
    if (hi > 0 && mc_me_core_exists(s, hi - 1)) {
        val |= (uint32_t)s->cctl[hi - 1] << 16;
    }
    if (mc_me_core_exists(s, hi)) {
        val |= s->cctl[hi];
    }
    return val;
}

static void mc_me_write_cctl_pair(S32RMCMEState *s, int hi, uint32_t val,
                                  uint32_t be)
{
    uint32_t old = mc_me_read_cctl_pair(s, hi);

    val = (old & ~be) | (val & be);
    if ((be >> 16) && hi > 0 && mc_me_core_exists(s, hi - 1)) {
        s->cctl[hi - 1] = (val >> 16) & CCTL_WMASK;
    }
    if ((be & 0xffff) && mc_me_core_exists(s, hi)) {
        s->cctl[hi] = val & CCTL_WMASK;
    }
}

static uint32_t mc_me_read32(S32RMCMEState *s, hwaddr addr)
{
    switch (addr) {
    case A_GS:
        return s->gs;
    case A_MCTL:
        /* Reads return the inverted key (67.3.2) */
        return (s->mctl & 0xf0000000u) | MCTL_INVKEY;
    case A_ME:
        return s->me;
    case A_IS:
        return s->is;
    case A_IM:
        return s->im;
    case A_IMTS:
        return s->imts;
    case A_DMTS:
        return 0;
    case A_CS:
        return s->cs;
    case A_CCTL01:
        return mc_me_read_cctl_pair(s, 0);
    case A_CCTL23:
        return mc_me_read_cctl_pair(s, 2);
    }
    if (addr >= A_MC && addr < A_MC_END) {
        unsigned mode = (addr - A_MC) / 4;

        return mc_me_mode_has_mc(mode) ? s->mc[mode] : 0;
    }
    if (addr >= A_PS && addr < A_RUN_PC) {
        return 0;
    }
    if (addr >= A_RUN_PC && addr < A_LP_PC) {
        return s->run_pc[(addr - A_RUN_PC) / 4];
    }
    if (addr >= A_LP_PC && addr < A_PCTL) {
        return s->lp_pc[(addr - A_LP_PC) / 4];
    }
    if (addr >= A_PCTL && addr < A_PCTL_END) {
        return ldl_be_p(&s->pctl[addr - A_PCTL]);
    }
    if (addr >= A_CADDR1 && addr < A_CADDR_END) {
        int i = (addr - A_CADDR1) / 4;

        return mc_me_core_exists(s, i) ? s->caddr[i] : 0;
    }
    qemu_log_mask(LOG_GUEST_ERROR, "s32r-mc-me: read of unused offset 0x%"
                  HWADDR_PRIx "\n", addr);
    return 0;
}

static void mc_me_write32(S32RMCMEState *s, hwaddr addr, uint32_t val,
                          uint32_t be)
{
    switch (addr) {
    case A_MCTL:
        if (be != UINT32_MAX) {
            qemu_log_mask(LOG_GUEST_ERROR, "s32r-mc-me: MCTL takes word "
                          "writes only\n");
            return;
        }
        mc_me_write_mctl(s, val);
        return;
    case A_ME:
        s->me = (((s->me & ~be) | (val & be)) & ME_WMASK) | ME_ALWAYS;
        return;
    case A_IS:
        s->is &= ~(val & be);
        return;
    case A_IM:
        s->im = ((s->im & ~be) | (val & be)) & IM_MASK;
        return;
    case A_IMTS:
        s->imts &= ~(val & be);
        return;
    case A_CCTL01:
        mc_me_write_cctl_pair(s, 0, val, be);
        return;
    case A_CCTL23:
        mc_me_write_cctl_pair(s, 2, val, be);
        return;
    }
    if (addr >= A_MC && addr < A_MC_END) {
        unsigned mode = (addr - A_MC) / 4;

        /* RESET_MC and SAFE_MC are read-only (memory map) */
        if (mc_me_mode_has_mc(mode) && mode != S32R_MODE_RESET &&
            mode != S32R_MODE_SAFE) {
            s->mc[mode] = (((s->mc[mode] & ~be) | (val & be)) & MC_WMASK) |
                          MC_FIXED;
            return;
        }
    } else if (addr >= A_RUN_PC && addr < A_LP_PC) {
        uint32_t *r = &s->run_pc[(addr - A_RUN_PC) / 4];

        *r = (*r & ~be) | (val & be);
        return;
    } else if (addr >= A_LP_PC && addr < A_PCTL) {
        uint32_t *r = &s->lp_pc[(addr - A_LP_PC) / 4];

        *r = (*r & ~be) | (val & be);
        return;
    } else if (addr >= A_PCTL && addr < A_PCTL_END) {
        uint8_t *p = &s->pctl[addr - A_PCTL];

        stl_be_p(p, (ldl_be_p(p) & ~be) | (val & be));
        return;
    } else if (addr >= A_CADDR1 && addr < A_CADDR_END) {
        int i = (addr - A_CADDR1) / 4;

        if (!mc_me_core_exists(s, i)) {
            /* fall through to the error below */
        } else if (be != UINT32_MAX) {
            qemu_log_mask(LOG_GUEST_ERROR, "s32r-mc-me: CADDR%d takes word "
                          "writes only\n", i + 1);
            return;
        } else {
            /* GS[S_MTRANS] is never set, so I_ICONF_CC cannot happen */
            s->caddr[i] = val & (S32R_MC_ME_CADDR_ADDR |
                                 S32R_MC_ME_CADDR_RMC);
            return;
        }
    }
    qemu_log_mask(LOG_GUEST_ERROR, "s32r-mc-me: write to read-only or unused "
                  "offset 0x%" HWADDR_PRIx "\n", addr);
}

/* Every register can be read and written by byte, halfword or word */
static uint64_t mc_me_read(void *opaque, hwaddr addr, unsigned size)
{
    unsigned shift = (4 - (addr & 3) - size) * 8;

    return extract32(mc_me_read32(opaque, addr & ~3), shift, size * 8);
}

static void mc_me_write(void *opaque, hwaddr addr, uint64_t val,
                        unsigned size)
{
    unsigned shift = (4 - (addr & 3) - size) * 8;
    uint32_t be = MAKE_64BIT_MASK(shift, size * 8);

    mc_me_write32(opaque, addr & ~3, val << shift, be);
}

static const MemoryRegionOps mc_me_ops = {
    .read = mc_me_read,
    .write = mc_me_write,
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

void s32r_mc_me_set_core_control(S32RMCMEState *s, S32RCoreControl *cb,
                                 void *opaque)
{
    s->core_ctl = cb;
    s->core_ctl_opaque = opaque;
}

void s32r_mc_me_boot(S32RMCMEState *s, unsigned core, uint32_t addr)
{
    assert(core < S32R_MC_ME_NUM_CORES && mc_me_core_exists(s, core));

    /*
     * The run mode fields of CCTLn and CADDRn[ADDR] of the boot core are
     * "loaded from flash during reset sequence" (67.3.56-67.3.60); the
     * manual does not give the values. Here the boot core runs in every
     * run mode (TEST, SAFE, DRUN, RUN0-3), so that a change to RUN0 does
     * not stop it, and CADDRn holds its start address without RMC. CS
     * "depends on booting core" (67.3.55).
     */
    s->cctl[core] = CCTL_WMASK;
    s->caddr[core] = addr & S32R_MC_ME_CADDR_ADDR;
    s->cs = CS_S_CORE(core);
    s->started[core] = true;
}

static void mc_me_reset_hold(Object *obj, ResetType type)
{
    S32RMCMEState *s = S32R_MC_ME(obj);
    int i;

    s->gs = GS_RESET;
    s->mctl = MCTL_RESET;
    s->me = ME_RESET;
    s->is = 0;
    s->im = 0;
    s->imts = 0;
    memset(s->mc, 0, sizeof(s->mc));
    for (i = 0; i < ARRAY_SIZE(s->mc); i++) {
        if (mc_me_mode_has_mc(i)) {
            s->mc[i] = MC_RESET;
        }
    }
    s->mc[S32R_MODE_SAFE] = MC_SAFE_RESET;
    memset(s->run_pc, 0, sizeof(s->run_pc));
    memset(s->lp_pc, 0, sizeof(s->lp_pc));
    memset(s->pctl, 0, sizeof(s->pctl));
    /* No core runs until the reset sequence starts the boot core */
    s->cs = 0;
    memset(s->cctl, 0, sizeof(s->cctl));
    memset(s->caddr, 0, sizeof(s->caddr));
    memset(s->started, 0, sizeof(s->started));
    s->key_ok = false;
}

static void mc_me_init(Object *obj)
{
    S32RMCMEState *s = S32R_MC_ME(obj);

    memory_region_init_io(&s->mmio, obj, &mc_me_ops, s, TYPE_S32R_MC_ME,
                          S32R_MC_ME_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->mmio);
}

static const Property mc_me_properties[] = {
    DEFINE_PROP_UINT32("core-mask", S32RMCMEState, core_mask, 0x7),
    /* BAM entry (S32R274RM 8.2.4, S32R372RM 7.2.4) */
    DEFINE_PROP_UINT32("bam-addr", S32RMCMEState, bam_addr, 0xFFFFC000),
};

static const VMStateDescription vmstate_mc_me = {
    .name = TYPE_S32R_MC_ME,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(gs, S32RMCMEState),
        VMSTATE_UINT32(mctl, S32RMCMEState),
        VMSTATE_UINT32(me, S32RMCMEState),
        VMSTATE_UINT32(is, S32RMCMEState),
        VMSTATE_UINT32(im, S32RMCMEState),
        VMSTATE_UINT32(imts, S32RMCMEState),
        VMSTATE_UINT32_ARRAY(mc, S32RMCMEState, 16),
        VMSTATE_UINT32_ARRAY(run_pc, S32RMCMEState, 8),
        VMSTATE_UINT32_ARRAY(lp_pc, S32RMCMEState, 8),
        VMSTATE_UINT8_ARRAY(pctl, S32RMCMEState, 256),
        VMSTATE_UINT32(cs, S32RMCMEState),
        VMSTATE_UINT16_ARRAY(cctl, S32RMCMEState, S32R_MC_ME_NUM_CORES),
        VMSTATE_UINT32_ARRAY(caddr, S32RMCMEState, S32R_MC_ME_NUM_CORES),
        VMSTATE_BOOL_ARRAY(started, S32RMCMEState, S32R_MC_ME_NUM_CORES),
        VMSTATE_BOOL(key_ok, S32RMCMEState),
        VMSTATE_END_OF_LIST()
    },
};

static void mc_me_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "S32R274/S32R372 mode entry module (e200 fork)";
    dc->vmsd = &vmstate_mc_me;
    rc->phases.hold = mc_me_reset_hold;
    device_class_set_props(dc, mc_me_properties);
}

static const TypeInfo mc_me_info = {
    .name          = TYPE_S32R_MC_ME,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(S32RMCMEState),
    .instance_init = mc_me_init,
    .class_init    = mc_me_class_init,
};

static void mc_me_register_types(void)
{
    type_register_static(&mc_me_info);
}

type_init(mc_me_register_types)
