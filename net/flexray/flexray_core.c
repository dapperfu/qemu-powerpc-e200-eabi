/*
 * FlexRay bus emulation: the flexray-bus object
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Modelled on net/can/can_core.c.
 * The interface is described in include/net/flexray_emu.h.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qapi/error.h"
#include "qom/object_interfaces.h"
#include "net/flexray_emu.h"

/* Scheduled frames the bus holds; the oldest is dropped beyond this */
#define FLEXRAY_BUS_MAX_PENDING 1024

typedef struct FlexRayPending {
    FlexRayBusClientState *owner;
    FlexRayFrame frame;
    QTAILQ_ENTRY(FlexRayPending) next;
} FlexRayPending;

struct FlexRayBusState {
    Object object;

    QTAILQ_HEAD(, FlexRayBusClientState) clients;
    QTAILQ_HEAD(, FlexRayPending) pending;
    unsigned int num_pending;
};

static void flexray_bus_instance_init(Object *object)
{
    FlexRayBusState *bus = FLEXRAY_BUS(object);

    QTAILQ_INIT(&bus->clients);
    QTAILQ_INIT(&bus->pending);
}

int flexray_bus_insert_client(FlexRayBusState *bus,
                              FlexRayBusClientState *client)
{
    client->bus = bus;
    QTAILQ_INSERT_TAIL(&bus->clients, client, next);
    return 0;
}

static void flexray_bus_unlink(FlexRayBusState *bus, FlexRayPending *p)
{
    QTAILQ_REMOVE(&bus->pending, p, next);
    bus->num_pending--;
    g_free(p);
}

int flexray_bus_remove_client(FlexRayBusClientState *client)
{
    FlexRayBusState *bus = client->bus;
    FlexRayPending *p, *tmp;

    if (bus == NULL) {
        return 0;
    }
    QTAILQ_FOREACH_SAFE(p, &bus->pending, next, tmp) {
        if (p->owner == client) {
            flexray_bus_unlink(bus, p);
        }
    }
    QTAILQ_REMOVE(&bus->clients, client, next);
    client->bus = NULL;
    return 1;
}

int flexray_bus_send(FlexRayBusClientState *client, const FlexRayFrame *frame)
{
    FlexRayBusState *bus = client->bus;
    FlexRayBusClientState *peer;
    int n = 0;

    if (bus == NULL) {
        return -1;
    }
    QTAILQ_FOREACH(peer, &bus->clients, next) {
        if (peer != client && peer->info->receive) {
            peer->info->receive(peer, frame);
            n++;
        }
    }
    return n;
}

void flexray_bus_schedule(FlexRayBusClientState *client,
                          const FlexRayFrame *frame)
{
    FlexRayBusState *bus = client->bus;
    FlexRayPending *p;

    if (bus == NULL) {
        return;
    }
    if (bus->num_pending >= FLEXRAY_BUS_MAX_PENDING) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "flexray-bus: too many scheduled frames, dropping "
                      "the oldest\n");
        flexray_bus_unlink(bus, QTAILQ_FIRST(&bus->pending));
    }
    p = g_new(FlexRayPending, 1);
    p->owner = client;
    p->frame = *frame;
    QTAILQ_INSERT_TAIL(&bus->pending, p, next);
    bus->num_pending++;
}

bool flexray_bus_take(FlexRayBusClientState *client, uint8_t channel,
                      uint8_t cycle, uint16_t id_lo, uint16_t id_hi,
                      FlexRayFrame *frame)
{
    FlexRayBusState *bus = client->bus;
    FlexRayPending *p, *best = NULL;

    if (bus == NULL) {
        return false;
    }
    /* Oldest first among equal IDs, so a peer's frames keep their order */
    QTAILQ_FOREACH(p, &bus->pending, next) {
        const FlexRayFrame *f = &p->frame;

        if (p->owner == client || f->channel != channel ||
            f->frame_id < id_lo || f->frame_id > id_hi ||
            (f->cycle != FLEXRAY_ANY_CYCLE && f->cycle != cycle)) {
            continue;
        }
        if (!best || f->frame_id < best->frame.frame_id) {
            best = p;
        }
    }
    if (!best) {
        return false;
    }
    *frame = best->frame;
    frame->cycle = cycle;
    flexray_bus_unlink(bus, best);
    return true;
}

static bool flexray_bus_prepare_delete(UserCreatable *uc, Error **errp)
{
    error_setg(errp, "Deleting FlexRay bus '%s' is not supported",
               object_get_canonical_path_component(OBJECT(uc)));
    return false;
}

static void flexray_bus_class_init(ObjectClass *klass, const void *data)
{
    UserCreatableClass *uc_klass = USER_CREATABLE_CLASS(klass);

    uc_klass->prepare_delete = flexray_bus_prepare_delete;
}

static const TypeInfo flexray_bus_info = {
    .parent = TYPE_OBJECT,
    .name = TYPE_FLEXRAY_BUS,
    .instance_size = sizeof(FlexRayBusState),
    .instance_init = flexray_bus_instance_init,
    .class_init = flexray_bus_class_init,
    .interfaces = (const InterfaceInfo[]) {
        { TYPE_USER_CREATABLE },
        { }
    }
};

static void flexray_bus_register_types(void)
{
    type_register_static(&flexray_bus_info);
}

type_init(flexray_bus_register_types);
