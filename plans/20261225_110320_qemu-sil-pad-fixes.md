# QEMU SIL pad and lockstep fixes

Retest FlexPWM and eTimer on this checkout, then fix the two QEMU behaviours that still match the SIL report: FlexCAN pad bits while canbus is linked, and lockstep disconnect leaving the machine paused.

## What the report got wrong

Today's SIL report ran `/opt/e200-toolchain/bin/qemu-system-e200` (`0489843411`, 23 Dec). This plan uses this checkout's `build/qemu-system-e200`.

- **1.1 FlexPWM_0 is modelled.** Firmware and `hw/timer/mpc5744p_flexpwm.c` use base `0xFBC00000`. MCTRL is `0xFBC00148`, not `0xFFE24188`. A0–A3 already drive SIUL2 pads. SIL-15 evidence in the tests tree already shows `PD10` toggling.
- **1.2 eTimer_2 already drives ETC pads** when `CTRL2[OEN]` is set (`hw/timer/mpc5744p_etimer.c`). SIL-15 evidence already shows `PA7` toggling.
- **1.3 is real.** With `canbus` linked, `fc_bits()` is false, frames go to the host bus as wholes, and CAN Tx stays recessive. The DEVKIT machine always links `canbusN`.
- **1.4 is real.** Lockstep disconnect leaves the VM paused, `s->mode` stays lockstep, and QMP `cont` is re-stopped (`hw/misc/e200_sil.c` `CHR_EVENT_CLOSED` and `sil_vm_state()`).

Sections 2, 3, and 1.5 are other repositories.

## Decisions

- Retest 1.1 and 1.2 on this checkout first. Change FlexPWM or eTimer only if those pads stay idle.
- Keep whole-frame `canbus` delivery. Also mirror TXD and RXD as classic CAN NRZ bits.
- Bit time is 500 kbit/s while CTRL1 is still the reset value `0`. After firmware writes CTRL1, use `fc_bit_timing()`.
- Non-strict lockstep disconnect: set mode to free and `vm_start`.
- `sil-strict=on` still stops on disconnect.
- qtests and `docs/system/ppc/e200-sil.rst` only. The SIL pytest suite stays in its own repo.
- Leave the uncommitted gdb-stop edit in `hw/misc/e200_sil.c` and untracked `tests/e200/sil_gdb_stop.py` alone. Edit `e200_sil.c` for lockstep resume only after that work is committed or discarded.

## Work

### 1. Retest PWM and compare pads

Build `e200-softmmu`. Boot `DevkitBench.elf` on `devkit-mpc5744p` with this checkout's binary. Confirm `0xFBC00148` is readable, `pad:PD10` / `PC7` / `PG3` / `PG6` carry FlexPWM edges, and `pad:PA7` / `PA8` carry eTimer_2 edges. If they do, stop. If they do not, debug with a debugger and only then change the timer models.

### 2. Mirror CAN bits while canbus is linked

Keep `fc_tx()` delivering whole frames to `canbus` so XCP and heartbeats still reach `vcan`.

On transmit, serialize the same classic frame onto the `"tx"` GPIO with `hw/net/can/can_bit.c`, including stuff bits, CRC, ACK slot, EOF, and intermission. Drive recessive between frames.

On receive from `canbus`, keep delivering the frame to the controller, and play the same bits onto the board RX net so `pad:PB1` / `PA15` show them. The transceiver in `hw/misc/e200_board.c` currently only idles RX recessive.

Unlinked `canbus` stays the existing pad bit engine. CAN FD stays dropped.

qtest in `tests/qtest/mpc5744p-flexcan-test.c`: with `canbus` linked, a transmitted frame still reaches the bus client, and PB0 shows NRZ edges; a bus frame appears as bits on PB1.

### 3. Resume after a non-strict lockstep session

After the gdb-stop files are no longer dirty, on `CHR_EVENT_CLOSED` when `!s->strict`:

- drop the lockstep run as today
- set `s->mode` to free
- `vm_start()` if the VM is paused

`sil_vm_state()` then lets QMP `cont` and free-running time proceed. Strict disconnect stays paused.

qtest in `tests/qtest/devkit-mpc5744p-sil-test.c`: non-strict lockstep, close the socket, `query-status` is `running`. Existing `test_strict` still expects `paused` after unplug.

### 4. Docs

Update `docs/system/ppc/e200-sil.rst`: PWM/eTimer pad outputs exist; CAN pads carry bits even with `canbus`; non-strict lockstep disconnect resumes; strict still stops. Correct the stale `PWM_CONFIG` and `periph` paragraphs.

## Verification

`scripts/checkpatch.pl` on each commit. Build `e200-softmmu` and `ppc-softmmu`. Run `make check-qtest-e200`, `make check-qtest-ppc`, and `make -C tests/e200 check check-devkit`.

## Out of scope

- Simulink XCP padding, memory protection, FreeRTOS stack size
- XCP master CONNECT retries
- `qemu-eabivle-sil` hold / multi-session / timed-drive items
- Installing a new `/opt/e200-toolchain` binary

## Todos

- [ ] Save the approved plan under plans/ with a timestamped filename and commit only that file
- [ ] Retest FlexPWM and eTimer_2 pads on this checkout's qemu-system-e200 with DevkitBench.elf; change those models only if pads stay idle
- [ ] Mirror classic CAN TX/RX bits on pads while canbus stays linked; 500 kbit/s until CTRL1 is written
- [ ] Add FlexCAN qtests for pad bits with canbus linked, TX to the bus and RX onto the pad
- [ ] After the gdb-stop tree is clean, resume a non-strict machine on lockstep disconnect and leave strict mode paused
- [ ] Add a SIL qtest that non-strict lockstep disconnect leaves query-status running
- [ ] Update e200-sil.rst for PWM/eTimer pads, CAN pad bits, and lockstep disconnect resume
- [ ] Run checkpatch, e200-softmmu and ppc-softmmu builds, check-qtest-e200, check-qtest-ppc, and tests/e200 check plus check-devkit
