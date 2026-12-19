/*
 * FlexRay bus emulation: a host process as a node, over a chardev
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Modelled on the can-host
 * objects (net/can/can_host.c).
 *
 *   -object flexray-bus,id=frbus0
 *   -chardev socket,id=fr,path=/tmp/fr.sock,server=on,wait=off
 *   -object flexray-host-socket,id=frhost,flexraybus=frbus0,chardev=fr
 *
 * Frames use the framed protocol of include/hw/net/e200_busproto.h with
 * bus type E200_BUSPROTO_FLEXRAY; the channel byte is 0 for channel A and
 * 1 for channel B. The Python side is tests/e200/busproto.py. The
 * FlexRay payload, all fields big-endian:
 *
 *   u8   cycle         communication cycle 0-63; from the host, 0xff means
 *                      "the next time the slot comes round"
 *   u8   flags         bit 0  payload preamble indicator
 *                      bit 1  null frame
 *                      bit 2  sync frame indicator
 *                      bit 3  startup frame indicator
 *                      bit 6  error injection: syntax error
 *                      bit 7  error injection: CRC error
 *   u16  frame ID      the slot, 1-2047
 *   u8   length        payload length in 16-bit words, 0-127
 *   u8   reserved      0
 *   u16  header CRC    11 bits, carried, not checked
 *   ...  data          2 * length bytes
 *
 * Frames from QEMU are what the guest's controller put on the wire, sent
 * at the end of their slot, with the virtual time of that moment in the
 * frame's timestamp.
 *
 * Frames from the host are scheduled, not sent: the host acts ahead and
 * sends the contents of its slots before they are due, and the bus hands
 * each one to the controller when the controller's schedule (virtual
 * time) reaches that cycle and slot. Nothing has to arrive within a guest
 * instruction. A frame with an error flag is delivered as a frame with a
 * syntax or CRC error, which the controller reports in its slot status.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qapi/error.h"
#include "qom/object_interfaces.h"
#include "chardev/char.h"
#include "chardev/char-fe.h"
#include "net/flexray_emu.h"
#include "hw/net/e200_busproto.h"

#define TYPE_FLEXRAY_HOST_SOCKET "flexray-host-socket"
OBJECT_DECLARE_SIMPLE_TYPE(FlexRayHostSocketState, FLEXRAY_HOST_SOCKET)

#define FR_PAYLOAD_HDR  8

struct FlexRayHostSocketState {
    Object parent_obj;

    FlexRayBusState *bus;
    char *chardev;
    CharFrontend chr;
    FlexRayBusClientState client;
    E200BusProtoRx rx;
};

static void flexray_host_receive(FlexRayBusClientState *client,
                                 const FlexRayFrame *frame)
{
    FlexRayHostSocketState *s = container_of(client, FlexRayHostSocketState,
                                             client);
    E200BusProtoFrame f = {
        .type = E200_BUSPROTO_FLEXRAY,
        .channel = frame->channel,
        .time_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL),
        .len = FR_PAYLOAD_HDR + 2 * frame->length,
    };
    uint8_t out[E200_BUSPROTO_MAX_FRAME];
    size_t n;

    f.payload[0] = frame->cycle;
    f.payload[1] = frame->flags;
    stw_be_p(&f.payload[2], frame->frame_id);
    f.payload[4] = frame->length;
    f.payload[5] = 0;
    stw_be_p(&f.payload[6], frame->header_crc);
    memcpy(&f.payload[FR_PAYLOAD_HDR], frame->data, 2 * frame->length);

    n = e200_busproto_encode(&f, out);
    /* Nobody connected: the frame is lost, as on an open bus */
    qemu_chr_fe_write_all(&s->chr, out, n);
}

static const FlexRayBusClientInfo flexray_host_client_info = {
    .receive = flexray_host_receive,
};

static void flexray_host_frame(FlexRayHostSocketState *s,
                               const E200BusProtoFrame *f)
{
    FlexRayFrame fr = { 0 };

    if (f->type != E200_BUSPROTO_FLEXRAY) {
        qemu_log_mask(LOG_GUEST_ERROR, "flexray-host-socket: bus type %u "
                      "is not FlexRay, dropped\n", f->type);
        return;
    }
    if (f->len < FR_PAYLOAD_HDR || f->channel >= FLEXRAY_NUM_CHANNELS) {
        qemu_log_mask(LOG_GUEST_ERROR, "flexray-host-socket: malformed "
                      "frame (channel %u, %u bytes), dropped\n",
                      f->channel, f->len);
        return;
    }
    fr.channel = f->channel;
    fr.cycle = f->payload[0];
    fr.flags = f->payload[1];
    fr.frame_id = lduw_be_p(&f->payload[2]);
    fr.length = f->payload[4];
    fr.header_crc = lduw_be_p(&f->payload[6]) & 0x7ff;
    if ((fr.cycle > FLEXRAY_MAX_CYCLE && fr.cycle != FLEXRAY_ANY_CYCLE) ||
        fr.frame_id == 0 || fr.frame_id > FLEXRAY_MAX_FRAME_ID ||
        fr.length > FLEXRAY_MAX_PAYLOAD_WORDS ||
        f->len < FR_PAYLOAD_HDR + 2 * fr.length) {
        qemu_log_mask(LOG_GUEST_ERROR, "flexray-host-socket: bad cycle %u, "
                      "frame ID %u or length %u, dropped\n",
                      fr.cycle, fr.frame_id, fr.length);
        return;
    }
    memcpy(fr.data, &f->payload[FR_PAYLOAD_HDR], 2 * fr.length);
    flexray_bus_schedule(&s->client, &fr);
}

static int flexray_host_can_read(void *opaque)
{
    return E200_BUSPROTO_MAX_FRAME;
}

static void flexray_host_read(void *opaque, const uint8_t *buf, int size)
{
    FlexRayHostSocketState *s = opaque;
    E200BusProtoFrame f;
    int i;

    for (i = 0; i < size; i++) {
        int r = e200_busproto_rx_byte(&s->rx, buf[i], &f);

        if (r > 0) {
            flexray_host_frame(s, &f);
        } else if (r < 0) {
            qemu_log_mask(LOG_GUEST_ERROR, "flexray-host-socket: bad length "
                          "or CRC, frame dropped\n");
        }
    }
}

static void flexray_host_event(void *opaque, QEMUChrEvent event)
{
    FlexRayHostSocketState *s = opaque;

    if (event == CHR_EVENT_OPENED || event == CHR_EVENT_CLOSED) {
        s->rx.fill = 0;
    }
}

static void flexray_host_complete(UserCreatable *uc, Error **errp)
{
    FlexRayHostSocketState *s = FLEXRAY_HOST_SOCKET(uc);
    Chardev *chr;

    if (s->bus == NULL) {
        error_setg(errp, "'flexraybus' property not set");
        return;
    }
    if (s->chardev == NULL) {
        error_setg(errp, "'chardev' property not set");
        return;
    }
    chr = qemu_chr_find(s->chardev);
    if (chr == NULL) {
        error_setg(errp, "chardev '%s' not found", s->chardev);
        return;
    }
    if (!qemu_chr_fe_init(&s->chr, chr, errp)) {
        return;
    }
    qemu_chr_fe_set_handlers(&s->chr, flexray_host_can_read,
                             flexray_host_read, flexray_host_event, NULL,
                             s, NULL, true);
    s->client.info = &flexray_host_client_info;
    flexray_bus_insert_client(s->bus, &s->client);
}

static void flexray_host_unparent(Object *obj)
{
    FlexRayHostSocketState *s = FLEXRAY_HOST_SOCKET(obj);

    flexray_bus_remove_client(&s->client);
    qemu_chr_fe_deinit(&s->chr, false);
}

static char *flexray_host_get_chardev(Object *obj, Error **errp)
{
    return g_strdup(FLEXRAY_HOST_SOCKET(obj)->chardev);
}

static void flexray_host_set_chardev(Object *obj, const char *value,
                                     Error **errp)
{
    FlexRayHostSocketState *s = FLEXRAY_HOST_SOCKET(obj);

    g_free(s->chardev);
    s->chardev = g_strdup(value);
}

static void flexray_host_finalize(Object *obj)
{
    g_free(FLEXRAY_HOST_SOCKET(obj)->chardev);
}

static void flexray_host_class_init(ObjectClass *klass, const void *data)
{
    UserCreatableClass *uc_klass = USER_CREATABLE_CLASS(klass);

    object_class_property_add_link(klass, "flexraybus", TYPE_FLEXRAY_BUS,
                                   offsetof(FlexRayHostSocketState, bus),
                                   object_property_allow_set_link,
                                   OBJ_PROP_LINK_STRONG);
    object_class_property_add_str(klass, "chardev", flexray_host_get_chardev,
                                  flexray_host_set_chardev);
    object_class_property_set_description(klass, "chardev",
        "Chardev of the host node (e200 bus protocol, FlexRay frames)");
    klass->unparent = flexray_host_unparent;
    uc_klass->complete = flexray_host_complete;
}

static const TypeInfo flexray_host_socket_info = {
    .parent = TYPE_OBJECT,
    .name = TYPE_FLEXRAY_HOST_SOCKET,
    .instance_size = sizeof(FlexRayHostSocketState),
    .instance_finalize = flexray_host_finalize,
    .class_init = flexray_host_class_init,
    .interfaces = (const InterfaceInfo[]) {
        { TYPE_USER_CREATABLE },
        { }
    }
};

static void flexray_host_register_types(void)
{
    type_register_static(&flexray_host_socket_info);
}

type_init(flexray_host_register_types);
