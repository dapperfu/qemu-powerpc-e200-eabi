#!/usr/bin/env python3
#
# Runs the HeartBeatCAN example for the DEVKIT-MPC5744P on devkit-mpc5744p
# in strict lockstep under -icount, 1 ms a step, to 400 ms of machine
# time. e200 fork only; not for upstream (docs/devel/code-provenance.rst).
#
# The example drives the green LED with eTimer_0 channel 5 at LENGTH = 1,
# COMP2 = LOAD = 0, so the counter matches COMP2 on every count of the
# 160 MHz MOTC_CLK and stays at 0. The CPU sleeps between its FreeRTOS
# ticks, and the virtual clock is moved on to the next timer deadline;
# if the eTimer arms its timer for every count, one quantum takes seconds
# of host time and the harness gives up waiting for its SYNC. Each step
# here has to come back within --step-timeout seconds, and has to end
# within one instruction of its boundary: the CPU's icount budget is a
# whole number of instructions, so a boundary between two of them is
# passed by less than ns_per_insn.
#
# With --can-if the CAN_0 controller is connected to a SocketCAN
# interface (a vcan the test may use), as the SIL harness does.
#
# SPDX-License-Identifier: GPL-2.0-or-later

import argparse
import os
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                '..', '..', 'scripts'))
from e200_sil import Harness, map_hash    # noqa: E402

MS = 1000000
NETS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..',
                    'plans', 'devkit-mpc5744p-nets.tsv')


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--qemu', default='qemu-system-e200')
    ap.add_argument('--ms', type=int, default=400,
                    help='machine time to run, in ms')
    ap.add_argument('--step-timeout', type=float, default=2.0,
                    help='host seconds one 1 ms step may take')
    ap.add_argument('--can-if', help='SocketCAN interface for CAN_0')
    ap.add_argument('elf')
    args = ap.parse_args()

    tmp = tempfile.TemporaryDirectory(prefix='hbc-')
    sock = os.path.join(tmp.name, 'sil')
    machine = 'devkit-mpc5744p,sil=sil,sil-strict=on'
    cmd = [args.qemu]
    if args.can_if:
        machine += ',canbus0=canbus0'
        cmd += ['-object', 'can-bus,id=canbus0',
                '-object', 'can-host-socketcan,id=canhost0,if=%s,'
                'canbus=canbus0' % args.can_if]
    cmd += ['-M', machine,
            '-chardev', 'socket,id=sil,path=%s,server=on,wait=off' % sock,
            '-icount', 'shift=4,sleep=off', '-display', 'none',
            '-monitor', 'none', '-serial', 'null', '-kernel', args.elf]
    qemu = subprocess.Popen(cmd)
    try:
        h = Harness(sock, timeout=args.step_timeout)
        h.hello(mode='lockstep', quantum_ns=MS, map_hash=map_hash(NETS))
        insn_ns = h.ready['timebase']['ns_per_insn']
        t0 = time.monotonic()
        for i in range(args.ms):
            last = h.sync['t']
            try:
                h.step()
            except (OSError, TimeoutError) as e:
                print('FAIL: no SYNC for the step from %d ns (%s)'
                      % (last, e))
                return 1
            late = h.sync['t'] - (last + MS)
            if not 0 <= late < insn_ns or h.sync.get('stopped'):
                print('FAIL: step from %d ns gave %r' % (last, h.sync))
                return 1
        print('PASS: %d ms of machine time in %.2f s'
              % (args.ms, time.monotonic() - t0))
        h.close()
    finally:
        qemu.terminate()
        qemu.wait()
    return 0


if __name__ == '__main__':
    sys.exit(main())
