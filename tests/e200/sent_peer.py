#!/usr/bin/env python3
#
# SENT (SAE J2716) sensor model for the MPC5744P SRX chardev
#
# e200 fork only; not an upstream QEMU file. The receiver side and the
# payload format are described in hw/net/mpc5744p_srx.c.
#
# SPDX-License-Identifier: GPL-2.0-or-later

"""A SENT sensor on the socket of an SRX chardev.

Start QEMU with, for example,

    -chardev socket,id=srx0,path=/tmp/sent0,server=on,wait=off

and run

    sent_peer.py /tmp/sent0 --channel 0 --data 123456 --count 100

Each message is sent as one frame of bus type SENT: the tick period in ns,
then the pulse widths in ticks (calibration, status, data nibbles, CRC and
an optional pause pulse). Errors can be injected: --bad-crc, --cal-ticks
for a calibration pulse of another length, --bad-nibble for a nibble pulse
out of range, --pause and --pause-jitter for the pause pulse diagnostic.
Status bits 3 and 2 can carry a short or enhanced serial message.

There is no hardware SENT adapter in this setup, so there is no board-side
test with this script: any test that would need one is skipped.
"""

import argparse
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import busproto  # noqa: E402

CRC4 = [0, 13, 7, 10, 14, 3, 9, 4, 1, 12, 6, 11, 15, 2, 8, 5]


def crc4(nibbles, legacy=False):
    crc = 5
    for n in nibbles:
        crc = n ^ CRC4[crc]
    return crc if legacy else CRC4[crc]


def crc6(bits, nbits):
    """J2716 CRC-6, seed 0x15, augmented by six zero bits."""
    crc = 0x15
    for i in range(nbits - 1, -7, -1):
        b = (bits >> i) & 1 if i >= 0 else 0
        fb = (crc >> 5) & 1
        crc = ((crc << 1) | b) & 0x3F
        if fb:
            crc ^= 0x19
    return crc


def short_serial(ident, data, legacy=False):
    """Bits (bit3, bit2) of the 16 status nibbles of a short message."""
    nib = [ident & 0xF, (data >> 4) & 0xF, data & 0xF]
    b2 = (ident << 12) | (data << 4) | crc4(nib, legacy)
    return [(1 if i == 0 else 0, (b2 >> (15 - i)) & 1) for i in range(16)]


def enhanced_serial(ident, data, c=False):
    """Bits of the 18 status nibbles of an enhanced message (12-bit data,
    8-bit ID; or 16-bit data, 4-bit ID when c)."""
    if c:
        f1, f2, d12 = ident & 0xF, (data >> 12) & 0xF, data & 0xFFF
    else:
        f1, f2, d12 = (ident >> 4) & 0xF, ident & 0xF, data & 0xFFF
    b3 = [1] * 6 + [0, int(c)] + [(f1 >> (3 - i)) & 1 for i in range(4)] \
        + [0] + [(f2 >> (3 - i)) & 1 for i in range(4)] + [0]
    bits = 0
    for k in range(12):
        bits = (bits << 2) | (((d12 >> (11 - k)) & 1) << 1) | b3[6 + k]
    crc = crc6(bits, 24)
    b2 = [(crc >> (5 - i)) & 1 for i in range(6)] + \
         [(d12 >> (11 - i)) & 1 for i in range(12)]
    return list(zip(b3, b2))


def message(tick_ns, status, data, cal=56, bad_crc=False, bad_nibble=False,
            pause=None, legacy=False, sc_in_crc=False):
    """Payload of one fast message."""
    crc = crc4(([status] if sc_in_crc else []) + list(data), legacy)
    if bad_crc:
        crc ^= 1
    pulses = [cal, 12 + status] + [12 + d for d in data] + [12 + crc]
    if bad_nibble:
        pulses[2] = 30
    if pause is not None:
        pulses.append(pause)
    return struct.pack(">IB", tick_ns, len(pulses)) + \
        b"".join(struct.pack(">H", p) for p in pulses)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("socket", help="unix socket path, or host:port")
    ap.add_argument("--channel", type=int, default=0)
    ap.add_argument("--tick-ns", type=int, default=3000)
    ap.add_argument("--data", default="000000", help="hex data nibbles")
    ap.add_argument("--status", type=lambda v: int(v, 0), default=0)
    ap.add_argument("--count", type=int, default=1)
    ap.add_argument("--interval", type=float, default=0.001)
    ap.add_argument("--cal-ticks", type=int, default=56)
    ap.add_argument("--bad-crc", action="store_true")
    ap.add_argument("--bad-nibble", action="store_true")
    ap.add_argument("--legacy-crc", action="store_true")
    ap.add_argument("--pause", type=int, help="pause pulse in ticks")
    ap.add_argument("--pause-jitter", type=int, default=0,
                    help="add this many ticks to every other pause pulse")
    ap.add_argument("--short", metavar="ID:DATA",
                    help="carry a short serial message")
    ap.add_argument("--enhanced", metavar="ID:DATA",
                    help="carry an enhanced serial message (8-bit ID)")
    args = ap.parse_args()

    addr = args.socket
    if ":" in addr and not os.path.exists(addr):
        host, port = addr.rsplit(":", 1)
        addr = (host, int(port))
    stream = busproto.Stream.connect(addr)
    data = [int(ch, 16) for ch in args.data]

    serial = []
    if args.short:
        i, d = (int(v, 0) for v in args.short.split(":"))
        serial = short_serial(i, d, args.legacy_crc)
    elif args.enhanced:
        i, d = (int(v, 0) for v in args.enhanced.split(":"))
        serial = enhanced_serial(i, d)

    for n in range(max(args.count, len(serial))):
        status = args.status
        if serial:
            b3, b2 = serial[n % len(serial)]
            status = (status & 3) | (b3 << 3) | (b2 << 2)
        pause = args.pause
        if pause is not None and n % 2:
            pause += args.pause_jitter
        stream.send(busproto.SENT, args.channel,
                    message(args.tick_ns, status, data, args.cal_ticks,
                            args.bad_crc, args.bad_nibble, pause,
                            args.legacy_crc))
        time.sleep(args.interval)


if __name__ == "__main__":
    main()
