#!/usr/bin/env python3
#
# Ethernet peer for the MPC5744P ENET_0 model
#
# e200 fork only; not an upstream QEMU file. Plan: plans/qemu-mpc5744p.md,
# D14.
#
# SPDX-License-Identifier: GPL-2.0-or-later

"""Echo Ethernet frames back to a qemu-system-e200 ENET_0.

QEMU side:

    qemu-system-e200 -M devkit-mpc5744p ... \\
        -netdev stream,id=n0,server=off,addr.type=inet,\\
addr.host=127.0.0.1,addr.port=5555 -nic netdev=n0

(or "-nic socket,connect=127.0.0.1:5555"). This script listens on the port
and answers each frame with the same frame, source and destination MAC
addresses exchanged, so firmware can test its transmit and receive paths
without a host tap device. The stream netdev frames each packet with a
32-bit big-endian length.

A real DEVKIT-MPC5744P is tested over a tap device bridged to a NIC cabled
to the board's Ethernet. Whether the board brings the ENET pins out to a
PHY and connector is not known (plan Open items), and no such setup
exists here, so board-side runs of this test skip.
"""

import argparse
import socket
import struct
import sys


def recv_exact(conn, n):
    data = b""
    while len(data) < n:
        chunk = conn.recv(n - len(data))
        if not chunk:
            raise EOFError
        data += chunk
    return data


def serve(conn, count, verbose):
    seen = 0
    while count == 0 or seen < count:
        try:
            (n,) = struct.unpack(">I", recv_exact(conn, 4))
            frame = recv_exact(conn, n)
        except EOFError:
            break
        seen += 1
        if verbose:
            print("rx %d bytes: %s" % (n, frame[:32].hex()))
        reply = frame[6:12] + frame[0:6] + frame[12:]
        conn.sendall(struct.pack(">I", len(reply)) + reply)
    return seen


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--port", type=int, default=5555)
    ap.add_argument("--count", type=int, default=0,
                    help="frames to echo before exiting (0: until EOF)")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()

    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", args.port))
    srv.listen(1)
    conn, _ = srv.accept()
    n = serve(conn, args.count, args.verbose)
    print("echoed %d frames" % n)
    return 0


if __name__ == "__main__":
    sys.exit(main())
