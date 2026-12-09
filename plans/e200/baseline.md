# e200 microcontroller expansion: development baseline

e200 fork only. Not an upstream QEMU document and not for qemu-devel
(`AGENTS.md`, `docs/devel/code-provenance.rst`).

Recorded 2026-12-08, before any functional change for the expansion. It
is the configuration the expansion's later commits are measured against.
[`plans/qemu-mpc5xxx-spc5.md`](../qemu-mpc5xxx-spc5.md) stays the plan
of record for phase order; this directory holds the expansion's
controlled records:

| File | Content |
| --- | --- |
| `baseline.md` | This file: scope, configuration, rules, known defects |
| `reference-manifest.tsv` | Every file in `e200_references/` with SHA-256, identity, applicability and disposition (added in the commit after this one) |

Later records (architecture matrix, gap analysis, requirement and
traceability tables, status reports) land in this directory as their
own commits.

## Scope

Twenty-two microcontrollers, each judged on its own manuals. Production
silicon only; MPC5777M targets cut 2.0. No NXP, Freescale and ST part is
assumed equivalent to another, even where the dies are shared.

| ID | MCU | Chip manual on hand (see manifest) | Initial status |
| --- | --- | --- | --- |
| MCU-001 | MPC5534 | MPC5534RM | NOT ASSESSED |
| MCU-002 | MPC5553 | MPC5553_MPC5554_RM, MPC5553 DS | NOT ASSESSED |
| MCU-003 | MPC5554 | MPC5553_MPC5554_RM, MPC5554 DS | NOT ASSESSED |
| MCU-004 | MPC5565 | MPC5565RM, MPC5565 DS | NOT ASSESSED |
| MCU-005 | MPC5566 | MPC5566RM, MPC5566 DS, MPC5566_REV0 | NOT ASSESSED |
| MCU-006 | MPC5604P | MPC560XPRM, MPC5604P DS | NOT ASSESSED |
| MCU-007 | MPC5607B | MPC5607BRM, MPC5607B DS | NOT ASSESSED |
| MCU-008 | MPC5644A | MPC5644ARM, MPC5644A DS | NOT ASSESSED |
| MCU-009 | MPC5674F | MPC5674FRM Rev 7 (Rev 6 superseded) | NOT ASSESSED |
| MCU-010 | MPC5676R | MPC5676RRM | NOT ASSESSED |
| MCU-011 | MPC5743R | MPC5746RRM (family manual), AN5234 | NOT ASSESSED |
| MCU-012 | MPC5744P | MPC5744PRM | PARTIAL (in tree) |
| MCU-013 | MPC5746C | MPC5746CRM, MPC5746C DS | NOT ASSESSED |
| MCU-014 | MPC5748G | MPC5748GRM, MPC5748G DS | PARTIAL (in tree) |
| MCU-015 | MPC5777C | MPC5777CRM, DS, errata 2N45H / 3N45H | NOT ASSESSED |
| MCU-016 | MPC5777M | MPC5777MRM Rev 4.3 (4.2 superseded), DS | NOT ASSESSED |
| MCU-017 | S32R274 | S32R274RM, truncated and unreadable (replaced since; see D-002) | BLOCKED |
| MCU-018 | S32R372 | none (S32R372RM added since; see D-003) | BLOCKED |
| MCU-019 | SPC560B50 | RM0017, SPC560B50 DS | NOT ASSESSED |
| MCU-020 | SPC564A80 | RM0029, SPC564A80 DS | NOT ASSESSED |
| MCU-021 | SPC56EL60 | RM0032, SPC56EL60 DS | NOT ASSESSED |
| MCU-022 | SPC58NH92 | RM0452, DS12304 | NOT ASSESSED |

The core names that each chip manual uses most are noted in the
manifest's `cores` column. They are a survey made by searching the
text, not an identification. The architecture matrix settles each
core from the manual's own tables.

## Configuration

| Item | Value |
| --- | --- |
| Branch | `e200-vle-mpc5744p` |
| Baseline commit | `ec1e5b3cea803324644bc662b5d2a6d6fda12b92` ("updated CLAUDE.md for new development"), the last code change before the expansion |
| Expansion brief | `1af8a2a1a9` adds `plans/computer_add_more_chips.md`, the brief this work follows. It was committed on top of `ec1e5b3cea` while the baseline was being taken. It is documentation only and does not change the build or the test results below. |
| Working tree | clean |
| QEMU version | `VERSION` 11.1.92 |
| Upstream baseline | last sync tag `eabivle/base-20261204` (`ead5b5daec`); no `upstream` remote is configured in this checkout |
| Remote | `origin` = `github.com/dapperfu/qemu-powerpc-e200-eabi` |
| `e200_references` | submodule at `63955f216dd340eb79922fe90aad924810c35661` (2026-12-08 22:45 -0500), 115 files |
| `.cursor/rules` | submodule `035b53c0dc2a`, not checked out (the rules it holds were not available to read) |
| Other submodules | `roms/*`, `tests/lcitool/libvirt-ci`: not checked out, not used |
| Host | Linux 7.0.0, gcc 13.3.0, ninja 1.13.2, Python 3.12.3 |
| Build | `build-e200`: `../configure --target-list=ppc-softmmu --disable-docs`, `ninja` (2941 steps, OK) |
| Guest toolchain | `/tun/projects/llvm-project/build-e200` (e200/VLE LLVM fork) |

## Existing implementation

From the tree at the baseline commit; the gap analysis audits it in
detail and does not take any of it as correct.

| Area | In tree |
| --- | --- |
| CPU models | `e200z4251n3`, `e200z446n3`, `e200z760n3`, `e200z4204n3`, `e200z210n3` (`target/ppc/cpu_init.c`) |
| ISA | Book E; VLE (`target/ppc/translate/vle-impl.c.inc`); SPE 1.1 and EFPU scalar; SPE2 decode open |
| Machines | `mpc5744p-soc` / `devkit-mpc5744p`, `mpc5748g-soc` / `devkit-mpc5748g`, `e200-test` |
| MPC5744P devices | INTC, PIT, SWT, LINFlexD, SIUL2, FlexCAN, ADC, SSCM, MC_CGM (aux clock 0), FlexPWM, DSPI |
| MPC5748G devices | SIUL2, INTC, MC_ME, SEMA42 |
| SIL | `e200-board`, `e200-sil-bridge` (`hw/misc/e200_sil.c`, JSON Lines protocol 2), lab I2C/SPI parts; host client lives out of tree (`qemu-eabivle-sil`) |
| Tests | qtests `tests/qtest/mpc5744p-*`, `devkit-mpc5744p*`, `devkit-mpc5748g-test`; guest programs in `tests/e200` |

`plans/qemu-mpc5xxx-spc5.md` lists MPC5534, MPC5565, MPC5604P, MPC5674F,
MPC5676R, MPC5746C and MPC5777M as blocked for want of a manual. The
reference submodule now has a chip reference manual for each of them, so
that register is out of date. The architecture matrix replaces it.

## Baseline verification

Run on the baseline commit with the build above:

```text
make -C build-e200 check-qtest-ppc
make -C tests/e200 check check-devkit \
    LLVM_TOOLCHAIN_DIR=/tun/projects/llvm-project/build-e200 \
    QEMU=$PWD/build-e200/qemu-system-ppc
```

| Suite | Result |
| --- | --- |
| `check-qtest-ppc` | 0 OK, 31 FAIL, 1 skipped |
| `tests/e200 check` | 8 of 8 runs FAIL, exit 134 |
| `tests/e200 check-devkit` | not reached (`check` failed first) |

All the failures have one cause, D-001 below. `qemu-system-ppc -M none`
aborts before it parses a machine. So the baseline has no working
regression suite, and the earlier "25 OK" baseline in
`plans/qemu-mpc5xxx-spc5.md` does not hold for this commit.

## Known defects

| ID | Defect | Found | Effect |
| --- | --- | --- | --- |
| D-001 | `siul2_class_tables()` asserts `m < MPC57XX_SIUL2_MAX_MODULE_OUT` (256). The MPC5748G pin table has 305 distinct module outputs; the MPC5744P table has 121. The class is initialised when its type is registered, so every start of `qemu-system-ppc` aborts. Introduced by `a5369d1db4` ("hw/gpio/mpc57xx_siul2: Add the MPC5748G SIUL2"). | baseline test run | No ppc machine starts; no test can run |
| D-002 | `S32R274RM` is a truncated download: its linearisation dictionary declares 24386406 bytes and the file has 9754745. Poppler cannot open it. | manifest | S32R274 blocked. Closed, see below |
| D-003 | No document for S32R372. | manifest | S32R372 blocked. Closed, see below |
| D-004 | MPC5674FRM Rev 6 names the core `e200z759n3`; Rev 7 names it `e200z760n3`. | manifest | MPC5674F core identity unresolved until the architecture matrix settles it |

### Defects closed since the baseline

The rows above record the state on 2026-12-08 and are not rewritten.
Closures are recorded here.

| ID | Closed by | Resolution |
| --- | --- | --- |
| D-002 | `bfed01692cc7`, `1a1f08d7337e`, `a0972668eb7f` | `e200_references` moved to `e565035d5bcf`. That commit replaces the truncated file with `chips/S32R274RM.pdf` (S32R274RM Rev. 5.1, 06/2021, 4137 pages, readable). The manifest row is replaced, and MCU-017 now has an architecture matrix entry in `arch/spc56el-spc58-s32r.md`. `e565035d5bcf` was not yet on the `e200_references` origin when this was recorded. |
| D-003 | `8d483ae59e66`, `235e6e203b04`, `aad6859129ce` | `e200_references` moved to `4acc83f224cf`, which adds `chips/S32R372RM.pdf` (S32R372RM Rev. 3.2, 11/2018). It is recorded in the manifest, and MCU-018 now has an architecture matrix entry in `arch/spc56el-spc58-s32r.md`. |

With these, the `e200_references` pin in "Configuration" above is the
baseline pin, not the current one.

## Change management

Repository rules (`CLAUDE.md`) take precedence over the expansion
brief wherever the two differ. In practice:

- Records for the expansion live in `plans/e200/`, which is the fork's
  own documentation area, not `docs/devel/e200/`. Commits that touch
  only `plans/` (or `reference/`) are fork-only commits and start with
  `eabivle:`. Code commits use the QEMU subsystem prefix and never
  touch `plans/` as well.
- One engineering change per commit, one opcode per commit, the tree
  builds after each commit, tests come with the change.
- Author `jed <jed@5700G.local>`. No `Signed-off-by:`. `Assisted-by:`
  names the tool. `Tokens:` is the last line.
- Nothing is sent upstream.
- No history rewriting, force pushes, global git configuration or git
  hooks without explicit permission. Corrections are new commits with a
  `Fixes:` trailer that names the commit at fault.
- `human.md` is never touched.
- Reference files are not copied into this repository. They stay in the
  `e200_references` submodule. The manifest records paths and hashes
  only.

A change to a reference file is a configuration change: its hash stops
matching `reference-manifest.tsv`, and the manifest is updated in its
own commit with the impact on code that cites it.

## Reference traceability

Every behaviour taken from a manual is cited twice: in a C comment
immediately above the code (or test vector) that implements it, and in
the commit that adds or changes it. A citation gives the manufacturer
document ID from the manifest, the revision, the date where there is
one, the printed page and the section, table or figure. It also gives
the PDF page where the printed page alone is ambiguous. IDs resolve to
exactly one manifest row with an `APPLICABLE` or `CONFLICTING`
disposition. A `SUPERSEDED`, `RELATED` or `INCOMPLETE` document may be
cited only to note a difference, never as the source of behaviour.

## Verification strategy

- CPU and instruction behaviour: guest programs in `tests/e200`, run on
  every CPU model they apply to. Expected values come from the manuals,
  not from running the model.
- Devices: qtests in `tests/qtest`, at minimum the reset values,
  access widths, reserved bits and side effects of each register.
- Machines: firmware boot tests per SoC; SIL tests through the existing
  bridge protocol, in lockstep under `-icount` where they need to be
  repeatable.
- Regression: `check-qtest-ppc`, `tests/e200 check check-devkit` and
  `scripts/checkpatch.pl` before every code commit.
- No result is reported without the command and its output. No physical
  hardware comparison has been made for this baseline.

## Status vocabulary

NOT ASSESSED, BLOCKED, NOT IMPLEMENTED, PARTIAL, IMPLEMENTED,
VERIFIED, HARDWARE COMPARED, NOT APPLICABLE. Implementation and
verification status are kept apart. These records support a later tool
qualification. They do not make one, and they do not claim ISO 26262 or
IEC 61508 compliance for QEMU.
