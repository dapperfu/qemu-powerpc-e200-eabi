#!/usr/bin/env python3
#
# A second FlexRay node for the devkit-mpc5744p's FLEXRAY_0
#
# e200 fork only; not an upstream QEMU file. The frame format is in
# net/flexray/flexray_host_socket.c, the framing in
# include/hw/net/e200_busproto.h and tests/e200/busproto.py.
#
# SPDX-License-Identifier: GPL-2.0-or-later

"""Act as the second coldstart node of a FlexRay cluster with QEMU.

QEMU is started with

    -object flexray-bus,id=frbus0
    -chardev socket,id=fr,path=/tmp/fr.sock,server=on,wait=off
    -object flexray-host-socket,id=frhost,flexraybus=frbus0,chardev=fr
    -M devkit-mpc5744p,flexraybus0=frbus0

and this script connects to /tmp/fr.sock. The node sends sync and startup
frames in its key slot and data in its other slots, always ahead of time:
for each cycle QEMU reports (every frame from QEMU carries its cycle), it
queues the contents of its slots for the next cycle, and QEMU's bus hands
them to the controller when the schedule reaches them. It prints what the
guest's controller sends.

Board side: there is no FlexRay adapter with a Linux API to put this node
on a real cluster with the board, so there is no board-side test and
--board only says so and exits with the skip status 77.
"""

import argparse
import struct
import sys

import busproto

F_PPI = 0x01
F_NULL = 0x02
F_SYNC = 0x04
F_STARTUP = 0x08
F_ERR_SYNTAX = 0x40
F_ERR_CRC = 0x80
ANY_CYCLE = 0xFF


def payload(cycle, flags, frame_id, data=b"", header_crc=0):
    """The FlexRay payload of one e200 bus protocol frame."""
    if len(data) % 2:
        data += b"\0"
    return struct.pack(">BBHBBH", cycle, flags, frame_id, len(data) // 2,
                       0, header_crc) + data


def parse(frame):
    cycle, flags, frame_id, words, _, crc = struct.unpack(
        ">BBHBBH", frame.payload[:8])
    return cycle, flags, frame_id, frame.payload[8:8 + 2 * words]


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("socket", nargs="?", default="/tmp/fr.sock")
    ap.add_argument("--key-slot", type=int, default=2)
    ap.add_argument("--slots", type=int, nargs="*", default=[3],
                    help="other static slots this node sends in")
    ap.add_argument("--channels", default="AB")
    ap.add_argument("--crc-error-every", type=int, default=0,
                    help="inject a CRC error in every n-th data frame")
    ap.add_argument("--cycles", type=int, default=0,
                    help="stop after this many cycles (0: never)")
    ap.add_argument("--board", action="store_true")
    args = ap.parse_args()

    if args.board:
        print("SKIP: no FlexRay adapter with a Linux API to reach the board")
        return 77

    chans = [c for c in (0, 1) if "AB"[c] in args.channels]
    st = busproto.Stream.connect(args.socket)

    def queue(cycle):
        for ch in chans:
            st.send(busproto.FLEXRAY, ch,
                    payload(cycle, F_SYNC | F_STARTUP, args.key_slot))
        for slot in args.slots:
            data = struct.pack(">HH", slot, cycle) + b"peer"
            flags = 0
            if args.crc_error_every and cycle % args.crc_error_every == 0:
                flags |= F_ERR_CRC
            for ch in chans:
                st.send(busproto.FLEXRAY, ch,
                        payload(cycle, flags, slot, data))

    # The first round goes to whichever cycle comes; then one ahead
    queue(ANY_CYCLE)
    last = None
    seen = 0
    while not args.cycles or seen < args.cycles:
        f = st.recv()
        if f.bustype != busproto.FLEXRAY:
            continue
        cycle, flags, frame_id, data = parse(f)
        print("t=%d ch %s cycle %2d slot %4d flags %02x %s" % (
            f.time_ns, "AB"[f.channel], cycle, frame_id, flags, data.hex()))
        if cycle != last:
            last = cycle
            seen += 1
            queue((cycle + 1) % 64)
    st.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
