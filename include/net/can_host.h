/*
 * CAN common CAN bus emulation support
 *
 * Copyright (c) 2013-2014 Jin Yang
 * Copyright (c) 2014-2018 Pavel Pisa
 *
 * Initial development supported by Google GSoC 2013 from RTEMS project slot
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#ifndef NET_CAN_HOST_H
#define NET_CAN_HOST_H

#include "net/can_emu.h"
#include "qom/object.h"

#define TYPE_CAN_HOST "can-host"
OBJECT_DECLARE_TYPE(CanHostState, CanHostClass, CAN_HOST)

struct CanHostState {
    Object oc;

    CanBusState *bus;
    CanBusClientState bus_client;
};

struct CanHostClass {
    ObjectClass oc;

    void (*connect)(CanHostState *ch, Error **errp);
    void (*disconnect)(CanHostState *ch);
};

/*
 * Buses by the name of a host interface, net/can/can_ifname.c (e200 fork
 * only)
 */

/**
 * can_bus_from_name:
 * @name: the id or QOM path of a can-bus, or a CAN interface of the host
 * @errp: pointer to error object
 *
 * If there is no can-bus @name, create one and join it to the interface
 * @name: through can-host-socketcan where QEMU has it, otherwise through
 * can-host-socketcand. Later calls with the same name return that bus.
 *
 * Returns: the bus, or %NULL with @errp set.
 */
CanBusState *can_bus_from_name(const char *name, Error **errp);

/**
 * can_bus_name_property_add:
 * @obj: the object, usually a machine
 * @name: the name of the property
 * @field: where the value is stored; freed with the property
 *
 * Add a string property for can_bus_from_name(). Setting it joins nothing
 * yet.
 */
void can_bus_name_property_add(Object *obj, const char *name, char **field);

#endif
