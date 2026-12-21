# e200 core implementation matrix

e200 fork only. Not an upstream QEMU document and not for qemu-devel
(`AGENTS.md`, `docs/devel/code-provenance.rst`).

This record says what each e200 core *is*, from the core manuals in
`e200_references/cores/`. Which chip uses which core is settled in the
architecture matrix, not here. The last two sections compare the five
CPU models in `target/ppc/cpu_init.c` against the manuals and list the
differences. They are notes only. No code is changed by this record.

## Sources and citation keys

Only documents whose disposition in `reference-manifest.tsv` is
APPLICABLE are cited. The key is used in every table cell below.
`p.` is the printed page. Where the printed page alone is ambiguous the
PDF page is given as well.

| Key | doc_id | Revision | Date | Notes on pagination |
| --- | --- | --- | --- | --- |
| Z0 | e200z0CORERM | 0 | 2008-04 | Chapter-page (`2-21`); covers e200z0 and e200z0h |
| Z3 | e200z3coreRM | 2 | 2008-06 | Chapter-page; covers e200z3 and e200z335 |
| UM | UM0434 | 2 | 2013-11 | Plain numbers; printed = PDF + 1 |
| Z4 | e200z4RM | 0 | 2009-10 | Chapter-page; describes the e200z446n3 (see below) |
| Z6 | e200z6RM | 0 | 2004-06 | Chapter-page; read with Z6E and Z6A |
| Z6E | e200z6RMAD | 0.2 | 2006-10 | Plain numbers = PDF |
| Z6A | e200z6RMAD1 | 1 | 2006-10 | Plain numbers = PDF |
| Z759 | e200z759n3CRM | 2 | 2015-01 | Plain numbers; printed = PDF + 2 |
| Z760 | e200z760RM | 2 | 2012-06 | Chapter-page; covers the e200z760n3 |
| AN4802 | AN4802 | 0 | 2013-10 | Plain numbers = PDF; comparison only |
| AN4341 | AN4341 | 1 | 2011-08 | Plain numbers = PDF |
| 5644 | MPC5644ARM | 6 | 2012-01-16 | Plain numbers = PDF |
| 0029 | RM0029 | 8 | 2013-09 | Printed as `173/1740` = PDF |
| 4088 | AN4088 | 0 | 2010-10 | Plain numbers = PDF |
| 0032 | RM0032 | 13 | 2014-02 | PDF page given |
| C2N | MPC5777C_2N45H | 13 | 2025-06-06 | Printed `78 / 83` = PDF |
| C3N | MPC5777C_3N45H | 13 | 2025-06-06 | As C2N |
| 5566E | MPC5566_REV0 | 30 APR 2013 | 2013-04-30 | Mask REV0 only (manifest) |

A citation reads `Z4 p.2-12 T2-3`: key, printed page, then the table
(`T`), figure (`F`) or section (`§`). The e200z4RM cover and most
footers say Rev. 0, but the preface footers say "Rev. A" (Z4 PDF p.38);
the manifest records Rev 0.

Abbreviations: S = supervisor only ("Privileged: Yes"), U = user
accessible, RW read/write, RO read-only, RC read/clear (write 1 to
clear), WO write-only.

## Cores in scope

| Core | Core manual on hand | Notes |
| --- | --- | --- |
| e200z0, e200z0h | Z0 | One manual for both; differences marked "e200z0h" |
| e200z3 (and e200z335) | Z3, cross-checked with UM | One manual for both |
| e200z446n3 | Z4 | Z4 is written for this variant (Z4 p.1-1 §1.1) |
| e200z448n3 | none; Z4 plus chip RM deltas | 5644 p.131 ch.7; 0029 p.173 ch.7 |
| e200z6 | Z6 + Z6E + Z6A | Z6A adds the "e200z6 with VLE" |
| e200z759n3 | Z759 | |
| e200z760n3 | Z760, AN4341 | |
| e200z210n3, e200z4204n3, e200z4251n3, e200z425n3, e200z425bn3, e200z710n3, e200z420n3 | none | AN4802 tables 3, 5, 6 give some options; chip RM chapter is the only full source |
| e200z4256n3, e200z4d | none | No core manual on hand; chip RM chapter is the only source; not in AN4802 |

## 1. Summary matrix

One column per documented core. "—" means the manual says the feature is
absent. UNKNOWN means no document on hand states it.

| Item | e200z0 / z0h | e200z3 | e200z446n3 | e200z6 | e200z759n3 | e200z760n3 |
| --- | --- | --- | --- | --- | --- | --- |
| Book E 32-bit encodings | — (VLE only) Z0 p.3-1 ch.3 | yes Z3 p.1-3 | yes Z4 p.1-1 §1.1 | yes Z6 p.1-1 §1.1 | yes Z759 p.23 §1.1 | yes Z760 p.1-1 §1.1 |
| VLE | yes, only ISA Z0 p.1-1 §1.1 | yes Z3 p.1-1 §1.1 | yes Z4 p.1-9 §1.3.2 | only "e200z6 with VLE" Z6A p.1 (1.1, 1-1) | yes Z759 p.23 §1.1 | yes Z760 p.1-1 §1.1 |
| Issue width | single Z0 p.1-1 | single Z3 p.1-4 §1.1.1 | dual Z4 p.1-3 §1.2 | single Z6 p.1-3 §1.1.1 | dual Z759 p.23 §1.1.1 | dual Z760 p.1-2 §1.1.1 |
| GPR width | 32 Z0 p.1-1 | 64 Z3 p.1-3 | 64 Z4 p.1-1 | 64 Z6 p.1-1 | 64 Z759 p.23 | 64 Z760 p.1-1 |
| SPE | — (MSR[38] "not supported") Z0 p.2-8 T2-1 | SPE, version not stated Z3 p.1-4 | SPE 1.1 Z4 p.1-3 §1.2 | SPE APU, version not stated Z6 p.1-3 | SPE 1.1 Z759 p.24 §1.1.1 | SPE 2.1 Z760 p.6-1 ch.6 |
| Embedded FP | — | scalar and vector SP, version not stated Z3 p.1-4 | EFPU2, scalar and vector Z4 p.1-3 | scalar and vector SP, version not stated Z6 p.1-3 | EFPU2, scalar and vector Z759 p.24 | EFPU2, scalar and vector Z760 p.5-1 ch.5 |
| LSP | UNKNOWN (not mentioned) | UNKNOWN | UNKNOWN | UNKNOWN | UNKNOWN | UNKNOWN |
| Book E FP (FPR) | — | trapped Z3 p.1-3 | trapped Z4 p.1-1 | trapped Z6 p.1-2 | trapped Z759 p.23 | trapped Z760 p.1-1 |
| isel | yes Z0 p.3-3 §3.7.1 | yes Z3 p.1-7 | yes Z4 p.1-9 | yes Z6 p.1-6 | yes Z759 p.69 §3.9 | yes Z760 p.1-6 |
| Multiply | 8x32 array, 1-4 cycles Z0 p.1-6 §1.1.2.2 | UNKNOWN (cycle counts not read) | 32x32, 2-cycle latency Z4 p.1-4 §1.2.1.2 | UNKNOWN (not read) | 32x32, 3-cycle latency Z759 p.27 §1.1.2.2 | UNKNOWN (not read) |
| Divide | 5-34 clocks Z0 p.1-6 | UNKNOWN (not read) | ≤14 clocks, unit 1 only Z4 p.1-4 | UNKNOWN (not read) | 4-15 clocks, EU1 only Z759 p.27 | UNKNOWN (not read) |
| String insns | unsupported, illegal Z0 p.3-1 T3-1 | UNKNOWN (not read) | UNKNOWN (not read) | UNKNOWN (not read) | UNKNOWN (not read) | UNKNOWN (not read) |
| Translation | none; MMUCFG = 0x0000_0003 Z0 p.2-7 | MMU, TLB1 16 entries (e200z335: 8) Z3 p.1-4, p.2-64 T2-31 | MMU, TLB1 16 entries Z4 p.10-9 T10-5 | MMU, TLB1 32 entries Z6 p.2-62 T2-32 | MMU, TLB1 32 entries Z759 p.567 T10-5 | MMU, TLB1 64 entries Z760 p.10-9 T10-5 |
| TLB0 | — | not implemented Z3 p.2-63 | UNKNOWN (TLB0CFG field values not read) | UNKNOWN (not read) | UNKNOWN (not read) | UNKNOWN (not read) |
| Page sizes | — | 4 KB to 256 MB (z3) Z3 p.2-64 T2-31 | 1 KB to 4 GB, P2PSA Z4 p.10-9 T10-5 | 4 KB to 256 MB Z6 p.2-62 T2-32 | 1 KB to 4 GB, P2PSA Z759 p.566-567 T10-5 | 1 KB to 4 GB, P2PSA Z760 p.10-8 T10-5 |
| MAS registers | — | MAS0-4, MAS6 (SPR table) | MAS0-4, MAS6 | MAS0-4, MAS6 | MAS0-4, MAS6 | MAS0-4, MAS6 |
| VLE page attribute | n/a | MAS2[VLE] Z3 p.5-13 T5-5 | TLB VLE bit Z4 p.10-15 T10-7 | MAS2[58] VLE, MAS4[58] VLED Z6A p.3-4 | TLB VLE bit Z759 p.573 T10-7 | TLB VLE bit Z760 p.10-14 T10-7 |
| I-cache | — (L1CFG0 = 0) Z0 p.2-7 | — Z3 p.1-15 | 4 KB, 2/4-way, 32 B line Z4 p.1-4 §1.2.2 | unified 32 KB, 8-way Z6 p.1-3 | 16 KB, 4-way Z759 p.27 §1.1.2.4 | 16 KB, 4-way Z760 p.9-12 T9-4 |
| D-cache | — | — Z3 p.1-15 | — Z4 p.9-8 §9.4.3 | (unified) | 16 KB, 4-way, copyback Z759 p.27 | 16 KB, 4-way Z760 p.9-11 T9-3 |
| Interrupt vectors | IVPR[0:19] + hardwired offsets Z0 p.5-9 T5-7 | IVPR[32:47]‖IVOR[48:59]‖0000 Z3 p.1-11 T1-2 | same Z4 p.1-11 T1-1 | same Z6 p.1-10 T1-3 | same Z759 p.148 | same Z760 p.1-12 T1-4 |
| IVORs | none Z0 p.3-6 T3-3 | 0-15 (9 unsupported), 32-34 Z3 p.2-74 T2-40 n.3 | 0-15, 32-34 Z4 p.1-11 T1-2 | 0-15, 32-34 Z6 p.1-11 T1-4 | 0-15, 32-35 Z759 p.59 T16 | 0-15, 32-35 Z760 p.2-29 T2-15 |
| Machine check class | CSRR0/1 Z0 p.5-11 T5-9 | UNKNOWN (save pair not read) | MCSRR0/1, rfmci Z4 p.1-10 T1-1 | UNKNOWN (save pair not read) | MCSRR0/1 (SPR 570/571) Z759 p.59 T16 | MCSRR0/1, rfmci Z760 p.1-11 T1-3 |
| Debug class | DSRR0/1 when HID0[DAPUEN] Z0 p.2-18 T2-8 | DSRR0/1 when HID0[DAPUEN] Z3 p.1-4 | DSRR0/1, rfdi Z4 p.1-10 | DSRR0/1, rfdi Z6 p.1-3 | DSRR0/1 Z759 p.58 T16 | DSRR0/1, rfdi Z760 p.1-11 |
| Time base / DEC | — Z0 p.3-6 T3-3 | yes, IVOR10 Z3 p.4-19 §4.6.11 | yes Z4 p.1-11 T1-2 | yes Z6 p.5-17 §5.6.11 | yes Z759 p.60 T16 | yes Z760 p.1-12 T1-5 |
| FIT / WDT | — | yes, IVOR11/12 Z3 p.4-19, 4-20 | yes Z4 p.1-11 T1-2 | yes Z6 p.5-18, 5-19 | yes (IVOR11/12 registered) Z759 p.58 T16 | yes Z760 p.1-12 T1-5 |
| Performance monitor | — | — | — | — | yes, IVOR35, MSR[PMM] Z759 p.519 §7.7.21, p.39 | yes, IVOR35, MSR[PMM] Z760 p.7-43 §7.6.21; AN4341 p.2 |
| PVR[0:15] | UNKNOWN (fields only, values not given) Z0 p.2-10 T2-3 | 0x8112 (Type 010001, Version 0010) Z3 p.2-10 T2-3; same in UM p.46 T11 | 0x8155 (Type 010101, Version 0101) Z4 p.2-12 T2-3 | 0x8112 (Type 010001, Version 0010) Z6 p.2-10 T2-3 | 0x8169 (Type 010110, Version 1001) Z759 p.40 T4 | 0x8163 (Type 010110, Version 0011) Z760 p.2-12 T2-3 |
| PVR[16:31] | p_pvrin pins (SoC) Z0 p.2-10 | p_pvrin[16:31] Z3 p.2-10 | p_pvrin[16:31] Z4 p.2-12 | p_pvrin[16:31] Z6 p.2-10 | p_pvrin[16:31] Z759 p.41 | p_pvrin[16:31] Z760 p.2-12 |
| PIR | RO, p_cpuid[0:7] in bits 24:31 Z0 p.2-10 T2-2 | RO Z3 p.2-73 T2-40 | RW, reset 0x000000‖p_cpuid Z4 p.2-32, p.2-35 | RO Z6 p.2-73 T2-42 | RW Z759 p.59 T16 | RW Z760 p.2-30 T2-15 |
| SVR | RO, SoC value Z0 p.2-11 T2-4 | RO Z3 p.2-74 | RO Z4 p.2-32 | RO Z6 p.2-74 | RO Z759 p.60 | RO Z760 p.2-31 |
| Reset PC | p_rstbase[0:29]‖00 Z0 p.2-23 T2-14 | p_rstbase[0:19]‖0xFFC Z3 p.2-74 T2-41 | p_rstbase[0:29]‖00 Z4 p.2-33 T2-16 (but see §10) | p_rstbase[0:19]‖0xFFC Z6 p.2-74 T2-43 | p_rstbase[0:29]‖00 Z759 p.61 T17 | p_rstbase[0:29]‖00 Z760 p.2-31 T2-16 (but see §10) |
| Reset MSR | 0 Z0 p.2-23 T2-14 | 0 Z3 p.2-75 T2-41 | 0 Z4 p.2-35 T2-16 | 0 Z6 p.2-75 T2-43 | 0 Z759 p.62 T17 | all zeros Z760 p.2-33 T2-16 |
| Nexus class | 2+ Z0 p.1-7 §1.1.2.6 | 3 (e200z335: 2+) Z3 p.1-4 | 3+ Z4 p.1-6 §1.2.5 | 3+ Z6 p.1-2 | 3+ Z759 p.24 | 3+ Z760 p.1-3 |

## 2. Special purpose registers

All registers on all cores are 32 bits (Z0 p.2-21 §2.4.3 and the
matching paragraph of each manual). Each cell gives access, privilege
and the printed page of the SPR summary table it was read from:
Z0 T2-13 (p.2-21..2-22), Z3 T2-40 (p.2-71..2-74), Z4 T2-15
(p.2-29..2-33), Z6 T2-42 (p.2-71..2-74), Z759 T16 (p.57..60), Z760
T2-15 (p.2-28..2-31). Shaded (optional) rows in Z4/Z759 are included as
the table lists them. Corrections from Z6E and Z6A do not change the
access of any SPR.

| SPR | Name | z0 | z3 | z446n3 | z6 | z759n3 | z760n3 |
| ---: | --- | --- | --- | --- | --- | --- | --- |
| 1 | XER | RW U 2-22 | RW U 2-74 | RW U 2-33 | RW U 2-74 | RW U 60 | RW U 2-31 |
| 8 | LR | RW U 2-22 | RW U 2-73 | RW U 2-31 | RW U 2-73 | RW U 59 | RW U 2-29 |
| 9 | CTR | RW U 2-21 | RW U 2-72 | RW U 2-30 | RW U 2-72 | RW U 57 | RW U 2-28 |
| 22 | DEC | — | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 58 | RW S 2-28 |
| 26 | SRR0 | RW S 2-22 | RW S 2-74 | RW S 2-32 | RW S 2-74 | RW S 60 | RW S 2-31 |
| 27 | SRR1 | RW S 2-22 | RW S 2-74 | RW S 2-32 | RW S 2-74 | RW S 60 | RW S 2-31 |
| 48 | PID0 | RW S 2-22 | RW S 2-73 | RW S 2-32 | RW S 2-73 | RW S 59 | RW S 2-30 |
| 54 | DECAR | — | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 58 | RW S 2-28 |
| 58 | CSRR0 | RW S 2-21 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 57 | RW S 2-28 |
| 59 | CSRR1 | RW S 2-21 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 57 | RW S 2-28 |
| 61 | DEAR | RW S 2-22 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 58 | RW S 2-28 |
| 62 | ESR | RW S 2-22 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 58 | RW S 2-28 |
| 63 | IVPR | RW S 2-22 | RW S 2-73 | RW S 2-31 | RW S 2-73 | RW S 59 | RW S 2-29 |
| 256 | USPRG0 | — | RW U 2-74 | RW U 2-33 | RW U 2-74 | RW U 60 | RW U 2-31 |
| 260-263 | SPRG4-7 (user read) | — | RO U 2-73..74 | RO U 2-32 | RO U 2-73..74 | RO U 60 | RO U 2-30 |
| 268 | TBL (read) | — | RO U 2-74 | RO U 2-32 | RO U 2-74 | RO U 60 | RO U 2-31 |
| 269 | TBU (read) | — | RO U 2-74 | RO U 2-32 | RO U 2-74 | RO U 60 | RO U 2-31 |
| 272 | SPRG0 | RW S 2-22 | RW S 2-73 | RW S 2-32 | RW S 2-73 | RW S 59 | RW S 2-30 |
| 273 | SPRG1 | RW S 2-22 | RW S 2-73 | RW S 2-32 | RW S 2-73 | RW S 59 | RW S 2-30 |
| 274 | SPRG2 | — | RW S 2-73 | RW S 2-32 | RW S 2-73 | RW S 59 | RW S 2-30 |
| 275 | SPRG3 | — | RW S 2-73 | RW S 2-32 | RW S 2-73 | RW S 59 | RW S 2-30 |
| 276-279 | SPRG4-7 | — | RW S 2-73..74 | RW S 2-32 | RW S 2-73..74 | RW S 60 | RW S 2-30 |
| 284 | TBL (write) | — | WO S 2-74 | WO S 2-32 | WO S 2-74 | WO S 60 | WO S 2-31 |
| 285 | TBU (write) | — | WO S 2-74 | WO S 2-32 | WO S 2-74 | WO S 60 | WO S 2-31 |
| 286 | PIR | RO S 2-22 | RO S 2-73 | RW S 2-32 | RO S 2-73 | RW S 59 | RW S 2-30 |
| 287 | PVR | RO S 2-22 | RO S 2-73 | RO S 2-32 | RO S 2-73 | RO S 59 | RO S 2-30 |
| 304 | DBSR | RC S 2-22 | RC S 2-72 | RC S 2-30 | RC S 2-72 | RC S 57 | RC S 2-28 |
| 308 | DBCR0 | RW S 2-22 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 57 | RW S 2-28 |
| 309 | DBCR1 | RW S 2-22 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 57 | RW S 2-28 |
| 310 | DBCR2 | RW S 2-22 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 57 | RW S 2-28 |
| 312-315 | IAC1-4 | RW S 2-22 | RW S 2-73 | RW S 2-30 | RW S 2-72..73 | RW S 58 | RW S 2-28..29 |
| 316 | DAC1 | RW S 2-22 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 57 | RW S 2-28 |
| 317 | DAC2 | RW S 2-22 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 57 | RW S 2-28 |
| 318 | DVC1 | — | RW S 2-72 | RW S 2-30 | — | RW S 58 | RW S 2-28 |
| 319 | DVC2 | — | RW S 2-72 | RW S 2-30 | — | RW S 58 | RW S 2-28 |
| 336 | TSR | — | RC S 2-74 | RC S 2-32 | RC S 2-74 | RC S 60 | RC S 2-31 |
| 340 | TCR | — | RW S 2-74 | RW S 2-32 | RW S 2-74 | RW S 60 | RW S 2-31 |
| 400-408 | IVOR0-8 | — | RW S 2-73 | RW S 2-30..31 | RW S 2-72 | RW S 58 | RW S 2-29 |
| 409 | IVOR9 | — | RW S 2-73 (not supported, note 3) | RW S 2-31 | RW S 2-72 | RW S 58 | RW S 2-29 |
| 410-415 | IVOR10-15 | — | RW S 2-73 | RW S 2-31 | RW S 2-72..73 | RW S 58..59 | RW S 2-29 |
| 512 | SPEFSCR | — | RW U 2-73 | RW U 2-32 | RW U 2-73 | RW U 59 | RW U 2-30 |
| 515 | L1CFG0 | RO U 2-22 | RO U 2-73 | RO U 2-31 | RO U 2-73 | RO U 59 | RO U 2-29 |
| 516 | L1CFG1 | — | — | RO U 2-31 | — | RO U 59 | RO U 2-29 |
| 528-530 | IVOR32-34 | — | RW S 2-73 | RW S 2-31 | RW S 2-73 | RW S 59 | RW S 2-29 |
| 531 | IVOR35 | — | — | — | — | RW S 59 | RW S 2-29 |
| 560 | CTXCR | — | RW S 2-72 | — | RW S 2-72 | — | — |
| 561 | DBCR3 | — | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 57 | RW S 2-28 |
| 562 | DBCNT | — | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 57 | RW S 2-28 |
| 563 | DBCR4 | — | — | RW S 2-30 | — | RW S 57 | RW S 2-28 |
| 564 | DBCR5 | — | — | RW S 2-30 | — | RW S 57 | RW S 2-28 |
| 565-567 | IAC5-7 | — | — | RW S 2-31 | — | RW S 58 | RW S 2-29 |
| 568 | IAC8 | — | — | RW S 2-31 | — | RW S 58 | RW S 2-29 |
| 568 | ALTCTXCR | — | — | — | RW S 2-71 | — | — |
| 569 | DBERC0 | — | — | RO S 2-30 | — | RO S 57 | RO S 2-28 |
| 570 | MCSRR0 | — | — | RW S 2-31 | — | RW S 59 | RW S 2-30 |
| 571 | MCSRR1 | — | — | RW S 2-31 | — | RW S 59 | RW S 2-30 |
| 572 | MCSR | RW S 2-22 | RW S 2-73 | RC S 2-31 | RW S 2-73 | RC S 59 | RC S 2-30 |
| 573 | MCAR | — | — | RW S 2-31 | — | RW S 59 | RW S 2-30 |
| 574 | DSRR0 | RW S 2-22 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 58 | RW S 2-28 |
| 575 | DSRR1 | RW S 2-22 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 58 | RW S 2-28 |
| 576 | DDAM | — | — | RW U 2-30 | — | RW U 58 | RW U 2-28 |
| 603 | DBCR6 | — | — | RW S 2-30 | — | RW S 57 | RW S 2-28 |
| 604 | SPRG8 | — | — | RW S 2-32 | — | RW S 60 | RW S 2-30 |
| 605 | SPRG9 | — | — | RW S 2-32 | — | RW S 60 | RW S 2-30 |
| 624-628 | MAS0-4 | — | RW S 2-73 | RW S 2-31 | RW S 2-73 | RW S 59 | RW S 2-29..30 |
| 630 | MAS6 | — | RW S 2-73 | RW S 2-31 | RW S 2-73 | RW S 59 | RW S 2-30 |
| 688 | TLB0CFG | — | RO S 2-74 | RO S 2-32 | RO S 2-74 | RO S 60 | RO S 2-31 |
| 689 | TLB1CFG | — | RO S 2-74 | RO S 2-32 | RO S 2-74 | RO S 60 | RO S 2-31 |
| 959 | L1FINV1 | — | — | RW S 2-31 | — | RW S 59 | RW S 2-29 |
| 975 | DEVENT | — | — | RW U 2-30 | — | RW U 58 | RW U 2-28 |
| 1008 | HID0 | RW S 2-22 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 58 | RW S 2-28 |
| 1009 | HID1 | RW S 2-22 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 58 | RW S 2-28 |
| 1010 | L1CSR0 | — | — | RW S 2-31 | RW S 2-73 | RW S 59 | RW S 2-29 |
| 1011 | L1CSR1 | — | — | RW S 2-31 | — | RW S 59 | RW S 2-29 |
| 1012 | MMUCSR0 | — | RW S 2-73 | RW S 2-32 | RW S 2-73 | RW S 59 | RW S 2-30 |
| 1013 | BUCSR | RW S 2-21 | RW S 2-72 | RW S 2-30 | RW S 2-72 | RW S 57 | RW S 2-28 |
| 1015 | MMUCFG | RO S 2-22 | RO S 2-73 | RO S 2-32 | RO S 2-73 | RO S 59 | RO S 2-30 |
| 1016 | L1FINV0 | — | — | — | RW S 2-73 | RW S 59 | RW S 2-29 |
| 1023 | SVR | RO S 2-22 | RO S 2-74 | RO S 2-32 | RO S 2-74 | RO S 60 | RO S 2-31 |

Notes on the table:

- e200z0 has no TB, DEC, DECAR, TCR, TSR, USPRG0, SPRG2-7 or
  IVOR0-15; access to them gives an unimplemented-instruction
  exception, or a privileged exception from user mode (Z0 p.3-6 T3-3).
  Its MMUCFG reads 0x0000_0003 ("no MMU") and its L1CFG0 reads zero
  (Z0 p.2-7 §2.2).
- e200z0 MCSR is RW in T2-13. Its cache parity bits CP_PERR and CPERR
  are "implemented, but never set by hardware"; bit 11 NMI exists on
  the e200z0h only (Z0 p.5-8 T5-5).
- The e200z446n3 has L1CSR0 although it has no data cache; its fields
  control instruction cache ways (Z4 p.9-6 §9.4.1). L1CFG0 reads
  0x8000_0000 (CARCH = 10, instruction cache only) (Z4 p.9-9 F9-6).
- e200z3 lists L1CFG0 but implements no cache (Z3 p.1-15).
- e200z6 L1FINV0 and L1CSR0 serve the unified cache. Z6E p.3-4 adds
  L1CSR0[42] WAM (way access mode), and replaces T2-26.
- Performance monitor registers are PMRs, not SPRs, accessed with
  mfpmr/mtpmr: PMGC0 400, PMLCa0-3 144-147, PMLCb0-3 272-275,
  PMC0-3 16-19, user read-only copies UPMGC0 384, UPMLCa0-3 128-131,
  UPMLCb0-3 256-259, UPMC0-3 0-3 (Z760 p.1-5 F1-3; AN4341 p.3 T1; Z759
  p.31).

## 3. MSR bits implemented

Bit numbers are 32-bit (0 = MSB); Z3 and Z6 number them 32-63.

| Bit | Name | z0 / z0h | z3 | z446n3 | z6 | z759n3 | z760n3 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 5 | UCLE | yes (no cache; ignored) Z0 p.2-8 | yes Z3 p.2-8 | yes Z4 p.2-9 | yes Z6 p.2-8 | yes Z759 p.38 | yes Z760 p.2-9 |
| 6 | SPE | "Allocated", not supported Z0 p.2-8 | yes Z3 p.2-8 | yes Z4 p.2-9 | yes Z6 p.2-8 | yes Z759 p.38 | yes Z760 p.2-9 |
| 13 | WE | yes | yes | yes Z4 p.2-10 | yes | yes | yes |
| 14 | CE | yes | yes | yes | yes | yes | yes |
| 16 | EE | yes | yes | yes | yes | yes | yes |
| 17 | PR | yes | yes | yes | yes | yes | yes |
| 18 | FP | yes, ignored Z0 p.2-8 n.4 | yes Z3 p.2-8 | yes Z4 p.2-10 | yes Z6 p.2-8 | yes Z759 p.38 | yes Z760 p.2-10 |
| 19 | ME | yes | yes | yes | yes | yes | yes |
| 20 | FE0 | not used Z0 p.2-8 | not used | not used Z4 p.2-10 | not used Z6 p.2-8 | not used | not used |
| 22 | DE | yes | yes | yes | yes | yes Z759 p.39 | yes |
| 23 | FE1 | not used Z0 p.2-9 | not used | not used | not used | not used Z759 p.39 | not used |
| 26 | IS | yes Z0 p.2-9 | yes Z3 p.2-9 | yes Z4 p.2-11 | yes Z6 p.2-9 | yes Z759 p.39 | yes Z760 p.2-10 |
| 27 | DS | yes | yes | yes | yes | yes | yes |
| 29 | PMM | — | — | — | — | yes Z759 p.39 | yes Z760 p.2-11 |
| 30 | RI | yes Z0 p.2-9 | e200z335 only Z3 p.2-9 | yes Z4 p.2-11 | — (reserved) Z6 p.2-9 | yes Z759 p.39 | yes Z760 p.2-11 |

Rows without a citation per cell take it from the same table as the
cells either side (Z0 T2-1 p.2-8..2-9; Z3 T2-1 p.2-8..2-9; Z4 T2-1
p.2-9..2-11; Z6 T2-1 p.2-8..2-9; Z759 MSR field table p.38..39; Z760
T2-1 p.2-9..2-11). All reset to 0 (section 1, "Reset MSR").

## 4. Interrupts

IVOR assignments, from Z4 p.1-11 T1-2, Z760 p.1-12 T1-5, Z3 p.1-11
T1-3, Z6 p.1-11 T1-4: 0 critical input, 1 machine check, 2 DSI, 3 ISI,
4 external input, 5 alignment, 6 program, 7 FP unavailable, 8 system
call, 9 AP unavailable (not used), 10 decrementer, 11 FIT, 12 watchdog,
13 DTLB error, 14 ITLB error, 15 debug, 32 SPE unavailable, 33 SPE data,
34 SPE round, 35 performance monitor (Z759, Z760 only; Z760 p.7-4,
p.7-43 §7.6.21; Z759 p.519 §7.7.21). Critical input and external input
are autovectored through IVOR0/IVOR4 or take a vector offset from the
interrupt controller (Z4 p.1-11 T1-2 n.2).

Vector address: IVPR[32:47] ‖ IVORn[48:59] ‖ 0b0000 on every IVOR core
(Z3 p.1-11; Z4 p.1-11; Z6 p.1-10; Z760 p.1-12; Z759 p.148). IVPR and
the IVORs are undefined at reset (Z4 p.1-11).

e200z0 / e200z0h: no IVORs; IVPR[0:19] is the vector base (4 KB
aligned) and the offsets are hardwired: critical input 0x000, machine
check 0x010, DSI 0x020, ISI 0x030, external 0x040, alignment 0x050,
program 0x060, system call 0x080, debug 0x0F0; FP unavailable, AP
unavailable, DEC, FIT, WDT, DTLB, ITLB unused (Z0 p.5-8 T5-6, p.5-9..5-10
T5-7). A non-autovectored critical or external input goes to
IVPR[0:19] ‖ p_voffset[0:9] ‖ 00 (Z0 p.5-10 T5-8). The e200z0h adds a
non-maskable interrupt (MCSR[NMI]) (Z0 p.5-8 T5-5, §5.7.2.3 p.5-13).

Classes and save/restore pairs:

| Class | z0 | z3 | z446n3 | z6 | z759n3 | z760n3 |
| --- | --- | --- | --- | --- | --- | --- |
| Non-critical | SRR0/1 | SRR0/1 | SRR0/1 Z4 p.1-10 T1-1 | SRR0/1 | SRR0/1 | SRR0/1 Z760 p.1-11 T1-4 |
| Critical | CSRR0/1 Z0 p.5-10 T5-8 | CSRR0/1 | CSRR0/1 | CSRR0/1 | CSRR0/1 | CSRR0/1 |
| Machine check | CSRR0/1 Z0 p.5-11 T5-9 | UNKNOWN | MCSRR0/1, rfmci Z4 p.1-10 | UNKNOWN | MCSRR0/1 Z759 p.59 T16 | MCSRR0/1, rfmci Z760 p.1-11 |
| Debug | DSRR0/1 if HID0[DAPUEN], else CSRR0/1 Z0 p.2-18 T2-8 | as z0 Z3 p.1-4 | DSRR0/1, rfdi Z4 p.1-10 | DSRR0/1 Z6 p.1-3 | DSRR0/1 | DSRR0/1, rfdi Z760 p.1-11 |

The UNKNOWN cells for z3 and z6: their SPR tables list no MCSRR0/1
(section 2), so machine check most likely uses CSRR0/1, but the
interrupt chapters were not read for this record.

## 5. HID0, HID1, BUCSR

| Field (32-bit bit) | z0 Z0 p.2-16..2-18 T2-8 | z3 Z3 p.2-58..2-59 T2-25 | z446n3 Z4 p.2-22..2-24 T2-10 | z6 Z6 p.2-52..2-54 T2-23 | z759n3 Z759 p.50..52 T11 | z760n3 Z760 p.2-21..2-23 T2-10 |
| --- | --- | --- | --- | --- | --- | --- |
| 0 EMCP | yes | yes | yes | yes | yes | yes |
| 6:7 BPRED | unused (n.2) | yes | — | yes | — | — |
| 8 DOZE, 9 NAP, 10 SLEEP | yes | yes | yes | yes | yes | yes |
| 14 ICR | yes | yes | yes | yes | yes | yes |
| 15 NHR | yes | yes | yes | yes | yes | yes |
| 17 TBEN | unused | yes | yes | yes | yes | yes |
| 18 SEL_TBCLK | — | yes | yes | yes | yes | yes |
| 19 DCLREE, 20 DCLRCE, 21 CICLRDE, 22 MCCLRDE | yes | yes | yes | yes | yes | yes |
| 23 DAPUEN | yes | yes | yes | yes | yes | yes |
| 31 NOPTI | — | — | yes | — | yes | yes |

HID1: e200z0, e200z446n3, e200z759n3, e200z760n3 have SYSCTL[16:23]
(output pins) and ATS[24] (reservation status, read-only) (Z0 p.2-19
T2-9; Z4 p.2-25 T2-11; Z759 p.53 T12; Z760 p.2-23 T2-11). e200z3 has
ATS[56] and ARD[63] only (Z3 p.2-60 T2-26). e200z6 has ATS[56] only
(Z6 p.2-54 T2-24). All reset to 0 where the reset table lists them.

BUCSR (SPR 1013): BBFI[22] flash invalidate, BPEN[31] enable on e200z0
(Z0 p.2-19 T2-10) and e200z759n3 (Z759 p.53-54 T13); e200z760n3 adds
BALLOC[26:27] and BPRED[29:30] (Z760 p.2-24..2-25).

## 6. MMU and caches

TLB1CFG field values, from the manuals' TLB1CFG tables:

| | z3 Z3 p.2-64 T2-31 | z446n3 Z4 p.10-9 T10-5 | z6 Z6 p.2-62 T2-32 | z759n3 Z759 p.566-567 T10-5 | z760n3 Z760 p.10-8..10-9 T10-5 |
| --- | --- | --- | --- | --- | --- |
| ASSOC | 16 (z335: 8) | 16 | 32 | 32 | 64 |
| MINSIZE | 1 (4 KB) | 0 (1 KB) | 1 (4 KB) | 0 (1 KB) | 0 (1 KB) |
| MAXSIZE | 9 (256 MB); 0xB listed as alternative | 0xB (4 GB) | 9 (256 MB) | 0xB (4 GB) | 0xB (4 GB) |
| IPROT | 1 | 1 | 1 | 1 | 1 |
| AVAIL | 1 | 1 | 1 | 1 | 1 |
| P2PSA | field absent | 1 | field absent | 1 | 1 |
| NENTRY | 16 (z335: 8) | 16 | 32 | 32 | 64 |

Z3 F2-46 shows a reset value with NENTRY 0x020 (32) while T2-31 gives
0x8 or 0x10; the figure looks copied from Z6. T2-31 and the feature
list (Z3 p.1-4) agree on 16 (8 on e200z335), so 16 is taken. UM p.91
also gives 16.

TLB entry 0 after reset, on every MMU core: valid, TS 0, TID 0, EPN =
RPN = the page of p_rstbase, 4 KB, full user and supervisor access,
WIMG = 0100 (cache-inhibited), IPROT 1, E from p_rst_endmode, VLE from
p_rst_vlemode (Z3 p.5-13 T5-5; Z4 p.10-14..10-15 T10-7; Z6 p.6-15 T6-5;
Z759 p.572-573 T10-7; Z760 p.10-14 T10-7). In Z6 the VLE bit exists only
on the e200z6 with VLE (Z6A p.3).

L1 configuration register values:

| | L1CFG0 | L1CFG1 |
| --- | --- | --- |
| z0 | 0 (Z0 p.2-7) | not implemented |
| z446n3 | 0x8000_0000 (Z4 p.9-9 F9-6) | 2-way: 0x0858_0804; 4-way: 0x0858_1804 (Z4 p.9-9 F9-7) |
| z760n3 | 0x2858_1810 (Z760 p.9-10 F9-6, p.9-11 T9-3) | 0x0858_1810 (Z760 p.9-11 F9-7, p.9-12 T9-4) |
| z759n3 | DCNWAY 3, DCSIZE 0x010 (Z759 p.596); full value not assembled | ICNWAY 3, ICSIZE 0x010 (Z759 p.597); full value not assembled |
| z3, z6 | not read | not read |

The z760n3 values are assembled from the field reset bits in the
figures; the 4-way z446n3 value from the alternative encoding in F9-7.

## 7. Timers and debug

- Time base, decrementer, FIT and watchdog are present on every core
  except the e200z0 (section 1). e200z0 HID0[TBEN] is "unused" (Z0
  p.2-17 T2-8 n.2).
- Debug registers by core are the IAC/DAC/DVC/DBCR/DBCNT/DBERC/DEVENT/
  DDAM rows of section 2: e200z0 has IAC1-4, DAC1-2, DBCR0-2; z3 and z6
  add DBCR3 and DBCNT (z3 also DVC1-2); z446n3, z759n3 and z760n3 have
  IAC1-8, DAC1-2, DVC1-2, DBCR0-6, DBCNT, DBERC0, DEVENT, DDAM.
- DBSR resets to 0x1000_0000 (MRR = 01) on every core (Z0 p.2-23 T2-14;
  Z3 p.2-75; Z4 p.2-34; Z6 p.2-75; Z759 p.61; Z760 p.2-32). Z6A p.2-3
  adds DBSR[59] VLES on the e200z6 with VLE.

## 8. Reset state

Registers that are "Unaffected" by reset are undefined after power-on
reset (m_por) and keep their value over p_reset_b (Z0 p.2-24 T2-14 n.1;
Z6 p.2-76 T2-43 n.1; Z759 p.63 T17 n.1).

| | z0 | z3 | z446n3 | z6 | z759n3 | z760n3 |
| --- | --- | --- | --- | --- | --- | --- |
| Source table | Z0 p.2-23..2-24 T2-14 | Z3 p.2-74..2-76 T2-41 | Z4 p.2-33..2-36 T2-16 | Z6 p.2-74..2-76 T2-43 | Z759 p.61..63 T17 | Z760 p.2-31..2-34 T2-16 |
| PC | p_rstbase[0:29]‖00 | p_rstbase[0:19]‖0xFFC | p_rstbase[0:29]‖00 | p_rstbase[0:19]‖0xFFC | p_rstbase[0:29]‖00 | p_rstbase[0:29]‖00 |
| Undefined at power-on | GPRs, CR, CTR, LR, CSRR0/1, DSRR0/1, SRR0/1, DEAR, IVPR, SPRG0-1 | GPRs, CR, CTR, LR, CSRR0/1, DSRR0/1, SRR0/1, DEAR, DEC, DECAR, DBCNT, IVPR, TBL/TBU, USPRG0 | as z3 plus IVOR0-15, MAS0-4/6, MCAR, MCSRR0/1, SPRG0-9, DVC1-2 | as z3 plus ALTCTXCR | as z446n3 | as z446n3 |
| Zero | MSR, ESR, MCSR, HID0/1, BUCSR, PID0, DBCR0-2, IAC1-4, DAC1-2, XER | MSR, ESR, MCSR, PID0, MMUCSR0, SPEFSCR, TCR, BUCSR, XER | MSR, ESR, MCSR, HID0/1, BUCSR, PID0, SPEFSCR, TCR, TSR, L1CSR0/1, L1FINV1, debug control (DBCR0-6, IAC1-8, DAC1-2, DDAM, DEVENT), XER | as z3 plus L1CSR0, L1FINV0 | as z446n3, for the registers its table lists | as z446n3, for the registers its table lists |
| TSR | — | undefined at power-on, else WRS kept | 0 | undefined at power-on, else WRS kept | 0 | 0 |
| PIR | read-only, no reset value listed | 0x000000‖p_cpuid | 0x000000‖p_cpuid | read-only, no reset value listed | 0x000000‖p_cpuid | 0x000000‖p_cpuid |

The z0 "Undefined at power-on" cell lists what T2-14 marks
"Unaffected": GPRs, CR, CSRR0/1, CTR, DEAR, DSRR0/1, IVPR, LR,
SPRG0/1, SRR0/1. XER is 0. Debug-register resets on z446n3, z759n3 and
z760n3 also happen on p_reset_b only if DBCR0[EDM] = 0 (Z759 p.63 T17
n.2).

## 9. Documented core errata

| Core | Item | Source |
| --- | --- | --- |
| e200z6 | MSR[EE] = 0 with a transfer error takes DSI/ISI, not machine check; does not affect the e200z6 with VLE | Z6E p.1 (2.3.1) and p.23 (5.6.2-5.6.4) |
| e200z6 | MCSR bits 59-60 (BUS_IRERR, BUS_DRERR) are implemented, not reserved | Z6E p.2 (2.7.2.3, T2-14) |
| e200z6 | L1CSR0[42] WAM added | Z6E p.3-4 (2.13.1, T2-26) |
| e200z6 | Full instruction list added as T3-11 | Z6E p.5 (3.9.2) |
| e200z6 | Nexus TCODE 33 event code 0100 added | Z6E p.23 (11.3) |
| e200z6 with VLE | VLE added (1.1, 3.1); DBSR[59] VLES; MAS2[58] VLE; MAS4[58] VLED; Nexus event 1110 | Z6A p.1-4, p.23 |
| e200z6 | Silicon errata on MPC5566 mask REV0: e1031 cache invalidate abort on masked interrupt; e846 erroneous debug interrupt (IVOR15); e655 JTAG part ID 0x5; e1729 MMU has 32 entries; e779 new SPE instructions; e2116 single step near VLE page; e1581 VLE added; e860 WAM added; e851 wrong exception after FPU instruction before lmw; e3421 cache returns value when disabled; e2096, e2103, e1618 (NZ6C3 Nexus) | 5566E p.2 (summary), p.17-23 |
| e200z759n3 | ERR050782: TBU increments one count late when TBL rolls over (read TBL/TBU/TBL and retry) | C2N p.78; C3N p.67 |
| e200z759n3 | ERR007120: NZxC3 DQTAG implemented as variable-length field | C2N p.15; C3N p.13; matches AN4802 p.10 |
| e200z0, z3, z446n3, z760n3 | none in the documents on hand | — |

The MPC5566 entries come from a mask REV0 errata sheet whose
production-mask applicability the manifest still marks as to confirm.
The MPC5777C entries apply to the e200z759n3 as instantiated there; the
chip mapping decides whether they apply elsewhere.

## 10. Conflicts and errors in the documents

| ID | Document | Finding | Resolution |
| --- | --- | --- | --- |
| CF-01 | Z4 | T1-2 note 1 (p.1-11) gives the reset vector as `p_rstbase[0:29] ‖ 0xFFC`, which is 42 bits; T2-16 (p.2-33) and T5-30 (p.5-34) give `p_rstbase[0:29] ‖ 2'b00` | Take T2-16 / T5-30. The note looks carried over from the z3/z6 manuals |
| CF-02 | Z760 | Same as CF-01: T1-5 note 1 (p.1-12) vs T2-16 (p.2-31) and T7-30 (p.7-41) | Take T2-16 / T7-30 |
| CF-03 | Z3, Z6 | Both give PVR Type 0b010001 and Version 0b0010, so PVR[0:15] = 0x8112 for both cores (Z3 p.2-10, Z6 p.2-10; UM p.46 agrees for z3) | Recorded as the manuals state it. A board read is the only way to tell them apart by PVR |
| CF-04 | Z3 | F2-46 reset NENTRY = 32, T2-31 says 8 or 16 | Take T2-31 and p.1-4 (16; 8 on e200z335) |
| CF-05 | AN4341 | T1 p.3 gives PMLCa2 = PMR 145, the same as PMLCa1 | Z760 p.1-5 and Z759 p.31 give 146; take 146 |
| CF-06 | AN4802 | MPC5748G e200z210n3 is "Core 2" in T2 and T3 (p.2, p.3) but "Core 0" in T5 (p.6); e200z4204n3 is "Core 0/1" in T3 but "Core 1/2" in T5 and T6 | The chip RM settles instance numbering |
| CF-07 | Z4 | Footer says Rev. 0 in the body and Rev. A in the preface (PDF p.38) | Manifest Rev 0 kept |
| CF-08 | Z760 | Feature list (p.1-3) says "EFPU supporting scalar single-precision"; ch.5 (p.5-1) says EFPU version 2, scalar and vector | Take ch.5 |

## 11. Cores with no core manual on hand

For these cores the chip RM core chapter is the only full source. The
cells below are only what AN4802 (comparison only; the chip RM governs)
states; everything else is UNKNOWN.

| Core | Book E | Issue | GPR | SP ext. | Saturation | FP | MPU | I/D cache | DTCM/ITCM | Source |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| e200z210n3 | No | single | 32 | none | No | none ("No") | No | none | none | AN4802 p.3 T3, p.6 T5 |
| e200z4204n3 | No | dual | 32 | none | No | scalar | No | 8 KB / 4 KB | none | AN4802 p.4 T3, p.6 T5 |
| e200z4251n3 | No | dual, delayed lock-step | 32 | LSP | No | scalar | 24 entries | 8 KB / 4 KB | 64 KB / none | AN4802 p.4 T3, p.6 T5 |
| e200z425n3 | No | dual | 32 | LSP | No or Yes by device | scalar | 24 | 8 KB / none | 32 KB / 16 KB | AN4802 p.4 T3, p.6 T5 |
| e200z425Bn3 | No | dual | 32 | LSP | No (MPC5777M 1.0) / Yes (2.0) | scalar | 24 | 8 KB / none | 64 KB / 16 KB | AN4802 p.4 T3, p.6 T5 |
| e200z710n3 | No | single, delayed lock-step | 32 | none | Yes | scalar | 24 | 16 KB / 4 KB | 64 KB / 16 KB | AN4802 p.4 T3, p.6 T5 |
| e200z420n3 | No | dual | 32 | none | No | scalar | 24 | 8 KB / 4 KB | 64 KB / 16 KB | AN4802 p.4 T3, p.6 T5 |
| e200z4256n3, e200z4d, e200z448n3 core details | UNKNOWN | UNKNOWN | UNKNOWN | UNKNOWN | UNKNOWN | UNKNOWN | UNKNOWN | UNKNOWN | UNKNOWN | not in AN4802 |

All rows: Nexus class 3+ (AN4802 p.8-9 T6). The MPC5777M e200z425Bn3 has
a 32-bit data XBAR port (64I/32D) (AN4802 p.6 T5).

e200z448n3 is the one exception with a documented relation to a core
manual: MPC5644A and SPC564A80 say their core differs from the e200z4 of
the core reference manual only in an 8 KB instruction cache (vs. 4 KB)
and 24 MMU entries (vs. 16) (5644 p.131 ch.7; 0029 p.173 ch.7). With Z4
describing the e200z446n3 (4 KB, 16 entries), the e200z448n3 is Z4 with
those two changes.

e200z4d (SPC56EL60) is named in RM0032 (§2.5.1, PDF p.71; ch.18
"e200z4d Core Complex Overview"). The architecture matrix decides
whether Z4 applies to it.

## 12. What e200z446n3 is

- e200z4RM is the manual of the e200z446n3: "The e200z446n3 integrates
  an e200z4 CPU core, a memory management unit (MMU), a 4-Kbyte
  instruction cache, and a Nexus Class 3+ real-time debug unit" (Z4
  p.1-1 §1.1); PVR Version 0b0101 is "for the e200z446n3" (Z4 p.2-12
  T2-3).
- None of the 22 targets' governing chip manuals names it as its core.
  A text search of every PDF under `chips/`, `boards/`, `instructions/`
  and `peripherals/` for `z446` finds it only in three places:
  - MPC5644ARM revision history: "Replaced z446n3 with e200z4" in the
    XBAR chapter (5644 p.1714). The current text names the core
    e200z448n3 (5644 p.33 §1.4.2, p.131 ch.7).
  - AN4088 T1 (p.3-4) "e200z446/e200z448 Class 3+" Nexus client, and
    T10 (p.10-11), which lists MPC564xL with an e200z446. MPC564xL is
    the NXP counterpart of SPC56EL60, whose manual names the core
    e200z4d (0032 §2.5.1). AN4088 is a Nexus overview; it does not
    override RM0032.
- So the e200z446n3 is the reference e200z4 variant of the core manual,
  kept in tree as the generic z4 model. It is not the core of any in-
  scope chip as far as the documents on hand show. Its nearest in-scope
  relative is the e200z448n3 (MPC5644A, SPC564A80).

## 13. In-tree CPU models compared with the manuals

`target/ppc/cpu_init.c` lines 2789-3340 and `target/ppc/cpu-models.h`
lines 124-135 at the baseline. Only the e200z446n3 and e200z760n3 have a
core manual; the other three are compared with AN4802 only.

### e200z446n3

| Item | In tree | Manual | Status |
| --- | --- | --- | --- |
| PVR | 0x8155_0000 | 0x8155 in [0:15] (Z4 p.2-12) | agrees |
| TLB1 | 16 entries, 1 KB-4 GB, IPROT, AVAIL, P2PSA | same (Z4 p.10-9 T10-5) | agrees |
| IVOR set | IVOR0-15, 32-34 | same (Z4 p.1-11 T1-2) | agrees |
| Vector format | IVPR[0:15], IVOR mask 0xFFF0 | IVPR[32:47]‖IVOR[48:59]‖0000 (Z4 p.1-11) | agrees |
| L1CFG0 | 0x0000_0000 | 0x8000_0000 (Z4 p.9-9 F9-6) | **differs** |
| L1CFG1 | 0x0858_0804 (2-way) | same (Z4 p.9-9 F9-7) | agrees |
| MSR mask | UCLE SPE WE CE EE PR FP ME FE0 DE FE1 IS DS RI | same set (Z4 T2-1) | agrees |
| SPE / EFPU | PPC_SPE, PPC_SPE_SINGLE, EFPU2 | SPE 1.1, EFPU2 (Z4 p.1-3) | agrees |
| Reset vector | board sets hreset_vector | p_rstbase[0:29]‖00 (Z4 T2-16) | agrees in method |

### e200z760n3

| Item | In tree | Manual | Status |
| --- | --- | --- | --- |
| PVR | 0x8163_0000 | 0x8163 in [0:15] (Z760 p.2-12) | agrees |
| TLB1 | 64 entries, 1 KB-4 GB | same (Z760 p.10-8 T10-5) | agrees |
| IVOR set | IVOR0-15, 32-34 (`register_BookE_sprs` mask 0x7_0000FFFF) | adds IVOR35, SPR 531, performance monitor (Z760 p.2-29 T2-15, p.7-43) | **differs: IVOR35 missing** |
| MSR[PMM] | not in mask | bit 29 PMM (Z760 p.2-11 T2-1) | **differs** |
| Performance monitor | no PMRs, no mfpmr/mtpmr support | PMGC0, PMLCa/b0-3, PMC0-3 and user copies (Z760 p.1-5; AN4341 p.3) | **missing** |
| L1CFG0 | 0 | 0x2858_1810 (Z760 F9-6) | **differs** |
| L1CFG1 | 0 | 0x0858_1810 (Z760 F9-7) | **differs** |
| L1FINV0 (SPR 1016) | not registered | listed RW S (Z760 p.2-29) | **missing** |
| SPE | PPC_SPE + PPC2_SPE2 | SPE 2.1 (Z760 p.6-1) | agrees |
| EFPU | EFPU2 | EFPU2 (Z760 p.5-1) | agrees |

### e200z4204n3 (no core manual; AN4802 only)

| Item | In tree | AN4802 | Status |
| --- | --- | --- | --- |
| Book E encodings | allowed (no PPC2_VLE_ONLY); comment cites AN4802 for "Book E + VLE" | Book E: No (p.4 T3) | **differs; the code comment misquotes AN4802** |
| Memory protection | BookE 2.06 MMU, 16-entry TLB1 (copied from z446n3) | MPU: No; MMU listed only for the e200z759n3 (p.6 T5) | **differs** (the chip RM decides; MPC5748G has a system-level SMPU) |
| Caches | L1CFG0 0, L1CFG1 = z446n3 4 KB I-cache | 8 KB I-cache, 4 KB D-cache (p.6 T5) | **differs** |
| SPE | not set; PPC_SPE_SINGLE + EFPU2 | GPR 32x32, no SP extension, scalar FP (p.4 T3) | agrees in substance (EFPU version not stated in AN4802) |
| PVR | 0x8154_0000 | not stated | placeholder (cpu-models.h says so) |

### e200z4251n3 (no core manual; AN4802 only)

| Item | In tree | AN4802 | Status |
| --- | --- | --- | --- |
| Book E | VLE only | No (p.4 T3) | agrees |
| Signal processing | LSP | LSP (p.4 T3) | agrees |
| FP | EFPU2 scalar | scalar (p.4 T3) | agrees |
| MPU | storage only, MMU_REAL | 24 entries (p.6 T5) | not implemented yet (plan Q4) |
| Caches | L1CFG0/1 = 0 ("probe on the board") | 8 KB I, 4 KB D (p.6 T5) | **differs** |
| Local memory | not modelled in the core | DTCM 64 KB, no ITCM (p.6 T5) | out of scope for the CPU model; note for the SoC |
| PVR | 0x8150_0000 | not stated | placeholder |

### e200z210n3 (no core manual; AN4802 only)

| Item | In tree | AN4802 | Status |
| --- | --- | --- | --- |
| Book E | VLE only | No (p.3 T3) | agrees |
| SPE / FP | none; MSR[FP] not in mask | none (p.3 T3) | agrees |
| Caches | none; but L1CSR0, L1CSR1, L1FINV1, L1CFG0/1 registered via `register_e200_common_sprs` | no I- or D-cache (p.6 T5) | **open**: whether those SPRs exist is not stated by AN4802 |
| IVOR SPRs, DEC, TB | none (fixed vectors from MPC5744PRM) | not stated | the vector scheme is from another chip's core; check MPC5748GRM |
| PVR | 0x8110_0000 | not stated | **suspect**: Type 0b010001 is the e200z3/e200z6 type code (Z3 p.2-10, Z6 p.2-10), not a z2 one |

### Common to all five

- `register_e200_common_sprs` gives every model DVC1-2, DBCR3-6,
  IAC3-8, DDAM, DEVENT, MCSRR0/1, MCAR, L1CSR0/1, L1FINV1. For the two
  documented cores this matches the manuals (section 2). For the
  e200z210n3 and e200z4204n3 it is not supported by any document on
  hand.
- `PIR` is RW in all five (spr_write_pir). That matches Z4 and Z760; it
  is the reverse of e200z0, e200z3 and e200z6, where PIR is read-only,
  if a model for those cores is added later.
- SVR reads 0 until a board supplies it; every manual says SVR is a SoC
  value (Z0 p.2-11, Z4 p.2-12), so 0 is a placeholder, not an error.

## 14. Most significant differences

1. e200z4204n3 is modelled with Book E encodings and a Book E MMU.
   AN4802, which the code cites, says Book E "No" and lists no MPU or
   MMU for this core. Guests could run non-VLE code or use tlbwe on a
   model of a core that, by the only document on hand, has neither.
2. e200z760n3 lacks IVOR35, MSR[PMM] and the performance monitor
   registers of Z760 and AN4341, and lacks L1FINV0.
3. L1CFG0/L1CFG1 are wrong or zero on every model where a document
   gives a value: z446n3 L1CFG0 (0x8000_0000), z760n3 (0x2858_1810 /
   0x0858_1810), z4204n3 and z4251n3 (8 KB I, 4 KB D per AN4802).
4. e200z210n3 PVR placeholder uses the e200z3/z6 Type code.
5. The z3 and z6 manuals give the same PVR[0:15] (0x8112); a model for
   either cannot tell them apart by PVR from the manuals alone (CF-03).

## Open items

| ID | Item | Status | Why |
| --- | --- | --- | --- |
| OI-01 | e200z3/e200z6 machine check save/restore pair | UNKNOWN | Interrupt chapters not read for this record |
| OI-02 | e200z759n3 full L1CFG0/1 values | UNKNOWN | Field reset bits not assembled |
| OI-03 | Instruction-level differences (string insns, cache ops, dcbz without D-cache) for z3/z446n3/z6/z759n3/z760n3 | NOT ASSESSED | Belongs to the instruction set matrix |
| OI-04 | Core manuals for e200z2xx, e200z42xx, e200z425, e200z7x0, e200z4256n3, e200z4d | BLOCKED | Not on hand; chip RM chapters only |
| OI-05 | e200z0 PVR Type/Version values | UNKNOWN | Z0 T2-3 gives fields, not values |
