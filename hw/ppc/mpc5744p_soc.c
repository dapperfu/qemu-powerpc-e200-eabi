/*
 * NXP MPC5744P system on chip
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU. Plan: plans/qemu-mpc5744p.md, D6.
 *
 * The SoC owns the core, the memories of MPC5744PRM Tables 5-1 and 5-4,
 * the modelled peripherals and an unimplemented-device slot for every other
 * module of Table 5-1. The core is e200z4251n3 on the real chip; the
 * e200z446n3 and e200z760n3 run the same SoC as what-if variants.
 *
 * Memories:
 *   UTEST 0x00400000 (16 KB), data flash 0x00800000 (96 KB) and code flash
 *   0x00F98000-0x011FFFFF are ROM, erased (0xFF) until an image is loaded;
 *   program and erase come with the flash controller (plan Q10). The code
 *   flash mirror at 0x08F98000 is an alias. SRAM 0x40000000 (384 KB) and
 *   DMEM 0x50800000 (64 KB) are RAM.
 *
 * Boot (MPC5744PRM 56.4.5, done at every reset once all devices and ROM
 * images are reset): the eight boot locations of Table 5-4 are searched,
 * lowest first, for a reset configuration halfword (RCHW) whose BOOT_ID
 * (low byte) is 0x5A; the core starts at the word at offset 4 and
 * SSCM_STATUS/SSCM_PSA report the result. Without a valid sector:
 *   - with -kernel, the core starts at the ELF entry point, as a debugger
 *     would start a RAM image (an emulator convenience);
 *   - otherwise the chip is in static mode (55.4.2.2): the BAM firmware,
 *     not emulated, would put the core in wait. Here the core halts and
 *     the SWT is stopped by the same register writes a program would use,
 *     so that the run does not reset every 16 ms.
 *
 * On the MMU cores the boot also writes TLB1: with boot-tlb-map=on (the
 * default) five entries map flash, SRAM, DMEM and the two peripheral
 * bridge windows; with boot-tlb-map=off only the e200z4RM 10.6.7 entry 0
 * is written (the 4 KB page of the start address, cache-inhibited). The
 * VLE bit of the flash (or boot page) entry follows the RCHW VLE flag.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/error-report.h"
#include "qemu/units.h"
#include "qapi/error.h"
#include "qapi/qapi-builtin-type-infos.h"
#include "qapi/visitor.h"
#include "cpu.h"
#include "hw/core/split-irq.h"
#include "hw/ppc/mpc5744p_soc.h"
#include "hw/ppc/ppc.h"
#include "hw/core/qdev-clock.h"
#include "hw/core/qdev-properties.h"
#include "hw/misc/unimp.h"
#include "net/net.h"
#include "system/address-spaces.h"
#include "system/memory.h"
#include "system/runstate.h"
#include "hw/core/irq.h"

/* Boot locations, lowest first (MPC5744PRM Table 5-4) */
static const hwaddr mpc5744p_boot_locations[] = {
    0x00F98000, 0x00F9C000, 0x00FA0000, 0x00FB0000,
    0x01000000, 0x01040000, 0x01080000, 0x010C0000,
};

/* RCHW (56.4.5.2): bit 7 VLE, bits 8-15 BOOT_ID */
#define RCHW_VLE        0x0100
#define RCHW_BOOT_ID    0x00FF
#define RCHW_BOOT_ID_OK 0x5A

/* SWT_0 registers the static-mode stop writes (MPC5744PRM 43.3) */
#define SWT_CR          0x00
#define SWT_SR          0x10
#define SWT_CR_WEN      0x00000001u

/* Book E time base frequency on the MMU cores: the reset system clock */
#define MPC5744P_TB_HZ  MPC5744P_IRCOSC_HZ

typedef struct {
    const char *name;
    hwaddr base;
    hwaddr size;
} MPC5744PSlot;

/*
 * Every Table 5-1 slot without a model yet. Bridges and modules run
 * from the plan's Q6-Q10; a slot moves to a real device when one exists.
 */
/* The platform configuration registers (Table 5-1), as register files */
static const struct {
    const char *name;
    const char *type;
    hwaddr base;
} mpc5744p_platform[MPC5744P_NUM_PLATFORM] = {
    { "pbridge_1",  TYPE_MPC5744P_PBRIDGE_B,    0xF8000000 },
    { "pbridge_0",  TYPE_MPC5744P_PBRIDGE_A,    0xFC000000 },
    { "xbar_0",     TYPE_MPC5744P_XBAR,         0xFC004000 },
    { "pram",       TYPE_MPC5744P_PRAMC,        0xFC020000 },
    { "pcm",        TYPE_MPC5744P_PCM,          0xFC028000 },
    { "pflash",     TYPE_MPC5744P_PFLASH_REGS,  0xFC030000 },
};

static const MPC5744PSlot mpc5744p_unimplemented[] = {
    { "dcl_ips0",   0xFFC00104, 4 },
    { "gcr",        0xFFC0C000, 8 },            /* GCR, RCCU_STAT */
    /* IRCOSC, XOSC, PLLDIG and MC_CGM are modelled over it */
    { "mc_cgm",     0xFFFB0000, 16 * KiB },
    { "c55fmc",     0xFFFE0000, 16 * KiB },
    { "bam",        MPC5744P_BAM_BASE, 16 * KiB },
};

/*
 * The analog inputs on the pads: the ADC channels each pad reaches.
 *
 * Reference: reference/MPC5744PRM.pdf, Rev. 6
 * Table: 35-1 (ADC pin muxing; agrees with Table 2-5 of the Addendum)
 * Implementation notes: a pad shared by two ADCs is one property that
 * sets the input of both. The internal channels (bandgap, TSENS) and the
 * factory test channels have no pad.
 */
typedef struct {
    const char *pad;
    struct {
        int8_t adc;
        int8_t ch;
    } in[2];
} MPC5744PAnalogPad;

static const MPC5744PAnalogPad mpc5744p_analog_pads[] = {
    { "PB7", { { 0, 0 }, { -1, -1 } } },
    { "PB8", { { 0, 1 }, { -1, -1 } } },
    { "PB9", { { 0, 11 }, { 1, 11 } } },
    { "PB10", { { 0, 12 }, { 1, 12 } } },
    { "PB11", { { 0, 13 }, { 1, 13 } } },
    { "PB12", { { 0, 14 }, { 1, 14 } } },
    { "PB13", { { 1, 0 }, { -1, -1 } } },
    { "PB14", { { 1, 1 }, { -1, -1 } } },
    { "PB15", { { 1, 2 }, { -1, -1 } } },
    { "PC0", { { 1, 3 }, { -1, -1 } } },
    { "PC1", { { 0, 2 }, { -1, -1 } } },
    { "PC2", { { 0, 3 }, { -1, -1 } } },
    { "PE0", { { 1, 5 }, { 3, 4 } } },
    { "PE2", { { 0, 5 }, { -1, -1 } } },
    { "PE4", { { 0, 7 }, { -1, -1 } } },
    { "PE5", { { 0, 8 }, { -1, -1 } } },
    { "PE6", { { 0, 4 }, { 2, 4 } } },
    { "PE7", { { 0, 6 }, { -1, -1 } } },
    { "PE9", { { 1, 7 }, { 3, 6 } } },
    { "PE10", { { 1, 8 }, { 3, 7 } } },
    { "PE11", { { 1, 4 }, { 3, 3 } } },
    { "PE12", { { 1, 6 }, { 3, 5 } } },
    { "PJ5", { { 2, 0 }, { 3, 0 } } },
    { "PJ6", { { 2, 1 }, { 3, 1 } } },
    { "PJ7", { { 2, 2 }, { 3, 2 } } },
};

static void mpc5744p_ain_get(Object *obj, Visitor *v, const char *name,
                             void *opaque, Error **errp)
{
    MPC5744PSoCState *s = MPC5744P_SOC(obj);
    const MPC5744PAnalogPad *p = opaque;
    uint16_t val = s->adc[p->in[0].adc].input[p->in[0].ch];

    visit_type_uint16(v, name, &val, errp);
}

static void mpc5744p_ain_set(Object *obj, Visitor *v, const char *name,
                             void *opaque, Error **errp)
{
    MPC5744PSoCState *s = MPC5744P_SOC(obj);
    const MPC5744PAnalogPad *p = opaque;
    uint16_t val;
    int i;

    if (!visit_type_uint16(v, name, &val, errp)) {
        return;
    }
    for (i = 0; i < 2 && p->in[i].adc >= 0; i++) {
        g_autofree char *prop = g_strdup_printf("input[%d]", p->in[i].ch);

        if (!object_property_set_uint(OBJECT(&s->adc[p->in[i].adc]), prop,
                                      val, errp)) {
            return;
        }
    }
}

/* The INTC input of a peripheral vector (vectors 0-31 are software) */
static qemu_irq mpc5744p_intc_in(MPC5744PSoCState *s, int vector)
{
    return qdev_get_gpio_in(DEVICE(&s->intc), vector - MPC5744P_INTC_NUM_SW);
}

/*
 * The FCCU's reset reaction (NCF_CFG/NCFS_CFG: short or long functional
 * reset) resets the chip through MC_RGM, which is the machine reset here.
 */
static void mpc5744p_fccu_reset_req(void *opaque, int n, int level)
{
    if (level) {
        qemu_system_reset_request(SHUTDOWN_CAUSE_GUEST_RESET);
    }
}

/*
 * NMIOUT (Addendum 3.7.5, Figure 3-6): the FCCU's own NMI or the WKPU's,
 * which reaches the core through the FCCU, masked until software has
 * requested a mode change after the reset. It drives p_nmi_b.
 */
enum {
    MPC5744P_NMI_FCCU,
    MPC5744P_NMI_WKPU,
    MPC5744P_NMI_UNMASK,
};

static void mpc5744p_nmi_in(void *opaque, int n, int level)
{
    MPC5744PSoCState *s = opaque;

    s->nmi_in[n] = level;
    qemu_set_irq(qdev_get_gpio_in(DEVICE(s->cpu), PPCE500_INPUT_E200_NMI),
                 (s->nmi_in[MPC5744P_NMI_FCCU] ||
                  s->nmi_in[MPC5744P_NMI_WKPU]) &&
                 s->nmi_in[MPC5744P_NMI_UNMASK]);
}

/* FCCU, XBIC_0/1; SMPU_0 is realized before the core */
static bool mpc5744p_realize_safety(MPC5744PSoCState *s, Error **errp)
{
    static const hwaddr xbic_base[] = {
        MPC5744P_XBIC0_BASE, MPC5744P_XBIC1_BASE,
    };
    static const int xbic_ncf[] = {
        MPC5744P_NCF_XBIC0, MPC5744P_NCF_XBIC1,
    };
    DeviceState *fccu = DEVICE(&s->fccu);
    int i;

    if (!sysbus_realize(SYS_BUS_DEVICE(fccu), errp)) {
        return false;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(fccu), 0, MPC5744P_FCCU_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(fccu), 0,
                       mpc5744p_intc_in(s, MPC5744P_IRQ_FCCU_ALARM));
    sysbus_connect_irq(SYS_BUS_DEVICE(fccu), 1,
                       mpc5744p_intc_in(s, MPC5744P_IRQ_FCCU_CFG_TO));
    sysbus_connect_irq(SYS_BUS_DEVICE(fccu), MPC5744P_FCCU_IRQ_NMI,
                       qemu_allocate_irq(mpc5744p_nmi_in, s,
                                         MPC5744P_NMI_FCCU));
    for (i = 0; i < 2; i++) {
        qdev_connect_gpio_out_named(fccu, "reset-req", i,
            qemu_allocate_irq(mpc5744p_fccu_reset_req, s, i));
    }

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->memu), errp)) {
        return false;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->memu), 0, MPC5744P_MEMU_BASE);
    for (i = 0; i < MPC5744P_MEMU_NUM_NCF; i++) {
        qdev_connect_gpio_out_named(DEVICE(&s->memu), "ncf", i,
            qdev_get_gpio_in_named(fccu, "ncf", MPC5744P_NCF_MEMU + i));
    }
    object_property_set_link(OBJECT(&s->eim), "memu", OBJECT(&s->memu),
                             &error_abort);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->eim), errp)) {
        return false;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->eim), 0, MPC5744P_EIM_BASE);
    /* Self-test passes at reset; the shutdown test's reset is not wired */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->stcu2), errp)) {
        return false;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->stcu2), 0, MPC5744P_STCU2_BASE);
    for (i = 0; i < MPC5744P_STCU2_NUM_NCF; i++) {
        qdev_connect_gpio_out_named(DEVICE(&s->stcu2), "ncf", i,
            qdev_get_gpio_in_named(fccu, "ncf", MPC5744P_NCF_STCU2 + i));
    }

    for (i = 0; i < MPC5744P_NUM_XBIC; i++) {
        if (!sysbus_realize(SYS_BUS_DEVICE(&s->xbic[i]), errp)) {
            return false;
        }
        sysbus_mmio_map(SYS_BUS_DEVICE(&s->xbic[i]), 0, xbic_base[i]);
        qdev_connect_gpio_out_named(DEVICE(&s->xbic[i]), "ncf", 0,
            qdev_get_gpio_in_named(fccu, "ncf", xbic_ncf[i]));
    }
    return true;
}

static uint32_t mpc5744p_ldl(hwaddr addr)
{
    return address_space_ldl_be(&address_space_memory, addr,
                                MEMTXATTRS_UNSPECIFIED, NULL);
}

static void mpc5744p_stl(hwaddr addr, uint32_t val)
{
    address_space_stl_be(&address_space_memory, addr, val,
                         MEMTXATTRS_UNSPECIFIED, NULL);
}

/* One IPROT TLB1 entry, identity-mapped; size a power of 2 >= 1 KB */
static void mpc5744p_set_tlb1(CPUPPCState *env, int entry, hwaddr base,
                              uint64_t size, uint32_t mas2_attr,
                              uint32_t mas3_perm)
{
    ppcmas_tlb_t *tlb = booke206_get_tlbm(env, 1, 0, entry);
    int tsize = ctz64(size / KiB);

    tlb->mas1 = MAS1_VALID | MAS1_IPROT | (tsize << MAS1_TSIZE_SHIFT);
    tlb->mas2 = (base & ~(size - 1)) | mas2_attr;
    tlb->mas7_3 = (base & ~(size - 1)) | mas3_perm;
}

#define PERM_ALL    (MAS3_SR | MAS3_SW | MAS3_SX | MAS3_UR | MAS3_UW | MAS3_UX)
#define PERM_IO     (MAS3_SR | MAS3_SW | MAS3_UR | MAS3_UW)

static void mpc5744p_boot_tlb(MPC5744PSoCState *s, uint32_t start, bool vle)
{
    CPUPPCState *env = &s->cpu->env;
    uint32_t vle_attr = vle ? MAS2_VLE : 0;

    if (!s->boot_tlb_map) {
        /* e200z4RM Table 10-7: 4 KB page of p_rstbase, WIMG = 0100 */
        mpc5744p_set_tlb1(env, 0, start & ~0xfffu, 4 * KiB,
                          MAS2_I | vle_attr, PERM_ALL);
        return;
    }
    /* Emulator convenience: the whole map, documented above */
    mpc5744p_set_tlb1(env, 0, 0x00000000, 32 * MiB, vle_attr, PERM_ALL);
    mpc5744p_set_tlb1(env, 1, MPC5744P_SRAM_BASE, 512 * KiB, 0, PERM_ALL);
    mpc5744p_set_tlb1(env, 2, MPC5744P_DMEM_BASE, MPC5744P_DMEM_SIZE, 0,
                      PERM_ALL);
    mpc5744p_set_tlb1(env, 3, MPC5744P_PBRIDGE1_BASE, MPC5744P_PBRIDGE_SIZE,
                      MAS2_I | MAS2_G, PERM_IO);
    mpc5744p_set_tlb1(env, 4, MPC5744P_PBRIDGE0_BASE, MPC5744P_PBRIDGE_SIZE,
                      MAS2_I | MAS2_G, PERM_IO);
}

static void mpc5744p_soc_boot(MPC5744PSoCState *s)
{
    PowerPCCPU *cpu = s->cpu;
    CPUPPCState *env = &cpu->env;
    CPUState *cs = CPU(cpu);
    bool vle_only = env->insns_flags2 & PPC2_VLE_ONLY;
    uint32_t start = 0;
    bool found = false;
    bool vle = false;
    int i;

    /* cpu_reset() also empties QEMU's TLB, so the entries below apply */
    cpu_reset(cs);

    for (i = 0; i < ARRAY_SIZE(mpc5744p_boot_locations); i++) {
        hwaddr loc = mpc5744p_boot_locations[i];
        uint16_t rchw = mpc5744p_ldl(loc) >> 16;

        if ((rchw & RCHW_BOOT_ID) == RCHW_BOOT_ID_OK) {
            found = true;
            vle = rchw & RCHW_VLE;
            start = mpc5744p_ldl(loc + 4);
            break;
        }
    }

    if (found) {
        if (vle_only && !vle) {
            warn_report_once("mpc5744p: the boot sector at 0x%" HWADDR_PRIx
                             " has RCHW[VLE] = 0, but %s executes VLE code "
                             "only (MPC5744PRM 56.4.5.2)",
                             mpc5744p_boot_locations[i], s->cpu_type);
        }
        mpc5744p_sscm_set_boot(&s->sscm, MPC5744P_SSCM_BMODE_SC, vle, start);
    } else if (s->kernel_entry != MPC5744P_NO_KERNEL_ENTRY) {
        start = s->kernel_entry;
        vle = vle_only;
        warn_report_once("mpc5744p: no boot sector holds a valid RCHW; "
                         "starting at the -kernel entry point 0x%08" PRIx32,
                         start);
        mpc5744p_sscm_set_boot(&s->sscm, MPC5744P_SSCM_BMODE_SC, vle, start);
    } else {
        warn_report_once("mpc5744p: no boot sector holds a valid RCHW: "
                         "static mode, the core stays halted "
                         "(MPC5744PRM 55.4.2.2)");
        mpc5744p_sscm_set_boot(&s->sscm, MPC5744P_SSCM_BMODE_SC, false,
                               MPC5744P_BAM_BASE);
        /* What the BAM would do: unlock and disable SWT_0 */
        mpc5744p_stl(MPC5744P_SWT0_BASE + SWT_SR, 0xC520);
        mpc5744p_stl(MPC5744P_SWT0_BASE + SWT_SR, 0xD928);
        mpc5744p_stl(MPC5744P_SWT0_BASE + SWT_CR,
                     mpc5744p_ldl(MPC5744P_SWT0_BASE + SWT_CR) & ~SWT_CR_WEN);
        cs->halted = 1;
        return;
    }

    env->nip = start;
    cs->halted = 0;
    if (env->mmu_model == POWERPC_MMU_BOOKE206) {
        mpc5744p_boot_tlb(s, start, vle);
    }
}

/*
 * The boot runs in the exit phase: by then every device has taken its
 * reset values and the ROM loader has filled the flash.
 */
static void mpc5744p_soc_reset_exit(Object *obj, ResetType type)
{
    MPC5744PSoCState *s = MPC5744P_SOC(obj);

    if (s->cpu) {
        mpc5744p_soc_boot(s);
    }
}

static void mpc5744p_soc_init(Object *obj)
{
    MPC5744PSoCState *s = MPC5744P_SOC(obj);
    int i;

    s->kernel_entry = MPC5744P_NO_KERNEL_ENTRY;
    s->ircosc = clock_new(obj, "ircosc");
    s->xosc = clock_new(obj, "xosc");

    for (i = 0; i < MPC5744P_NUM_LINFLEXD; i++) {
        g_autofree char *name = g_strdup_printf("linflexd_%d", i);

        object_initialize_child(obj, name, &s->linflexd[i],
                                TYPE_MPC5744P_LINFLEXD);
    }
    object_initialize_child(obj, "swt_0", &s->swt, TYPE_MPC5744P_SWT);
    object_initialize_child(obj, "sscm", &s->sscm, TYPE_MPC5744P_SSCM);
    object_initialize_child(obj, "crc", &s->crc, TYPE_MPC5744P_CRC);
    object_initialize_child(obj, "fccu", &s->fccu, TYPE_MPC5744P_FCCU);
    object_initialize_child(obj, "memu", &s->memu, TYPE_MPC5744P_MEMU);
    object_initialize_child(obj, "eim", &s->eim, TYPE_MPC5744P_EIM);
    object_initialize_child(obj, "stcu2", &s->stcu2, TYPE_MPC5744P_STCU2);
    object_initialize_child(obj, "smpu_0", &s->smpu, TYPE_MPC5744P_SMPU);
    object_initialize_child(obj, "xbic_0", &s->xbic[0], TYPE_MPC5744P_XBIC);
    object_initialize_child(obj, "xbic_1", &s->xbic[1], TYPE_MPC5744P_XBIC);
    object_initialize_child(obj, "intc_0", &s->intc, TYPE_MPC5744P_INTC);
    object_initialize_child(obj, "pit_0", &s->pit, TYPE_MPC5744P_PIT);
    object_initialize_child(obj, "enet_0", &s->enet, TYPE_IMX_ENET);
    object_initialize_child(obj, "flexray_0", &s->flexray,
                            TYPE_MPC5744P_FLEXRAY);
    object_initialize_child(obj, "stm_0", &s->stm, TYPE_MPC5744P_STM);
    for (i = 0; i < MPC5744P_NUM_FLEXCAN; i++) {
        g_autofree char *name = g_strdup_printf("can_%d", i);

        object_initialize_child(obj, name, &s->flexcan[i],
                                TYPE_MPC5744P_FLEXCAN);
    }
    for (i = 0; i < MPC5744P_NUM_ADC; i++) {
        g_autofree char *name = g_strdup_printf("adc_%d", i);

        object_initialize_child(obj, name, &s->adc[i], TYPE_MPC5744P_ADC);
    }
    for (i = 0; i < MPC5744P_NUM_FLEXPWM; i++) {
        g_autofree char *name = g_strdup_printf("flexpwm_%d", i);

        object_initialize_child(obj, name, &s->flexpwm[i],
                                TYPE_MPC5744P_FLEXPWM);
    }
    for (i = 0; i < MPC5744P_NUM_ETIMER; i++) {
        g_autofree char *name = g_strdup_printf("etimer_%d", i);

        object_initialize_child(obj, name, &s->etimer[i],
                                TYPE_MPC5744P_ETIMER);
    }
    for (i = 0; i < MPC5744P_NUM_CTU; i++) {
        g_autofree char *name = g_strdup_printf("ctu_%d", i);

        object_initialize_child(obj, name, &s->ctu[i], TYPE_MPC5744P_CTU);
    }
    object_initialize_child(obj, "sgen_0", &s->sgen, TYPE_MPC5744P_SGEN);
    /* "ain-PB7" and so on: the 12-bit value an ADC reads on the pad */
    for (i = 0; i < ARRAY_SIZE(mpc5744p_analog_pads); i++) {
        g_autofree char *name =
            g_strdup_printf("ain-%s", mpc5744p_analog_pads[i].pad);

        object_property_add(obj, name, "uint16", &uint16_type_info,
                            mpc5744p_ain_get,
                            mpc5744p_ain_set, NULL,
                            (void *)&mpc5744p_analog_pads[i]);
    }
    object_initialize_child(obj, "mc_cgm", &s->cgm, TYPE_MPC5744P_CGM);
    object_initialize_child(obj, "mc_me", &s->mc_me, TYPE_MPC5744P_MC_ME);
    object_initialize_child(obj, "mc_rgm", &s->rgm, TYPE_MPC5744P_RGM);
    object_initialize_child(obj, "mc_pcu", &s->pcu, TYPE_MPC5744P_PCU);
    for (i = 0; i < MPC5744P_NUM_PLATFORM; i++) {
        object_initialize_child(obj, mpc5744p_platform[i].name,
                                &s->platform[i], mpc5744p_platform[i].type);
    }
    object_initialize_child(obj, "wkpu", &s->wkpu, TYPE_MPC5744P_WKPU);
    for (i = 0; i < MPC5744P_NUM_CMU; i++) {
        g_autofree char *name = g_strdup_printf("cmu_%d", i);

        object_initialize_child(obj, name, &s->cmu[i], TYPE_MPC5744P_CMU);
    }
    object_initialize_child(obj, "siul2", &s->siul2, TYPE_MPC5744P_SIUL2);
    object_initialize_child(obj, "sipi_0", &s->sipi, TYPE_MPC5744P_SIPI);
    object_initialize_child(obj, "lfast_0", &s->lfast, TYPE_MPC5744P_LFAST);
    for (i = 0; i < MPC5744P_NUM_DSPI; i++) {
        g_autofree char *name = g_strdup_printf("dspi_%d", i);

        object_initialize_child(obj, name, &s->dspi[i], TYPE_MPC57XX_DSPI);
    }
    object_initialize_child(obj, "dma_0", &s->edma, TYPE_MPC5744P_EDMA);
    for (i = 0; i < 2; i++) {
        g_autofree char *name = g_strdup_printf("dmamux_%d", i);

        object_initialize_child(obj, name, &s->dmamux[i],
                                TYPE_MPC5744P_DMAMUX);
    }
    for (i = 0; i < MPC5744P_NUM_SRX; i++) {
        g_autofree char *name = g_strdup_printf("srx_%d", i);

        object_initialize_child(obj, name, &s->srx[i], TYPE_MPC5744P_SRX);
    }
}

static void mpc5744p_ctu_result_a(void *opaque, unsigned ch, uint16_t data)
{
    mpc5744p_ctu_adc_result(opaque, 0, ch, data);
}

static void mpc5744p_ctu_result_b(void *opaque, unsigned ch, uint16_t data)
{
    mpc5744p_ctu_adc_result(opaque, 1, ch, data);
}

/*
 * Connect the output @line[@n] of @dev to the SIUL2 port of @signal of
 * @module, and the "routed" answer to @routed when the device takes it
 */
static void mpc5744p_pad_out(MPC5744PSoCState *s, DeviceState *dev,
                             const char *line, int n, const char *routed,
                             const char *module, const char *signal)
{
    DeviceState *siul2 = DEVICE(&s->siul2);
    int k = mpc57xx_siul2_module_out(&s->siul2, module, signal);

    if (k < 0) {
        return;     /* no pad of this package carries it */
    }
    qdev_connect_gpio_out_named(dev, line, n,
        qdev_get_gpio_in_named(siul2, MPC57XX_SIUL2_MODULE_OUT, k));
    if (routed) {
        qdev_connect_gpio_out_named(siul2, MPC57XX_SIUL2_MODULE_OUT_ROUTED, k,
                                    qdev_get_gpio_in_named(dev, routed, 0));
    }
}

/* The same for the module input @signal, through its IMCR */
static void mpc5744p_pad_in(MPC5744PSoCState *s, DeviceState *dev,
                            const char *line, int n, const char *routed,
                            const char *module, const char *signal)
{
    DeviceState *siul2 = DEVICE(&s->siul2);
    int k = mpc57xx_siul2_module_in(&s->siul2, module, signal);

    if (k < 0) {
        return;
    }
    if (line) {
        qdev_connect_gpio_out_named(siul2, MPC57XX_SIUL2_MODULE_IN, k,
                                    qdev_get_gpio_in_named(dev, line, n));
    }
    if (routed) {
        qdev_connect_gpio_out_named(siul2, MPC57XX_SIUL2_MODULE_IN_ROUTED, k,
                                    qdev_get_gpio_in_named(dev, routed, 0));
    }
}

/*
 * Reference: reference/MPC5744PRM.pdf
 * Revision: Rev. 6, 06/2016
 * Section: 16.2.11 MSCR, 16.2.12 IMCR, 4.3.6
 * Table: 4-7 (pin muxing), 4-9 (peripheral muxing)
 * Implementation notes: the modelled modules reach the pins only through
 * the SIUL2. The pin table names the signals: TXD/RXD of LIN0-1 and
 * CAN0-2, A0-3, B0-3, X0-3, FAULT0-3 and EXT_SYNC of FlexPWM_0-1.
 */
static void mpc5744p_soc_wire_pads(MPC5744PSoCState *s)
{
    int i, n;

    for (i = 0; i < MPC5744P_NUM_LINFLEXD; i++) {
        DeviceState *dev = DEVICE(&s->linflexd[i]);
        g_autofree char *module = g_strdup_printf("LIN%d", i);

        mpc5744p_pad_out(s, dev, MPC5744P_LINFLEXD_TXD, 0,
                         MPC5744P_LINFLEXD_TXD_ROUTED, module, "TXD");
        mpc5744p_pad_in(s, dev, NULL, 0, MPC5744P_LINFLEXD_RXD_ROUTED,
                        module, "RXD");
    }
    for (i = 0; i < MPC5744P_NUM_FLEXCAN; i++) {
        DeviceState *dev = DEVICE(&s->flexcan[i]);
        g_autofree char *module = g_strdup_printf("CAN%d", i);

        mpc5744p_pad_out(s, dev, MPC5744P_FLEXCAN_TX, 0,
                         MPC5744P_FLEXCAN_TX_ROUTED, module, "TXD");
        mpc5744p_pad_in(s, dev, MPC5744P_FLEXCAN_RX, 0,
                        MPC5744P_FLEXCAN_RX_ROUTED,
                        module, "RXD");
    }
    for (i = 0; i < MPC5744P_NUM_FLEXPWM; i++) {
        DeviceState *dev = DEVICE(&s->flexpwm[i]);
        g_autofree char *module = g_strdup_printf("FlexPWM_%d", i);
        static const char *const line[MPC5744P_FLEXPWM_NUM_OUTS] = {
            MPC5744P_FLEXPWM_PWMA, MPC5744P_FLEXPWM_PWMB,
            MPC5744P_FLEXPWM_PWMX,
        };

        for (n = 0; n < MPC5744P_FLEXPWM_NUM_SUB; n++) {
            g_autofree char *x = g_strdup_printf("X%d", n);
            int o;

            for (o = 0; o < MPC5744P_FLEXPWM_NUM_OUTS; o++) {
                g_autofree char *signal = g_strdup_printf("%c%d", "ABX"[o], n);

                mpc5744p_pad_out(s, dev, line[o], n, NULL, module, signal);
            }
            /* PWMX is an input as well, read in OCTRL[PWMX_IN] */
            mpc5744p_pad_in(s, dev, MPC5744P_FLEXPWM_PWMX_IN, n, NULL,
                            module, x);
        }
        for (n = 0; n < MPC5744P_FLEXPWM_NUM_FAULTS; n++) {
            g_autofree char *signal = g_strdup_printf("FAULT%d", n);

            mpc5744p_pad_in(s, dev, MPC5744P_FLEXPWM_FAULT, n, NULL,
                            module, signal);
        }
    }
    mpc5744p_pad_in(s, DEVICE(&s->flexpwm[0]), MPC5744P_FLEXPWM_EXT_SYNC, 0,
                    NULL, "FlexPWM_0", "EXT_SYNC");
    /* eTimer_0-2: ETC0-5 are both outputs and inputs */
    for (i = 0; i < MPC5744P_NUM_ETIMER; i++) {
        DeviceState *dev = DEVICE(&s->etimer[i]);
        g_autofree char *module = g_strdup_printf("eTimer_%d", i);

        for (n = 0; n < MPC5744P_ETIMER_NUM_CH; n++) {
            g_autofree char *signal = g_strdup_printf("ETC%d", n);

            mpc5744p_pad_out(s, dev, MPC5744P_ETIMER_ETC, n, NULL, module,
                             signal);
            mpc5744p_pad_in(s, dev, MPC5744P_ETIMER_ETC_IN, n, NULL, module,
                            signal);
        }
    }
    /* CTU_0/1: EXT_IN is TGS input 15, EXT_TRG the trigger output */
    for (i = 0; i < MPC5744P_NUM_CTU; i++) {
        DeviceState *dev = DEVICE(&s->ctu[i]);
        g_autofree char *module = g_strdup_printf("CTU_%d", i);

        mpc5744p_pad_out(s, dev, MPC5744P_CTU_EXT_TRG, 0, NULL, module,
                         "EXT_TGR");
        mpc5744p_pad_in(s, dev, MPC5744P_CTU_INPUT, 15, NULL, module,
                        "EXT_IN");
    }
}

/*
 * Send what output @line[@n] of @dev already drives to @extra as well,
 * through a split-irq
 */
static void mpc5744p_tap(MPC5744PSoCState *s, DeviceState *dev,
                         const char *line, int n, qemu_irq extra)
{
    qemu_irq old = qdev_get_gpio_out_connector(dev, line, n);
    DeviceState *split = qdev_new(TYPE_SPLIT_IRQ);
    g_autofree char *name = g_strdup_printf("%s-%s-%d-split",
                                            object_get_canonical_path_component(
                                                OBJECT(dev)), line, n);

    object_property_add_child(OBJECT(s), name, OBJECT(split));
    qdev_prop_set_uint16(split, "num-lines", old ? 2 : 1);
    qdev_realize_and_unref(split, NULL, &error_abort);
    qdev_connect_gpio_out(split, 0, extra);
    if (old) {
        qdev_connect_gpio_out(split, 1, old);
    }
    qdev_connect_gpio_out_named(dev, line, n, qdev_get_gpio_in(split, 0));
}

/*
 * Reference: reference/MPC5744PRM.pdf, Rev. 6
 * Section: 7.8.6, Figure 7-6, Table 7-26 (TGSISR inputs), 35.3
 * Implementation notes: CTU_0 issues conversions to ADC_0 (port A) and
 * ADC_1 (port B), CTU_1 to ADC_2 and ADC_3. The ETIMERx_TRG outputs and
 * the eTimer AUX inputs are left open: Figure 7-6 does not settle them.
 */
static void mpc5744p_soc_wire_ctu(MPC5744PSoCState *s)
{
    static const struct {
        int etimer;
        int ch;
    } etimer_in[MPC5744P_NUM_CTU][2] = {
        { { 0, 2 }, { 1, 2 } },     /* ETIMER1_IN, ETIMER2_IN of CTU_0 */
        { { 2, 2 }, { 2, 5 } },     /* and of CTU_1 */
    };
    int i, j, n;

    for (i = 0; i < MPC5744P_NUM_CTU; i++) {
        DeviceState *ctu = DEVICE(&s->ctu[i]);
        DeviceState *pwm = DEVICE(&s->flexpwm[i]);

        mpc5744p_tap(s, pwm, MPC5744P_FLEXPWM_MASTER_RELOAD, 0,
                     qdev_get_gpio_in_named(ctu, MPC5744P_CTU_INPUT, 0));
        for (n = 0; n < MPC5744P_FLEXPWM_NUM_SUB; n++) {
            qdev_connect_gpio_out_named(pwm, MPC5744P_FLEXPWM_OUT_TRIG0, n,
                qdev_get_gpio_in_named(ctu, MPC5744P_CTU_INPUT, 1 + n));
            qdev_connect_gpio_out_named(pwm, MPC5744P_FLEXPWM_OUT_TRIG1, n,
                qdev_get_gpio_in_named(ctu, MPC5744P_CTU_INPUT, 5 + n));
            mpc5744p_tap(s, pwm, MPC5744P_FLEXPWM_PWMX, n,
                         qdev_get_gpio_in_named(ctu, MPC5744P_CTU_INPUT,
                                                9 + n));
        }
        for (j = 0; j < 2; j++) {
            qdev_connect_gpio_out_named(
                DEVICE(&s->etimer[etimer_in[i][j].etimer]),
                MPC5744P_ETIMER_OFLAG, etimer_in[i][j].ch,
                qdev_get_gpio_in_named(ctu, MPC5744P_CTU_INPUT, 13 + j));
        }
        for (j = 0; j < 2; j++) {
            MPC5744PADCState *adc = &s->adc[2 * i + j];

            for (n = 0; n < MPC5744P_CTU_NUM_ADC_CH; n++) {
                qdev_connect_gpio_out_named(ctu,
                    j ? MPC5744P_CTU_ADC_B : MPC5744P_CTU_ADC_A, n,
                    qdev_get_gpio_in_named(DEVICE(adc), "ctu-trigger", n));
            }
            mpc5744p_adc_set_ctu_sink(adc, j ? mpc5744p_ctu_result_b
                                             : mpc5744p_ctu_result_a,
                                      &s->ctu[i]);
        }
    }
}

static bool mpc5744p_soc_init_rom(MPC5744PSoCState *s, MemoryRegion *mr,
                                  const char *name, hwaddr base,
                                  uint64_t size, Error **errp)
{
    if (!memory_region_init_rom(mr, OBJECT(s), name, size, errp)) {
        return false;
    }
    /* Erased flash reads as all ones */
    memset(memory_region_get_ram_ptr(mr), 0xff, size);
    memory_region_add_subregion(get_system_memory(), base, mr);
    return true;
}

/* Route a DMA request output of @dev to source slot @slot of DMAMUX_@mux */
static void mpc5744p_dma_slot(MPC5744PSoCState *s, int mux, int slot,
                              DeviceState *dev, const char *line)
{
    qdev_connect_gpio_out_named(dev, line, 0,
        qdev_get_gpio_in_named(DEVICE(&s->dmamux[mux]),
                               MPC5744P_DMAMUX_SLOT, slot));
}

/*
 * DMA_0 and DMAMUX_0/1 (7.4.7, 7.4.8): DMAMUX_0 feeds channels 0-15,
 * DMAMUX_1 channels 16-31, with the source slots of Tables 7-18 and 7-19
 * whose modules have DMA requests. The ADC model has no DMA request yet
 * and the PIT no trigger outputs (Table 7-17): neither is wired.
 */
static bool mpc5744p_soc_realize_dma(MPC5744PSoCState *s, Error **errp)
{
    static const hwaddr mux_base[2] = {
        MPC5744P_DMAMUX0_BASE, MPC5744P_DMAMUX1_BASE,
    };
    /* The first always-on slot of each DMAMUX */
    static const uint8_t mux_always[2] = { 24, 28 };
    /* DSPI_n TFFF and RFDF: DSPI_2/3 on DMAMUX_0, DSPI_0/1 on DMAMUX_1 */
    static const int dspi_mux[MPC5744P_NUM_DSPI] = { 1, 1, 0, 0 };
    static const int dspi_slot[MPC5744P_NUM_DSPI] = { 1, 3, 1, 3 };
    /* LINFlexD_0 on DMAMUX_0 slots 20/21, LINFlexD_1 on DMAMUX_1 14/15 */
    static const int lin_mux[MPC5744P_NUM_LINFLEXD] = { 0, 1 };
    static const int lin_slot[MPC5744P_NUM_LINFLEXD] = { 20, 14 };
    SysBusDevice *edma = SYS_BUS_DEVICE(&s->edma);
    int i, j;

    object_property_set_link(OBJECT(edma), "dma-mr",
                             OBJECT(get_system_memory()), &error_abort);
    if (!sysbus_realize(edma, errp)) {
        return false;
    }
    sysbus_mmio_map(edma, 0, MPC5744P_EDMA0_BASE);
    for (i = 0; i < MPC5744P_EDMA_NUM_CH; i++) {
        sysbus_connect_irq(edma, i,
                           mpc5744p_intc_in(s, MPC5744P_IRQ_EDMA_CH0 + i));
    }
    sysbus_connect_irq(edma, MPC5744P_EDMA_IRQ_ERR,
                       mpc5744p_intc_in(s, MPC5744P_IRQ_EDMA_ERR));

    for (i = 0; i < 2; i++) {
        DeviceState *mux = DEVICE(&s->dmamux[i]);

        qdev_prop_set_uint8(mux, "always-first", mux_always[i]);
        if (!sysbus_realize(SYS_BUS_DEVICE(mux), errp)) {
            return false;
        }
        sysbus_mmio_map(SYS_BUS_DEVICE(mux), 0, mux_base[i]);
        for (j = 0; j < MPC5744P_DMAMUX_NUM_CH; j++) {
            int ch = i * MPC5744P_DMAMUX_NUM_CH + j;

            qdev_connect_gpio_out_named(mux, MPC5744P_DMAMUX_REQUEST, j,
                qdev_get_gpio_in_named(DEVICE(edma), MPC5744P_EDMA_DMA_REQ,
                                       ch));
            qdev_connect_gpio_out_named(DEVICE(edma), MPC5744P_EDMA_DMA_ACK,
                ch, qdev_get_gpio_in_named(mux, MPC5744P_DMAMUX_ACK, j));
        }
    }

    for (i = 0; i < MPC5744P_NUM_DSPI; i++) {
        mpc5744p_dma_slot(s, dspi_mux[i], dspi_slot[i],
                          DEVICE(&s->dspi[i]), MPC57XX_DSPI_DMA_TX);
        mpc5744p_dma_slot(s, dspi_mux[i], dspi_slot[i] + 1,
                          DEVICE(&s->dspi[i]), MPC57XX_DSPI_DMA_RX);
    }
    for (i = 0; i < MPC5744P_NUM_LINFLEXD; i++) {
        mpc5744p_dma_slot(s, lin_mux[i], lin_slot[i],
                          DEVICE(&s->linflexd[i]), MPC5744P_LINFLEXD_DMA_TX);
        mpc5744p_dma_slot(s, lin_mux[i], lin_slot[i] + 1,
                          DEVICE(&s->linflexd[i]), MPC5744P_LINFLEXD_DMA_RX);
    }
    return true;
}

static void mpc5744p_soc_realize(DeviceState *dev, Error **errp)
{
    MPC5744PSoCState *s = MPC5744P_SOC(dev);
    MemoryRegion *sysmem = get_system_memory();
    static const hwaddr linflexd_base[MPC5744P_NUM_LINFLEXD] = {
        MPC5744P_LINFLEXD0_BASE, MPC5744P_LINFLEXD1_BASE,
    };
    Object *cpuobj;
    int i;

    if (!s->cpu_type) {
        error_setg(errp, "%s: cpu-type must be set", TYPE_MPC5744P_SOC);
        return;
    }

    /*
     * SMPU_0 sits between the core and the crossbar: the core's memory is
     * its upstream region. The loader, qtest and the boot search use the
     * system bus directly and are not checked.
     */
    object_property_set_link(OBJECT(&s->smpu), "downstream",
                             OBJECT(sysmem), &error_abort);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->smpu), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->smpu), 0, MPC5744P_SMPU0_BASE);

    if (!memory_region_init_ram(&s->dmem, OBJECT(s), "mpc5744p.dmem",
                                MPC5744P_DMEM_SIZE, errp)) {
        return;
    }
    memory_region_add_subregion(sysmem, MPC5744P_DMEM_BASE, &s->dmem);

    /*
     * The core's view: everything through SMPU_0, except the DMEM, which
     * the core reaches on its own CPU port and not over the crossbar
     * (MPC5744PRM Rev. 6.1, 2.11.1 DMEMCTL0; 20.1: the SMPU checks system
     * bus references only). Other masters (eDMA) still reach the DMEM
     * through the system bus.
     */
    memory_region_init(&s->cpu_view, OBJECT(s), "mpc5744p.cpu-view",
                       UINT64_C(1) << 32);
    memory_region_add_subregion_overlap(&s->cpu_view, 0,
        sysbus_mmio_get_region(SYS_BUS_DEVICE(&s->smpu), 1), 0);
    memory_region_init_alias(&s->dmem_cpu_port, OBJECT(s),
                             "mpc5744p.dmem-cpu-port", &s->dmem, 0,
                             MPC5744P_DMEM_SIZE);
    memory_region_add_subregion_overlap(&s->cpu_view, MPC5744P_DMEM_BASE,
                                        &s->dmem_cpu_port, 1);

    /* Core */
    cpuobj = object_new(s->cpu_type);
    object_property_add_child(OBJECT(s), "cpu", cpuobj);
    object_unref(cpuobj);
    object_property_set_link(cpuobj, "memory", OBJECT(&s->cpu_view),
                             &error_abort);
    if (!qdev_realize(DEVICE(cpuobj), NULL, errp)) {
        return;
    }
    s->cpu = POWERPC_CPU(cpuobj);
    if (s->cpu->env.mmu_model == POWERPC_MMU_BOOKE206) {
        /* e200z4RM 2.4.8: time base, decrementer, FIT, watchdog */
        ppc_booke_timers_init(s->cpu, MPC5744P_TB_HZ, PPC_TIMER_E500);
    }

    /* Memories */
    if (!mpc5744p_soc_init_rom(s, &s->utest, "mpc5744p.utest",
                               MPC5744P_UTEST_BASE, MPC5744P_UTEST_SIZE,
                               errp) ||
        !mpc5744p_soc_init_rom(s, &s->dflash, "mpc5744p.dflash",
                               MPC5744P_DFLASH_BASE, MPC5744P_DFLASH_SIZE,
                               errp) ||
        !mpc5744p_soc_init_rom(s, &s->cflash, "mpc5744p.cflash",
                               MPC5744P_CFLASH_BASE, MPC5744P_CFLASH_SIZE,
                               errp)) {
        return;
    }
    memory_region_init_alias(&s->cflash_mirror, OBJECT(s),
                             "mpc5744p.cflash-mirror", &s->cflash, 0,
                             MPC5744P_CFLASH_SIZE);
    memory_region_add_subregion(sysmem, MPC5744P_CFLASH_MIRROR,
                                &s->cflash_mirror);

    if (!memory_region_init_ram(&s->sram, OBJECT(s), "mpc5744p.sram",
                                MPC5744P_SRAM_SIZE, errp)) {
        return;
    }
    memory_region_add_subregion(sysmem, MPC5744P_SRAM_BASE, &s->sram);

    /*
     * Clocks: IRCOSC and the board's crystal are fixed. MC_CGM, with XOSC
     * and PLLDIG, gives the system clock and the auxiliary clock 0 outputs
     * (MOTC_CLK for FlexPWM).
     */
    clock_set_hz(s->ircosc, MPC5744P_IRCOSC_HZ);
    clock_set_hz(s->xosc, MPC5744P_XOSC_HZ);
    qdev_connect_clock_in(DEVICE(&s->cgm), "ircosc", s->ircosc);
    qdev_connect_clock_in(DEVICE(&s->cgm), "xosc", s->xosc);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->cgm), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->cgm), 0,
                    MPC5744P_CGM_BASE + MPC5744P_CGM_OFFSET);
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->cgm), 1,
                    MPC5744P_CGM_BASE + MPC5744P_XOSC_OFFSET);
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->cgm), 2,
                    MPC5744P_CGM_BASE + MPC5744P_PLLDIG_OFFSET);
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->cgm), 3,
                    MPC5744P_CGM_BASE + MPC5744P_IRCOSC_OFFSET);

    /* Peripherals */
    for (i = 0; i < MPC5744P_NUM_LINFLEXD; i++) {
        /* The baud clock is HALFSYS_CLK (Figure 13-3) */
        qdev_connect_clock_in(DEVICE(&s->linflexd[i]), "clk",
                              qdev_get_clock_out(DEVICE(&s->cgm),
                                                 "halfsys-clk"));
        if (!sysbus_realize(SYS_BUS_DEVICE(&s->linflexd[i]), errp)) {
            return;
        }
        sysbus_mmio_map(SYS_BUS_DEVICE(&s->linflexd[i]), 0,
                        linflexd_base[i]);
    }

    qdev_connect_clock_in(DEVICE(&s->swt), "clk", s->ircosc);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->swt), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->swt), 0, MPC5744P_SWT0_BASE);

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->sscm), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->sscm), 0, MPC5744P_SSCM_BASE);

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->crc), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->crc), 0, MPC5744P_CRC_BASE);

    /* INTC: its request goes to the core's external interrupt input */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->intc), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->intc), 0, MPC5744P_INTC_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->intc), 0,
                       qdev_get_gpio_in(DEVICE(s->cpu), PPCE500_INPUT_INT));
    /* Hardware vector mode: the core acknowledges through the INTC */
    s->cpu->env.ext_vector_cb = mpc5744p_intc_hw_vector;
    s->cpu->env.ext_vector_opaque = &s->intc;

    if (!mpc5744p_realize_safety(s, errp)) {
        return;
    }

    qdev_connect_gpio_out_named(DEVICE(&s->cgm), "xosc-irq", 0,
                                mpc5744p_intc_in(s, MPC5744P_IRQ_XOSC));

    /* MC_ME switches the clock sources of MC_CGM */
    object_property_set_link(OBJECT(&s->mc_me), "cgm", OBJECT(&s->cgm),
                             &error_abort);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->mc_me), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->mc_me), 0, MPC5744P_MC_ME_BASE);
    for (i = 0; i < MPC5744P_MC_ME_NUM_IRQ; i++) {
        sysbus_connect_irq(SYS_BUS_DEVICE(&s->mc_me), i,
                           mpc5744p_intc_in(s, MPC5744P_IRQ_MC_ME_SAFE + i));
    }

    /*
     * MC_RGM takes the software resets of MC_ME and the SWT reset
     * requests, and gives MC_ME its SAFE request
     */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->rgm), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->rgm), 0, MPC5744P_RGM_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->rgm), 0,
                       mpc5744p_intc_in(s, MPC5744P_IRQ_MC_RGM));
    qdev_connect_gpio_out_named(DEVICE(&s->rgm), "safe-request", 0,
        qdev_get_gpio_in_named(DEVICE(&s->mc_me), "safe-request", 0));
    qdev_connect_gpio_out_named(DEVICE(&s->mc_me), "reset-func", 0,
        qdev_get_gpio_in_named(DEVICE(&s->rgm), "event",
                               MPC5744P_RGM_EV_SOFT_FUNC));
    qdev_connect_gpio_out_named(DEVICE(&s->mc_me), "reset-dest", 0,
        qdev_get_gpio_in_named(DEVICE(&s->rgm), "event",
                               MPC5744P_RGM_EV_SOFT_DEST));
    qdev_connect_gpio_out_named(DEVICE(&s->swt), "reset-request", 0,
        qdev_get_gpio_in_named(DEVICE(&s->rgm), "event",
                               MPC5744P_RGM_EV_SWT));

    /* MC_PCU with the PMC at +0x400 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->pcu), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->pcu), 0, MPC5744P_PCU_BASE);

    for (i = 0; i < MPC5744P_NUM_PLATFORM; i++) {
        if (!sysbus_realize(SYS_BUS_DEVICE(&s->platform[i]), errp)) {
            return;
        }
        sysbus_mmio_map(SYS_BUS_DEVICE(&s->platform[i]), 0,
                        mpc5744p_platform[i].base);
    }

    /*
     * WKPU: its NMI goes through the FCCU to p_nmi_b (Addendum 3.7.5);
     * the critical and machine check requests go to p_critint_b and
     * p_mcp_b (72.5.1)
     */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->wkpu), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->wkpu), 0, MPC5744P_WKPU_BASE);
    qdev_connect_gpio_out_named(DEVICE(&s->wkpu), "nmi", 0,
        qemu_allocate_irq(mpc5744p_nmi_in, s, MPC5744P_NMI_WKPU));
    qdev_connect_gpio_out_named(DEVICE(&s->mc_me), "mode-requested", 0,
        qemu_allocate_irq(mpc5744p_nmi_in, s, MPC5744P_NMI_UNMASK));
    qdev_connect_gpio_out_named(DEVICE(&s->wkpu), "critical", 0,
        qdev_get_gpio_in(DEVICE(s->cpu), PPCE500_INPUT_CINT));
    qdev_connect_gpio_out_named(DEVICE(&s->wkpu), "machine-check", 0,
        qdev_get_gpio_in(DEVICE(s->cpu), PPCE500_INPUT_E200_MCP));

    /*
     * CMU_0-4 against IRCOSC, monitoring the clocks of Table 13-6:
     * MOTC_CLK (and XOSC), CHKR_CLK (the core's, the system clock),
     * PBRIDGEx_CLK, ADC_CLK and SENT_CLK, which is not modelled. Their
     * FHH/FLL/OLR events go to the FCCU, not modelled either.
     */
    for (i = 0; i < MPC5744P_NUM_CMU; i++) {
        static const char *const mon[MPC5744P_NUM_CMU] = {
            "motc-clk", "sys-clk", "pbridge-clk", "adc-clk", NULL,
        };
        DeviceState *cmu = DEVICE(&s->cmu[i]);

        qdev_prop_set_uint32(cmu, "index", i);
        qdev_connect_clock_in(cmu, "ircosc", s->ircosc);
        if (i == 0) {
            qdev_connect_clock_in(cmu, "xosc",
                qdev_get_clock_out(DEVICE(&s->cgm), "xosc-clk"));
        }
        if (mon[i]) {
            qdev_connect_clock_in(cmu, "mon",
                qdev_get_clock_out(DEVICE(&s->cgm), mon[i]));
        }
        if (!sysbus_realize(SYS_BUS_DEVICE(cmu), errp)) {
            return;
        }
        sysbus_mmio_map(SYS_BUS_DEVICE(cmu), 0,
                        MPC5744P_CMU0_BASE + i * MPC5744P_CMU_STRIDE);
    }

    /* LINFlexD: RXI, TXI and ERR, four vectors apart (Table 7-16) */
    for (i = 0; i < MPC5744P_NUM_LINFLEXD; i++) {
        int j;

        for (j = 0; j < MPC5744P_LINFLEXD_NUM_IRQS; j++) {
            sysbus_connect_irq(SYS_BUS_DEVICE(&s->linflexd[i]), j,
                mpc5744p_intc_in(s, MPC5744P_IRQ_LINFLEXD0 +
                                    i * MPC5744P_IRQ_LINFLEXD_STRIDE + j));
        }
    }

    /* PIT_0 and STM_0 run on PBRIDGEx_CLK (Figure 13-3, 7.9.1) */
    qdev_connect_clock_in(DEVICE(&s->pit), "clk",
                          qdev_get_clock_out(DEVICE(&s->cgm), "pbridge-clk"));
    qdev_connect_clock_in(DEVICE(&s->stm), "clk",
                          qdev_get_clock_out(DEVICE(&s->cgm), "pbridge-clk"));
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->pit), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->pit), 0, MPC5744P_PIT0_BASE);
    for (i = 0; i < MPC5744P_PIT_NUM_CHANNELS; i++) {
        sysbus_connect_irq(SYS_BUS_DEVICE(&s->pit), i,
                           mpc5744p_intc_in(s, MPC5744P_IRQ_PIT0_CH0 + i));
    }

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->stm), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->stm), 0, MPC5744P_STM0_BASE);
    for (i = 0; i < MPC5744P_STM_NUM_CHANNELS; i++) {
        sysbus_connect_irq(SYS_BUS_DEVICE(&s->stm), i,
                           mpc5744p_intc_in(s, MPC5744P_IRQ_STM0_CH0 + i));
    }

    /* SWT_0's time-out interrupt (CR[ITR] = 1), realized before the INTC */
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->swt), 0,
                       mpc5744p_intc_in(s, MPC5744P_IRQ_SWT0));

    for (i = 0; i < MPC5744P_NUM_FLEXCAN; i++) {
        SysBusDevice *can = SYS_BUS_DEVICE(&s->flexcan[i]);
        int j;

        if (!sysbus_realize(can, errp)) {
            return;
        }
        sysbus_mmio_map(can, 0,
                        MPC5744P_CAN0_BASE + i * MPC5744P_CAN_STRIDE);
        for (j = 0; j < MPC5744P_FLEXCAN_NUM_IRQS; j++) {
            sysbus_connect_irq(can, j,
                mpc5744p_intc_in(s, MPC5744P_IRQ_CAN0 +
                                    i * MPC5744P_IRQ_CAN_STRIDE + j));
        }
    }

    for (i = 0; i < MPC5744P_NUM_ADC; i++) {
        static const hwaddr base[MPC5744P_NUM_ADC] = {
            MPC5744P_ADC0_BASE, MPC5744P_ADC1_BASE,
            MPC5744P_ADC2_BASE, MPC5744P_ADC3_BASE,
        };
        SysBusDevice *adc = SYS_BUS_DEVICE(&s->adc[i]);
        int j;

        if (!sysbus_realize(adc, errp)) {
            return;
        }
        sysbus_mmio_map(adc, 0, base[i]);
        /* EOC, ER and WD */
        for (j = 0; j < 3; j++) {
            sysbus_connect_irq(adc, j, mpc5744p_intc_in(s,
                MPC5744P_IRQ_ADC0_EOC + i * MPC5744P_IRQ_ADC_STRIDE + j));
        }
    }

    /* FlexPWM: RF, COF and CAF of each submodule, FFLAG, REF (Table 7-16) */
    for (i = 0; i < MPC5744P_NUM_FLEXPWM; i++) {
        static const hwaddr base[MPC5744P_NUM_FLEXPWM] = {
            MPC5744P_FLEXPWM0_BASE, MPC5744P_FLEXPWM1_BASE,
        };
        static const int vector[MPC5744P_NUM_FLEXPWM] = {
            MPC5744P_IRQ_FLEXPWM0, MPC5744P_IRQ_FLEXPWM1,
        };
        SysBusDevice *pwm = SYS_BUS_DEVICE(&s->flexpwm[i]);
        int j;

        qdev_connect_clock_in(DEVICE(pwm), "clk",
                              qdev_get_clock_out(DEVICE(&s->cgm),
                                                 "motc-clk"));
        if (!sysbus_realize(pwm, errp)) {
            return;
        }
        sysbus_mmio_map(pwm, 0, base[i]);
        for (j = 0; j < MPC5744P_FLEXPWM_NUM_IRQS; j++) {
            sysbus_connect_irq(pwm, j, mpc5744p_intc_in(s, vector[i] + j));
        }
    }
    /* FlexPWM_0 master reload is the EXT_SYNC of FlexPWM_1 (Table 7-25) */
    qdev_connect_gpio_out_named(DEVICE(&s->flexpwm[0]),
        MPC5744P_FLEXPWM_MASTER_RELOAD, 0,
        qdev_get_gpio_in_named(DEVICE(&s->flexpwm[1]),
                               MPC5744P_FLEXPWM_EXT_SYNC, 0));

    /* eTimer_0-2 on MOTC_CLK: TC0IR-TC5IR, WTIF and RCF (Table 7-16) */
    for (i = 0; i < MPC5744P_NUM_ETIMER; i++) {
        static const hwaddr base[MPC5744P_NUM_ETIMER] = {
            MPC5744P_ETIMER0_BASE, MPC5744P_ETIMER1_BASE,
            MPC5744P_ETIMER2_BASE,
        };
        static const int tc[MPC5744P_NUM_ETIMER] = {
            MPC5744P_IRQ_ETIMER0, MPC5744P_IRQ_ETIMER1, MPC5744P_IRQ_ETIMER2,
        };
        static const int rcf[MPC5744P_NUM_ETIMER] = {
            MPC5744P_IRQ_ETIMER0_RCF, MPC5744P_IRQ_ETIMER1_RCF,
            MPC5744P_IRQ_ETIMER2_RCF,
        };
        SysBusDevice *et = SYS_BUS_DEVICE(&s->etimer[i]);
        int j;

        qdev_prop_set_uint8(DEVICE(et), "instance", i);
        qdev_connect_clock_in(DEVICE(et), "clk",
                              qdev_get_clock_out(DEVICE(&s->cgm),
                                                 "motc-clk"));
        if (!sysbus_realize(et, errp)) {
            return;
        }
        sysbus_mmio_map(et, 0, base[i]);
        for (j = 0; j < MPC5744P_ETIMER_NUM_CH; j++) {
            sysbus_connect_irq(et, MPC5744P_ETIMER_IRQ_TC(j),
                               mpc5744p_intc_in(s, tc[i] + j));
        }
        if (i == 0) {
            /* Only eTimer_0 has the watchdog (7.8.4) */
            sysbus_connect_irq(et, MPC5744P_ETIMER_IRQ_WTIF,
                               mpc5744p_intc_in(s,
                                                MPC5744P_IRQ_ETIMER0_WTIF));
        }
        sysbus_connect_irq(et, MPC5744P_ETIMER_IRQ_RCF,
                           mpc5744p_intc_in(s, rcf[i]));
    }

    /* CTU_0/1 on MOTC_CLK, 15 vectors each, 16 apart (Table 7-16) */
    for (i = 0; i < MPC5744P_NUM_CTU; i++) {
        static const hwaddr base[MPC5744P_NUM_CTU] = {
            MPC5744P_CTU0_BASE, MPC5744P_CTU1_BASE,
        };
        static const int vector[MPC5744P_NUM_CTU] = {
            MPC5744P_IRQ_CTU0, MPC5744P_IRQ_CTU1,
        };
        SysBusDevice *ctu = SYS_BUS_DEVICE(&s->ctu[i]);
        int j;

        qdev_prop_set_uint8(DEVICE(ctu), "instance", i);
        qdev_connect_clock_in(DEVICE(ctu), "clk",
                              qdev_get_clock_out(DEVICE(&s->cgm),
                                                 "motc-clk"));
        if (!sysbus_realize(ctu, errp)) {
            return;
        }
        sysbus_mmio_map(ctu, 0, base[i]);
        for (j = 0; j < MPC5744P_CTU_NUM_IRQS; j++) {
            sysbus_connect_irq(ctu, j, mpc5744p_intc_in(s, vector[i] + j));
        }
    }

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->sgen), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->sgen), 0, MPC5744P_SGEN0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->sgen), 0,
                       mpc5744p_intc_in(s, MPC5744P_IRQ_SGEN));

    /* SIUL2: one INTC vector for each eight REQ pins (Table 7-16) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->siul2), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->siul2), 0, MPC5744P_SIUL2_BASE);
    for (i = 0; i < MPC57XX_SIUL2_NUM_IRQS; i++) {
        sysbus_connect_irq(SYS_BUS_DEVICE(&s->siul2), i,
                           mpc5744p_intc_in(s, MPC5744P_IRQ_SIUL2_EIRQ0 + i));
    }

    /*
     * DSPI_0-3 (Addendum 2.4.9: 8, 8, 4 and 4 PCS), clocked by
     * PBRIDGEx_CLK (Figure 2-8); five vectors each, nine apart
     * (Table 7-16)
     */
    for (i = 0; i < MPC5744P_NUM_DSPI; i++) {
        static const hwaddr dspi_base[MPC5744P_NUM_DSPI] = {
            MPC5744P_DSPI0_BASE, MPC5744P_DSPI1_BASE,
            MPC5744P_DSPI2_BASE, MPC5744P_DSPI3_BASE,
        };
        SysBusDevice *spi = SYS_BUS_DEVICE(&s->dspi[i]);
        int j;

        qdev_prop_set_uint8(DEVICE(spi), "instance", i);
        qdev_prop_set_uint8(DEVICE(spi), "num-pcs", i < 2 ? 8 : 4);
        object_property_set_link(OBJECT(spi), "siul2", OBJECT(&s->siul2),
                                 &error_abort);
        qdev_connect_clock_in(DEVICE(spi), "clk",
                              qdev_get_clock_out(DEVICE(&s->cgm),
                                                 "pbridge-clk"));
        if (!sysbus_realize(spi, errp)) {
            return;
        }
        sysbus_mmio_map(spi, 0, dspi_base[i]);
        for (j = 0; j < MPC57XX_DSPI_NUM_IRQS; j++) {
            sysbus_connect_irq(spi, j,
                mpc5744p_intc_in(s, MPC5744P_IRQ_DSPI0 +
                                    i * MPC5744P_IRQ_DSPI_STRIDE + j));
        }
    }

    /*
     * ENET_0: the i.MX ENET with big-endian registers and descriptors
     * (MPC5744PRM 53.1), its own MII PHY at address 0, and -nic.
     * Vectors: timer, transmit, receive, error and generic (Table 7-16).
     */
    qdev_prop_set_bit(DEVICE(&s->enet), "big-endian", true);
    /* ENET_TIME_CLK: IRCOSC until MC_CGM gives the auxiliary clock 11 */
    qdev_prop_set_uint32(DEVICE(&s->enet), "ptp-clock-hz",
                         MPC5744P_IRCOSC_HZ);
    qemu_configure_nic_device(DEVICE(&s->enet), true, NULL);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->enet), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->enet), 0, MPC5744P_ENET0_BASE);
    for (i = 0; i < IMX_ETH_NUM_SPLIT_IRQS; i++) {
        qdev_connect_gpio_out_named(DEVICE(&s->enet), "irq-split", i,
            mpc5744p_intc_in(s, MPC5744P_IRQ_ENET0_TIMER + i));
    }

    /*
     * SRX_0 and SRX_1, protocol clock IRCOSC until MC_CGM is modelled;
     * the chardev with id "srx0" or "srx1" is the sensor side. Their
     * "dma-req" lines wait for the DMAMUX and are left unconnected.
     */
    for (i = 0; i < MPC5744P_NUM_SRX; i++) {
        static const hwaddr srx_base[MPC5744P_NUM_SRX] = {
            MPC5744P_SRX0_BASE, MPC5744P_SRX1_BASE,
        };
        static const int srx_irq[MPC5744P_NUM_SRX] = {
            MPC5744P_IRQ_SRX0, MPC5744P_IRQ_SRX1,
        };
        SysBusDevice *srx = SYS_BUS_DEVICE(&s->srx[i]);
        g_autofree char *id = g_strdup_printf("srx%d", i);
        int j;

        qdev_prop_set_string(DEVICE(srx), "chardev-id-default", id);
        qdev_connect_clock_in(DEVICE(srx), "clk", s->ircosc);
        if (!sysbus_realize(srx, errp)) {
            return;
        }
        sysbus_mmio_map(srx, 0, srx_base[i]);
        for (j = 0; j < MPC5744P_SRX_NUM_IRQS; j++) {
            sysbus_connect_irq(srx, j, mpc5744p_intc_in(s, srx_irq[i] + j));
        }
    }

    /* FLEXRAY_0 (MPC5744PRM chapter 50), vectors 453-462 (Table 7-28) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->flexray), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->flexray), 0, MPC5744P_FLEXRAY0_BASE);
    for (i = 0; i < MPC5744P_FLEXRAY_NUM_IRQS; i++) {
        sysbus_connect_irq(SYS_BUS_DEVICE(&s->flexray), i,
                           mpc5744p_intc_in(s, MPC5744P_IRQ_FLEXRAY0 + i));
    }

    /*
     * Zipwire: LFAST_0 and SIPI_0 (MPC5744PRM chapters 47 and 48). SIPI
     * sends over its chardev while LFAST has the link up. The SIPI DMA
     * requests ("dma-req") are left unconnected until DMAMUX is modelled.
     */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->lfast), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->lfast), 0, 0xFFFD8000);
    for (i = 0; i < MPC5744P_LFAST_NUM_IRQS; i++) {
        sysbus_connect_irq(SYS_BUS_DEVICE(&s->lfast), i,
                           mpc5744p_intc_in(s, MPC5744P_IRQ_LFAST0_TX + i));
    }
    object_property_set_link(OBJECT(&s->sipi), "lfast", OBJECT(&s->lfast),
                             &error_abort);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->sipi), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->sipi), 0, 0xFFFD0000);
    for (i = 0; i < MPC5744P_SIPI_NUM_IRQS; i++) {
        int vector = i < MPC5744P_SIPI_IRQ_ERR1 ?
                     MPC5744P_IRQ_SIPI0_CH0 + i :
                     MPC5744P_IRQ_SIPI0_ERR1 + i - MPC5744P_SIPI_IRQ_ERR1;

        sysbus_connect_irq(SYS_BUS_DEVICE(&s->sipi), i,
                           mpc5744p_intc_in(s, vector));
    }

    if (!mpc5744p_soc_realize_dma(s, errp)) {
        return;
    }

    mpc5744p_soc_wire_pads(s);
    mpc5744p_soc_wire_ctu(s);

    if (s->test_device) {
        /* Created here: an unrealized child would fail qdev's checks */
        object_initialize_child(OBJECT(s), "testdev", &s->testdev,
                                TYPE_E200_TESTDEV);
        if (!sysbus_realize(SYS_BUS_DEVICE(&s->testdev), errp)) {
            return;
        }
        sysbus_mmio_map(SYS_BUS_DEVICE(&s->testdev), 0,
                        MPC5744P_TESTDEV_BASE);
    }

    for (i = 0; i < ARRAY_SIZE(mpc5744p_unimplemented); i++) {
        g_autofree char *name =
            g_strdup_printf("mpc5744p.%s", mpc5744p_unimplemented[i].name);

        create_unimplemented_device(name, mpc5744p_unimplemented[i].base,
                                    mpc5744p_unimplemented[i].size);
    }
}

static const Property mpc5744p_soc_properties[] = {
    DEFINE_PROP_STRING("cpu-type", MPC5744PSoCState, cpu_type),
    DEFINE_PROP_BOOL("test-device", MPC5744PSoCState, test_device, false),
    DEFINE_PROP_BOOL("boot-tlb-map", MPC5744PSoCState, boot_tlb_map, true),
};

static void mpc5744p_soc_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);
    ResettableClass *rc = RESETTABLE_CLASS(oc);

    dc->desc = "NXP MPC5744P (e200 fork)";
    dc->realize = mpc5744p_soc_realize;
    /* Owns the CPU and the system memory map: one per machine */
    dc->user_creatable = false;
    rc->phases.exit = mpc5744p_soc_reset_exit;
    device_class_set_props(dc, mpc5744p_soc_properties);
}

static const TypeInfo mpc5744p_soc_info = {
    .name          = TYPE_MPC5744P_SOC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PSoCState),
    .instance_init = mpc5744p_soc_init,
    .class_init    = mpc5744p_soc_class_init,
};

static void mpc5744p_soc_register_types(void)
{
    type_register_static(&mpc5744p_soc_info);
}

type_init(mpc5744p_soc_register_types)
