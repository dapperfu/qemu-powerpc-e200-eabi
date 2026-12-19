#!/usr/bin/env python3
#
# A SIPI node for the MPC5744P Zipwire model: initiator, target, or both
#
# e200 fork only; not an upstream QEMU file. The SIPI payload is described
# in hw/net/mpc5744p_sipi.c, the framing in include/hw/net/e200_busproto.h.
#
# QEMU side:
#   -chardev socket,id=sipi0,path=/tmp/sipi.sock,server=on,wait=off
# then, for a target with 64 KiB of memory at 0x40000000:
#   zipwire_peer.py /tmp/sipi.sock target --base 0x40000000
# or, as initiator, a 32-bit read of the QEMU guest's SRAM:
#   zipwire_peer.py /tmp/sipi.sock read 0x40000000
#
# SPDX-License-Identifier: GPL-2.0-or-later

"""SIPI initiator and target over the e200 bus protocol."""

import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import busproto  # noqa: E402

READ8, READ16, READ32 = 0x00, 0x01, 0x02
WRITE8, WRITE16, WRITE32 = 0x04, 0x05, 0x06
ACK_OK, ACK_FAULT, READ_ANSWER = 0x08, 0x09, 0x0A
TRIGGER, ID_REQUEST, STREAM = 0x0C, 0x12, 0x17

FRAME_LEN = {READ8: 8, READ16: 8, READ32: 8, READ_ANSWER: 8,
             WRITE8: 12, WRITE16: 12, WRITE32: 12,
             ACK_OK: 4, ACK_FAULT: 4, TRIGGER: 4, ID_REQUEST: 4,
             STREAM: 36}


def header(tid, cmd, ch, table1=False):
    """Header of Figure 47-9; code table II (channel | 4) by default."""
    return (tid & 7) << 13 | (cmd & 0x1F) << 8 | \
        ((ch if table1 else ch | 4) & 7) << 1


def frame(hdr, *words, bad_crc=False):
    """SIPI frame bytes: header, 32-bit fields, CRC-16."""
    body = struct.pack(">H", hdr) + b"".join(struct.pack(">I", w & 0xFFFFFFFF)
                                            for w in words)
    crc = busproto.crc16(body) ^ (0xFFFF if bad_crc else 0)
    return body + struct.pack(">H", crc)


def parse(payload, table1=False):
    """Return (tid, cmd, channel, words), or None for a bad frame."""
    if len(payload) < 4:
        return None
    (hdr,) = struct.unpack(">H", payload[:2])
    cmd = (hdr >> 8) & 0x1F
    if FRAME_LEN.get(cmd) != len(payload):
        return None
    if busproto.crc16(payload[:-2]) != struct.unpack(">H", payload[-2:])[0]:
        return None
    code = (hdr >> 1) & 7
    ch = code if table1 else code ^ 4
    n = (len(payload) - 4) // 4
    words = struct.unpack(">%dI" % n, payload[2:-2]) if n else ()
    return hdr >> 13, cmd, ch, words


class Node:
    def __init__(self, stream, table1=False):
        self.s = stream
        self.table1 = table1
        self.tid = 0

    def send(self, ch, payload, bad_crc=False):
        self.s.send(busproto.ZIPWIRE, ch, payload, bad_crc=bad_crc)

    # Initiator ------------------------------------------------------------

    def request(self, ch, cmd, *words, sipi_bad_crc=False):
        """Send a request, wait for its reply; return (cmd, words)."""
        tid = self.tid
        self.tid = (self.tid + 1) & 7
        self.send(ch, frame(header(tid, cmd, ch, self.table1), *words,
                            bad_crc=sipi_bad_crc))
        while True:
            r = parse(self.s.recv().payload, self.table1)
            if r and r[1] in (ACK_OK, ACK_FAULT, READ_ANSWER) and r[2] == ch:
                if r[0] != tid:
                    raise RuntimeError("transaction ID %d, want %d"
                                       % (r[0], tid))
                return r[1], r[3]

    def read(self, addr, size=4, ch=0):
        cmd, words = self.request(ch, {1: READ8, 2: READ16, 4: READ32}[size],
                                  addr)
        if cmd != READ_ANSWER:
            raise RuntimeError("read of %#x: ACK - Fault" % addr)
        return words[0]

    def write(self, addr, data, size=4, ch=0):
        rep = {1: 0x01010101, 2: 0x00010001, 4: 1}[size]
        data = (data & ((1 << (8 * size)) - 1)) * rep
        cmd, _ = self.request(ch, {1: WRITE8, 2: WRITE16, 4: WRITE32}[size],
                              addr, data)
        return cmd == ACK_OK

    def trigger(self, ch=0):
        return self.request(ch, TRIGGER)[0] == ACK_OK

    def chip_id(self, ch=0):
        return self.request(ch, ID_REQUEST)[1][0]

    def stream(self, words):
        return self.request(2, STREAM, *words)[0] == ACK_OK

    # Target ---------------------------------------------------------------

    def serve(self, mem, base, chip_id=0x19B4501D, verbose=False):
        """Answer requests from QEMU's SIPI with @mem at @base, forever."""
        acr = base
        while True:
            f = self.s.recv()
            r = parse(f.payload, self.table1)
            if not r:
                continue            # bad SIPI CRC: no answer (47.11.2)
            tid, cmd, ch, w = r
            hdr = (tid << 13) | (header(0, 0, ch, self.table1) & 0xF)
            reply, data = ACK_OK, None
            if verbose:
                print("ch%d tid%d cmd %02x %s" % (ch, tid, cmd,
                      " ".join("%08x" % x for x in w)), file=sys.stderr)
            try:
                if cmd in (READ8, READ16, READ32):
                    size = 1 << cmd
                    a = w[0] & ~(size - 1 if size > 1 else 0)
                    if a < base or a + size > base + len(mem):
                        raise IndexError
                    v = int.from_bytes(mem[a - base:a - base + size], "big")
                    data = v * {1: 0x01010101, 2: 0x00010001, 4: 1}[size]
                    reply = READ_ANSWER
                elif cmd in (WRITE8, WRITE16, WRITE32):
                    size = 1 << (cmd - WRITE8)
                    a = w[0] & ~(size - 1 if size > 1 else 0)
                    lane = a & 3
                    b = struct.pack(">I", w[1])[lane:lane + size]
                    if a < base or a + size > base + len(mem):
                        raise IndexError
                    mem[a - base:a - base + size] = b
                elif cmd == ID_REQUEST:
                    data, reply = chip_id, READ_ANSWER
                elif cmd == STREAM:
                    for x in w:
                        mem[acr - base:acr - base + 4] = struct.pack(">I", x)
                        acr += 4
                elif cmd != TRIGGER:
                    continue
            except IndexError:
                reply, data = ACK_FAULT, None
            words = () if data is None else (data,)
            self.send(ch, frame(hdr | reply << 8, *words))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("socket", help="unix socket path, or host:port")
    ap.add_argument("--table1", action="store_true",
                    help="channel code table I (MCR[CHNSB] = 1)")
    sub = ap.add_subparsers(dest="op", required=True)
    t = sub.add_parser("target")
    t.add_argument("--base", type=lambda x: int(x, 0), default=0x40000000)
    t.add_argument("--size", type=lambda x: int(x, 0), default=0x10000)
    t.add_argument("-v", "--verbose", action="store_true")
    r = sub.add_parser("read")
    r.add_argument("addr", type=lambda x: int(x, 0))
    r.add_argument("--size", type=int, default=4, choices=(1, 2, 4))
    w = sub.add_parser("write")
    w.add_argument("addr", type=lambda x: int(x, 0))
    w.add_argument("data", type=lambda x: int(x, 0))
    w.add_argument("--size", type=int, default=4, choices=(1, 2, 4))
    sub.add_parser("id")
    tr = sub.add_parser("trigger")
    tr.add_argument("--channel", type=int, default=0)
    args = ap.parse_args()

    addr = args.socket
    if ":" in addr and not os.path.exists(addr):
        host, port = addr.rsplit(":", 1)
        addr = (host, int(port))
    node = Node(busproto.Stream.connect(addr), args.table1)
    if args.op == "target":
        node.serve(bytearray(args.size), args.base, verbose=args.verbose)
    elif args.op == "read":
        print("%#010x" % node.read(args.addr, args.size))
    elif args.op == "write":
        print("ACK" if node.write(args.addr, args.data, args.size)
              else "ACK - Fault")
    elif args.op == "id":
        print("%#010x" % node.chip_id())
    else:
        print("ACK" if node.trigger(args.channel) else "ACK - Fault")


if __name__ == "__main__":
    main()
