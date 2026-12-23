#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""A debugger resume does not release lockstep.

Runs one devkit-mpc5744p ELF in strict lockstep with a TCP gdbstub. At a
boundary it attaches a gdb remote client and resumes the machine with
`c`, `s` and a detach `D`, each time waiting in wall time; the next SYNC
has to come exactly one quantum after the last one, and the debugger
must not have moved machine time.
"""

import argparse
import os
import socket
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..',
                                'scripts'))
import e200_sil  # noqa: E402

QUANTUM = 1000000
NETS = os.path.join(os.path.dirname(__file__), '..', '..', 'plans',
                    'devkit-mpc5744p-nets.tsv')


class Rsp:
    """The few gdb remote protocol packets this test needs."""

    def __init__(self, port):
        self.sock = socket.create_connection(('127.0.0.1', port), timeout=10)
        self.sock.sendall(b'+')

    def send(self, payload):
        sum_ = sum(payload.encode()) & 0xff
        self.sock.sendall(b'$%s#%02x' % (payload.encode(), sum_))

    def reply(self):
        buf = b''
        while not (b'#' in buf and len(buf) >= buf.index(b'#') + 3):
            buf += self.sock.recv(4096)
            buf = buf.lstrip(b'+')
        self.sock.sendall(b'+')
        return buf[buf.index(b'$') + 1:buf.index(b'#')].decode()

    def close(self):
        self.sock.close()


def free_port():
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--qemu', default='qemu-system-ppc')
    ap.add_argument('--wait', type=float, default=0.5,
                    help='wall seconds the resumed machine is left alone')
    ap.add_argument('elf')
    args = ap.parse_args()

    tmp = tempfile.TemporaryDirectory(prefix='sil-gdb-')
    sock, port = os.path.join(tmp.name, 'sil'), free_port()
    qemu = subprocess.Popen([
        args.qemu, '-M', 'devkit-mpc5744p,sil=sil,sil-strict=on',
        '-chardev', 'socket,id=sil,path=%s,server=on,wait=off' % sock,
        '-gdb', 'tcp:127.0.0.1:%d' % port,
        '-icount', 'shift=4,sleep=off', '-display', 'none',
        '-monitor', 'none', '-serial', 'null', '-kernel', args.elf])
    failed = 0
    try:
        h = e200_sil.Harness(sock, timeout=30)
        h.hello(mode='lockstep', quantum_ns=QUANTUM,
                map_hash=e200_sil.map_hash(NETS))
        for _ in range(3):
            h.step()
        for what, packets in (('continue', ['c']), ('step', ['s']),
                              ('detach', ['D'])):
            t0 = h.sync['t']
            gdb = Rsp(port)
            gdb.send('?')
            gdb.reply()
            for p in packets:
                gdb.send(p)
                time.sleep(args.wait)
                if p == 'D':
                    stop = gdb.reply()
                    continue
                gdb.sock.settimeout(0.2)
                try:
                    stop = gdb.reply()
                except socket.timeout:
                    # Still running in wall time: lockstep was released
                    gdb.sock.settimeout(10)
                    gdb.sock.sendall(b'\x03')
                    stop = 'none, interrupted'
                    gdb.reply()
                gdb.sock.settimeout(10)
            if what != 'detach':
                gdb.send('D')
                gdb.reply()
            gdb.close()
            time.sleep(args.wait)
            h.step()
            dt = h.sync['t'] - t0
            ok = dt == QUANTUM and not h.sync.get('stopped')
            failed += not ok
            print('%s %s: next SYNC %d ns later (stop reply %s)'
                  % ('PASS' if ok else 'FAIL', what, dt, stop))
        h.close()
    finally:
        qemu.terminate()
        qemu.wait()
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
