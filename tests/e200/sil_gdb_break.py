#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""A debugger catches a breakpoint during a lockstep CONTINUE.

e200 fork only; not for upstream (docs/devel/code-provenance.rst).

Runs devkit_sil.elf in strict lockstep with a TCP gdbstub. A gdb remote
client sets a breakpoint on the PIT heartbeat interrupt handler and
continues. The machine only runs in harness quanta, so the continue must
not be answered by the stops at the boundaries: the client has to stay
"running" until the breakpoint, which a CONTINUE reaches. Then the SYNC
has to say the machine stopped for the debugger before its boundary,
and the client gets its SIGTRAP stop reply. Without the breakpoint, a
further continue lasts over whole quanta, and an interrupt from the
client is answered at once while the harness holds the machine.
"""

import argparse
import os
import socket
import struct
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..',
                                'scripts'))
import e200_sil  # noqa: E402
from sil_gdb_hold import Rsp, free_port, NETS, QUANTUM  # noqa: E402


def elf_symbol(path, name):
    """Value of symbol @name in a 32-bit big-endian ELF file."""
    with open(path, 'rb') as f:
        data = f.read()
    shoff, = struct.unpack_from('>I', data, 0x20)
    shentsize, shnum = struct.unpack_from('>HH', data, 0x2e)
    secs = [struct.unpack_from('>IIIIIIIIII', data, shoff + i * shentsize)
            for i in range(shnum)]
    for sec in secs:
        if sec[1] != 2:                 # SHT_SYMTAB
            continue
        strtab = secs[sec[6]]
        for off in range(sec[4], sec[4] + sec[5], 16):
            st_name, st_value = struct.unpack_from('>II', data, off)
            start = strtab[4] + st_name
            end = data.index(b'\0', start)
            if data[start:end].decode() == name:
                return st_value
    raise KeyError(name)


def no_reply(gdb, wait):
    """True if the client gets nothing within @wait seconds."""
    deadline = time.monotonic() + wait
    got = b''
    try:
        while not got.lstrip(b'+'):
            gdb.sock.settimeout(max(deadline - time.monotonic(), 0.001))
            got += gdb.sock.recv(4096)
    except socket.timeout:
        return True
    finally:
        gdb.sock.settimeout(10)
    print('  unexpected from the stub: %r' % got)
    return False


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--qemu', default='qemu-system-ppc')
    ap.add_argument('--wait', type=float, default=0.3,
                    help='wall seconds to wait for a reply that must not come')
    ap.add_argument('elf')
    args = ap.parse_args()

    bp = elf_symbol(args.elf, 'heartbeat_isr')
    tmp = tempfile.TemporaryDirectory(prefix='sil-gdb-')
    sock, port = os.path.join(tmp.name, 'sil'), free_port()
    qemu = subprocess.Popen([
        args.qemu, '-M', 'devkit-mpc5744p,sil=sil,sil-strict=on',
        '-chardev', 'socket,id=sil,path=%s,server=on,wait=off' % sock,
        '-gdb', 'tcp:127.0.0.1:%d' % port,
        '-icount', 'shift=4,sleep=off', '-display', 'none',
        '-monitor', 'none', '-serial', 'null', '-kernel', args.elf])
    failed = 0

    def check(ok, what):
        nonlocal failed
        failed += not ok
        print('%s %s' % ('PASS' if ok else 'FAIL', what))
        return ok

    try:
        h = e200_sil.Harness(sock, timeout=30)
        h.hello(mode='lockstep', quantum_ns=QUANTUM,
                map_hash=e200_sil.map_hash(NETS))
        h.step()
        gdb = Rsp(port)
        gdb.send('?')
        gdb.reply()
        gdb.send('Z0,%x,4' % bp)
        check(gdb.reply() == 'OK', 'breakpoint on heartbeat_isr at 0x%x' % bp)
        gdb.send('c')
        if not check(no_reply(gdb, args.wait),
                     'continue is not answered while the harness holds'):
            return 1

        hit = None
        for _ in range(100):
            last = h.sync['t']
            h.step()
            if h.sync.get('stopped'):
                hit = (last, h.sync)
                break
        if not check(hit is not None, 'a CONTINUE stops for the debugger'):
            return 1
        last, sync = hit
        check(sync['stopped'] == 'debug' and
              last < sync['t'] < last + QUANTUM,
              'SYNC stopped=debug inside the quantum (%d ns after %d)'
              % (sync['t'] - last, last))
        stop = gdb.reply()
        check(stop.startswith('T05'), 'stop reply %s' % stop)

        gdb.send('z0,%x,4' % bp)
        gdb.reply()
        gdb.send('c')
        no_reply(gdb, args.wait)
        for _ in range(3):
            last = h.sync['t']
            h.step()
            check(h.sync['t'] == last + QUANTUM and
                  not h.sync.get('stopped'),
                  'a quantum without the breakpoint ends at its boundary')
        check(no_reply(gdb, args.wait),
              'the boundaries do not answer the continue')
        gdb.sock.sendall(b'\x03')
        gdb.sock.settimeout(2)
        try:
            stop = gdb.reply()
        except socket.timeout:
            stop = 'none'
        check(stop.startswith('T02'), 'interrupt answered at once (%s)'
              % stop)
        gdb.sock.settimeout(10)
        gdb.send('D')
        gdb.reply()
        gdb.close()
        time.sleep(args.wait)
        last = h.sync['t']
        h.step()
        check(h.sync['t'] == last + QUANTUM, 'detached: next SYNC one '
              'quantum later')
        h.close()
    finally:
        qemu.terminate()
        qemu.wait()
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
