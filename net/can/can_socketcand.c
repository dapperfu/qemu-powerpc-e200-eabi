/*
 * CAN host endpoint: a CAN interface behind a socketcand server
 *
 * e200 fork only (github.com/dapperfu/qemu-powerpc-e200-eabi); not an
 * upstream QEMU file. Written with AI assistance; under
 * docs/devel/code-provenance.rst it must never be submitted to upstream
 * QEMU.
 *
 * can-host-socketcan needs the SocketCAN of a Linux host. This object
 * joins a can-bus to an interface over TCP instead, so it also works on
 * Windows, where vcan-gateway of the vcan-rs project is the server:
 *
 *   -object can-bus,id=canbus0
 *   -object can-host-socketcand,id=canhost0,if=vcan0,canbus=canbus0
 *
 * socketcand carries CAN as text. The server greets with "< hi >"; the
 * client sends "< open BUS >" and "< rawmode >", each answered with
 * "< ok >". Then "< send ID LEN B0 B1 .. >" transmits a frame and
 * "< frame ID SECONDS.MICROS B0B1.. >" is a received one. Identifiers are
 * hexadecimal, with 8 digits when they are extended.
 *
 * Only classical data frames pass. The protocol has no remote frames, and
 * CAN FD frames are left out.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/cutils.h"
#include "qemu/error-report.h"
#include "qemu/main-loop.h"
#include "qemu/module.h"
#include "qemu/sockets.h"
#include "qemu/units.h"
#include "qapi/error.h"
#include "qapi/qapi-builtin-type-infos.h"
#include "qapi/qapi-builtin-visit.h"
#include "qom/object.h"
#include "net/can_emu.h"
#include "net/can_host.h"

#define TYPE_CAN_HOST_SOCKETCAND "can-host-socketcand"
OBJECT_DECLARE_SIMPLE_TYPE(CanHostSocketcand, CAN_HOST_SOCKETCAND)

#define SOCKETCAND_HOST         "127.0.0.1"
/* vcan-gateway; the socketcand daemon of Linux has 29536 */
#define SOCKETCAND_PORT         29537
/* For each answer while opening */
#define SOCKETCAND_TIMEOUT_MS   2000
/* Longest element; a received CAN FD frame has about 180 characters */
#define SOCKETCAND_MAX_ELEMENT  1024
/* Commands that wait for a server that does not read */
#define SOCKETCAND_MAX_TX       (64 * KiB)

struct CanHostSocketcand {
    CanHostState parent;
    char *ifname;
    char *host;
    uint16_t port;

    int fd;
    char rx[SOCKETCAND_MAX_ELEMENT];
    size_t rx_len;
    GByteArray *tx;
    bool warned_full;
    bool warned_kind;
};

static void can_host_socketcand_read(void *opaque);
static void can_host_socketcand_write(void *opaque);

static void can_host_socketcand_close(CanHostSocketcand *c)
{
    if (c->fd >= 0) {
        qemu_set_fd_handler(c->fd, NULL, NULL, NULL);
        close(c->fd);
        c->fd = -1;
    }
    c->rx_len = 0;
    g_byte_array_set_size(c->tx, 0);
}

/* The guest runs on, as on a bus whose cable is unplugged. */
static void can_host_socketcand_lost(CanHostSocketcand *c, const char *why)
{
    warn_report("can-host-socketcand: %s at %s:%u: %s, "
                "the CAN bus is no longer connected to the host",
                c->ifname, c->host, c->port, why);
    can_host_socketcand_close(c);
}

static void can_host_socketcand_update_handler(CanHostSocketcand *c)
{
    qemu_set_fd_handler(c->fd, can_host_socketcand_read,
                        c->tx->len ? can_host_socketcand_write : NULL, c);
}

static void can_host_socketcand_write(void *opaque)
{
    CanHostSocketcand *c = opaque;

    while (c->tx->len) {
        ssize_t n = send(c->fd, c->tx->data, c->tx->len, 0);

        if (n > 0) {
            g_byte_array_remove_range(c->tx, 0, n);
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            break;
        } else {
            can_host_socketcand_lost(c, "the connection was lost");
            return;
        }
    }
    can_host_socketcand_update_handler(c);
}

/*
 * Take the text inside the first "< .. >" of the buffer, without the
 * spaces around it. NULL if there is no whole element.
 */
static char *can_host_socketcand_element(CanHostSocketcand *c)
{
    char *end = memchr(c->rx, '>', c->rx_len);
    char *start, *text;

    if (!end) {
        return NULL;
    }
    start = memchr(c->rx, '<', end - c->rx);
    start = start ? start + 1 : end;
    text = g_strstrip(g_strndup(start, end - start));
    c->rx_len -= end + 1 - c->rx;
    memmove(c->rx, end + 1, c->rx_len);
    return text;
}

/* "frame ID SECONDS.MICROS DATA"; the data bytes may be separated. */
static bool can_host_socketcand_parse(const char *text, qemu_can_frame *f)
{
    const char *p, *end;
    unsigned int id;

    if (!strstart(text, "frame ", &p) || !g_ascii_isxdigit(*p) ||
        qemu_strtoui(p, &end, 16, &id) < 0 || *end != ' ') {
        return false;
    }
    memset(f, 0, sizeof(*f));
    if (end - p == 8) {
        if (id > QEMU_CAN_EFF_MASK) {
            return false;
        }
        f->can_id = id | QEMU_CAN_EFF_FLAG;
    } else {
        if (id > QEMU_CAN_SFF_MASK) {
            return false;
        }
        f->can_id = id;
    }

    /* An empty frame ends after the time. */
    p = strchr(end + 1, ' ');
    while (p && *p) {
        if (*p == ' ') {
            p++;
            continue;
        }
        if (f->can_dlc == 8 || !g_ascii_isxdigit(p[0]) ||
            !g_ascii_isxdigit(p[1])) {
            return false;
        }
        f->data[f->can_dlc++] = g_ascii_xdigit_value(p[0]) << 4 |
                                g_ascii_xdigit_value(p[1]);
        p += 2;
    }
    return true;
}

static void can_host_socketcand_read(void *opaque)
{
    CanHostSocketcand *c = opaque;
    CanHostState *ch = CAN_HOST(c);
    char *text;
    ssize_t n;

    n = recv(c->fd, c->rx + c->rx_len, sizeof(c->rx) - c->rx_len, 0);
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK ||
                  errno == EINTR)) {
        return;
    }
    if (n <= 0) {
        can_host_socketcand_lost(c, n ? "the connection was lost"
                                      : "the server closed the connection");
        return;
    }
    c->rx_len += n;

    while ((text = can_host_socketcand_element(c))) {
        qemu_can_frame frame;

        if (can_host_socketcand_parse(text, &frame)) {
            can_bus_client_send(&ch->bus_client, &frame, 1);
        }
        g_free(text);
        /* An answer of the guest may have found the connection broken. */
        if (c->fd < 0) {
            return;
        }
    }
    if (c->rx_len == sizeof(c->rx)) {
        can_host_socketcand_lost(c, "the server does not speak socketcand");
    }
}

static bool can_host_socketcand_can_receive(CanBusClientState *client)
{
    return true;
}

static void can_host_socketcand_send_frame(CanHostSocketcand *c,
                                           const qemu_can_frame *f)
{
    g_autoptr(GString) text = g_string_new("< send ");
    unsigned int len = MIN(f->can_dlc, 8);
    unsigned int i;

    if ((f->flags & QEMU_CAN_FRMF_TYPE_FD) ||
        (f->can_id & (QEMU_CAN_RTR_FLAG | QEMU_CAN_ERR_FLAG))) {
        if (!c->warned_kind) {
            c->warned_kind = true;
            warn_report("can-host-socketcand: only classical data frames "
                        "reach %s, others are dropped", c->ifname);
        }
        return;
    }
    if (f->can_id & QEMU_CAN_EFF_FLAG) {
        g_string_append_printf(text, "%08X", f->can_id & QEMU_CAN_EFF_MASK);
    } else {
        g_string_append_printf(text, "%03X", f->can_id & QEMU_CAN_SFF_MASK);
    }
    g_string_append_printf(text, " %u ", len);
    for (i = 0; i < len; i++) {
        g_string_append_printf(text, "%02X ", f->data[i]);
    }
    g_string_append_c(text, '>');

    if (c->tx->len + text->len > SOCKETCAND_MAX_TX) {
        if (!c->warned_full) {
            c->warned_full = true;
            warn_report("can-host-socketcand: %s:%u does not read, "
                        "frames are dropped", c->host, c->port);
        }
        return;
    }
    g_byte_array_append(c->tx, (const uint8_t *)text->str, text->len);
}

static ssize_t can_host_socketcand_receive(CanBusClientState *client,
                                           const qemu_can_frame *frames,
                                           size_t frames_cnt)
{
    CanHostState *ch = container_of(client, CanHostState, bus_client);
    CanHostSocketcand *c = CAN_HOST_SOCKETCAND(ch);
    size_t i;

    if (c->fd < 0) {
        return -1;
    }
    for (i = 0; i < frames_cnt; i++) {
        can_host_socketcand_send_frame(c, &frames[i]);
    }
    can_host_socketcand_write(c);
    return frames_cnt;
}

static CanBusClientInfo can_host_socketcand_bus_client_info = {
    .can_receive = can_host_socketcand_can_receive,
    .receive = can_host_socketcand_receive,
};

/*
 * Wait for the answer to an opening command. One byte at a time, so that
 * frames which follow the last answer stay in the socket.
 */
static bool can_host_socketcand_expect(CanHostSocketcand *c,
                                       const char *answer, Error **errp)
{
    g_autofree char *text = NULL;

    while (!(text = can_host_socketcand_element(c))) {
        ssize_t n;

        if (c->rx_len == sizeof(c->rx)) {
            error_setg(errp, "%s:%u does not speak socketcand",
                       c->host, c->port);
            return false;
        }
        n = recv(c->fd, c->rx + c->rx_len, 1, 0);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            error_setg(errp, "socketcand server %s:%u %s", c->host, c->port,
                       n ? "does not answer" : "closed the connection");
            return false;
        }
        c->rx_len++;
    }
    if (strcmp(text, answer)) {
        error_setg(errp, "socketcand server %s:%u answered '%s' for CAN "
                   "interface %s", c->host, c->port, text, c->ifname);
        return false;
    }
    return true;
}

static bool can_host_socketcand_command(CanHostSocketcand *c,
                                        const char *text, Error **errp)
{
    size_t len = strlen(text);

    if (qemu_send_full(c->fd, text, len) != len) {
        error_setg_errno(errp, errno, "cannot write to socketcand server "
                         "%s:%u", c->host, c->port);
        return false;
    }
    return can_host_socketcand_expect(c, "ok", errp);
}

static bool can_host_socketcand_set_timeout(int fd, unsigned int ms)
{
#ifdef _WIN32
    DWORD timeout = ms;
#else
    struct timeval timeout = {
        .tv_sec = ms / 1000,
        .tv_usec = ms % 1000 * 1000,
    };
#endif

    return !setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                       sizeof(timeout));
}

static void can_host_socketcand_connect(CanHostState *ch, Error **errp)
{
    ERRP_GUARD();
    CanHostSocketcand *c = CAN_HOST_SOCKETCAND(ch);
    g_autofree char *port = g_strdup_printf("%u", c->port);
    g_autofree char *command = NULL;
    InetSocketAddress addr = {
        .host = c->host,
        .port = port,
    };

    if (!c->ifname) {
        error_setg(errp, "'if' property not set");
        return;
    }

    c->fd = inet_connect_saddr(&addr, errp);
    if (c->fd < 0) {
        c->fd = -1;
        error_append_hint(errp, "can-host-socketcand needs a socketcand "
                          "server, such as vcan-gateway.\n");
        return;
    }
    socket_set_nodelay(c->fd);
    if (!can_host_socketcand_set_timeout(c->fd, SOCKETCAND_TIMEOUT_MS)) {
        error_setg_errno(errp, errno, "cannot set the socket timeout");
        goto fail;
    }

    command = g_strdup_printf("< open %s >", c->ifname);
    if (!can_host_socketcand_expect(c, "hi", errp) ||
        !can_host_socketcand_command(c, command, errp) ||
        !can_host_socketcand_command(c, "< rawmode >", errp) ||
        !qemu_set_blocking(c->fd, false, errp)) {
        goto fail;
    }

    ch->bus_client.info = &can_host_socketcand_bus_client_info;
    can_host_socketcand_update_handler(c);
    return;

fail:
    can_host_socketcand_close(c);
}

static void can_host_socketcand_disconnect(CanHostState *ch)
{
    can_host_socketcand_close(CAN_HOST_SOCKETCAND(ch));
}

static bool can_host_socketcand_settable(CanHostSocketcand *c, Error **errp)
{
    if (c->fd != -1) {
        error_setg(errp, "CAN interface already connected");
        return false;
    }
    return true;
}

static char *can_host_socketcand_get_if(Object *obj, Error **errp)
{
    return g_strdup(CAN_HOST_SOCKETCAND(obj)->ifname);
}

static void can_host_socketcand_set_if(Object *obj, const char *value,
                                       Error **errp)
{
    CanHostSocketcand *c = CAN_HOST_SOCKETCAND(obj);
    const char *p;

    if (!can_host_socketcand_settable(c, errp)) {
        return;
    }
    /* The name goes into a command: nothing that could end it. */
    for (p = value; g_ascii_isgraph(*p) && *p != '<' && *p != '>'; p++) {
        /* next character */
    }
    if (p == value || *p) {
        error_setg(errp, "invalid CAN interface name '%s'", value);
        return;
    }
    g_free(c->ifname);
    c->ifname = g_strdup(value);
}

static char *can_host_socketcand_get_host(Object *obj, Error **errp)
{
    return g_strdup(CAN_HOST_SOCKETCAND(obj)->host);
}

static void can_host_socketcand_set_host(Object *obj, const char *value,
                                         Error **errp)
{
    CanHostSocketcand *c = CAN_HOST_SOCKETCAND(obj);

    if (!can_host_socketcand_settable(c, errp)) {
        return;
    }
    g_free(c->host);
    c->host = g_strdup(value);
}

static void can_host_socketcand_get_port(Object *obj, Visitor *v,
                                         const char *name, void *opaque,
                                         Error **errp)
{
    visit_type_uint16(v, name, &CAN_HOST_SOCKETCAND(obj)->port, errp);
}

static void can_host_socketcand_set_port(Object *obj, Visitor *v,
                                         const char *name, void *opaque,
                                         Error **errp)
{
    CanHostSocketcand *c = CAN_HOST_SOCKETCAND(obj);
    uint16_t port;

    if (!can_host_socketcand_settable(c, errp) ||
        !visit_type_uint16(v, name, &port, errp)) {
        return;
    }
    c->port = port;
}

static void can_host_socketcand_instance_init(Object *obj)
{
    CanHostSocketcand *c = CAN_HOST_SOCKETCAND(obj);

    c->fd = -1;
    c->host = g_strdup(SOCKETCAND_HOST);
    c->port = SOCKETCAND_PORT;
    c->tx = g_byte_array_new();
}

static void can_host_socketcand_finalize(Object *obj)
{
    CanHostSocketcand *c = CAN_HOST_SOCKETCAND(obj);

    can_host_socketcand_close(c);
    g_byte_array_unref(c->tx);
    g_free(c->ifname);
    g_free(c->host);
}

static void can_host_socketcand_class_init(ObjectClass *klass,
                                           const void *class_data G_GNUC_UNUSED)
{
    CanHostClass *chc = CAN_HOST_CLASS(klass);

    object_class_property_add_str(klass, "if",
                                  can_host_socketcand_get_if,
                                  can_host_socketcand_set_if);
    object_class_property_set_description(klass, "if",
        "CAN interface to open at the server");
    object_class_property_add_str(klass, "host",
                                  can_host_socketcand_get_host,
                                  can_host_socketcand_set_host);
    object_class_property_set_description(klass, "host",
        "Host of the socketcand server (default " SOCKETCAND_HOST ")");
    object_class_property_add(klass, "port", "uint16", &uint16_type_info,
                              can_host_socketcand_get_port,
                              can_host_socketcand_set_port, NULL, NULL);
    object_class_property_set_description(klass, "port",
        "TCP port of the socketcand server (default "
        stringify(SOCKETCAND_PORT) ")");
    chc->connect = can_host_socketcand_connect;
    chc->disconnect = can_host_socketcand_disconnect;
}

static const TypeInfo can_host_socketcand_info = {
    .parent = TYPE_CAN_HOST,
    .name = TYPE_CAN_HOST_SOCKETCAND,
    .instance_size = sizeof(CanHostSocketcand),
    .instance_init = can_host_socketcand_instance_init,
    .instance_finalize = can_host_socketcand_finalize,
    .class_init = can_host_socketcand_class_init,
};

static void can_host_socketcand_register_types(void)
{
    type_register_static(&can_host_socketcand_info);
}

type_init(can_host_socketcand_register_types);
