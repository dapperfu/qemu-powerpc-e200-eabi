# Architecture matrix: MPC5674F, MPC5676R, MPC5777C

e200 fork only. Not an upstream QEMU document and not for qemu-devel
(`AGENTS.md`, `docs/devel/code-provenance.rst`).

Covers MCU-009 MPC5674F, MCU-010 MPC5676R and MCU-015 MPC5777C from
`plans/e200/baseline.md`. It settles baseline defect D-004 and records,
for each MCU, what the manuals on hand establish about the cores,
memory, interrupts, boot, clocks, DMA, debug and errata. Nothing here is
implemented by this record; the gap analysis compares it with the tree.

Status vocabulary is the baseline's. A cell that the manuals do not
settle says BLOCKED or UNKNOWN and why; those are collected in the last
section.

## Sources and citation form

Every file was checked against its SHA-256 in `reference-manifest.tsv`
before it was read (all 18 matched, submodule
`63955f216dd340eb79922fe90aad924810c35661`).

| doc_id | Rev | Date | Manifest disposition | Used for |
| --- | --- | --- | --- | --- |
| MPC5674FRM | 7 | 2015-02 | CONFLICTING (D-004) | MPC5674F, governs |
| MPC5674FRM | 6 | 2011-12-06 | SUPERSEDED | D-004 differences only |
| MPC5674F | 11 | 2021-10 | APPLICABLE | MPC5674F ordering, family |
| AN3903 | 0 | 2009-08 | APPLICABLE | Comparison only |
| AN4097 | 0 | 2010-04 | APPLICABLE | Init sequence |
| AN4513 | 0 | 2012-04 | APPLICABLE | ECC init |
| AN4175 | 1 | 2012-12 | APPLICABLE | Comparison only |
| AN3971 | 2 | 2015-02-17 | APPLICABLE | Board/electrical, core naming |
| MPC5676RRM | 5 | 2012-09 | APPLICABLE | MPC5676R, governs |
| MPC5777CRM | 8.1 | 2018-09 | APPLICABLE | MPC5777C, governs (RM Rev 8 + Addendum Rev 2) |
| MPC5777C | 15 | 2021-03 | APPLICABLE | MPC5777C ordering, features |
| MPC5777C_2N45H | 13 | 2025-06-06 | APPLICABLE | Errata, mask 2N45H |
| MPC5777C_3N45H | 13 | 2025-06-06 | APPLICABLE | Errata, mask 3N45H |
| e200z759n3CRM | 2 | 2015-01 | APPLICABLE | Core, MPC5676R and MPC5777C |
| e200z760RM | 2 | 2012-06 | APPLICABLE | Core, MPC5674F |
| AN4341 | 1 | 2011-08 | APPLICABLE | PMU, core naming |
| AN4756 | 0 | 2013-10 | APPLICABLE | eTPU2 timing modes |
| AN4088 | 0 | 2010-10 | APPLICABLE | Nexus classes |

A citation reads `doc_id rRev (date) p.N §x/Table y`, where p.N is the
printed page. The printed pages of MPC5777CRM restart in the addendum
and in the RM proper, so its citations also give the PDF page
(`[PDF n]`) and say `Add.` for the addendum. In the RM proper the
printed page is the PDF page minus 18; in the addendum, minus 1.
Application notes, data sheets and errata print the PDF page number.
e200z759n3CRM prints the PDF page plus 2.

Short forms used in the tables below, each standing for the full
citation prefix:

| Short | Means |
| --- | --- |
| 74F-RM7 | MPC5674FRM r7 (2015-02) |
| 74F-RM6 | MPC5674FRM r6 (2011-12-06) |
| 74F-DS | MPC5674F r11 (2021-10) |
| 76R-RM | MPC5676RRM r5 (2012-09) |
| 77C-RM | MPC5777CRM r8.1 (2018-09) |
| 77C-DS | MPC5777C r15 (2021-03) |
| 2N45H | MPC5777C_2N45H r13 (2025-06-06) |
| 3N45H | MPC5777C_3N45H r13 (2025-06-06) |
| z759 | e200z759n3CRM r2 (2015-01) |
| z760 | e200z760RM r2 (2012-06) |
| AN3903, AN4097, AN4175, AN3971, AN4341, AN4513, AN4756, AN4088 | that note, at the revision and date in the table above |

## D-004: the MPC5674F core name

### What each document says

MPC5674FRM Rev 6 names the core e200z759n3 in eight places, all in the
core and NDI chapters:

| 74F-RM6 page [PDF] | Text |
| --- | --- |
| p.12-4 [403], p.12-12 [411] | "refer to z759n3 Core Reference Manual" |
| p.12-16 [415] | MAS1 footnote, "as described in the e200z759n3" |
| p.12-18 [417] | "guarded attribute as described in the e200z759n3 reference" |
| p.12-20 [419] | exceptions, "see z759n3 Core Reference" |
| p.12-43 [442] | Performance Monitor, "see z759n3 Core Reference Manual" |
| p.30-10 [1330] | NDI, "Debug Support section in the z759n3 Core Reference Manual" |
| p.A-9 [1444] | revision history of an earlier revision quoting the same NDI text |

Rev 7 has the same eight places, and in each one where the text is a
live reference it now reads z760n3 (74F-RM7 p.12-4, 12-12, 12-16,
12-18, 12-20, 12-43, 30-10). Its revision history says why:

- 74F-RM7 p.A-1 §A.1 Table A-1, row "e200z7 Core": "Updated the
  occurrences of z759n3 core to z760n3 core."
- 74F-RM7 p.A-2 §A.1 Table A-1, row "NDI": the same.
- 74F-RM7 p.A-10 [1436] keeps the old Rev 3-to-4 history entry with the
  z759n3 text; it is a quotation of history, not a statement about the
  part.

Neither revision gives the full core name anywhere else; elsewhere both
say "e200z7". A word-level comparison of the core chapter (Rev 6 PDF
401-445 against Rev 7 PDF 399-443) found no difference beyond the
name and page layout, and Table A-1 lists no other change to that
chapter.

### What the content of the chapter says

Both revisions describe the same core, and that core is the e200z760n3
of the core manuals, not the e200z759n3:

| Property | MPC5674FRM (Rev 6 and Rev 7) | e200z760RM | e200z759n3CRM |
| --- | --- | --- | --- |
| TLB | 64-entry fully associative (74F-RM6 and 74F-RM7 p.12-12; 74F-RM7 p.1-9 §1.2.6.1; Table 1-1 p.1-1) | 64-entry (z760 p.1-3 §1.1) | 32-entry (z759 p.24 §1.1.1, p.559 §10) |
| SIMD APU | SPE2 (74F-RM6 and 74F-RM7 p.1-5 §1.2.4, p.1-9 §1.2.6.1, p.12-1) | SPE version 2.1 (z760 p.6-1 §6) | SPE 1.1 (z759 p.24 §1.1.1, p.261 §6) |
| PVR[12:15] | not given | 0b0011 for e200z760n3 (z760 p.2-12 Table 2-3) | 0b1001 for e200z759n3 (z759 p.40 Table 4) |

The other documents agree:

- AN4175 p.3 Table 1: core "e200z760" for MPC5674F, "e200z759" for
  MPC5676R; p.4 §4: "two e200z759 cores, instead of the single
  e200z760 core used on the MPC5674F", the e200z759 having 32 TLB
  entries per core instead of 64 and SPE 1.1 "instead of the SPE
  version 2 supported by MPC5674F".
- AN3971 p.1 §1: "The MPC567xF is a single e200z760 core based MCU";
  p.72 lists e200z760RM as the core manual.
- AN3903 p.5 §4: the MPC5674F core has 64 MMU entries and the SPE2
  instruction set. It says "e200z7" only.
- AN4341 p.1 and p.9 (e200z760n3 PMU note, filed for MPC5674F in the
  manifest) cites e200z760RM.
- AN4088 p.4 Table 1 footnote 1: "both the e200z759 and the e200z760
  are referred to as e200z7"; it does not assign either to a part.
- 74F-DS p.1 and p.5 say "e200z7" and SPE2 only.

### Disposition

**e200z760n3 applies to MPC5674F. The e200z759n3 name in Rev 6 is an
editorial error that Rev 7 corrected; it does not describe different
silicon.** Reasons:

1. Rev 7 records the rename as a correction (Table A-1), not as a
   product change, and changes nothing else in the core chapter.
2. Rev 6 itself describes a 64-entry TLB and SPE2, which is the
   e200z760n3 feature set and contradicts the e200z759n3 manual
   (32 entries, SPE 1.1).
3. AN4175, AN3971 and AN4341 name e200z760 for MPC5674F and e200z759
   for MPC5676R, with the feature differences that follow from that.

No document ties a core name to a silicon revision or mask. The data
sheet lists silicon revisions F3 (ATMC, "Rev 3") and K0 (TSMC,
"Rev 0") and fab code A (74F-DS p.3 Figure 1, Table 1; p.4 Table 1).
Nothing says any of them carries an e200z759n3, so the disposition is
taken to hold for all of them; it is not confirmed per revision. The
PVR value of real MPC5674F silicon is not in any document on hand
(the RM does not print it), so PVR[12:15] = 0b0011 on hardware is
UNKNOWN until read from a board.

Consequences for later work, not made by this commit: the manifest row
for MPC5674FRM Rev 7 can move from CONFLICTING to APPLICABLE, and the
baseline's D-004 can be closed by reference to this file; the
e200z759n3CRM row lists "MPC5674F (Rev 6)" among its MCUs, which this
disposition does not support. Each is its own commit.

## MCU-009 MPC5674F

Governing manual: MPC5674FRM Rev 7. Single core; MPC5673F is a
sibling covered by the same data sheet and is out of scope.

| Item | Value | Citation |
| --- | --- | --- |
| Core | e200z760n3, one | D-004 above; 74F-RM7 p.1-1 Table 1-1; AN4175 p.3 Table 1 |
| Cores / independent / lockstep | 1 / 1 / none | 74F-RM7 p.1-4 Figure 1-1; AN4175 p.3 Table 1 |
| Max core clock | 264 MHz; platform and peripherals typically half | 74F-RM7 p.1-4 §1.2.1; 74F-DS p.3 Table 1 (270 MHz with +2% FM) |
| ISA | Power Architecture Book E, 32-bit, 64-bit GPRs | 74F-RM7 p.1-9 §1.2.6.1 |
| VLE | yes; BAM sets VLE on TLB 1-3 when RCHW[VLE]=1 | 74F-RM7 p.1-9 §1.2.6.1; p.8-8 §8.5.4 |
| SPE | SPE2 (chip RM); "version 2.1" in the core manual | 74F-RM7 p.1-9 §1.2.6.1; z760 p.6-1 §6 |
| EFPU | EFPU2 | z760 p.xl [PDF 39] About This Book |
| Hardware FP (Book E FPU) | not stated in 74F-RM7; z760 core overview UNKNOWN | see BLOCKED/UNKNOWN |
| MMU | 64-entry fully associative TLB, 23 page sizes | 74F-RM7 p.12-12; z760 p.1-3 |
| MPU | yes (crossbar MPU), off by default | 74F-RM7 p.1-10 §1.2.6.2; AN3903 p.5 §5.1 |
| Caches | 16 KB I + 16 KB D, 4-way, 32-byte line, VIPT, error detection | 74F-RM7 p.12-4 §12.3.1; p.1-9 §1.2.6.1 |
| PVR | upper half 0x8163 by the core manual fields (MANID 0b1000, Type 0b010110, Version 0b0011); lower half from SoC inputs, not documented | z760 p.2-11 Figure 2-7, p.2-12 Table 2-3 |
| SVR | not documented in 74F-RM7 | UNKNOWN |
| PIR | not documented in 74F-RM7 | UNKNOWN |
| SIU_MIDR | PARTNUM 0x5674; PKG 0b0110 (416) / 0b1110 (516); MASKNUM major/minor 0 "initial mask" | 74F-RM7 p.6-11 Figure 6-2, Table 6-6 |
| JTAG / Nexus DID | reset 0x0827_401D, PIN 0x274, design centre 0x20 | 74F-RM7 p.30-15 table, p.30-17 Figure 30-3, Table 30-10 |
| Endianness | per page, MAS2[E]: big-endian or true little-endian; BAM maps all its pages big-endian | 74F-RM7 p.12-18; p.8-4 Table 8-2 |
| Physical address space | 32-bit | 74F-RM7 p.1-10 §1.2.6.2 |
| Flash | 4 MB at 0x0000_0000; shadow B 0x00EF_C000, shadow A 0x00FF_C000; emulation remap 0x0100_0000-0x1FFF_FFFF | 74F-RM7 p.1-6/1-7 Table 1-2 |
| SRAM | 256 KB at 0x4000_0000; first 32 KB standby (0x4000_0000-0x4000_7FFF) | 74F-RM7 p.1-7 Table 1-2; p.1-5 §1.2.4 |
| SRAM ECC init | 64-bit writes to all SRAM after POR before reads | AN4513 p.2 §3.1 |
| External bus | 0x2000_0000-0x3FFF_FFFF; EBI on 516 BGA only | 74F-RM7 p.1-7 Table 1-2; p.1-3 Table 1-1 note 2 |
| Crossbar | masters: core I (0), core D (1), Nexus (8), eDMA_A (4), eDMA_B (5), FlexRay (6); slaves flash 0, EBI 1, SRAM 2, PBRIDGE_A 6, PBRIDGE_B 7 | 74F-RM7 p.1-10 Table 1-3 |
| INTC | 16 priorities, SW and HW vector mode (INTC_MCR[HVEN]); 9-bit vector; 8 software IRQs. Count conflicts, see below | 74F-RM7 p.9-1 to 9-5 §9.1 |
| INTC size | 480 entries: 410 peripheral, 8 software, 62 reserved; vector N = 479 | 74F-RM7 p.9-1 note 1, p.9-4 |
| NMI / critical | from one pin via SIU edge logic | 74F-RM7 p.1-9 §1.2.6.1 |
| Reset vector | 0xFFFF_FFFC (in BAM); BAM exits via 0xFFFF_FFF8 | 74F-RM7 p.8-2 §8.4, Table 8-1 |
| Boot modes | BOOTCFG[1:0]: 00 internal flash, 01 serial (eSCI/FlexCAN), 10 EBI non-muxed, 11 EBI muxed | 74F-RM7 p.8-3 Figure 8-1, p.8-5 Table 8-3 |
| BAM MMU setup | TLB0 0xFFF0_0000 1 MB; TLB1 flash 16 MB; TLB2 EBI 0x2000_0000 to phys 0, 16 MB; TLB3 SRAM 256 KB; TLB4 0xC3F0_0000 1 MB | 74F-RM7 p.8-4 Table 8-2 |
| RCHW | halfword: bit 4 SWT, 5 WTE, 6 PS0, 7 VLE, 8-15 BOOTID 0x5A; start address in next word | 74F-RM7 p.8-6 Figure 8-4, p.8-7 Table 8-4 |
| RCHW locations | 0x0000_0000, 0x0000_4000, 0x0001_0000, 0x0001_C000, 0x0002_0000, 0x0003_0000 | 74F-RM7 p.8-8 Table 8-6 |
| Censorship | censorship word 0x00FF_FDE0, serial boot control 0x00FF_FDE2 (0x55AA = uncensored / flash password); flash password 0x00FF_FDD8; public password 0xFEED_FACE_CAFE_BEEF | 74F-RM7 p.8-5 Table 8-3, Figure 8-2; p.8-6 Figure 8-3 |
| Clocks | FMPLL, crystal 8-40 MHz in two ranges, FM, loss-of-lock reset/IRQ, self-clocked mode | 74F-RM7 p.1-12 §1.2.6.5 |
| Low power | Stop and Slow modes | 74F-RM7 p.1-5 §1.2.2 |
| eDMA | two eDMA2: eDMA_A 64 ch at 0xFFF4_4000, eDMA_B 32 ch at 0xFFF5_4000 | 74F-RM7 p.1-10 §1.2.6.3; p.1-8 Table 1-2 |
| Debug | Nexus Class 3+ (NZ7C3), JTAG IEEE 1149.1; standard cited as IEEE-ISTO 5001-2011 (RM) and 5001-2003/2008 (DS) | 74F-RM7 p.1-6 §1.2.4, p.1-9; 74F-DS p.1; AN4088 p.4 Table 1 |
| Silicon revisions | F3 (ATMC, Rev 3), K0 (TSMC, Rev 0), A (ATMC or TSMC); mask set codes not given | 74F-DS p.3 Figure 1, Table 1; p.4 Table 1 |
| Errata | no MPC5674F errata document on hand | BLOCKED |

### MPC5674F peripheral base addresses

All from 74F-RM7 p.1-6 to p.1-9 Table 1-2. Each block is 16 KB unless
the range says otherwise.

| Block | Base | Block | Base |
| --- | --- | --- | --- |
| PBRIDGE_A regs | 0xC3F0_0000 | PBRIDGE_B regs | 0xFFF0_0000 |
| FMPLL | 0xC3F8_0000 | XBAR | 0xFFF0_4000 |
| EBI config | 0xC3F8_4000 | MPU | 0xFFF1_0000 |
| Flash A config | 0xC3F8_8000 | SWT | 0xFFF3_8000 |
| Flash B config | 0xC3F8_C000 | STM | 0xFFF3_C000 |
| SIU | 0xC3F9_0000 | ECSM | 0xFFF4_0000 |
| eMIOS | 0xC3FA_0000 | eDMA_A | 0xFFF4_4000 |
| PMC | 0xC3FB_C000 | INTC | 0xFFF4_8000 |
| eTPU regs | 0xC3FC_0000 | eDMA_B | 0xFFF5_4000 |
| eTPU PRAM / mirror | 0xC3FC_8000 / 0xC3FC_C000 (6 KB) | eQADC_A / _B | 0xFFF8_0000 / 0xFFF8_4000 |
| eTPU code RAM | 0xC3FD_0000 (24 KB) | DECFIL A-H | 0xFFF8_8000 + n x 0x800 |
| PIT/RTI | 0xC3FF_0000 | DSPI_A-D | 0xFFF9_0000 + n x 0x4000 |
| SIM (temp sensor, UID) | 0xFFFE_C000 | eSCI_A-C | 0xFFFB_0000 + n x 0x4000 |
| FlexRay | 0xFFFE_0000 | FlexCAN_A-D | 0xFFFC_0000 + n x 0x4000 |
| BAM | 0xFFFF_C000 | | |

Table 1-2 prints the end of the eSCI_C-following reserved range as
"0xFFFB_C0000" (nine digits); a typo, read as 0xFFFB_C000.

## MCU-010 MPC5676R

Governing manual: MPC5676RRM Rev 5. No data sheet and no errata for
this part are on hand.

| Item | Value | Citation |
| --- | --- | --- |
| Core | e200z759n3, two identical | 76R-RM p.10-1 §10.1 and its references to "e200z759n3" (p.10-4, 10-22, 10-24); AN4175 p.4 §4; AN3971 p.1 |
| Cores / independent / lockstep | 2 / 2 / none; "two symmetrical cores", caches and MMU per core, everything else shared | 76R-RM p.1-2 Table 1-1, note 1 p.1-3; p.10-1 §10.1 |
| Max core clock | 184 MHz (AN3971 p.1 says 180 MHz nominal) | 76R-RM p.1-5 §1.4; AN4175 p.4 §4 |
| ISA | Book E, 64-bit GPRs; Book E FP trapped for emulation | 76R-RM p.10-1 §10.1 |
| VLE | yes, both cores; SIU_RSTVECn[VLE] picks VLE at the reset vector | 76R-RM p.10-1; p.3-82/3-83 Tables 3-52, 3-53 |
| SPE | SPE 1.1 | AN4175 p.4 §4; z759 p.24 §1.1.1 |
| EFPU | EFPU2 | 76R-RM p.10-1 §10.1; z759 p.23 |
| MMU | 32-entry TLB per core | 76R-RM p.1-2 Table 1-1; AN4175 p.3 Table 1; z759 p.559 |
| MMU tool control | SIU_C0PID/SIU_C1PID let a tool change PID mapping | 76R-RM p.3-83 §3.2.1.33 |
| MPU | yes | 76R-RM p.1-2 Table 1-1 |
| Caches | 16 KB I + 16 KB D per core; I-cache ECC; hardware coherency (CCU) incl. Nexus and DMA writes | 76R-RM p.1-1 Table 1-1, p.10-11 §10.3.3; AN4175 p.5 §4 |
| PVR | upper half 0x8169 by core manual fields (Version 0b1001); lower half from SoC, not documented | z759 p.40 Figure 7, Table 4 |
| PIR | core 0 = 0, core 1 = 1 at reset, writable | 76R-RM p.10-3 Table 10-1 |
| SVR | not documented in 76R-RM | UNKNOWN |
| SIU_MIDR | PARTNUM 0x5676; PKG 0b0110 / 0b1110; mask fields 0 "initial mask" | 76R-RM p.3-7 Figure 3-2, p.3-8 Table 3-5 |
| JTAG DID | PIN 0x276, design centre 0x20, MIC 0xE | 76R-RM p.13-6 |
| Endianness | per page, MAS2[E]; BAM pages big-endian | 76R-RM p.10-24; p.6-4 Table 6-2 |
| Flash | 6 MB at 0x0000_0000; shadow B 0x00EF_C000, A 0x00FF_C000; two XBAR slave ports, port 0 core 0 only, port 3 all other masters | 76R-RM p.1-7 Table 1-2; p.11-2 XBAR table; AN4175 p.4 §3.2 |
| SRAM | 384 KB at 0x4000_0000: 48 KB standby 0x4000_0000-0x4000_BFFF, 336 KB 0x4000_C000-0x4005_FFFF; BAM maps only 256 KB | 76R-RM p.1-7 Table 1-2; p.6-4 Table 6-2; AN4175 p.3 §3.1 |
| External bus | 0x2000_0000-0x3FFF_FFFF, not on 416 PBGA | 76R-RM p.1-7 Table 1-2; p.1-3 note 2 |
| Crossbar | masters: core0 I 0, core0 D 1, core1 I 2, core1 D 3, eDMA_A 4, eDMA_B 5, FlexRay 6, reserved 7 | 76R-RM p.11-2 |
| INTC | one INTC, two independent arbitration/vector/ack sets, one per core; each source steerable to core 0, core 1 or both; default all to core 0; HVEN per core (INTC_MCR[HVEN_PRCn]); 16 priorities; 8 software IRQs usable as inter-core interrupts | 76R-RM p.27-1 to 27-3 §27.1 |
| INTC size | "316 interrupt requests" in §27.1; Table 1-1 says 500 sources; AN4175 says 467 vectors | 76R-RM p.27-1; p.1-2 Table 1-1; AN4175 p.3 Table 1 (conflict) |
| Semaphores | 16 hardware gates, two processors, lock by single write, per-core notification interrupt | 76R-RM p.32-1 to 32-3 §32.1; p.1-2 Table 1-1 |
| Development trigger semaphores | DTS, 32 | 76R-RM p.1-3 Table 1-1; p.1-8 Table 1-2 |
| Watchdogs | SWT_A for core 0, SWT_B for core 1 | 76R-RM p.33-1 §33 |
| Boot core | core 0 only; runs the BAM | 76R-RM p.6-1 §6.1 |
| Reset vectors | SIU_RSTVEC0 (SIU+0x9AC) and SIU_RSTVEC1 (+0x9B0), both 0xFFFF_FFFC at POR; TLB0 EPN/RPN loaded from RSTVEC[0:21], 4 KB | 76R-RM p.3-82, 3-83 §3.2.1.32 |
| Secondary-core release | core 1 halt (SIU_HLT bit 1) and RSTVEC1[RST] asserted after any reset; core 1 runs when software negates them; setting both cores' RST causes a system reset | 76R-RM p.3-82 §3.2.1.32; p.3-79 Table 3-50 |
| Boot modes, censorship, passwords | as MPC5674F (same BOOTCFG table, censorship word 0x00FF_FDE0/E2, flash password 0x00FF_FDD8, public password) | 76R-RM p.6-5 Table 6-3, p.6-6 |
| BAM MMU setup | same five entries as MPC5674F (SRAM 256 KB) | 76R-RM p.6-4 Table 6-2 |
| RCHW locations | searched in order 0x0002_0000, 0x0003_0000, 0x0000_0000, 0x0000_4000, 0x0001_0000, 0x0001_C000 | 76R-RM p.6-8 Table 6-5 |
| Clocks | XOSC, 16 MHz IRC (system clock at reset), FMPLL, separate clock trees per core | 76R-RM p.7-1 §7.1, §7.2 |
| eDMA | two eDMA2, 64 channels each | 76R-RM p.1-6 §1.7; AN4175 p.3 Table 1 |
| Debug | NZ7C3 per core, eDMA Nexus, NDEDI; IEEE-ISTO 5001-2003 class 3 with some 2010 support; Nexus3 buffer four times the MPC5674F's | 76R-RM p.13-15; p.1-6; AN4175 p.5 §4 |
| Self test | STCU, user LBIST per core | 76R-RM p.1-3 Table 1-1; AN4175 p.4-5 §4 |
| Mask sets, errata | no data sheet or errata on hand | BLOCKED |

### MPC5676R peripheral base addresses

From 76R-RM p.1-7 to p.1-10 Table 1-2.

| Block | Base | Block | Base |
| --- | --- | --- | --- |
| eTPU2_C regs | 0xC3E2_0000 | CRCX3 | 0xFFE6_8000 |
| eTPU2_C PRAM / mirror | 0xC3E2_8000 / 0xC3E2_C000 (3 KB) | XBAR | 0xFFF0_4000 |
| eTPU2_C code RAM | 0xC3E3_0000 (12 KB) | MPU | 0xFFF1_0000 |
| PLL | 0xC3F8_0000 | Semaphores | 0xFFF2_4000 |
| EBI config | 0xC3F8_4000 | SWT_B / SWT_A | 0xFFF3_4000 / 0xFFF3_8000 |
| Flash config | 0xC3F8_8000 (32 KB) | STM | 0xFFF3_C000 |
| SIU / SIU_B | 0xC3F9_0000 / 0xC3F9_8000 | ECSM | 0xFFF4_0000 |
| DTS | 0xC3F9_C000 | eDMA_A / eDMA_B | 0xFFF4_4000 / 0xFFF5_4000 |
| eMIOS_A | 0xC3FA_0000 | INTC | 0xFFF4_8000 |
| PMC | 0xC3FB_C000 | CCU | 0xFFF5_0000 |
| eTPU2_AB regs | 0xC3FC_0000 | eQADC_A / _B | 0xFFF8_0000 / 0xFFF8_4000 |
| eTPU2_AB PRAM / mirror | 0xC3FC_8000 / 0xC3FC_C000 (6 KB) | DECFIL A-L | 0xFFF8_8000 + n x 0x800 |
| eTPU2_AB code RAM | 0xC3FD_0000 (24 KB) | DSPI_A-E | 0xFFF9_0000 + n x 0x4000 |
| PIT/RTI | 0xC3FF_0000 | SCI_A-C | 0xFFFB_0000 + n x 0x4000 |
| STCU | 0xC3FF_4000 | FlexCAN_A-D | 0xFFFC_0000 + n x 0x4000 |
| SIM | 0xFFFE_C000 | FlexRay | 0xFFFE_0000 |
| BAM | 0xFFFF_C000 | | |

Table 1-2 marks 0xC3F0_0000 and 0xFFF0_0000 "Reserved" where the
MPC5674F map has the PBRIDGE registers. Whether the bridges' registers
are there is UNKNOWN from Table 1-2; chapter 30 (PBRIDGE) would settle
it and was not read for this record.

## MCU-015 MPC5777C

Governing manual: MPC5777CRM 8.1, the set of RM Rev 8 (11/2016) and
Addendum Rev 2 (09/2018). The addendum's memory map (Add. Table 2-1)
replaces the RM's Table 4-1 and is the one cited.

| Item | Value | Citation |
| --- | --- | --- |
| Cores | Core0 e200z759n3 "main boot computational core"; Core1 e200z759n3; checker e200z758 in delayed lockstep with Core1 | 77C-RM p.169 [PDF 187] §6.1 Table 6-1 |
| Cores / independent / lockstep | 3 physical / 2 programmable / checker shadows Core1 only. The checker is not a programmable CPU and must not be modelled as one | 77C-RM p.169-170 §6.1-6.3; p.90 Table 2-1 ("2 + 1 lockstep core") |
| Checker core | no I/D cache, no Nexus 3+, otherwise as e200z759n3; enabled by LOCKSTEP_EN in the Miscellaneous DCF record, needs a reset to change; status in SIU_LOCKSTEP; RCCU checks disabled with it | 77C-RM p.169-170 §6.3 [PDF 187-188]; p.2749 [PDF 2767] §50.2; p.337-338 [PDF 355-356] |
| Max core clock | 264 MHz parts; 300 MHz parts per addendum. The DS ordering code says "4 = 2 x 306 MHz" | 77C-RM Add. p.14-15 [PDF 15-16] Tables 2-4, 2-5; 77C-DS p.86 Figure 49 (conflict) |
| ISA | Book E, VLE, SPE 1.1 on the two computational cores, single-precision FP | 77C-RM p.94 [PDF 112] §2.2.4; 77C-DS p.3 §1.1; z759 p.24 |
| EFPU | EFPU2 | z759 p.23, p.143 §5 |
| MMU | 32 entries per core | 77C-RM p.90 [PDF 108] Table 2-1; z759 p.559 |
| MMU tool control | yes | 77C-RM p.90 Table 2-1 |
| MPU | MPU_0 at 0xFFF0_C000, MPU_1 at 0xFFF1_0000 | 77C-RM Add. p.10 [PDF 11] Table 2-1 |
| Caches | 16 KB I + 16 KB D per computational core; PCU keeps them coherent (needs MMU M and W bits, DMA_GPORn per channel, PCU_CESR[ENB]) | 77C-RM p.94 §2.2.4; p.171 [PDF 189] §7.1 |
| PVR | upper half 0x8169 by core manual fields; lower half not documented | z759 p.40 Table 4 |
| PIR | used to tell cores apart; reset values for this chip not tabulated in the chapters read | 77C-RM p.531 [PDF 549] (SEMA4 text); UNKNOWN |
| SVR | not documented in the chapters read | UNKNOWN |
| SIU_MIDR | PARTNUM 0x5777; PKG 0110 (416) / 1110 (516) / 1100 (552); mask: 1N45H major 0 minor 1, 2N45H 0/2, 3N45H 1/0 | 77C-RM p.236-237 [PDF 254-255] §8.2.1 |
| JTAG ID | 2N45H 0x0837_701D, 3N45H 0x1837_701D | 2N45H p.1 Table 1; 3N45H p.1 Table 1 |
| Endianness | per page, MAS2[E]; BAM pages big-endian | z759 p.577; 77C-RM p.2755 [PDF 2773] Table 51-2 |
| Flash | low/mid 256 KB at 0x0000_0000 (4 x 64 KB), UTEST 16 KB at 0x0040_0000, high 2 x 16 KB at 0x0060_0000 (CSE), large 8 MB at 0x0080_0000 (32 x 256 KB); emulation remap 0x1000_0000-0x1FFF_FFFF | 77C-RM Add. p.7, p.11-12 [PDF 8, 12-13] Tables 2-1, 2-2 |
| UTEST | UID at 0x0040_00A0, DCF records from 0x0040_0300, life-cycle slots 0x0040_0200-0x0040_024F, speed indicator 0x0040_00E0 | 77C-RM Add. p.13-14 [PDF 14-15] Table 2-3 |
| SRAM | 512 KB: standby 64 KB 0x4000_0000 and 192 KB 0x4001_0000 on XBAR slave 2; 256 KB 0x4004_0000 on slave 4 | 77C-RM Add. p.8 [PDF 9] Table 2-1 |
| External bus | 0x2000_0000-0x3FFF_FFFF; 516 package | 77C-RM Add. p.7 Table 2-1; p.93 §2.2.3 |
| INTC | dual-processor INTC, per-CPU arbitration/vector/ack, any source to Core0, Core1 or both, software-settable IRQs for inter-core interrupts; HVEN per core | 77C-RM p.557-558 [PDF 575-576] §15.1 |
| INTC size | vectors 0-511 in Table 4-4; "500+ sources" in Table 2-1; block diagram still shows "316 x" | 77C-RM p.118-140 [PDF 136-158] Table 4-4; p.91 Table 2-1; p.559 [PDF 577] Figure 15-1 |
| Semaphores | SEMA4, 16 gates, at 0xFFF2_4000 | 77C-RM p.501 [PDF 519] §13.1; Add. p.10 Table 2-1 |
| DTS | 32 | 77C-RM p.91 Table 2-1 |
| Watchdogs | SWT_A, SWT_B; SWT_A can drive Core0 NMI or critical (SIU NMISEL0) | 77C-RM p.1351 [PDF 1369] §34.1; p.245 [PDF 263] |
| Boot core | Core0 only; CSE runs secure boot in parallel | 77C-RM p.2751-2752 [PDF 2769-2770] §51.1, §51.3.2; p.2738 [PDF 2756] §50 |
| Reset vectors | SIU_RSTVEC0 (SIU+0x9AC) reset 0xFFFF_FFFC; SIU_RSTVEC1 (+0x9B0) reset 0xFFFF_FFFE (RST set) | 77C-RM p.221 [PDF 239] SIU map; p.324-325 [PDF 342-343] §8.2.40-41 |
| Secondary-core release | Core1 and checker held in reset; Core0 software writes RSTVEC1 and negates SIU_HLT1[CORE1] or RSTVEC1[RST] (either is enough) | 77C-RM p.325-326 [PDF 343-344] §8.2.41; p.2738 [PDF 2756] |
| Boot modes | BOOTCFG 00 internal, 01 serial, 10 EBI non-muxed, 11 EBI muxed; BOOTCFG from pins, DCF record or fixed 00 depending on life cycle and legacy mode; serial/EBI not available "In Field" | 77C-RM p.2755-2756 [PDF 2773-2774] Tables 51-3, 51-4 |
| BAM MMU setup | TLB0 0xFFE0_0000 2 MB; TLB1 flash 16 MB; TLB2 EBI 0x2000_0000 to phys 0; TLB3 SRAM 512 KB; TLB4 0xC3E0_0000 2 MB | 77C-RM p.2755 [PDF 2773] Table 51-2 |
| RCHW | same layout as MPC5674F; SWT timeout counted on IRC; locations by priority 0x0080_0000, 0x0002_0000, 0x0003_0000, 0x0000_0000, 0x0001_0000 | 77C-RM p.2757-2758 [PDF 2775-2776] Tables 51-5, 51-6 |
| Censorship | no censorship word; flash access governed by PASS and life cycle; serial boot always uses the public password 0xFEED_FACE_CAFE_BEEF | 77C-RM p.2756 [PDF 2774] |
| Clocks | two PLLs: PLL1 (FM) for system clock, PLL0 (non-FM) for peripheral protocol clocks; references XOSC, external, 16 MHz IRC; both domains on IRC out of reset; PCS for gradual switching; CMU_0-8 | 77C-RM p.791-792 [PDF 809-810] §19.1 |
| eDMA | eDMA_A and eDMA_B, 64 channels each | 77C-RM p.603 [PDF 621] §16.1 |
| Debug | NZ7C3 for Core0 and Core1, NDEDI/NSEDI, NXDM per eDMA, NXSI; JTAG 1149.1 and 1149.7; CSE not traceable | 77C-RM p.2905 [PDF 2923] Table 58-1; p.95 §2.2.4 |
| Safety | FCCU, STCU2, XBIC, EIM/ERM, end-to-end ECC | 77C-RM p.94-95 §2.2.4 |
| Mask sets | 1N45H, 2N45H, 3N45H by SIU_MIDR; errata on hand for 2N45H and 3N45H only | 77C-RM p.236; manifest |

### MPC5777C errata by mask

Errata that touch the cores, the instruction set, INTC, eDMA, timers
(STM, PIT, SWT, eTPU, eMIOS), lockstep, the crossbar or boot. Title as
in each document's Table 3; page is where the erratum is described.
"Both" means listed in both errata documents. Not listed: analogue,
pad, PMC, communication peripherals, SDADC, PSI5, SENT, M_CAN, FCCU,
PASS and the other modules outside this record's scope; the two
documents list 155 (2N45H) and 137 (3N45H) entries in all.

| Erratum | Masks | 2N45H p. | 3N45H p. | Title (abridged) |
| --- | --- | --- | --- | --- |
| ERR050782 | both | 78 | 67 | e200: Time Base TBU wrong during TBL rollover |
| ERR008195 | both | 31 | 26 | INTC: hardware vector mode wrong with FMPERDIV divide-by-4 or -8 (multiple requests for one event; SW vector mode not affected) |
| ERR010714 | both | 63 | 52 | Lockstep errors (FCCU NCF 10/11) must be ignored when debugging Core1 in lockstep |
| ERR009856 | both | 53 | 44 | SWT keeps running in debug when one core is single-stepped and the other halted |
| ERR010025 | both | 56 | 45 | SWT: system clock must be IRC before changing SWT clock select |
| ERR052226 | both | 79 | 69 | SWT: toggling enable may cause unexpected timeout |
| ERR011321 | both | 71 | 60 | PIT_RTI: false RTI interrupt on re-enable |
| ERR050130 | both | 76 | 65 | PIT: LMTR64H transiently wrong in lifetimer mode |
| ERR009125 | 2N45H only | 42 | — | Pending read optimisation can cause incorrect XBAR operation |
| ERR010109 | 3N45H only | — | 45 | Enabling pending read optimisation (off by default) can cause incorrect XBAR operation (masters incl. Core0/1 and eDMA_A/B) |
| ERR009332 | both | 44 | 35 | PCM optimisation bits degrade performance |
| ERR009637 | 2N45H only | 48 | — | Device may halt after BAM exit on uncorrectable ECC in first word of flash block 0 |
| ERR009877 | 2N45H only | 54 | — | More than 104 DCF records breaks the device |
| ERR009784 | both | 51 | 42 | Reset escalation count one short when set by UTEST DCF |
| ERR007422 | both | 20 | 18 | FLASH: pipeline should not be enabled |
| ERR010963 | both | 66 | 56 | Flash accesses may be corrupted between 33 and 75 MHz |
| ERR005642 | both | 12 | 10 | ETPU2: forced instructions via debug have limits |
| ERR008252 | both | 32 | 27 | eTPU: EAC TPR write may fail |
| ERR009090 | both | 40 | 33 | eTPU: angle counter wrong in some conditions |
| ERR009338 | both | 44 | 36 | eTPU: time base counters may fail to export |
| ERR009809 | both | 53 | 43 | eTPU: MDU overflow/carry flags may be wrong |
| ERR008368 | both | 36 | 30 | REACM2: eTPU_C clock does not halt with REACM2 MDIS |
| ERR009978 | both | 55 | 44 | eMIOS: flag on GPIO to MCB transition |
| ERR011235, ERR011293, ERR011294, ERR011295, ERR050575 | both | 69-70, 77 | 59-60, 67 | eMIOS: OPWMB/OPWMCB/OPWFMB/MCB counter and reload faults |
| ERR007120 | both | 15 | 13 | NZxC3: DQTAG variable length in DQM message |
| ERR010610 | both | 61 | 51 | NPC: core cannot be halted if NPC not enabled entering debug |
| ERR010737 | both | 63 | 53 | Nexus program trace sync sometimes missing after overflow |
| ERR007236, ERR008310, ERR008730 | both | 18, 33, 38 | 16, 27, 32 | XBIC: false alarms and wrong or missed fault records |

No erratum in either document names eDMA, SEMA4, PCU, the MMU, the
caches, SPE or VLE in its title. The documents also list the chips
MPC5775E and MPC5775B as covered (3N45H p.1); they are out of scope.

### MPC5777C peripheral base addresses

From 77C-RM Add. p.8-11 [PDF 9-12] Table 2-1. 16 KB blocks unless
shown otherwise.

| Block | Base | Block | Base |
| --- | --- | --- | --- |
| IGF 1 | 0xC3E0_4000 | eTPU_C regs | 0xFFE0_0000 |
| PSI5_1 | 0xC3E1_4000 | REACM2 | 0xFFE0_4000 |
| SDADC_2 / _4 | 0xC3E4_4000 / 0xC3E4_8000 | eTPU_C PRAM / mirror / code | 0xFFE0_8000 / 0xFFE0_C000 / 0xFFE1_0000 |
| eQADC_B | 0xC3E5_4000 | IGF 0 | 0xFFE2_0000 |
| SRX_1 | 0xC3E5_C000 | M_CAN_0 / RAM / M_CAN_1 | 0xFFE3_0000 / 0xFFE3_4000 / 0xFFE3_8000 |
| FlexCAN_C / _D | 0xC3E6_0000 / 0xC3E6_4000 | PSI5_0 | 0xFFE3_C000 |
| CMU_0-8 | 0xC3E6_C200 + n x 0x40 | SDADC_1 / _3 | 0xFFE4_4000 / 0xFFE4_8000 |
| PBRIDGE A regs | 0xC3F0_0000 | SRX_0 | 0xFFE5_C000 |
| FCCU | 0xC3F8_0000 | eMIOS_0 | 0xFFE6_4000 |
| EBI config | 0xC3F8_4000 | CRC | 0xFFE6_8000 |
| SIU / SIU_B | 0xC3F9_0000 / 0xC3F9_8000 | SIPI | 0xFFE6_C000 |
| eMIOS_1 | 0xC3FA_0000 | PCS / PLLDIG | 0xFFE7_0000 / 0xFFE7_4000 |
| eSCI_D-F | 0xC3FB_0000 + n x 0x4000 | DTS / JDC | 0xFFE7_8000 / 0xFFE7_C000 |
| PMC | 0xC3FB_C000 | PBRIDGE B regs / XBAR / XBIC | 0xFFF0_0000 / 0xFFF0_4000 / 0xFFF0_8000 |
| eTPU_A/B regs | 0xC3FC_0000 | MPU_0 / MPU_1 | 0xFFF0_C000 / 0xFFF1_0000 |
| eTPU_A/B PRAM / mirror | 0xC3FC_8000 / 0xC3FC_C000 | CSE / TDM | 0xFFF1_4000 / 0xFFF1_8000 |
| eTPU_A/B code RAM | 0xC3FD_0000 (32 KB) | PRAMC_0 / _1 | 0xFFF1_C000 / 0xFFF2_0000 |
| DSPI_D / _E | 0xC3FD_C000 / 0xC3FE_0000 | SEMA4 | 0xFFF2_4000 |
| PIT_RTI | 0xC3FF_0000 | SWT_B / SWT_A / STM_A | 0xFFF3_4000 / 0xFFF3_8000 / 0xFFF3_C000 |
| STCU | 0xC3FF_4000 | eDMA_A / INTC / FEC | 0xFFF4_4000 / 0xFFF4_8000 / 0xFFF4_C000 |
| LFAST | 0xFFFD_8000 | PCU / eDMA_B | 0xFFF5_0000 / 0xFFF5_4000 |
| C55FMC | 0xFFFE_8000 | ERM / EIM | 0xFFF6_0000 / 0xFFF6_4000 |
| ATX | 0xFFFF_0000 | PFLASH config / PCM | 0xFFF6_8000 / 0xFFF6_C000 (512 B) |
| PASS / SSCM | 0xFFFF_4000 / 0xFFFF_8000 | eQADC_A | 0xFFF8_0000 |
| BAM | 0xFFFF_C000 | DECFIL A-L | 0xFFF8_8000 + n x 0x800 |
| DSPI_A-C | 0xFFF9_0000 + n x 0x4000 | eSCI_A-C | 0xFFFB_0000 + n x 0x4000 |
| FlexCAN_A / _B | 0xFFFC_0000 / 0xFFFC_4000 | | |

Add. Table 2-1 prints the range after CMU_8 as starting at
0xC3E7_C440, which does not follow 0xC3E6_C43F; a typo for
0xC3E6_C440 is likely but is not confirmed.

## Peripherals by MCU

Count, then the IP name or revision the manual gives. "—" means the
module is absent from the part's memory map and feature list.

| Peripheral | MPC5674F | MPC5676R | MPC5777C |
| --- | --- | --- | --- |
| eTPU | 2 engines (A, B), eTPU2, 64 ch, 24 KB code, 6 KB PRAM (74F-RM7 p.1-6, ch.28 title) | 3 (A, B, C), eTPU2, 96 ch, 24+12 KB code, 6+3 KB PRAM (76R-RM p.1-2, p.1-6) | 3 (A, B, C), 96 ch, 36 KB code, 9 KB PRAM, ECC (77C-RM Add. p.15; p.91 Table 2-1 says eTPU2; see UNKNOWN on eTPU2 vs eTPU2+) |
| eQADC | 2 (A, B), 4 ADCs, 64 inputs (74F-RM7 p.1-6) | 2, 4 ADCs, 64 inputs (76R-RM p.1-6) | 2 (A, B), 70 inputs (77C-RM p.1081 [PDF 1099] §30.1; p.94) |
| Decimation filters | 8 (A-H) | 12 (A-L) | 12 (A-L) |
| SDADC | — | — | 4 (SDADC_1-4) (77C-RM p.1051 [PDF 1069] §29.1) |
| eMIOS | 1, eMIOS200, 32 ch (74F-RM7 ch.22 title, p.1-6) | 1 (eMIOS_A), eMIOS200, 32 ch (76R-RM ch.18 title) | 2 (eMIOS_0, eMIOS_1), 32 ch total (77C-RM p.1383 [PDF 1401] §36.1) |
| DSPI | 4 (A-D) | 5 (A-E), parity | 5 (A-E) (77C-RM p.2139 [PDF 2157] §42.1) |
| eSCI | 3 (A-C) | 3 (SCI_A-C) | 6 (A-F) per §49.1 and the map; 5 per feature list and DS (conflict) |
| FlexCAN | 4 (A-D), 64 MB each | 4 (A-D) | 4 (A-D), 64 MB each (77C-RM p.1941 [PDF 1959] §40.1) |
| M_CAN (CAN FD) | — | — | 2 (M_CAN_0, _1) + shared RAM; release in M_CAN_CREL, value not given (77C-RM p.2049-2050 [PDF 2067-2068]) |
| FlexRay | 1, dual channel; MVR reset 0x9D66 (74F-RM7 p.21-13) | 1 | — |
| FEC (Ethernet) | — | — | 1 at 0xFFF4_C000 (77C-RM ch.46) |
| SIU | SIU | SIU + SIU_B | SIU + SIU_B |
| PIT | PIT_RTI, 4 ch + RTI (74F-RM7 p.19-3) | PIT_RTI, 4 ch + RTI | PIT_RTI, 1 instance (77C-RM p.1367 [PDF 1385] §35.1) |
| STM | 1, 4 compare ch (74F-RM7 p.18-6) | 1 | 1 (STM_A), 4 ch (77C-RM p.1345 [PDF 1363] §33.1) |
| SWT | 1 | 2 (A core 0, B core 1) | 2 (A, B) |
| eDMA | eDMA2 64 + 32 | eDMA2 64 + 64 | eDMA 64 + 64 |
| Semaphores | — | 16-gate module | SEMA4, 16 gates |
| CRC | — | CRCX3, 3 ch | CRC, 3 ch |
| PSI5 / SENT / Zipwire | — | — | 2 / 2 SRX (12 ch) / SIPI + LFAST |
| REACM | — | — | REACM2, 10 ch |
| Security | — | — | CSE (SHE 1.1), PASS, TDM |
| Safety | MPU, ECSM | MPU, ECSM, STCU | MPU x2, FCCU, STCU2, XBIC, EIM, ERM, CMU x9 |

Counts for MPC5674F and MPC5676R rows without a page come from
74F-RM7 p.1-1 to 1-3 Table 1-1, p.1-5/1-6 §1.2.4 and 76R-RM p.1-1 to
1-3 Table 1-1, p.1-5/1-6 §1.7; for MPC5777C from 77C-RM p.90-92
[PDF 108-110] Table 2-1 and p.94-95 §2.2.4.

No manual on hand gives hardware IP revision numbers for FlexCAN,
DSPI, eSCI, eQADC, eMIOS, PIT, STM, SWT or SIU beyond the generation
names above. AN4756 p.2 §2 assigns eTPU to MPC55xx, eTPU2 to MPC56xx
and eTPU2+ to MPC57xx as families, not to these parts by name.

## Conflicts found in the documents

| Where | Conflict | Taken as |
| --- | --- | --- |
| MPC5674F INTC | 74F-RM7 p.1-11 §1.2.6.4: 474 slots, 404 peripheral; p.9-1, 9-4: 480, 410 peripheral; p.1-2 Table 1-1 and AN4175 p.3: 448 | Chapter 9 (the INTC chapter) for the vector space; the source count stays UNKNOWN until the vector table (ch. 9) is audited |
| MPC5676R INTC | 76R-RM p.27-1: 316 requests; p.1-2 Table 1-1: 500; AN4175 p.3: 467 | UNKNOWN, audit the vector table |
| MPC5676R clock | 76R-RM p.1-5: 184 MHz; AN3971 p.1: 180 MHz nominal | RM governs: 184 MHz |
| MPC5676R RSTVEC0 | 76R-RM p.3-82 Table 3-52 describes "Core 1 MMU TLB entry 0" under the Core 0 register | read as a copy error for Core 0; same text for Core 1 at p.3-83 |
| MPC5777C eSCI | §49.1 and map: six; p.95 and DS p.4: five | the chapter and map (six) |
| MPC5777C max clock | Addendum: 300 MHz; DS p.86: "2 x 306 MHz" | Addendum governs for the RM; the speed grade is UNKNOWN |
| MPC5777C INTC | Table 4-4 vectors to 511; Figure 15-1 shows 316 | Table 4-4 |
| MPC5674F Nexus standard | RM p.1-6: IEEE-ISTO 5001-2011; DS p.1: 5001-2003/2008; AN4088 p.4: 5001-2010 for e200z7 | no model consequence; noted only |

## BLOCKED and UNKNOWN

| ID | Item | MCU | Status | Reason |
| --- | --- | --- | --- | --- |
| A7-01 | Errata | MPC5674F | BLOCKED | No mask-set errata in `e200_references` |
| A7-02 | Mask set codes | MPC5674F | UNKNOWN | DS gives fab/revision letters (F3, K0, A) but no mask IDs; RM MIDR gives only "initial mask" values |
| A7-03 | Data sheet, mask sets, errata | MPC5676R | BLOCKED | Neither a data sheet nor errata on hand |
| A7-04 | Errata for mask 1N45H | MPC5777C | BLOCKED | Only 2N45H and 3N45H errata on hand; 1N45H appears in SIU_MIDR notes only |
| A7-05 | Fab code K3 to mask mapping | MPC5777C | UNKNOWN | DS ordering code has "K3"; no document maps it to 2N45H or 3N45H |
| A7-06 | PVR lower half, SVR | all three | UNKNOWN | Core manuals leave PVR[16:31] to SoC inputs; no chip manual prints PVR or SVR values |
| A7-07 | PVR upper half on silicon | MPC5674F | UNKNOWN | 0x8163 follows from e200z760RM; to be confirmed on hardware (D-004) |
| A7-08 | PIR reset values | MPC5674F, MPC5777C | UNKNOWN | Not found in the chapters read; MPC5676R gives 0 and 1 |
| A7-09 | INTC source count | MPC5674F, MPC5676R | UNKNOWN | Conflicting counts, see above; needs the vector tables audited |
| A7-10 | eTPU generation | MPC5777C | UNKNOWN | RM Table 2-1 says eTPU2; AN4756 puts MPC57xx on eTPU2+ as a family; the eTPU chapter does not say |
| A7-11 | M_CAN core release | MPC5777C | UNKNOWN | M_CAN_CREL reset value "depends on the module version" |
| A7-12 | PBRIDGE register blocks | MPC5676R | UNKNOWN | Memory map marks 0xC3F0_0000 and 0xFFF0_0000 reserved |
| A7-13 | Book E FPU presence | MPC5674F | UNKNOWN | MPC5676R and z759 state Book E FP is trapped; the same sentence was not found for MPC5674F |
| A7-14 | Speed grade | MPC5777C | UNKNOWN | 300 MHz (RM addendum) against 306 MHz (DS) |
| A7-15 | Hardware IP revisions | all three | UNKNOWN | Manuals give generation names only |

Nothing in this record has been compared with hardware.
