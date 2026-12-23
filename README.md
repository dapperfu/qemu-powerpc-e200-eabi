# qemu-powerpc-e200-eabi

An academic exercise in software-in-the-loop (SIL) testing for embedded
devices, built on a fork of [QEMU](https://www.qemu.org/).

The fork emulates NXP e200 cores (Power Architecture Book E and VLE) and the
DEVKIT-MPC5744P board, so that firmware built for those microcontrollers can
be run, tested and compared against real hardware without the board on the
desk.

## Not intended for upstream

This is a fork, and it stays one. It is **not** intended for, and will not be
submitted to, upstream QEMU:

- Much of the work here is AI-assisted. QEMU does not accept AI-generated
  contributions (see `docs/devel/code-provenance.rst`).
- It serves a narrow research purpose rather than QEMU's general user base.

The commits are still written to upstream's coding and commit style, so the
history stays readable and the fork can be rebased onto new QEMU releases.
Please do not send patches from this tree to qemu-devel.

## What the exercise is about

SIL testing runs real production firmware against a simulated target instead
of physical hardware. The questions this project explores:

- How faithfully can an instruction-set emulator model a small automotive
  class MCU core (e200, including the VLE compressed encoding)?
- How far can board-level peripherals be modelled before the cost outweighs
  the benefit of testing without hardware?
- How should emulator results be checked against the real board so that a
  passing SIL test means something?

It is a learning and research project. Nothing here is qualified for use in a
safety-related product.

## What is in the tree

- `target/ppc/` – e200 CPU models and the VLE instruction decoder.
- `hw/ppc/` – the MPC5744P SoC and DEVKIT-MPC5744P board models, plus
  synthetic test machines.
- `tests/qtest/` – qtests for the device models.
- `tests/e200/` – guest programs that exercise CPU and instruction behaviour.
- `plans/`, `reference/` – fork-only notes, plans and reference material.

The e200 machines are built into their own binary, `qemu-system-e200`
(the `e200-softmmu` target), separate from `qemu-system-ppc`.

Guest images are built with the companion e200/VLE fork of LLVM.

## Building

```bash
mkdir build-e200 && cd build-e200
../configure --target-list=e200-softmmu,ppc-softmmu
make -j"$(nproc)"
```

## Testing

From the build directory:

```bash
make check-qtest-e200 check-qtest-ppc
```

Guest-program tests, which need the e200/VLE LLVM toolchain:

```bash
make -C tests/e200 check check-devkit LLVM_TOOLCHAIN_DIR=/path/to/llvm-project/build-e200
```

## Upstream QEMU

For the original QEMU documentation, see [README.qemu.md](README.qemu.md) and
<https://www.qemu.org/>. QEMU is licensed under the GNU GPL version 2; see
`COPYING` and `LICENSE`.
