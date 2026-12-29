/*
 * CAN buses by the name of a host interface
 *
 * e200 fork only (github.com/dapperfu/qemu-powerpc-e200-eabi); not an
 * upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU.
 *
 * A board property such as canbus0 names a can-bus object. With these
 * helpers it also takes the name of a CAN interface of the host:
 *
 *   -M devkit-mpc5744p,canbus0=can0
 *
 * stands for
 *
 *   -object can-bus,id=can0
 *   -object can-host-socketcan,id=can0-host,if=can0,canbus=can0
 *   -M devkit-mpc5744p,canbus0=can0
 *
 * on a host with SocketCAN. On any other host, such as Windows, the
 * endpoint is can-host-socketcand with its default server, which is
 * vcan-gateway of the vcan-rs project.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/id.h"
#include "qapi/error.h"
#include "qapi/qapi-builtin-type-infos.h"
#include "qapi/qapi-builtin-visit.h"
#include "qom/object.h"
#include "net/can_emu.h"
#include "net/can_host.h"

/* The first one that this QEMU has. SocketCAN needs no server. */
static const char * const can_ifname_endpoints[] = {
    "can-host-socketcan",
    "can-host-socketcand",
};

static const char *can_ifname_endpoint(void)
{
    int i;

    for (i = 0; i < ARRAY_SIZE(can_ifname_endpoints); i++) {
        if (object_class_by_name(can_ifname_endpoints[i])) {
            return can_ifname_endpoints[i];
        }
    }
    g_assert_not_reached();
}

CanBusState *can_bus_from_name(const char *name, Error **errp)
{
    ERRP_GUARD();
    g_autofree char *host_id = NULL;
    g_autofree char *path = NULL;
    bool ambiguous = false;
    Object *bus;

    bus = object_resolve_path_type(name, TYPE_CAN_BUS, &ambiguous);
    if (ambiguous) {
        error_setg(errp, "'%s' matches more than one can-bus", name);
        return NULL;
    }
    if (bus) {
        return CAN_BUS(bus);
    }

    if (!id_wellformed(name)) {
        error_setg(errp, "'%s' is neither a can-bus nor the name of a CAN "
                   "interface", name);
        return NULL;
    }

    /*
     * The bus has the name of the interface, so the next controller with
     * that name finds it above and joins the same bus.
     */
    bus = object_new_with_props(TYPE_CAN_BUS, object_get_objects_root(),
                                name, errp, NULL);
    if (!bus) {
        return NULL;
    }
    path = object_get_canonical_path(bus);
    host_id = g_strdup_printf("%s-host", name);
    if (!object_new_with_props(can_ifname_endpoint(),
                               object_get_objects_root(), host_id, errp,
                               "if", name, "canbus", path, NULL)) {
        error_prepend(errp, "'%s' is not a can-bus, and cannot be joined as "
                      "a CAN interface of the host: ", name);
        object_unparent(bus);
        return NULL;
    }
    return CAN_BUS(bus);
}

static void can_bus_name_get(Object *obj, Visitor *v, const char *name,
                             void *opaque, Error **errp)
{
    char **field = opaque;
    char *value = *field ? *field : (char *)"";

    visit_type_str(v, name, &value, errp);
}

static void can_bus_name_set(Object *obj, Visitor *v, const char *name,
                             void *opaque, Error **errp)
{
    char **field = opaque;
    char *value;

    if (!visit_type_str(v, name, &value, errp)) {
        return;
    }
    g_free(*field);
    *field = value;
}

static void can_bus_name_release(Object *obj, const char *name, void *opaque)
{
    char **field = opaque;

    g_free(*field);
    *field = NULL;
}

void can_bus_name_property_add(Object *obj, const char *name, char **field)
{
    object_property_add(obj, name, "string", &str_type_info, can_bus_name_get,
                        can_bus_name_set, can_bus_name_release, field);
    object_property_set_description(obj, name,
        "CAN bus of this controller: the id of a can-bus object, or a CAN "
        "interface of the host such as can0 or vcan0 (SocketCAN on Linux, "
        "vcan-rs on Windows)");
}
