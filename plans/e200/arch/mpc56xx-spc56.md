# Architecture matrix: MPC5604P, MPC5607B, MPC5644A, SPC560B50, SPC564A80

e200 fork only. Not an upstream QEMU document and not for qemu-devel
(`AGENTS.md`, `docs/devel/code-provenance.rst`).

Part of the architecture matrix for the e200 microcontroller expansion
(`plans/computer_add_more_chips.md`, baseline in `plans/e200/baseline.md`).
It covers MCU-006, MCU-007, MCU-008, MCU-019 and MCU-020. Each part is
judged on its own manuals. The NXP and ST parts are kept apart even where
their manuals print the same tables: RM0022, RM0037, RM0068 and the other
`RELATED` ST manuals are not used as sources here.

Nothing in this file has been checked against silicon. It records what
the manuals say, where they say it, and where they disagree.

## Sources

Only documents with an `APPLICABLE` disposition in
`plans/e200/reference-manifest.tsv` are cited. Every file was hashed
before use and matched the manifest's SHA-256.

Citations in the tables give the doc_id, the printed page ("p") and the
section (§), table (T) or figure (F). The revision and date are those of
the row below. Where printed and PDF page numbers differ, the offset is
given here; a citation adds the PDF page only where the offset rule does
not apply.

| doc_id | Revision | Date | Printed page vs PDF page | Used for |
| --- | --- | --- | --- | --- |
| MPC560XPRM | 6 | 2014-06-17 | PDF = p + 2 | MPC5604P |
| MPC5604P | 8 (data sheet) | 2012-07 | PDF = p | MPC5604P |
| MPC5607BRM | 7.2 (RM Rev 7.1 + MPC5607BRMAD Rev 1) | 2012-05 | RM: PDF = p + 11; addendum ("AD") pages: PDF = p + 1 | MPC5607B |
| MPC5607B | 10 (data sheet) | 2021-10 | PDF = p | MPC5607B |
| MPC5644ARM | 6 | 2012-01-16 | PDF = p | MPC5644A |
| MPC5644A | 7.1 (DS Rev 7 + MPC5644A_AD Rev 1) | 2014-12 | DS: PDF = p + 4; addendum is PDF 2-3 | MPC5644A |
| AN4113 | 0 | 2011-07 | PDF = p | MPC5644A, comparison only |
| RM0017 | 9 (ST DocID14629) | 2015-07 | PDF = p | SPC560B50 |
| SPC560B50 | 13 (ST DocID14619) | 2015-02 | PDF = p | SPC560B50 |
| RM0029 | 8 (ST Doc ID 15177) | 2013-09 | PDF = p | SPC564A80 |
| SPC564A80 | 9 (ST Doc ID 15399) | 2013-09 | PDF = p | SPC564A80 |
| e200z0CORERM | 0 | 2008-04 | chapter-page ("1-1" is PDF 23) | e200z0h parts |
| e200z4RM | 0 | 2009-10 | chapter-page ("1-1" is PDF 43) | e200z448n3 parts |

AN4113 is comparison material. Where it disagrees with a chip reference
manual, the reference manual governs and the disagreement is listed
under Conflicts.

## Summary

| | MCU-006 MPC5604P | MCU-007 MPC5607B | MCU-008 MPC5644A | MCU-019 SPC560B50 | MCU-020 SPC564A80 |
| --- | --- | --- | --- | --- | --- |
| Vendor | NXP (Freescale) | NXP (Freescale) | NXP (Freescale) | ST | ST |
| Core | e200z0h | e200z0h | e200z448n3 | e200z0h | e200z448n3 |
| Closest in-tree CPU model | none (no e200z0 model) | none | `e200z446n3` (differs: cache, TLB) | none | `e200z446n3` (differs: cache, TLB) |
| System architecture | MPC56xx "MC" platform: MC_ME / MC_CGM / MC_RGM, SIUL | same as MPC5604P | MPC55xx-style: SIU, FMPLL, BAM with MMU set-up | same as MPC5604P | same as MPC5644A |
| Twin | none on hand | none on hand | SPC564A80 (identical memory map; different MIDR values) | none on hand | MPC5644A |

The two e200z448n3 parts share every base address in their memory maps
(MPC5644ARM p53-55 T2-1 and RM0029 p93-95 T2 compared row by row; the
only difference is how a description wraps). They differ in the MCU ID
registers (see the matrix). The three e200z0h parts share the MC_*
platform and the SIUL, but differ in peripherals, memory and interrupt
sources.

## Core and memory matrix

### MCU-006 MPC5604P

| Item | Value | Citation |
| --- | --- | --- |
| Core implementation | e200z0h ("The MPC5604P microcontroller implements the e200z0h core") | MPC560XPRM p275 §13.1; MPC560XPRM p23 T1-1; MPC5604P p3 T1 |
| Core count | 1 | MPC560XPRM p23 T1-1 ("Processor core: 32-bit e200z0h") |
| ISA | VLE only; no 32-bit Book E encodings | MPC560XPRM p23 T1-1 ("Instruction set: VLE"), p275 §13.2; e200z0CORERM p1-1 §1.1 ("only implement the VLE APU") |
| SPE / EFPU | none | e200z0CORERM p1-1 §1.1.1 (feature list has no SPE or EFPU); p2-13 (ESR[EFP] "allocated, not set by hardware") |
| MMU | none; MMUCFG reads 0x0000_0003 | e200z0CORERM p2-7 |
| MPU | none: no MPU chapter, and 0xFFF0_0000-0xFFF3_7FFF is reserved | MPC560XPRM p46 T2-1 |
| Cache | none; L1CFG0 reads 0 | e200z0CORERM p2-6, p2-7 |
| PVR | field layout only (Type, Version, MBG, Major Rev); no numeric value given | e200z0CORERM p2-10 §2.3.3 F2-6, T2-3 |
| SVR | "SVR number is SoC specific"; MPC560XPRM gives no value | e200z0CORERM p2-11 §2.3.4 T2-4 |
| MIDR | SIUL_MIDR1 at SIUL + 0x4: PARTNUM[15:0] 0x5604 (512 KB), PKG 01001 (100 LQFP) / 01101 (144 LQFP), CSP 0, major/minor mask; SIUL_MIDR2 at + 0x8: SF 0 = Freescale, FLASH_SIZE_1 0101 (512 KB), PARTNUM[23:16] 0x50 'P', EE, FR | MPC560XPRM p251 F11-3, p252 T11-3, p253 F11-4, T11-4 |
| Endianness | big-endian only | MPC560XPRM p275 §13.2 ("Big-endian support only"); e200z0CORERM p1-2 |
| Code flash | 0x0000_0000-0x0007_FFFF, 512 KB; shadow 0x0020_0000 (16 KB); test 0x0040_0000 (16 KB) | MPC560XPRM p45 T2-1 |
| Data flash | 0x0080_0000-0x0080_FFFF, 64 KB, optional feature | MPC560XPRM p45 T2-1, p23 T1-1 |
| SRAM | 0x4000_0000-0x4000_9FFF, 40 KB, ECC | MPC560XPRM p45 T2-1, p23 T1-1 |
| Peripheral bases | see "Peripheral base addresses" | MPC560XPRM p45-47 T2-1 |
| INTC | at 0xFFF4_8000; 147 sources (16 reserved, 8 software), 16 priorities, 9-bit vector, software and hardware vector modes; 8-bit PSR packed four to a word from 0x40 (INTC_PSR0_3) | MPC560XPRM p23 T1-1, p31 §1.7.6, p205 F9-1, p205-206 §9.4.1, p207 (PSR map) |
| Reset / boot | FAB (PA[4]) = 0: boot from the lowest flash boot sector (offsets 0x0, 0x8000, 0xC000, 0x10000, 0x18000) with RCHW BOOT_ID 0x5A, else static mode; FAB = 1: BAM serial boot, ABS[1:0] (PA[2], PA[3]) 00 LINFlex, 01 FlexCAN, 10 autobaud scan of both. BAM ROM at 0xFFFF_C000 | MPC560XPRM p992 §34.5.1 F34-1, p993 T34-2, T34-3, p994 F34-2 T34-4, p995 T34-5 §34.5.4, p47 T2-1 |
| Clocking | MC_ME, CGM (with XOSC, IRC, FMPLL_0, FMPLL_1, CMU_0, CMU_1), MC_RGM, PCU. 16 MHz IRC is the start-up clock; 4-40 MHz XOSC; FMPLL up to 64 MHz | MPC560XPRM p45-46 T2-1, p23 T1-1 (2 FMPLL), p32-33 §1.7.8-1.7.11 |
| DMA | eDMA, 16 channels, at 0xFFF4_4000; DMA_MUX at 0xFFFD_C000, up to 30 request sources | MPC560XPRM p24 T1-1, p29 §1.7.3, p46-47 T2-1 |
| Debug | JTAGC; Nexus port controller, Level 2+ | MPC560XPRM p24 T1-1; chapters 36 and 37 |
| Errata on hand | none: no MPC5604P errata or addendum in `e200_references/` | manifest |

### MCU-007 MPC5607B

| Item | Value | Citation |
| --- | --- | --- |
| Core implementation | e200z0h | MPC5607BRM p33 T2-1, p36 §2.4.1; MPC5607B p3 §1.1 |
| Core count | 1 | MPC5607BRM p33 T2-1 |
| ISA | VLE only | MPC5607BRM p33 §2.1 ("only implements the VLE ... APU"), p285 §15.4; e200z0CORERM p1-1 §1.1 |
| SPE / EFPU | none | e200z0CORERM p1-1 §1.1.1, p2-13 |
| MMU | none | e200z0CORERM p2-7. MPC5607BRMAD (AD p2, PDF 3) removes the RM's reference to configuring an MMU and to the e200z4 core manual |
| MPU | yes, 8 region descriptors, 32-byte granularity, at 0xFFF1_0000 | MPC5607BRM p33 T2-1, p38 §2.4.7, p51 T3-1 |
| Cache | none | e200z0CORERM p2-6, p2-7; MPC5607BRMAD AD p2 (PDF 3) changes "memory, branch and cache optimizations" to "memory and branch optimizations" |
| PVR | no numeric value (as MPC5604P) | e200z0CORERM p2-10 §2.3.3 |
| SVR | SoC specific; no value in MPC5607BRM | e200z0CORERM p2-11 §2.3.4 |
| MIDR | SIUL MIDR1 at + 0x4: PARTNUM[15:0] 0x5607 for 1.5 MB (0x5605 768 KB, 0x5606 1 MB), PKG 01001 / 01101 / 10000 (208 BGA) / 10001 (176 LQFP); MIDR2 at + 0x8: SF 0 = Freescale, PARTNUM[23:16] 0x42 'B' or 0x43 'C', EE | MPC5607BRM p411 F21-2, T21-3, p412 F21-3, T21-4. See conflict C-03 |
| Endianness | big-endian only | MPC5607BRM p286 §15.4 |
| Code flash | arrays 0-2, 0x0000_0000-0x0017_FFFF, 1.5 MB; shadow 0x0020_0000 | MPC5607BRM p49 T3-1, p33 T2-1 |
| Data flash | 0x0080_0000-0x0080_FFFF, 4 x 16 KB | MPC5607BRM p49 T3-1 |
| SRAM | 0x4000_0000-0x4001_7FFF, 96 KB | MPC5607BRM p50 T3-1, p33 T2-1 |
| Peripheral bases | see "Peripheral base addresses" | MPC5607BRM p50-52 T3-1 |
| INTC | at 0xFFF4_8000; 9-bit vector, 8 software sources, 16 priorities; 8-bit PSR packed from 0x40. Source count: 231 in §2.4.3, 204 in T18-1 (conflict C-01) | MPC5607BRM p36-37 §2.4.3, p346 T18-1, p349 (PSR map), p51 T3-1 |
| Reset / boot | FAB = PA[9], ABS = PA[8]: FAB 0 flash boot (default, weak pull-down on PA[9]); FAB 1 / ABS 0 serial boot via LINFlex; FAB 1 / ABS 1 via FlexCAN. MC_RGM samples PA[9:8] while RESET is asserted until 5 FIRC cycles before its release. BAM is VLE ROM at 0xFFFF_C000 | MPC5607BRM p81 T5-1, p89 §5.2; MPC5607BRMAD AD p2 (PDF 3), replacing §9.4.7 |
| Clocking | MC_ME, MC_CGM, MC_RGM, MC_PCU, CMU; one FMPLL (input 4-16 MHz); FIRC 16 MHz (reset default); SIRC 128 kHz; FXOSC 4-16 MHz; SXOSC 32 kHz | MPC5607BRM p41-42 §2.4.12, p50 T3-1, p35 F2 |
| DMA | eDMA, 16 channels, at 0xFFF4_4000; DMA_MUX at 0xFFFD_C000. Source count: "up to 64" in §2.4.18; the addendum gives 59 sources onto 16 channels (conflict C-02) | MPC5607BRM p33 T2-1, p45 §2.4.18, p51-52 T3-1; MPC5607BRMAD AD p2 (PDF 3) |
| Debug | JTAGC (IEEE 1149.1); Nexus 2+ per IEEE-ISTO 5001-2003, auxiliary port only on 208 MAPBGA | MPC5607BRM p34 T2-1, p47-48 §2.4.21, §2.4.22 |
| Errata on hand | MPC5607BRMAD Rev 1 (bundled in the RM set): corrections to chapters 1, 6, 9, 13, 16, 19 (XBAR), 20 (MPU), 23-25, 28-32. No silicon errata document | MPC5607BRMAD AD p2-10 (PDF 3-11) |

### MCU-008 MPC5644A

| Item | Value | Citation |
| --- | --- | --- |
| Core implementation | e200z448n3 | MPC5644ARM p33 §1.4.2, p131 (chapter 7 note); MPC5644A p6 §1.4.1 (PDF 10) |
| Core count | 1 | MPC5644ARM p28 T1-1 |
| ISA | Power Architecture Book E base instruction set plus VLE; classic floating point not implemented (traps for emulation) | MPC5644ARM p131 §7.1, p28 T1-1 ("VLE: Yes") |
| SPE / EFPU | SPE APU "SPE1.1"; embedded floating point "EFP2" (scalar and vector single precision); 64-bit GPRs | MPC5644ARM p131 §7.1, p132 §7.2 (version strings as printed, checked on the rendered page) |
| MMU | 24-entry fully associative TLB (core manual describes 16) | MPC5644ARM p131 note, p132 §7.2; e200z4RM p1-3 §1.2 |
| MPU | 16 region descriptors at 0xFFF1_0000, on the SRAM and PBRIDGE slave ports | MPC5644ARM p36 §1.4.6, p54 T2-1 |
| Cache | 8 KB instruction cache, 2- or 4-way; no data cache (core manual describes 4 KB) | MPC5644ARM p131 note, p132 §7.2; e200z4RM p1-1 §1.1 |
| PVR | PVR[0:3] manufacturer 1000, [6:11] type 010101 (e200z4) from the core manual; the Version field is given only for e200z446n3 (0101), not for e200z448n3; PVR[16:31] come from SoC inputs and are not given in MPC5644ARM | e200z4RM p2-12 §2.4.3 F2-5 T2-3 |
| SVR | not given in MPC5644ARM | search of MPC5644ARM text |
| MIDR | SIU_MIDR2 at SIU + 0x0: S_F 0 = FSL (metal option), FLASH_SIZE_1 8h (4 MB), PART_NUMBER 0x41 'A', EE, FR; SIU_MIDR at SIU + 0x4: PARTNUM 0x5644 (4 MB; 0x5643, 0x5647, 0x5642 for smaller flash), CSP, PKG 10001 (176 QFP) / 10000 (208 BGA) / 10100 (324 BGA), MASKNUM | MPC5644ARM p387 §16.6.2 F16-2 T16-3, p388 T16-4, p389 §16.6.3 F16-3 T16-6 |
| Endianness | big- and little-endian (load/store unit) | MPC5644ARM p132 §7.2 |
| Flash | 0x0000_0000-0x003F_FFFF, 4 MB; shadow blocks 0x00EF_C000 (FL_A) and 0x00FF_C000 (FL_B); emulation remapping 0x0100_0000-0x1FFF_FFFF | MPC5644ARM p53 T2-1 |
| SRAM | 0x4000_0000-0x4000_7FFF standby-powered (32 KB), 0x4000_8000-0x4002_FFFF (160 KB): 192 KB | MPC5644ARM p53 T2-1, p28 T1-1 |
| External / calibration bus | 0x2000_0000 external bus, 0x3000_0000 calibration bus | MPC5644ARM p53 T2-1 |
| Peripheral bases | see "Peripheral base addresses" | MPC5644ARM p53-55 T2-1 |
| INTC | at 0xFFF4_8000; 486 channels, 199 vectors reserved (AN4113 says 476, conflict C-04); 9-bit vectors; INTC_PSRn 0-485, 8 bit, at 0x40-0x1A7; NMI pin bypasses the INTC | MPC5644ARM p29 T1-1, p35-36 §1.4.5, p348; MPC5644A p5 T1 (PDF 9) |
| Reset / boot | BOOTCFG[0:1]: 00 internal flash, 01 FlexCAN / eSCI serial boot, 10 external memory (EBI packages only), 11 reserved; sampled by the SIU reset controller. BAM (0xFFFF_C000) sets up the MMU, finds the RCHW, chooses Book E (default) or VLE for the boot code, applies censorship (word at 0x00FF_FDE0) | MPC5644ARM p93 T4-1, p39 §1.4.10, p624-625 T21-3, p55 T2-1; AN4113 p4 T2 |
| Clocking | FMPLL (4-40 MHz reference; bypass or normal mode; PLLREF and PLLCFG pins at reset); no MC_ME / MC_CGM / MC_RGM | MPC5644ARM p37 §1.4.7, p93 (PLLCFG), p53 T2-1 (FMPLL at 0xC3F8_0000) |
| DMA | eDMA, 64 channels, at 0xFFF4_4000; no DMA_MUX in the memory map | MPC5644ARM p28 T1-1, p34 §1.4.4, p53-55 T2-1 |
| Debug | Nexus Class 3+ for the core, Class 1 for the eTPU; JTAG (5 pin); DTS at 0xC3F9_C000 | MPC5644ARM p33 (feature list), p28 T1-1, p53 T2-1 |
| Errata on hand | MPC5644A_AD Rev 1 (bundled with the data sheet): temperature-sensor accuracy only. No silicon errata document | MPC5644A addendum T1 (PDF 3) |

### MCU-019 SPC560B50

| Item | Value | Citation |
| --- | --- | --- |
| Core implementation | e200z0h (§2.2.3 writes "e200z0", conflict C-06) | RM0017 p47 T5, p260 §15.1; SPC560B50 p1 |
| Core count | 1 | RM0017 p47 T5 |
| ISA | VLE only | RM0017 p260 §15.1, p263 §15.4; e200z0CORERM p1-1 §1.1 |
| SPE / EFPU | none | e200z0CORERM p1-1 §1.1.1, p2-13 |
| MMU | none | e200z0CORERM p2-7 |
| MPU | 8 region descriptors, 32-byte granularity, at 0xFFF1_0000 | RM0017 p47 T5, p50 §2.2.3, p53 T6 |
| Cache | none | e200z0CORERM p2-6, p2-7 |
| PVR / SVR | no numeric value | e200z0CORERM p2-10, p2-11 |
| MIDR | MIDR1 at SIUL + 0x4: PARTNUM[15:0] 0x5604 for 512 KB; MIDR2 at + 0x8: SF 1 = ST (the NXP parts read 0), FLASH_SIZE_1 0101 (512 KB), PARTNUM[23:16] 0x42 'B' / 0x43 'C', EE | RM0017 p326 F141, p327 T139, F142, p328 T140 |
| Endianness | big-endian only | RM0017 p263 §15.4 |
| Code flash | 0x0000_0000-0x0007_FFFF, 512 KB (sectors 0-7); shadow 0x0020_0000 | RM0017 p46 T3, p52 T6 |
| Data flash | 0x0080_0000-0x0080_FFFF, 4 x 16 KB | RM0017 p47 T5, p52 T6 |
| SRAM | 32 KB at 0x4000_0000 for SPC560B50L1/L3/L5; 48 KB for SPC560B50B2 (the table's SRAM region is the 48 KB family maximum) | RM0017 p46 T4, p47 T5, p52 T6 |
| Peripheral bases | see "Peripheral base addresses" | RM0017 p52-54 T6 |
| INTC | at 0xFFF4_8000; 148 sources in §2.2.3, 142 in T114 (conflict C-05); 8-bit PSR packed from 0x40 | RM0017 p50 §2.2.3, p268 T114, p271, p277 |
| Reset / boot | FAB = PA[9], ABS = PA[8]: FAB 0 flash boot; FAB 1 / ABS 0 serial boot via "LINFlexD"; FAB 1 / ABS 1 via FlexCAN; weak pull-down on PA[9], pull-up on PA[8]. BAM at 0xFFFF_C000 | RM0017 p79 T11, p54 T6 |
| Clocking | MC_ME, MC_CGM, MC_RGM, MC_PCU, CMU, FMPLL; serial boot runs from the 4-16 MHz crystal oscillator | RM0017 chapters 6-10, p49 F2, p53 T6, p95 §5.2.2 |
| DMA | none: no eDMA chapter, no DMA row in T5, and 0xFFF4_4000 (eDMA on MPC5607B) is reserved. MC_ME still lists a DMA_MUX peripheral index (23) | RM0017 p47 T5, p53 T6, p174 |
| Debug | JTAG; Nexus Class 2+ (NDI) on the SPC560B50B2 / LBGA208 development package only | RM0017 p47 T5, p48 note 10, p50 §2.2.3 |
| Errata on hand | none | manifest |

### MCU-020 SPC564A80

| Item | Value | Citation |
| --- | --- | --- |
| Core implementation | e200z448n3 | RM0029 p74 §1.4.2, p173 (chapter 7 note); SPC564A80 p13 §1.5.1 |
| Core count | 1 | RM0029 p68 T1 |
| ISA | Book E base instruction set plus VLE; no classic floating point in hardware | RM0029 p173 §7.1, p68 T1 |
| SPE / EFPU | "SPE1.1" and "EFP2", as MPC5644A | RM0029 p173 §7.1, p174 §7.2 |
| MMU | 24-entry TLB | RM0029 p173 note, p174 §7.2 |
| MPU | 16 entries at 0xFFF1_0000 | RM0029 p68 T1, p94 T2 |
| Cache | 8 KB instruction cache | RM0029 p173 note, p174 §7.2 |
| PVR | as MPC5644A: PVR[0:11] from e200z4RM; Version and PVR[16:31] not given for e200z448n3 | e200z4RM p2-12 T2-3 |
| SVR | not given in RM0029 | search of RM0029 text |
| MIDR | SIU_MIDR2 at SIU + 0x0: S_F 1 = ST, FLASH_SIZE_1 8h (4 MB), PART_NUMBER 0x41 'A'; SIU_MIDR at SIU + 0x4: PARTNUM 0x5640 (MPC5644A reads 0x5644) | RM0029 p421 F144 T122, p423 F145 T125 |
| Endianness | big- and little-endian | RM0029 p174 §7.2 |
| Flash / SRAM / buses | same addresses as MPC5644A: 4 MB flash at 0, 192 KB SRAM at 0x4000_0000, external bus 0x2000_0000, calibration bus 0x3000_0000 | RM0029 p93 T2, p68 T1 |
| Peripheral bases | identical to MPC5644A | RM0029 p93-95 T2 |
| INTC | 486 channels, 199 vectors reserved; INTC_PSRn 8 bit at 0x40-0x1A7 | RM0029 p69 T1, p384 |
| Reset / boot | BOOTCFG[0:1] as MPC5644A (00 flash, 01 FlexCAN / eSCI, 10 external memory, 11 reserved); BAM boot modes and censorship words at 0x00FF_FDE0 / 0x00FF_FDE2 | RM0029 p137 T7, p652-653 T387 |
| Clocking | FMPLL; PLLREF selects crystal or external reference at reset | RM0029 p137 T8, chapter 17 |
| DMA | eDMA, 64 channels | RM0029 p68 T1 |
| Debug | Nexus Class 3+; JTAGC (chapter 36), NPC (chapter 37), DTS (chapter 38) | RM0029 p68 T1, contents p23-25 |
| Errata on hand | none | manifest |

## Peripheral base addresses

All modules are 16 KB windows unless noted. "-" means the manual's map
has no such module.

| Module | MPC5604P | MPC5607B | SPC560B50 | MPC5644A and SPC564A80 |
| --- | --- | --- | --- | --- |
| Code / data flash config | 0xC3F8_8000 / 0xC3F8_C000 | 0xC3F8_8000 / 0xC3F8_C000 | 0xC3F8_8000 / 0xC3F8_C000 | FL1 0xC3F8_8000, FL2 0xC3F8_C000 |
| SIUL / SIU | 0xC3F9_0000 | 0xC3F9_0000 | 0xC3F9_0000 | 0xC3F9_0000 (SIU) |
| WKPU | 0xC3F9_4000 | 0xC3F9_4000 | 0xC3F9_4000 | - |
| eMIOS | - | 0xC3FA_0000, 0xC3FA_4000 | 0xC3FA_0000, 0xC3FA_4000 | 0xC3FA_0000 |
| SSCM | 0xC3FD_8000 | 0xC3FD_8000 | 0xC3FD_8000 | - |
| MC_ME | 0xC3FD_C000 | 0xC3FD_C000 | 0xC3FD_C000 | - |
| MC_CGM / FMPLL | 0xC3FE_0000 (CGM, FMPLL_0/1, CMU_0/1) | 0xC3FE_0000 | 0xC3FE_0000 | FMPLL 0xC3F8_0000 |
| MC_RGM | 0xC3FE_4000 | 0xC3FE_4000 | 0xC3FE_4000 | - |
| PCU / PMC | 0xC3FE_8000 (PCU, with VREG) | 0xC3FE_8000 (MC_PCU) | 0xC3FE_8000 | PMC 0xC3FB_C000 |
| RTC/API | - | 0xC3FE_C000 | 0xC3FE_C000 | - |
| PIT | 0xC3FF_0000 | 0xC3FF_0000 | 0xC3FF_0000 | 0xC3FF_0000 (PIT/RTI) |
| ADC / eQADC | ADC0 0xFFE0_0000, ADC1 0xFFE0_4000 | ADC_0 0xFFE0_0000, ADC_1 0xFFE0_4000 | ADC_0 0xFFE0_0000 | eQADC 0xFFF8_0000; decimation filters 0xFFF8_8000, 0xFFF8_C000 |
| CTU | 0xFFE0_C000 | 0xFFE6_4000 | 0xFFE6_4000 | - |
| eTimer | 0xFFE1_8000, 0xFFE1_C000 | - | - | - |
| FlexPWM | 0xFFE2_4000 | - | - | - |
| I2C | - | 0xFFE3_0000 | 0xFFE3_0000 | - |
| LINFlex / eSCI | 0xFFE4_0000, 0xFFE4_4000 | 0..4 at 0xFFE4_0000 + 0x4000 n; 5-7 at 0xFFE5_4000..0xFFE5_C000; 8, 9 at 0xFFFB_0000, 0xFFFB_4000 | 0..3 at 0xFFE4_0000 + 0x4000 n | eSCI_A/B/C 0xFFFB_0000/4000/8000 |
| CRC | 0xFFE6_8000 | - | - | 0xFFE6_8000 |
| FCU | 0xFFE6_C000 | - | - | - |
| CAN sampler | - | 0xFFE7_0000 | 0xFFE7_0000 | - |
| Peripheral mirror | 0xFFE8_0000-0xFFEF_FFFF mirrors 0xC3F8_0000-0xC3FF_FFFF | same (printed with a missing digit, C-07) | same (C-07) | - |
| PBRIDGE / XBAR regs | - | - | - | 0xFFF0_0000 / 0xFFF0_4000 |
| MPU | - | 0xFFF1_0000 | 0xFFF1_0000 | 0xFFF1_0000 |
| SWT | 0xFFF3_8000 | 0xFFF3_8000 | 0xFFF3_8000 | 0xFFF3_8000 |
| STM | 0xFFF3_C000 | 0xFFF3_C000 | 0xFFF3_C000 | 0xFFF3_C000 |
| ECSM | 0xFFF4_0000 | 0xFFF4_0000 | 0xFFF4_0000 | 0xFFF4_0000 |
| eDMA | 0xFFF4_4000 | 0xFFF4_4000 | - (reserved) | 0xFFF4_4000 |
| INTC | 0xFFF4_8000 | 0xFFF4_8000 | 0xFFF4_8000 | 0xFFF4_8000 |
| DSPI | 0..3 at 0xFFF9_0000 + 0x4000 n | 0..5 at 0xFFF9_0000 + 0x4000 n | 0..2 at 0xFFF9_0000 + 0x4000 n | DSPI_B/C/D 0xFFF9_4000/8000/C000 |
| FlexCAN | CAN0 0xFFFC_0000; safety port 0xFFFE_8000 | 0..5 at 0xFFFC_0000 + 0x4000 n | 0..5 at 0xFFFC_0000 + 0x4000 n | A/B/C 0xFFFC_0000/4000/8000 |
| DMA_MUX | 0xFFFD_C000 | 0xFFFD_C000 | - | - |
| FlexRay | 0xFFFE_0000 | - | - | 0xFFFE_0000 |
| eTPU2 | - | - | - | regs 0xC3FC_0000; PRAM 0xC3FC_8000 (3 KB used), mirror 0xC3FC_C000; code RAM 0xC3FD_0000 (14 KB) |
| REACM | - | - | - | 0xC3FC_7000 (2 KB) |
| EBI config | - | - | - | 0xC3F8_4000 |
| DTS | - | - | - | 0xC3F9_C000 |
| SIM | - | - | - | 0xFFFE_C000 |
| BAM | 0xFFFF_C000 | 0xFFFF_C000 | 0xFFFF_C000 | 0xFFFF_C000 |

Sources: MPC560XPRM p45-47 T2-1; MPC5607BRM p49-52 T3-1; RM0017
p52-54 T6; MPC5644ARM p53-55 T2-1 and RM0029 p93-95 T2.

## Peripheral-to-MCU table

No manual on hand states an IP block version number for these modules.
The "IP revision" column gives what the manual does say: a protocol
version or a module generation name. "Shared with MPC5744P model" refers
to the files under `hw/` at this commit. "Family" means the same module
name and purpose; register compatibility with the MPC5744P model has
not been assessed unless a difference is cited.

| IP block | MPC5604P | MPC5607B | MPC5644A | SPC560B50 | SPC564A80 | IP revision as stated | Shared with MPC5744P model? |
| --- | --- | --- | --- | --- | --- | --- | --- |
| INTC | 147 src | 204 / 231 src (C-01) | 486 ch | 142 / 148 src (C-05) | 486 ch | none | Differs. `hw/intc/mpc5744p_intc.c` has 16-bit PSRs from 0x60; all five parts have 8-bit PSRs from 0x40 (MPC560XPRM p207; MPC5607BRM p349; MPC5644ARM p348; RM0017 p271; RM0029 p384) |
| SIUL (MPC56xx) / SIU (MPC55xx style) | SIUL | SIUL | SIU | SIUL | SIU | none | Differs. `hw/gpio/mpc57xx_siul2.c` models SIUL2 (MSCRs from 0x240). These have SIUL (MIDR1/2 at 0x4/0x8) or SIU (MIDR2/MIDR at 0x0/0x4) |
| LINFlex | 2 | 8 (instances 2-9) | - | 4 (C-08) | - | LIN 2.1 (MPC560XPRM p27 §1.6); LIN 1.3/2.0/2.1/J2602 (RM0017 p367 §21.1) | Differs: LINFlex is not LINFlexD (MPC5607BRM p47 T2-5 treats them as two controller types) |
| LINFlexD | - | 2 (instances 0, 1) | - | (C-08) | - | none | Family of `hw/char/mpc5744p_linflexd.c`; not assessed |
| eSCI | - | - | 3 (A, B with MSC uplink; C) | - | 3 | none | No model |
| DSPI | 4 | 6 | 3 (B, C with LVDS; D) | 3 (B50L3/L5), 2 (B50L1) | 3 | none | Family of `hw/ssi/mpc57xx_dspi.c`; instance count and PCS count differ; not assessed |
| FlexCAN | 1 + safety port, 32 MB each | 6, 64 MB | 3, 64 buf | 3 (L1/L3/L5), 6 (B2), 64 MB | 3, 64 buf | CAN 2.0B | Family of `hw/net/can/mpc5744p_flexcan.c` (64 MBs); MPC5604P has 32 MBs (MPC560XPRM p24 T1-1). Not assessed |
| ADC | 2 x 10-bit (2 x 15 ch, 4 shared) | 10-bit (ADC_0) + 12-bit (ADC_1) | - | 1 x 10-bit | - | none | Differs in resolution and count from `hw/adc/mpc5744p_adc.c` (12-bit); register compatibility not assessed |
| eQADC + decimation filter | - | - | 2 ADCs, 40 ch; 2 filters | - | same | none | No model |
| CTU | yes | yes (eMIOS / PIT triggers) | - | yes | - | none | No model (MPC5744P SoC maps `ctu_0` as unimplemented) |
| eTimer | 2 x 6 ch | - | - | - | - | none | No model (unimplemented region on MPC5744P) |
| FlexPWM | 1, 8 ch | - | - | - | - | none | Family of `hw/timer/mpc5744p_flexpwm.c`; not assessed |
| eMIOS | - | 2 instances, up to 64 ch, 16 bit | 1, 24 ch, 24 bit ("eMIOS200") | 2 instances, up to 56 ch, 16 bit | same as MPC5644A | eMIOS200 (MPC5644ARM chapter 22 title) | No model |
| eTPU2 | - | - | 32 ch, 14 KB code, 3 KB data | - | same | "second generation eTPU" (MPC5644ARM p40 §1.4.12) | No model |
| REACM | - | - | yes | - | yes | none | No model |
| PIT | 4 ch | 8 ch | 5 ch (PIT/RTI) | 6 ch | 5 ch (PIT_RTI) | none | Family of `hw/timer/mpc5744p_pit.c` (4 ch, LDVAL0 at 0x100). MPC5604P also has LDVAL0 at 0x100 (MPC560XPRM p966); RTI channel of the 55xx-style parts is not in the model |
| STM | 1, 4 ch | 1 (4 IRQs) | 4 ch | 1 | 4 ch | none | No model |
| SWT | yes; SWT_CR reset 0xFF00_011B | yes; SWT_CR reset 0x4000_011B | yes (register named SWT_MCR) | yes | yes | none | `hw/watchdog/mpc5744p_swt.c` resets SWT_CR to 0xFF00011B. MPC5604P matches (MPC560XPRM p930); MPC5607B differs (MPC5607BRM p959); others not assessed |
| SSCM | yes | yes | - | yes | - | none | Family of `hw/misc/mpc5744p_sscm.c`; not assessed |
| MC_CGM | yes (2 FMPLL) | yes (1 FMPLL) | - | yes | - | none | `hw/misc/mpc5744p_cgm.c` models only auxiliary clock 0; the clock trees differ |
| MC_ME / MC_RGM / MC_PCU | yes | yes | - | yes | - | none | MC_ME model exists for MPC5748G only (`hw/misc/mpc5748g_mc_me.c`) |
| FMPLL module (55xx style) | - | - | yes | - | yes | none | No model |
| eDMA | 16 ch | 16 ch | 64 ch | - | 64 ch | "second generation" (MPC560XPRM p29; MPC5644ARM p34) | No model |
| DMA_MUX | yes | yes | - | - | - | none | No model |
| MPU | - | 8 regions | 16 regions | 8 regions | 16 regions | none | No model |
| ECSM | yes | yes | yes | yes | yes | none | No model |
| FlexRay | optional | - | yes | - | yes | V2.1 (MPC560XPRM p27 §1.6) | No model |
| I2C | - | 1 | - | 1 | - | none | No model |
| RTC/API, WKPU, CAN sampler | WKPU only | all three | - | all three | - | none | No model |
| CRC | yes | - | yes | - | yes | none | No model |
| FCU | yes | - | - | - | - | none | No model |
| EBI / calibration bus | - | - | yes | - | yes | none | No model |
| BAM | ROM at 0xFFFF_C000 | same | same (sets up MMU) | same | same | none | No model |
| PMC, SIM, DTS, temperature sensor | - | - | yes | - | yes | none | No model |
| JTAGC / Nexus | L2+ | 2+ | Class 3+ | 2+ (B2 only) | Class 3+ | IEEE-ISTO 5001-2003 | Not modelled |

Peripheral counts: MPC560XPRM p23-24 T1-1, p26-27 §1.6; MPC5607BRM
p33-34 T2-1, p41-42 §2.4.11-2.4.13, p346 T18-1; MPC5644ARM p28-29 T1-1; RM0017 p47
T5, p50 §2.2.3; RM0029 p68-69 T1.

## Conflicts found

| ID | Where | Statement A | Statement B | Effect |
| --- | --- | --- | --- | --- |
| C-01 | MPC5607BRM | §2.4.3 p36: 231 interrupt sources | T18-1 p346: "Interrupt sources (204)" | INTC source count for MPC5607B undecided; the vector table (T18-x) must be read entry by entry before the INTC is sized |
| C-02 | MPC5607BRM | §2.4.18 p45: DMA_MUX "up to 64 potential request sources" | MPC5607BRMAD AD p2 (PDF 3): 59 sources onto 16 channels | The addendum is the later document; its value is preferred, but the source list in chapter 17 is to be checked |
| C-03 | MPC5607BRM | T21-3 p411: PARTNUM 0x5607 = 1.5 MB | F21-2 p411 reset row encodes 0x5604; F21-3 p412 reset row encodes FLASH_SIZE_1 0101 (512 KB) | Reset rows look carried over from a 512 KB part. The MIDR reset value for an MPC5607B is UNKNOWN until checked on silicon |
| C-04 | MPC5644A | MPC5644ARM p29 T1-1 and MPC5644A p5 T1: 486 INTC channels | AN4113 p3 T1: 476 channels | Reference manual governs (486, PSR 0-485 on p348) |
| C-05 | RM0017 | §2.2.3 p50: 148 interrupt sources | T114 p268: "Interrupt sources (142)" | As C-01, for SPC560B50 |
| C-06 | RM0017 | p47 T5 and §15: e200z0h | §2.2.3 p50: "core complex (e200z0)" | T5 and the core chapter are specific; e200z0h is taken. The two cores differ (BTB, separate buses; e200z0CORERM p1-1) |
| C-07 | MPC5607BRM p51 T3-1, RM0017 p53 T6 | mirror of "0x3F80000-0xC3FFFFFF" | MPC560XPRM p46 T2-1: mirror of 0xC3F8_0000-0xC3FF_FFFF | Typing error in the two manuals; the 512 KB window size only fits 0xC3F8_0000. Treated as UNKNOWN for those two parts until confirmed |
| C-08 | RM0017 | chapter 21 p367: "LIN Controller (LINFlex)" | chapter 5 p79 T11, p95 §5.2.2: boot via "LINFlexD_0" | Whether SPC560B50 LINFlex_0 is LINFlex or LINFlexD is UNKNOWN |
| C-09 | MPC5644ARM p54 T2-1 (also RM0029) | "Reserved 0xC3FC_7800-0xFFE6_7FFF" | the eTPU RAM rows 0xC3FC_8000-0xC3FD_37FF and PIT at 0xC3FF_0000 lie inside that range | Over-wide reserved row; the specific rows are taken |
| C-10 | MPC560XPRM p994 T34-4 | RCHW VLE bit "configures the MMU for the boot block" | e200z0CORERM p2-7: e200z0h has no MMU | Effect of RCHW[VLE] = 0 on an e200z0h part is UNKNOWN |
| C-12 | MPC560XPRM p993 T34-3 | pin A[3] labelled "ABS[2]" | §34.5.1 p993 list and T34-2: A[3] is ABS[1] | Typing error; ABS[1:0] = A[3:2] taken |
| C-11 | e200z4RM vs MPC5644ARM / RM0029 | core manual: e200z446n3, 4 KB I-cache, 16-entry TLB (p1-1, p1-3) | chip manuals: e200z448n3, 8 KB, 24 entries (MPC5644ARM p131; RM0029 p173) | Chip manuals govern; the in-tree `e200z446n3` model cannot be reused unchanged |

## BLOCKED and UNKNOWN

| ID | Item | MCU | Status | Reason |
| --- | --- | --- | --- | --- |
| U-01 | PVR value of e200z0h | 006, 007, 019 | UNKNOWN | e200z0CORERM p2-10 gives the field layout only; no chip manual gives a value |
| U-02 | PVR Version field and PVR[16:31] of e200z448n3 | 008, 020 | UNKNOWN | e200z4RM gives Version 0101 for e200z446n3 only; PVR[16:31] come from SoC inputs that the chip manuals do not list |
| U-03 | SVR value | all five | UNKNOWN | "SoC specific" (e200z0CORERM p2-11); no value in any chip manual on hand |
| U-04 | MIDR reset value | 007 | UNKNOWN | C-03 |
| U-05 | INTC source count and vector table | 007, 019 | UNKNOWN | C-01, C-05 |
| U-06 | LINFlex_0 controller type | 019 | UNKNOWN | C-08 |
| U-07 | Silicon errata | all five | BLOCKED | No errata sheet for any of the five in `e200_references/`; only the MPC5607BRMAD and MPC5644A_AD document addenda |
| U-08 | IP block versions | all five | UNKNOWN | None of the manuals states a module version register value or IP revision; register compatibility with the MPC5744P models must be shown chapter by chapter |
| U-09 | e200z0h CPU model | 006, 007, 019 | NOT IMPLEMENTED | No e200z0 or e200z0h model in `target/ppc/cpu-models.h`; a VLE-only CPU (no Book E 32-bit encodings, no MMU) is new work |
| U-10 | e200z448n3 CPU model | 008, 020 | NOT IMPLEMENTED | Needs a 24-entry TLB1 and 8 KB I-cache variant of the existing e200z446n3 model, and a PVR (U-02) |
| U-11 | Mirror window base | 007, 019 | UNKNOWN | C-07 |
| U-12 | RCHW[VLE] on e200z0h | 006 | UNKNOWN | C-10 |
| U-13 | SPC560B50 variant to model | 019 | UNKNOWN | SRAM (32 KB or 48 KB), FlexCAN count and Nexus differ between SPC560B50L1/L3/L5 and B50B2 (RM0017 p47 T5); the brief does not name a variant |
| U-14 | Debug (JTAG / Nexus) | all five | NOT APPLICABLE to the first models | Recorded for completeness; QEMU uses its own gdbstub |
