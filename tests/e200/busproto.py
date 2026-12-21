#!/usr/bin/env python3
#
# Framed bus protocol of the e200 boards' chardev and socket peers
#
# e200 fork only; not an upstream QEMU file. The C side, and the frame
# layout, are in include/hw/net/e200_busproto.h.
#
# SPDX-License-Identifier: GPL-2.0-or-later

"""Encode and decode e200 bus protocol frames."""

import socket
import struct

LIN = 1
SPI = 2
FLEXRAY = 3
SENT = 4
ZIPWIRE = 5


def crc16(data):
    """CRC-16/CCITT-FALSE."""
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) if crc & 0x8000 else crc << 1
            crc &= 0xFFFF
    return crc


def encode(bustype, channel, payload, time_ns=0, bad_crc=False):
    """Return the bytes of one frame."""
    body = struct.pack(">BBQ", bustype, channel, time_ns) + bytes(payload)
    crc = crc16(body) ^ (0xFFFF if bad_crc else 0)
    return struct.pack(">H", len(body) + 2) + body + struct.pack(">H", crc)


class Frame:
    def __init__(self, bustype, channel, time_ns, payload):
        self.bustype = bustype
        self.channel = channel
        self.time_ns = time_ns
        self.payload = payload

    def __repr__(self):
        return "Frame(type=%d, ch=%d, t=%d, %s)" % (
            self.bustype, self.channel, self.time_ns, self.payload.hex())


class Stream:
    """Frames over a connected socket."""

    def __init__(self, sock):
        self.sock = sock
        self.buf = b""

    @classmethod
    def connect(cls, addr, timeout=10.0):
        if isinstance(addr, str):
            s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        else:
            s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(timeout)
        s.connect(addr)
        return cls(s)

    def send(self, bustype, channel, payload, time_ns=0, bad_crc=False):
        self.sock.sendall(encode(bustype, channel, payload, time_ns,
                                 bad_crc))

    def _need(self, n):
        while len(self.buf) < n:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise EOFError("peer closed")
            self.buf += chunk

    def recv(self):
        """Return the next good frame; frames with a bad CRC are skipped."""
        while True:
            self._need(2)
            (n,) = struct.unpack(">H", self.buf[:2])
            self._need(2 + n)
            raw, self.buf = self.buf[2:2 + n], self.buf[2 + n:]
            body, (crc,) = raw[:-2], struct.unpack(">H", raw[-2:])
            if crc16(body) != crc:
                continue
            bustype, channel, t = struct.unpack(">BBQ", body[:10])
            return Frame(bustype, channel, t, body[10:])

    def close(self):
        self.sock.close()
