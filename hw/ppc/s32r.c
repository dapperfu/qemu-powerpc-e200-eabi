/*
 * NXP S32R radar microcontrollers: bare chip machines
 *
 * e200 fork only; not an upstream QEMU file and never to be submitted
 * there (docs/devel/code-provenance.rst). Architecture record:
 * plans/e200/arch/spc56el-spc58-s32r.md.
 *
 * One machine per chip, with the SoC of hw/ppc/s32r_soc.c and nothing
 * else: no board is modelled. The cores are those of the chip; -cpu
 * cannot change them.
 *
 * Images:
 *   -kernel x.elf                     load an ELF (its segments' physical
 *                                     addresses); boot from its RCHW,
 *                                     else start the boot core at its
 *                                     entry point
 *   -device loader,file=x.bin,addr=A,force-raw=on
 *                                     raw image at any address
 *
 * Machine properties:
 *   boot-core=N        the core the boot starts (an index into the chip's
 *                      cores; the chip's default otherwise)
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/error-report.h"
#include "qapi/error.h"
#include "qapi/qapi-builtin-type-infos.h"
#include "qapi/visitor.h"
#include "cpu.h"
#include "elf.h"
#include "hw/core/boards.h"
#include "hw/core/loader.h"
#include "hw/core/qdev-properties.h"
#include "hw/ppc/s32r_soc.h"

#define TYPE_S32R_MACHINE MACHINE_TYPE_NAME("s32r")
OBJECT_DECLARE_TYPE(S32RMachineState, S32RMachineClass, S32R_MACHINE)

struct S32RMachineClass {
    MachineClass parent_class;

    const char *soc_type;
};

struct S32RMachineState {
    MachineState parent_obj;

    S32RSoCState soc;
    int64_t boot_core;      /* -1: the chip's default */
};

static void s32r_machine_init(MachineState *machine)
{
    S32RMachineState *sms = S32R_MACHINE(machine);
    S32RMachineClass *smc = S32R_MACHINE_GET_CLASS(machine);
    DeviceState *soc;

    object_initialize_child(OBJECT(machine), "soc", &sms->soc,
                            smc->soc_type);
    soc = DEVICE(&sms->soc);
    if (sms->boot_core >= 0) {
        qdev_prop_set_uint32(soc, "boot-core", sms->boot_core);
    }
    sysbus_realize(SYS_BUS_DEVICE(soc), &error_fatal);

    if (machine->kernel_filename) {
        uint64_t entry;
        ssize_t size = load_elf(machine->kernel_filename, NULL, NULL, NULL,
                                &entry, NULL, NULL, NULL, ELFDATA2MSB,
                                PPC_ELF_MACHINE, 0, 0);

        if (size < 0) {
            error_report("%s: could not load ELF image '%s' (raw images: "
                         "-device loader)", MACHINE_GET_CLASS(machine)->name,
                         machine->kernel_filename);
            exit(EXIT_FAILURE);
        }
        sms->soc.kernel_entry = entry;
    }
}

static void s32r_machine_get_boot_core(Object *obj, Visitor *v,
                                       const char *name, void *opaque,
                                       Error **errp)
{
    int64_t value = S32R_MACHINE(obj)->boot_core;

    visit_type_int64(v, name, &value, errp);
}

static void s32r_machine_set_boot_core(Object *obj, Visitor *v,
                                       const char *name, void *opaque,
                                       Error **errp)
{
    uint32_t value;

    if (visit_type_uint32(v, name, &value, errp)) {
        S32R_MACHINE(obj)->boot_core = value;
    }
}

static void s32r_machine_instance_init(Object *obj)
{
    S32R_MACHINE(obj)->boot_core = -1;
}

static void s32r_machine_class_init(ObjectClass *oc, const void *data)
{
    MachineClass *mc = MACHINE_CLASS(oc);

    mc->init = s32r_machine_init;
    mc->no_floppy = 1;
    mc->no_cdrom = 1;
    mc->no_parallel = 1;

    object_class_property_add(oc, "boot-core", "uint32", &uint32_type_info,
                              s32r_machine_get_boot_core,
                              s32r_machine_set_boot_core, NULL, NULL);
    object_class_property_set_description(oc, "boot-core",
        "Index of the core the boot starts (default: the chip's)");
}

static void s32r372_machine_class_init(ObjectClass *oc, const void *data)
{
    MachineClass *mc = MACHINE_CLASS(oc);
    static const char * const valid_cpu_types[] = {
        POWERPC_CPU_TYPE_NAME("e200z7260n3"),
        NULL,
    };

    mc->desc = "NXP S32R372 (2x e200z7260n3; bare chip, e200 fork)";
    /* The SoC creates its two cores; -cpu cannot change them */
    mc->default_cpu_type = POWERPC_CPU_TYPE_NAME("e200z7260n3");
    mc->valid_cpu_types = valid_cpu_types;
    mc->min_cpus = 2;
    mc->max_cpus = 2;
    mc->default_cpus = 2;
    S32R_MACHINE_CLASS(oc)->soc_type = TYPE_S32R372_SOC;
}

static void s32r274_machine_class_init(ObjectClass *oc, const void *data)
{
    MachineClass *mc = MACHINE_CLASS(oc);
    static const char * const valid_cpu_types[] = {
        POWERPC_CPU_TYPE_NAME("e200z4201n3"),
        NULL,
    };

    mc->desc = "NXP S32R274 (e200z4201n3, 2x e200z7260n3; bare chip, "
               "e200 fork)";
    /* The SoC creates its three cores; -cpu cannot change them */
    mc->default_cpu_type = POWERPC_CPU_TYPE_NAME("e200z4201n3");
    mc->valid_cpu_types = valid_cpu_types;
    mc->min_cpus = 3;
    mc->max_cpus = 3;
    mc->default_cpus = 3;
    S32R_MACHINE_CLASS(oc)->soc_type = TYPE_S32R274_SOC;
}

static const TypeInfo s32r_machine_types[] = {
    {
        .name          = TYPE_S32R_MACHINE,
        .parent        = TYPE_MACHINE,
        .instance_size = sizeof(S32RMachineState),
        .instance_init = s32r_machine_instance_init,
        .class_size    = sizeof(S32RMachineClass),
        .class_init    = s32r_machine_class_init,
        .abstract      = true,
    }, {
        .name          = MACHINE_TYPE_NAME("s32r372"),
        .parent        = TYPE_S32R_MACHINE,
        .class_init    = s32r372_machine_class_init,
    }, {
        .name          = MACHINE_TYPE_NAME("s32r274"),
        .parent        = TYPE_S32R_MACHINE,
        .class_init    = s32r274_machine_class_init,
    },
};

DEFINE_TYPES(s32r_machine_types)
