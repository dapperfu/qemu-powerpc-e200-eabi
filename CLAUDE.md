# e200 / VLE fork of QEMU

This checkout is a fork of QEMU that emulates the NXP e200 cores (PowerPC
Book E and VLE) and the DEVKIT-MPC5744P board, developed on Linux. It runs the
images that the e200/VLE fork of LLVM (`/tun/projects/llvm-project`) builds,
so that they can be tested without the board and compared with it. It is
maintained apart from upstream QEMU and kept current with it.

## The rules come first

The rules in `.cursor/rules/` and `.claude/rules/` (both from the `.rules`
submodule: `.rules/cursor/` and `.rules/claude/`) take precedence over
everything else, `AGENTS.md` and this file included. They govern commit
timing, atomicity, message format, git user configuration, pushing, plans,
comments and debugging. Where this file or `AGENTS.md` seems to disagree
with them, the rules win. This file only adds what is specific to this
fork.

## This fork is never sent upstream

QEMU does not accept AI-generated contributions (`AGENTS.md`,
`docs/devel/code-provenance.rst`). Work done here with an agent stays in this
fork. Do not prepare patches for qemu-devel from it, do not suggest sending
it upstream, and do not add a `Signed-off-by:` line: that line is a person's
certification under the Developer Certificate of Origin, and these commits do
not ask for one.

## human.md is for people only

`human.md` at the top of this checkout is a space for a person to write
commentary without agent text over everything. Never edit, create, touch,
rename, move or delete it, under any circumstances. Do not read it unless a
person asks you to. Stage or commit it only when a person explicitly asks,
and never as part of a cleanup, format or rewrite. Otherwise leave it out of
every commit and of any list of files to change.

## Two kinds of commit

Keep them apart. One commit is one kind, never both.

- **Code commits** change QEMU itself (`target/ppc/`, `hw/`, `include/`,
  `tests/`, `docs/`, the build files). Their subject uses QEMU's
  `subsystem: Imperative description` form.
- **Fork-only commits** change only `reference/` and `plans/`. Their subject
  starts with `eabivle:`.

When a change needs both, for example a generator in `plans/tools` and the
file it generates, make two commits.

## Staying current with upstream

- Do not merge upstream `master` into a branch as part of committing. Syncing
  is a separate step, done when asked.
- To sync the curated branch: fetch `upstream`, tag the current tip
  (`eabivle/base-YYYYMMDD`), rebase the stack onto `upstream/master`,
  rebuild, run the PowerPC tests, then ask before force-pushing.

## Code and tests

- QEMU coding style (`docs/devel/style.rst`) and the existing layout of each
  subsystem: CPU and decoder work in `target/ppc/`, device models under
  `hw/<class>/` with their headers in `include/hw/`, the board in `hw/ppc/`.
- Run `scripts/checkpatch.pl` on each commit before committing it.
- New behaviour comes with a test: a qtest in `tests/qtest/` for a device
  model, a guest program in `tests/e200/` for CPU and instruction behaviour.
- The e200 boards are built into `qemu-system-e200` (the `e200-softmmu`
  target), not `qemu-system-ppc`. Build `e200-softmmu` and `ppc-softmmu`
  and run their tests before committing: `make check-qtest-e200` and
  `make check-qtest-ppc` in the build directory, and
  `make -C tests/e200 check check-devkit` (see `tests/e200/Makefile` for the
  `LLVM_TOOLCHAIN_DIR` and `QEMU` settings).
- Say in the header comment of each new file that it belongs to the e200
  fork and is not an upstream QEMU file.
