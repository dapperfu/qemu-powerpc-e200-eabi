# Architecture matrix: SPC56EL60, SPC58NH92, S32R274, S32R372

e200 fork only. Not an upstream QEMU document and not for qemu-devel.

Part of the expansion's architecture matrix (brief section 6,
`plans/computer_add_more_chips.md`). Covers:

| ID | MCU | Status after this record |
| --- | --- | --- |
| MCU-021 | SPC56EL60 | Architecture established from RM0032; implementation NOT ASSESSED |
| MCU-022 | SPC58NH92 | Architecture established from RM0452; HSM BLOCKED; implementation NOT ASSESSED |
| MCU-017 | S32R274 | BLOCKED (no readable manual) |
| MCU-018 | S32R372 | BLOCKED (no document at all) |

No code is changed by this record. It says what the manuals on hand
establish and what they do not. Nothing here comes from another part's
manual, from memory or from QEMU's existing models.

## Sources

All four are `APPLICABLE` in `reference-manifest.tsv`; the SHA-256 of
each file was checked against the manifest before reading.

| Cite as | Manifest doc_id | ST document | Revision | Date | Manifest SHA-256 (prefix) |
| --- | --- | --- | --- | --- | --- |
| RM0032 | RM0032 | RM0032, DocID15265, "SPC56EL60 32-bit MCU family" | Rev 13 | 2014-02 | `9a391ea51113` |
| EL60-DS | SPC56EL60 | DocID15457, SPC56EL60x/EL54x/564L60x/564L54x data sheet | Rev 12 | 2015-07 | `29051d3f5237` |
| RM0452 | RM0452 | RM0452, "SPC58 H Line" reference manual | Rev 4 | 2021-06 | `03dd7b4543ea` |
| DS12304 | DS12304 | DS12304, SPC58EHx/SPC58NHx data sheet | Rev 5 | 2021-06 | `640ffc310699` |

Page numbers are the printed page numbers. In all four documents the
printed page equals the PDF page (RM0032 prints "1/1454" on PDF page 1
and "412/1454" on PDF page 412; RM0452 "58/3897" on PDF 58; DS12304
"132/147" on PDF 132; EL60-DS "153/165" on PDF 153), so no separate PDF
page is given.

Not used as a source:

- `e200z4RM` (Rev 0, 2009-10) is APPLICABLE to SPC56EL60 per the
  manifest and RM0032 p.165 footnote e points to it for reset settings.
  This record does not need it; nothing below is taken from it.
- RM0421 (SPC58xNx, N line) is RELATED, not APPLICABLE; SPC58NH92 is an
  H-line part (DS12304 p.132 Figure 53: "H = SPC58xHx family"). Not
  cited.
- RM0361 (GTM 1.5.5.1): RM0452 contains no occurrence of "GTM" or
  "Generic Timer" (full-text search of all 3897 pages). The GTM is not
  part of the SPC58NH92 as RM0452 describes it, so RM0361 does not apply
  to MCU-022.

---

## MCU-021 SPC56EL60

### Identity and document coverage

| Item | Value | Citation |
| --- | --- | --- |
| Family covered | SPC56ELxx; Table 1 column "SPC56EL60" | RM0032 p.66 Table 1 |
| Silicon cuts | cut1 0M78X, cut2 0N28C, cut3.0 0N89D, cut3.1 2N89D | RM0032 p.63 §1.4 |
| Part code | SPC56 E L 60 …: E = e200z4d dual core, L = SPC56XL family, 60 = 1 MB flash; packages L3 LQFP100, L5 LQFP144, C3 LFBGA257 | EL60-DS p.153 Figure 44 |
| MIDR1 PARTNUM | `0101_0110_0100_0011` (0x5643), "device with 1 MB flash memory"; full part number combines with MIDR2.PARTNUM[23:16] | RM0032 p.1357 Table 728 |
| MIDR2 reset | SF=1 (ST), FLASH_SIZE_1=0b0110 (1 MB), PARTNUM[23:16]=`0100_1100`, FR=1 | RM0032 p.1358 Figure 847, Table 729 |
| MIDR1 PKG | 0b01001 100-QFP, 0b01101 144-QFP, 0b01000 257-BGA | RM0032 p.1357 Table 728 |
| MIDR1 MAJOR/MINOR_MASK | cut1 0x0/0x0; cut2 0x1/0x0; cut3 0x1/0x1; cut3.1 0x1/0x2; cut3.2 0x1/0x3 | RM0032 p.1357 Table 728 |

### Cores

| Item | Value | Citation |
| --- | --- | --- |
| Exact core name | **e200z4d** ("referred to as the e200z4d when speaking of e200z4d-specific implementations") | RM0032 p.406 §18.1 |
| Physical cores | 2 × e200z4 ("in lock-step or decoupled operation") | RM0032 p.66 Table 1 |
| Core_0 / Core_1 | Two z4d core complexes, `z4d_0` and `z4d_1` | RM0032 p.322 Table 126 |
| PVR | Fixed fields: bits 0-5 `100000`, TYPE `010101` (e200z4d), VERSION `0100` ("e200z4d core on this device"), bits 28-31 `0001`. Reset row printed as 0x8154_0001 with MINREV = MAJREV = 0. Per-cut MINREV/MAJREV not given | RM0032 p.412 Figure 189, Table 165 |
| PIR | CPUID in bits 24-31, "core-dependent" reset; software-writable | RM0032 p.413 §18.3.1.2, Figure 190 |
| SVR | Field VER; reset row printed as all zeros | RM0032 p.413 §18.3.1.3, Figure 191 |
| Pipeline | Dual issue, 5 stages (IF, DEC, EX1, EX2, WB), in order | RM0032 p.71 §2.5.1 |
| GPRs | 32 × 64-bit | RM0032 p.71 §2.5.1; p.405 §18.1 |

#### Lockstep mode (LSM) and decoupled parallel mode (DPM)

| Item | Value | Citation |
| --- | --- | --- |
| Modes | LSM or DPM, selected statically at power-up; changed only through a full power-on reset | RM0032 p.164 §5.1 |
| Selection | User option bit in the flash shadow block, read through SSCM UOPS[UOPT]. RM0032 calls it `LSM_DPM` in chapter 5 and `LSM_DPMB` (bit 9) in Table 307: 1 = LSM (default), 0 = "single core/DPM" | RM0032 p.165 §5.4; p.166 §5.4.1; p.621 Table 307 |
| LSM: what the guest sees | Both cores execute the same commands in lock step; the replicated modules of the Sphere of Replication (SoR) act as pairs. One instruction stream, so one programmable CPU. The checker is not separately programmable | RM0032 p.164 §5.2 |
| LSM: check point | Redundancy Control Checker Units (RCCU) at the SoR outputs to the peripheral bus, flash and SRAM detect (do not prevent) divergence; FCCU signals the error | RM0032 p.164-165 §5.2; p.87 §2.5.36 |
| LSM: software init | Listed core registers (GPRs, CR, CTR, LR, ACC, SPRGs, SRR/CSRR/DSRR/MCSRR, IVPR, IVORs, DEC/TB, MAS0-4/6, ...) and SRAM power up random and must be initialised by software. Note: this paragraph says "MPC5643L" twice, not SPC56ELxx | RM0032 p.165 §5.2 |
| DPM: what the guest sees | Each core and its channel run independently; RCCUs disabled. Two independently programmable CPUs | RM0032 p.165 §5.3 |
| DPM: Core_1 start | Core_0 runs after reset, Core_1 held in reset and unclocked. Core_0 writes DPMBOOT[P2BOOT] (reset vector) and DPMBOOT[DVLE] (1 = VLE, 0 = Book E), then 0x5AF0 then 0xA50F to DPMKEY[KEY]. Core_1 then starts; it cannot be disabled by software afterwards. Repeating the sequence has no effect until the next short external/functional reset | RM0032 p.165 §5.3; p.167 §5.4.2.2; p.1382 Table 754; p.1383 Figure 870 |
| DPM: after short reset | Core_1 is enabled immediately if it was enabled before a short external or short functional reset | RM0032 p.165 §5.3 |
| DPMBOOT | SSCM base + 0x18; P2BOOT and DVLE used only in DPM; reset 0 | RM0032 p.1382 Figure 869, Table 754 |
| DPM: mode control | Recommended that Core_0 alone drives MC_ME mode changes; each core handles its own NMI | RM0032 p.167 §5.4.2.1 |
| Runtime switch | An LSM/DPM runtime switch is a critical fault (CF[23], CF[24]) | RM0032 p.585 Table 284 |
| Safety use | Safety-critical use requires LSM | RM0032 p.176 §8.2 |
| DPM performance | About 1.6 × LSM at the same frequency | RM0032 p.165 §5.3 |

#### Differences between LSM and DPM visible to software

| Resource | LSM | DPM | Citation |
| --- | --- | --- | --- |
| SRAM | 128 KB at 0x4000_0000-0x4001_FFFF | 64 KB at 0x4000_0000-0x4000_FFFF and 64 KB at 0x5000_0000-0x5000_FFFF; the 0x5000_0000 range cannot be accessed by eDMA_0 | RM0032 p.96 Tables 5, 6 |
| Platform peripherals (PBRIDGE, XBAR, MPU, SWT, STM, ECSM, eDMA, INTC) | One address in the 0xFFF0_0000 platform-0 range serves both replicas ("_0, _1") | `_0` at 0xFFF0_0000 range; `_1` at 0x8FF0_0000 range | RM0032 p.91-93 Table 3 |
| SEMA4 | Not listed | SEMA4_0 0xFFF2_4000, SEMA4_1 0x8FF2_4000 | RM0032 p.91-92 Table 3 |
| eDMA | eDMA_0 and eDMA_1 replicated | eDMA_0 only; "DMA_1 is not enabled in DPM"; DMA_MUX_1 disabled in DPM; platform-1 peripherals not accessible to DMA_0 | RM0032 p.93 Table 3 notes 3, 4; p.321 Table 125 note 1 |
| Crossbar | 4 masters × 3 slaves | 6 × 3: each XBAR also carries the other core on M5/M6 | RM0032 p.66 Table 1; p.322 Table 126 |
| Logical master IDs | Core_0 I/D = 0, eDMA_0 = 2, FlexRay = 3, Core_0 Nexus = 8 | Core_1 I/D = 1, eDMA_1 = 6, Core_1 Nexus = 9 added | RM0032 p.321 Table 125 |
| SWT default | LSM_DPMB and WATCHDOG_ENABLE select which SWTs start enabled | | RM0032 p.621 Table 308 |
| RCCU faults | CF[0]-CF[11] | RCCUs disabled; FCCU note reads "CF[0] and CF[9] donot run in DP mode", CF[10]/CF[11] "(run in DP mode)" | RM0032 p.585 Table 284 |

### ISA

| Item | Value | Citation |
| --- | --- | --- |
| Book E (32-bit Power ISA embedded) | Yes. Power ISA floating-point, load string and store string are not implemented; FP instructions trap | RM0032 p.405 §18.1; p.413 §18.3.2 |
| VLE | Yes (mixed 16/32-bit) | RM0032 p.66 Table 1; p.414 §18.3.2 |
| SPE | Signal processing extension APU, version 1.1 | RM0032 p.414 §18.3.2; p.72 §2.5.1 |
| Embedded FP | "Embedded floating-point unit, version 2", scalar and vector single precision in 64-bit GPRs | RM0032 p.407 §18.2; p.414 §18.3.2 |
| LSP | Not listed for this core | RM0032 p.414 §18.3.2 (list of extensions) |
| Other categories | ISEL, enhanced debug, debug notify halt, machine check, WAIT, volatile context save/restore, cache line locking, enhanced reservations | RM0032 p.414 §18.3.2 |
| Exceptions | Book E model with SRR/CSRR/DSRR/MCSRR save/restore pairs; IVPR, IVOR0-15 and IVOR32-34 | RM0032 p.414 Table 168; p.411 Figure 187; p.165 §5.2 |

### MMU, MPU, caches, endianness

| Item | Value | Citation |
| --- | --- | --- |
| Core MMU | 16-entry fully associative TLB, EIS MMU architecture, tlbre/tlbwe/tlbsx/tlbsync/tlbivax | RM0032 p.409 §18.2.3 |
| Boot TLB | SSCM rewrites TLB entry 0 to a 4 KB page holding the reset vector, VLE attribute from the RCHW | RM0032 p.168-169 §6.2.1 |
| System MPU | 16 regions, 32-byte granularity, per-master rights; replicated per channel | RM0032 p.72 §2.5.3 |
| Instruction cache | 4 KB, 2- or 4-way configurable, 256-bit line, EDC, line locking | RM0032 p.71 §2.5.1; p.408 §18.2.2 |
| Data cache | None | RM0032 p.71 §2.5.1 |
| Endianness | Load/store unit supports big and little endian; PBRIDGE has a byte endianness swap capability | RM0032 p.408 §18.2.1.3; p.76 §2.5.11 |

### Memory map

| Region | Range | Citation |
| --- | --- | --- |
| Flash, 1 MB | 0x0000_0000-0x000F_FFFF in four partitions: 16 + 48 + 48 + 16 KB, 2 × 64 KB, 2 × 128 KB, 2 × 256 KB. 0x0000_0000 maps test flash when SSCM SCTR[TFE] is set | RM0032 p.91 Table 3 and note 1; p.73 §2.5.5 |
| Shadow block | 0x00F0_0000, 16 KB | RM0032 p.91 Table 3 |
| Flash emulation mapping | 0x0100_0000 | RM0032 p.91 Table 3 |
| SRAM | See LSM/DPM table above | RM0032 p.96 Tables 5, 6 |
| Platform-1 peripherals (DPM only) | 0x8FF0_0000-0x8FF4_BFFF | RM0032 p.91-92 Table 3 |
| Off-platform peripherals | 0xC3F8_8000-0xC3FF_7FFF, mirrored to 0xFFE8_0000-0xFFEF_FFFF; 0xFFE0_0000-0xFFE7_BFFF; 0xFFF9_0000-0xFFFF_FFFF | RM0032 p.92-93 Table 3 |
| Platform-0 peripherals | 0xFFF0_0000-0xFFF4_BFFF | RM0032 p.92-93 Table 3 |
| Reserved space | All memory not in Table 3 is reserved; access "may produce undesirable results" | RM0032 p.91 §3 |

### Peripherals

Base addresses from RM0032 p.91-93 Table 3 (cross-checked with Table 4,
p.93-95). Each slot is 16 KB. "Mode" is LS/DP as printed. RM0032 does
not give IP block revision numbers for any module; the only version
statements are the FlexRay protocol (V2.1 Rev. A, p.70 §2.4) and
FlexCAN 2.0B (p.69 §2.4).

| Module | Base | PCTL | Mode |
| --- | --- | --- | --- |
| FLASH0 configuration | 0xC3F8_8000 | 66 | LS/DP |
| SIUL | 0xC3F9_0000 | 68 | LS/DP |
| WKPU | 0xC3F9_4000 | 69 | LS/DP |
| SSCM | 0xC3FD_8000 | 86 | LS/DP |
| MC_ME | 0xC3FD_C000 | 87 | LS/DP |
| MC_CGM | 0xC3FE_0000 | 88 | LS/DP |
| MC_RGM | 0xC3FE_4000 | 89 | LS/DP |
| MC_PCU | 0xC3FE_8000 | 90 | LS/DP |
| PIT (1 × 4 ch) | 0xC3FF_0000 | 92 | LS/DP |
| STCU | 0xC3FF_4000 | 93 | LS/DP |
| ADC_0, ADC_1 | 0xFFE0_0000, 0xFFE0_4000 | 32, 33 | LS/DP |
| CTU | 0xFFE0_C000 | 35 | LS/DP |
| eTimer_0, _1, _2 | 0xFFE1_8000, 0xFFE1_C000, 0xFFE2_0000 | 38-40 | LS/DP |
| FlexPWM_0, _1 | 0xFFE2_4000, 0xFFE2_8000 | 41, 42 | LS/DP |
| LINFlexD_0, _1 | 0xFFE4_0000, 0xFFE4_4000 | 48, 49 | LS/DP |
| CRC | 0xFFE6_8000 | 58 | LS/DP |
| FCCU | 0xFFE6_C000 | 59 | LS/DP |
| SWG | 0xFFE7_8000 | 62 | LS/DP |
| PBRIDGE | 0xFFF0_0000 (LS: _0,_1; DP: _0), 0x8FF0_0000 (DP: _1) | — | |
| XBAR | 0xFFF0_4000 / 0x8FF0_4000 | — | as PBRIDGE |
| MPU | 0xFFF1_0000 / 0x8FF1_0000 | — | as PBRIDGE |
| SEMA4 | 0xFFF2_4000 / 0x8FF2_4000 | — | DP only |
| SWT | 0xFFF3_8000 / 0x8FF3_8000 | — | as PBRIDGE |
| STM | 0xFFF3_C000 / 0x8FF3_C000 | — | as PBRIDGE |
| ECSM | 0xFFF4_0000 / 0x8FF4_0000 | — | as PBRIDGE |
| eDMA | 0xFFF4_4000 (LS: _0,_1; DP: _0 only) | — | |
| INTC | 0xFFF4_8000 / 0x8FF4_8000 | — | as PBRIDGE |
| DSPI_0, _1, _2 | 0xFFF9_0000, 0xFFF9_4000, 0xFFF9_8000 | 4-6 | LS/DP |
| FlexCAN_0, _1 | 0xFFFC_0000, 0xFFFC_4000 | 16, 17 | LS/DP |
| DMA_MUX | 0xFFFD_C000 | 23 | LS/DP (DMA_MUX_1 disabled in DP) |
| FlexRay | 0xFFFE_0000 | 24 | LS/DP |
| BAM | 0xFFFF_C000 | 31 | LS/DP |

Package limits: eTimer_2 has external I/O only on BGA; FlexPWM_1 only
on BGA; LBGA257 is a development package only (RM0032 p.67 Table 1
notes 1-3).

### Interrupts

| Item | Value | Citation |
| --- | --- | --- |
| INTC | 256 sources: 248 peripheral, 8 software-settable; 9-bit vector; 16 priorities; software or hardware vector mode per processor (INTC_BCR[HVEN_PRC0]) | RM0032 p.939 §29.1.1; p.940 §29.1.3; p.941 |
| Replication | INTC replicated per processor; in DPM INTC_0 at 0xFFF4_8000 and INTC_1 at 0x8FF4_8000 | RM0032 p.76 §2.5.12; p.92-93 Table 3 |
| Source table | One table for INTC_0 and INTC_1 | RM0032 p.961 Table 480 |
| Inter-processor | Software-settable requests let processors interrupt each other | RM0032 p.939 §29.1.1 |

### Reset and boot

| Item | Value | Citation |
| --- | --- | --- |
| Boot modes | Single chip (flash) or serial boot (SCI or CAN, via BAM); static mode if nothing bootable | RM0032 p.168 §6.1 |
| Pin selection | FAB = 1 forces serial boot; ABS[2,0] 00 = SCI, 01 = CAN | RM0032 p.168 Table 15 |
| Boot sector search | 0x0000_0000, 0x0000_4000, 0x0001_0000, 0x0001_C000, 0x0002_0000, 0x0003_0000; lowest valid wins; not run on short reset | RM0032 p.169 §6.3, §6.3.1 |
| RCHW | Halfword at sector offset 0: BOOT_ID = 0x5A, plus VLE bit; reset vector at offset 0x04 | RM0032 p.170-171 §6.3.2, Figure 7 |
| BAM | ROM at 0xFFFF_C000; cut2 uses ROM and shadow flash, cut3 ROM only | RM0032 p.93 Table 3; p.63 §1.4 |
| Static mode | SAFE mode, core executes wait; SWT eventually resets | RM0032 p.172 §6.4.6 |
| Boot BIST | MBIST and LBIST on every destructive or long external reset, before software runs | RM0032 p.176 §8.3.1 |
| Security | NVSCI 0x55AA = unsecured; 64-bit NVPWD backdoor; JTAG CENSOR_CTRL unlock | RM0032 p.173-175 §7.1 |

### Clocking

| Item | Value | Citation |
| --- | --- | --- |
| Core clock | Up to 120 MHz | RM0032 p.66 Table 1; p.69 §2.4 |
| Sources | 16 MHz IRCOSC (safe clock), 4-40 MHz XOSC, two FMPLLs (FMPLL_0 system, FMPLL_1 auxiliary for FlexRay and motor control) | RM0032 p.67 Table 1; p.77-78 §2.5.13-2.5.16; p.249 Figure 69 |
| Monitoring | CMU_0/1/2 on system, motor-control and FlexRay clocks | RM0032 p.249 Figure 69; p.586 Table 285 |
| Modes | MC_ME chip modes (DRUN, RUN0, SAFE, ...) in both LSM and DPM | RM0032 p.164 §5.1; p.167 §5.4.2.1 |

### DMA

16-channel eDMA, TCDs in SRAM, replicated per channel in LSM; only
eDMA_0 in DPM; DMA_MUX feeds it (RM0032 p.72-73 §2.5.4; p.93 Table 3;
p.321 Table 125).

### Safety modules

| Module | Role | Citation |
| --- | --- | --- |
| RCCU | Checks all SoR outputs; itself duplicated | RM0032 p.87 §2.5.36 |
| FCCU | 32 critical + 32 non-critical faults; reactions: IRQ, short/long functional reset, NMI, SAFE request, FCCU_F pins; fake-fault injection | RM0032 p.536-537 §23.1-23.2 |
| FCCU map | CF[0]-CF[11] RCCU out-of-lock (cores, DMA_MUX, PBRIDGE, XBAR, SRAM, PFLASHC); CF[14]/[15] SWT; CF[16]/[17] ECSM uncorrectable; CF[23]/[24] LSM/DPM switch; NCF[0]-[11] core watchdogs, PLL lock, CMU, ECC correction, ADC self test | RM0032 p.584-586 Tables 284, 285 |
| ECSM | ECC reporting and SRAM error injection | RM0032 p.75 §2.5.10 |
| STCU | Boot-time MBIST/LBIST | RM0032 p.176 §8.3.1 |
| SWT, STM, TSENS | Replicated | RM0032 p.66-67 Table 1 |
| SEMA4, CRC, CMU, PMU, REG_PROT | Present | RM0032 p.66 Table 1 (SEMA4); p.87 §2.5.35 (CRC); p.274 §13 (CMU); p.1188 §40 (PMU); p.1200 §41 (REG_PROT) |

### Debug

Nexus class 3+ per core (RM0032 p.67 Table 1; p.407 §18.2); JTAGC
selects Core_0 or Core_1 TDO, status and RDY outputs and offers
`ACCESS_AUX_TAP_CORE_1` (RM0032 p.975, p.979). Nexus accesses share the
core's MPU master ID (RM0032 p.321 Table 125 note 2).

### Errata on hand

None. The manifest has no errata sheet for SPC56EL60.

---

## MCU-022 SPC58NH92

### Identity and document coverage

| Item | Value | Citation |
| --- | --- | --- |
| Manual coverage | RM0452 covers "SPC58xHx"; the part code makes SPC58NH92 an H-line part ("H = SPC58xHx family") | RM0452 p.1 Overview; DS12304 p.132 Figure 53 |
| Part code | SPC58 N H 92 …: N = triple computing e200z4 core (CPU_2 + CPU_1 + CPU_0), E = dual (CPU_2 + CPU_0); 92 = 10 MB | DS12304 p.132 Figure 53 |
| SPC58NH92 order codes | SPC58NH92E5 (eTQFP144), SPC58NH92E7 (eLQFP176), SPC58NH92C3 (FPBGA302), SPC58NH92C5 (FPBGA386) | DS12304 p.2 Table 1 |
| Manifest note | The manifest notes "SPC58NH92E5/E7/C3"; DS12304 Table 1 also lists SPC58NH92C5. The manifest row should be corrected in its own commit | DS12304 p.2 Table 1 |
| Other code fields | Speed/temperature F/H/P/R; option 0/T/G/E/P/M; security C/E/H/I; silicon revision 0/1 | DS12304 p.132 Figure 53 |
| SIUL2_MIDR1 | PARTNUM default 0x584A; PKG 01100 BGA302, 01010 BGA386, 01101 QFP144, 10001 QFP176; MAJOR/MINOR_MASK set at factory | RM0452 p.499-500 Table 234 |
| SIUL2_MIDR2 | SF = 1 (ST); reset row printed `1100 1001 0000 0000 0100 1000 0000 0000` (FLASH_SIZE_1, FLASH_SIZE_2, FAMILYNUM) | RM0452 p.500 Figure 140, Table 235 |

### Cores

RM0452 is not consistent in naming the cores. The device-specific
chapters (2, 7, 14, 15) use **e200z4256n3** for the main cores and
**e200z4246** for the checker. The introduction says "up to three
e200z425 processor cores" (p.58), the debug chapters say e200z425n3
(p.400, p.422, p.3512-3553), and the debug-support chapter refers the
reader to "Core (e200z420n3)" sections (p.3236, p.3252, p.3281, p.3293,
p.3312). This record takes e200z4256n3 / e200z4246 from the tables
that define the cores (p.58 Table 2; p.121 §7.2; p.425 §14). The
e200z420n3 references read as cross-references carried over from
another manual and are not treated as identifying a core.

| Core | Exact name | Role | Programmable | Citation |
| --- | --- | --- | --- | --- |
| Main Core_0 | e200z4256n3 | Processing shell, no checker | Yes | RM0452 p.58 Table 2; p.121 §7.2; p.425 §14 |
| Main Core_2 | e200z4256n3 | Processing shell, **boot core**, delayed-lockstep with Checker Core_2s | Yes | RM0452 p.58 Table 2; p.121 §7.2; p.300 §8.1; p.313 Table 128 |
| Checker Core_2s | e200z4246 | Lockstep replica of Core_2 only | **No**: no system bus, cannot execute user code independently | RM0452 p.58 Table 2; p.431 §14.3.8 |
| Main Core_1 | e200z4256n3 | Streaming shell, no checker | Yes | RM0452 p.58 Table 2; p.121 §7.2 |
| HSM core | e200z0 (no further suffix given), up to 100 MHz | Hardware Security Module | Yes, inside HSM; details in a separate Security Reference Manual | RM0452 p.58 §2.1.2; p.121 §7.2 |

Independently executing application cores: 3 (Core_0, Core_1, Core_2),
plus the HSM e200z0. Physical e200z4 cores: 4 including the checker
(RM0452 p.425 §14). The shells are heterogeneous in their bus
connections: Core_0 and Core_2 sit on XBAR_1, Core_1 on XBAR_0
(RM0452 p.130 Table 24; p.132 Table 27).

| Item | Value | Citation |
| --- | --- | --- |
| Checker / main difference | e200z4246 = e200z4256n3 without IMEM, ICACHE, DMEM, DCACHE; its bus interfaces are driven by the delayed lockstep logic | RM0452 p.431 §14.3.8 |
| Lockstep delay | Two clock cycles between main and checker | RM0452 p.114-116 §6.4.2 |
| Checker enable | UTEST Miscellaneous DCF client: CHKR_2s_EN (bit 8, reset 1 = enabled), CHKR_INTC_EN (bit 9); CHKR_INTC_EN must be 1 if any checker is enabled | RM0452 p.336 Table 137 |
| LSM off | Disabled by the DCF above, and automatically while the main core is in debug mode. With the checker disabled, Core_2 runs as an ordinary independent core. No DPM: main and checker cannot run different software. Out of lock needs a destructive or functional reset | RM0452 p.116 §6.4.2 |
| LSM status | Read from an FCCU register | RM0452 p.116 §6.4.2 |
| Checker clocking | Clocked with its main core; can be clock-gated (e.g. afterrun) | RM0452 p.350 |
| PVR, SVR | SPR 287 and 1023, read only; reset value given as "—" in Table 20. **Values UNKNOWN** | RM0452 p.122 Table 19; p.124-126 Table 20 |
| PIR | `0x0000_00 ‖ p_cpuid[0:7]`; p_cpuid values per core not given | RM0452 p.126 Table 20 |
| GPRs | 32-bit | RM0452 p.425 §14.1 |
| Pipeline | Dual issue, 5 stages, in order | RM0452 p.426 §14.2; p.427 §14.3 |
| Frequency | Up to 200 MHz (e200z4256n3), 100 MHz (e200z0) | RM0452 p.58 §2.1.2 |

### ISA

| Item | Value | Citation |
| --- | --- | --- |
| VLE | Yes; PowerISA 2.06 VLE | RM0452 p.425 §14.1; p.426 §14.2 |
| Book E 32-bit fixed-length encoding | **Not supported**: "The base PowerISA 2.06 fixed-length 32-bit instruction set is not directly supported" | RM0452 p.425 §14.1 |
| EFPU2 | Yes, single precision, in the 32-bit GPRs | RM0452 p.425 §14.1; p.426 §14.2; p.428 |
| LSP | Yes, on Core_0, Core_1 and Core_2. The block diagram labels LSP on only one core; the text and Table 3 say all three | RM0452 p.60 §2.1.5; p.63 Table 3; p.426 §14.2; cf. p.66 Figure 2 |
| SPE / SPE2 | Not listed; SPEFSCR is named "LSP/EFP APU status and control register" | RM0452 p.122 Table 19 |
| Other APUs | Performance monitor APU | RM0452 p.426 §14.2 |
| Reservations | Data reservations lock the XBAR master port; instruction fetches cannot | RM0452 p.121 §7.2 |
| Exceptions | IVPR-based fixed offsets (IVPR0:23 ‖ 0x00, 0x10, … 0xB0); external input non-autovectored form IVPR0:15 ‖ (IVPR16:29 \| p_voffset) ‖ 00. No IVORs | RM0452 p.456-466 §15.7 |

### MPU, MMU, caches, local memory, endianness

| Item | Value | Citation |
| --- | --- | --- |
| MMU | None: MMUCFG reports no TLB, one MPU structure, MMU architecture version 3.1 | RM0452 p.467-468 §15.8.6, Table 218 |
| Core MPU | 24-entry range table (6 instruction, 12 data, 6 either), 1 byte to 4 GB ranges, 8-bit PID | RM0452 p.426 §14.2; p.430 §14.3.4 |
| System MPU | SMPU_0..3, 24 descriptors per XBAR | RM0452 p.64 Table 3; p.137-140 §7.3.4 |
| Caches (e200z4256n3) | 16 KB I-cache, 8 KB D-cache, 2-way, write-through, EDC | RM0452 p.430 §14.3.5 |
| Local memory | 32 KB IMEM and 64 KB DMEM per main core, SECDED ECC; none on the checker | RM0452 p.430 §14.3.6 |
| Endianness | **UNKNOWN** for the core: RM0452 does not state whether the e200z4256n3 supports little-endian accesses or how they are selected | (searched RM0452; only peripheral-specific statements found, e.g. p.731, p.1667) |

### Memory map

RM0452 p.76 Table 5. Access to reserved space returns a transfer
error (p.76 §5), except reserved OctalSPI and SDMMC space, which gives
no error (p.80 Table 9 note 2; p.81 Table 10 note 1).

| Region | Range | Citation |
| --- | --- | --- |
| Flash controller space | 0x0040_0000-0x0FFF_FFFF | RM0452 p.76 Table 5 |
| UTEST, BAF | 0x0040_0000 (16 KB UTEST), 0x0040_4000 (16 KB BAF) | RM0452 p.76 Table 6 |
| HSM code / data flash | 0x0060_8000-0x0063_7FFF (32 + 64 + 96 KB); 0x0068_0000-0x0068_7FFF (2 × 16 KB) | RM0452 p.77 Table 6 |
| EEPROM (data flash) | 0x0080_0000-0x0083_FFFF, 4 × 64 KB | RM0452 p.77 Table 6 |
| Code flash | 0x00FC_0000-0x019B_FFFF for 10 MB; block sizes and RWR/RWW partitions as listed | RM0452 p.77-79 Table 6; DS12304 p.133-136 Tables 74, 75 (per-size options) |
| System RAM | PRAMC_0 0x4002_8000-0x4006_7FFF (256 KB), PRAMC_1 0x4006_8000-0x400A_7FFF (256 KB), PRAMC_2 standby 0x400A_8000-0x400E_7FFF (8 + 120 + 128 KB), PRAMC_3 0x400E_8000-0x4013_7FFF (320 KB), HSM emulated registers overlaid at 0x4013_7FC0-0x4013_7FE3 | RM0452 p.79 Table 7; DS12304 p.136 Table 76 |
| RAM table gap | Table 7 lists 0x4000_0000-0x4001_7FFF as reserved and starts PRAMC_0 at 0x4002_8000; 0x4001_8000-0x4002_7FFF is not listed | RM0452 p.79 Table 7 |
| Core local RAM | IMEM/DMEM at 0x5000_0000/0x5080_0000 (CPU_0), 0x5100_0000/0x5180_0000 (CPU_1), 0x5200_0000/0x5280_0000 (CPU_2); BAF uses part of CPU_2 DMEM | RM0452 p.79-80 Table 8 |
| OctalSPI | 0x6000_0000 (CS2), 0x7000_0000 (CS1), registers from 0x8000_0000 | RM0452 p.80 Table 9 |
| SDMMC | 0x9100_0000-0x9100_0233 | RM0452 p.81 Table 10 |
| PBRIDGE_2, _1, _0 | 0xF400_0000, 0xF800_0000, 0xFC00_0000 (64 MB each) | RM0452 p.76 Table 5 |

### Peripherals

From RM0452 Tables 11-13 (p.81-90). Slots are 16 KB unless shown.
RM0452 gives no IP block revisions; standards named in chapter 2 are
noted where they bound the model. Clock and oscillator digital
interfaces share the 0xF7FB_0000 page (p.85 Table 11).

| Module | Base | Bridge | Notes / citation |
| --- | --- | --- | --- |
| XBAR_1, SMPU_1, SMPU_3, XBIC_1 | 0xF400_8000, 0xF401_4000, 0xF401_8000, 0xF401_C000 | 2 | p.81 |
| PCM_0, PFLASH_1, SEMA42 | 0xF402_8000, 0xF403_4000, 0xF403_C000 | 2 | p.81 |
| INTC_1 | 0xF404_4000 | 2 | p.81 |
| SWT_0 (core 0), SWT_2 (core 2), SWT_3 (security) | 0xF405_0000, 0xF405_8000, 0xF405_C000 | 2 | p.81-82 |
| STM_0 (core 0), STM_2 (core 2) | 0xF406_8000, 0xF407_0000 | 2 | p.82 |
| eDMA_1 (64 ch) | 0xF40A_4000 | 2 | p.82; p.170 Figure 18 |
| PRAM_2, PRAM_3, TDM_0 | 0xF40A_8000, 0xF40A_C000, 0xF40E_4000 | 2 | p.82 |
| BCTU_0, STDBY_CTU_0, eMIOS_0, GST_0 | 0xF7C3_0000, 0xF7C3_4000, 0xF7C3_8000, 0xF7D5_0000 | 2 | p.82 |
| SAR_ADC_12bit_0, _2, 10bit_STDBY, 12bit_B0 (supervisor) | 0xF7E0_0000, 0xF7E0_4000, 0xF7E3_4000, 0xF7E3_C000 | 2 | p.82 |
| PSI5_0, FLEXRAY_0 | 0xF7E4_0000, 0xF7E5_0000 | 2 | p.82 |
| IIC_0, IIC_2 | 0xF7E6_8000, 0xF7E6_C000 | 2 | p.83 |
| DSPI_0, 2, 4, 6, 8 | 0xF7E7_0000 + 0x4000 steps to 0xF7E8_0000 | 2 | p.83 |
| LINFlexD_0, 2, …, 22 | 0xF7E8_C000 + 0x4000 steps to 0xF7EB_8000 | 2 | p.83 |
| CAN_SUB_0 message RAM, M_CAN_0..3 | 0xF7ED_4000; 0xF7ED_C000, 0xF7EE_8000, 0xF7EE_C000, 0xF7EF_0000 | 2 | p.83; M_CAN to ISO 11898-1:2015 (p.64 Table 3) |
| HSM host interface | 0xF7F3_0000 | 2 | p.83 |
| DTS, JDC, STCU2, JTAGM, MEMU, IMA, CRC_0 | 0xF7F3_8000, 0xF7F3_C000, 0xF7F4_4000, 0xF7F4_8000, 0xF7F5_0000, 0xF7F5_4000, 0xF7F6_4000 | 2 | p.84 |
| DMAMUX_0, DMAMUX_2 | 0xF7F6_C000, 0xF7F6_C200 (512 B each) | 2 | p.84 |
| PSI5_S, PIT_0, RTC/API, WKPU_0 | 0xF7F7_8000, 0xF7F8_4000, 0xF7F9_4000, 0xF7F9_8000 | 2 | p.84 |
| MC_PCU, PMC_DIG, MC_RGM | 0xF7FA_0000 (1 KB), 0xF7FA_0400, 0xF7FA_8000 | 2 | p.84 |
| RC16M, RC1024K, OSC40M, OSC32K, PLL_DIG, PLL_DIG_ETH, CMU_0 | 0xF7FB_0000, …0040, …0080, …00C0, …0100, …0140, …0200 (64 B each) | 2 | p.85 |
| MC_CGM, MC_ME, SIUL2 | 0xF7FB_0600, 0xF7FB_8000, 0xF7FC_0000 | 2 | p.85 |
| FLASH_0, FLASH_ALT_0, PASS, SSCM, BAR | 0xF7FE_0000, 0xF7FE_4000, 0xF7FF_4000, 0xF7FF_8000, 0xF7FF_C000 | 2 | p.85 |
| eMIOS_1, SAR_ADC_12bit_1, _3, PSI5_1, IIC_1, IIC_3 | 0xFBC3_8000, 0xFBE0_0000, 0xFBE0_4000, 0xFBE4_0000, 0xFBE6_8000, 0xFBE6_C000 | 1 | p.86 |
| DSPI_1, 3, 5, 7, 9 | 0xFBE7_0000 + 0x4000 steps to 0xFBE8_0000 | 1 | p.86 |
| LINFlexD_1, 3, …, 23 | 0xFBE8_C000 + 0x4000 steps to 0xFBEB_8000 | 1 | p.86 |
| CAN_SUB_1 message RAM, M_CAN_1..4 | 0xFBED_4000; 0xFBEE_4000-0xFBEF_0000 | 1 | p.86-87 |
| FCCU, CRC_1, DMAMUX_1/_3, PIT_1, WKPU_1 | 0xFBF5_8000, 0xFBF6_4000, 0xFBF6_C000/_C200, 0xFBF8_4000, 0xFBF9_8000 | 1 | p.87 |
| CMU_1..CMU_18 (not all numbers used) | 0xFBFB_0200-0xFBFB_063F, 64 B each | 1 | p.88 |
| XBAR_0, XBAR_2, XBIC_Concentrator_0, SMPU_0, SMPU_2, XBIC_0 | 0xFC00_4000, 0xFC00_8000, 0xFC00_C000, 0xFC01_0000, 0xFC01_4000, 0xFC01_8000 | 0 | p.88-89 |
| PRAM_0, PRAM_1, PFLASH_0 | 0xFC02_0000, 0xFC02_4000, 0xFC03_0000 | 0 | p.89 |
| SWT_1 (core 1), STM_1 (core 1) | 0xFC05_4000, 0xFC06_C000 | 0 | p.89 |
| eDMA_0 (16 ch), XBIC_2 | 0xFC0A_0000, 0xFC0B_0000 | 0 | p.89; p.170 Figure 18 |
| eMIOS_2, ETHERNET_0, ETHERNET_1 | 0xFFC3_8000, 0xFFC5_4000, 0xFFC5_8000 | 0 | p.89 |
| DSPI_LP, PCM_1 | 0xFFE7_0000, 0xFFE7_4000 | 0 | p.89 |
| CAN_SUB_2/3 message RAM, M_CAN_1..4 each | 0xFFED_4000, 0xFFED_8000; 0xFFEE_4000-0xFFF0_0000 | 0 | p.89-90 |
| CRC_2, DMAMUX_4 | 0xFFF6_4000, 0xFFF6_C000 | 0 | p.90 |

Table defects noticed while reading (recorded, not resolved): p.83
row "0xF7E70000 0xF7E6FFFF Reserved" has end below start; p.84
"0xF7F6C400 0xF7F77FF" is missing a digit; p.89 lists
0xFFED8000 as both CAN_SUB_3_MESSAGE_RAM and the start of a reserved
range; p.90 "0xFFE04000 0xFFF63FFF Reserved" overlaps listed modules;
p.90 gives DMAMUX_4 a 16384-byte size while DMAMUX_0..3 are 512 bytes.

### Interrupts

| Item | Value | Citation |
| --- | --- | --- |
| INTC | One INTC (INTC_1, 0xF404_4000), in lockstep with its checker | RM0452 p.60 §2.1.5; p.81 Table 11; p.336 Table 137 |
| Processors served | Three: "the safety core, the processing core and the streaming core" | RM0452 p.141 §7.3.6.1 |
| Sources | Feature list "> 710 sources"; Table 37 numbers sources up to IRQ 951 (gaps reserved); IRQ 0-31 software-settable (SSCIR) | RM0452 p.65 Table 3; p.141-168 Table 37 |
| Priorities | 64 | RM0452 p.578 §23; p.580 |
| Inter-processor | Software-settable requests between processors | RM0452 p.578 §23 |
| HSM interrupts | In the Security Reference Manual (not on hand) | RM0452 p.169 §7.3.6.4 |

### Reset, boot and core release

| Item | Value | Citation |
| --- | --- | --- |
| Reset phases | MC_RGM: POWERUP, PHASE0, PHASE1-3 [DEST]/[FUNC], IDLE; destructive vs functional | RM0452 p.301-303 §8.2.2, Figure 45 |
| Configuration | SSCM reads DCF records from TEST and UTEST flash in PHASE3[DEST], configures STCU2 and memory, writes reset vectors to MC_ME | RM0452 p.302 §8.2.4; p.307 §8.3.6 |
| Boot core | Core_2 woken after reset; Checker Core_2 and HSM may be (DCF) | RM0452 p.300 §8.1; p.59 §2.1.3 |
| Boot vector | MC_ME CADDR of the boot CPU, written by SSCM (or restored from MC_RGM on wake from standby) | RM0452 p.310 §8.3.12.1 |
| SSCM boot record | Tag 0x5A at offset 0, start address at offset 4; search 0x00FC_0000, 0x00FC_4000, 0x00FC_8000, 0x00FC_C000, 0x0100_0000, 0x0102_0000, then 0x0040_4000 (BAF block, factory record pointing to BAF). No VLE flag (the core is VLE only) | RM0452 p.312 Tables 126, 127 |
| BAF boot record | Tag 0xA5, CPU enable flags (bit 29 CPU_1, 30 CPU_0, 31 CPU_2), CPU_2 reset vector at offset 4; same first six locations | RM0452 p.313 Tables 128-130 |
| BAF | Serial boot over CAN or LIN/UART | RM0452 p.60 §2.1.5 |
| HSM start | Start address from an SSCM boot record | RM0452 p.314 §8.3.12.3 |
| Core release | MC_ME ME_CCTLn enables a core per chip mode; ME_CADDRn holds its start address and RMC (reset on next mode change). Mapping: CCTL0/CADDR0 = Core_2, CCTL1/CADDR1 = Core_0, CCTL3/CADDR3 = Core_1, CCTL4/CADDR4 = HSM. ME_CCTL0 reset 0x00FE (Core_2 running in DRUN, SAFE, TEST, RUN0-3); CCTL1, CCTL3 reset 0 | RM0452 p.3168-3169 register map; p.3207-3215 §64.3.2.28-35 |
| Chip modes | RESET, DRUN, SAFE, TEST, RUN0-3, HALT0, STOP0, STANDBY0; BAF runs in DRUN | RM0452 p.3162-3164 §64.1.3, Table 2012 |

### Clocking

| Item | Value | Citation |
| --- | --- | --- |
| Sources | XOSC, 16 MHz IRCOSC (boot and fallback), PLL0, PLL1 | RM0452 p.674 §26 |
| System clock | SYS_CLK for both shells, may be frequency modulated; peripherals on separate stable clocks | RM0452 p.674 §26; p.60 §2.1.5 |
| Bus speeds | XBARs 200 MHz; peripherals at 200 MHz or 50 MHz; INTC clock 100 MHz in latency figures | RM0452 p.59 §2.1.4; p.168 §7.3.6.3 notes c, d |
| Dividers | In MC_CGM except the HSM clock divider | RM0452 p.675 §26.2 |
| Monitoring | CMU_0..CMU_18; CMU1-17 reference IRCOSC | RM0452 p.675; p.85, p.88 |

### DMA

| Item | Value | Citation |
| --- | --- | --- |
| eDMA_1 | 64 channels, XBAR_1 master M2, four DMACHMUX | RM0452 p.132 Table 27; p.170 Figure 18 |
| eDMA_0 | 16 channels, XBAR_0 master M2, one DMACHMUX | RM0452 p.130 Table 24; p.170 Figure 18 |
| DMACHMUX | 16 channels each | RM0452 p.173 |
| Total | 80 channels | RM0452 p.64 Table 3 |

### Crossbars and master IDs

XBAR_0 (streaming) masters: Core_1 I/D, eDMA_0, concentrator 0
(FlexRay/Ethernet_0), Ethernet_1, cross-links from XBAR_2 and XBAR_1
(RM0452 p.130 Table 24). XBAR_1 (processing) masters: Core_2 I/D,
eDMA_1, Core_0 I/D on M4/M5, HSM, cross-link from XBAR_0 (RM0452 p.132
Table 27; the text says eight masters, the table lists seven). SMPU
logical master IDs: 0-2 Core0-2, 3 eDMA_0, 4 Ethernet_0, 5 FlexRay_0,
6 SDMMC, 8-10 Core0-2 debug, 11 eDMA_1, 13 Ethernet_1, 14 HSM (RM0452
p.136 Table 34; it spells Core0 "z42560n3_0").

### Safety modules

| Module | Citation |
| --- | --- |
| Delayed lockstep of Core_2 and INTC with RCCUs | RM0452 p.99 §6.4.1.6; p.114-116 §6.4.2 |
| FCCU (0xFBF5_8000), FOSU | RM0452 p.99-114 §6.4.1.7-6.4.1.9; p.87 Table 12 |
| End-to-end ECC on data paths; MEMU | RM0452 p.95 §6.4.1.1; p.117-120 §6.4.4 |
| XBIC (crossbar integrity checkers) | RM0452 chapter 18 (p.532); p.81, p.88-89 |
| STCU2 (LBIST/MBIST), SWT ×4, CMUs, REG_PROT, CRC ×3, TDM, PASS | RM0452 p.64 Table 3; p.302 §8.2.5; chapters 77-84 |
| HSM (EVITA full) | RM0452 p.60 §2.1.5 |

### Debug

Nexus class 3+ per core, NPC, Aurora router, DCI, JTAGC, compact JTAG
(IEEE 1149.7), JDC, SPU, JTAGM, DTS (RM0452 p.64 Table 3; p.66
Figure 2; §13, p.400-422). Debug over CAN is mentioned (§13.3, p.418).

### Errata on hand

None. DS12304 p.6 refers to an errata sheet; none is in
`e200_references/`.

---

## MCU-017 S32R274 — BLOCKED

| Field (brief §20) | Entry |
| --- | --- |
| 1. Microcontroller | MCU-017 S32R274 |
| 2. Affected core / peripheral | Entire SoC: core identification, ISA, memory map, every peripheral, interrupt map, reset and boot, clocks, DMA, safety, debug |
| 3. Missing capability | All of the matrix fields in brief §6 |
| 4. Missing document | A complete, readable S32R274 reference manual. The file on hand, `chips/S32R274 Series Reference Manual Rev 4 (truncated download) [S32R274RM].pdf`, is truncated (manifest; baseline D-002): its linearisation dictionary declares 24386406 bytes, the file has 9754745, and Poppler cannot open it. No S32R274 data sheet or errata is on hand |
| 5. Manufacturer number / revision | "S32R274RM", "Rev 4" come only from the file name and the submodule README, which is UNRELATED metadata; no readable document on hand states them. Treat as unverified |
| 6. Why available documentation is insufficient | No readable page of any S32R274 document exists in the reference set. A full-text search of every PDF in `e200_references/` for "S32R" found no occurrence in any document Poppler can read. Facts from MPC57xx manuals are not carried over: the brief and the baseline forbid treating parts as equivalent |
| 7. Dependent work | CPU model selection, machine definition, memory map, all device models, boot tests and SIL integration for S32R274 |
| 8. Status | BLOCKED |
| 9. Unblocks when | A complete copy of the S32R274 reference manual (and preferably data sheet and errata) is added to `e200_references/` and recorded in the manifest |

## MCU-018 S32R372 — BLOCKED

| Field (brief §20) | Entry |
| --- | --- |
| 1. Microcontroller | MCU-018 S32R372 |
| 2. Affected core / peripheral | Entire SoC (as MCU-017) |
| 3. Missing capability | All of the matrix fields in brief §6 |
| 4. Missing document | S32R372 reference manual, data sheet and errata: none on hand (manifest; baseline D-003) |
| 5. Manufacturer number / revision | UNKNOWN. No document on hand names an S32R372 manual or data sheet number; the full-text search above found no "S32R" anywhere |
| 6. Why available documentation is insufficient | No document of any kind for this part. Nothing is inferred from S32R274's file name or from MPC57xx parts |
| 7. Dependent work | As MCU-017 |
| 8. Status | BLOCKED |
| 9. Unblocks when | The S32R372 reference manual (and data sheet, errata) is added and recorded in the manifest |

---

## BLOCKED and UNKNOWN items

| ID | MCU | Item | State | Reason |
| --- | --- | --- | --- | --- |
| A-021-1 | SPC56EL60 | PVR MINREV/MAJREV per cut | UNKNOWN | RM0032 p.412 prints them as 0 in the reset row and gives no per-cut value |
| A-021-2 | SPC56EL60 | SVR value | UNKNOWN | RM0032 p.413 prints an all-zero reset row and no device value |
| A-021-3 | SPC56EL60 | IP block revisions of all peripherals | UNKNOWN | Not stated in RM0032 |
| A-021-4 | SPC56EL60 | FCCU note "CF[0] and CF[9] donot run in DP mode" | UNKNOWN | Wording does not say whether CF[0]-CF[9] (range) or the two faults are meant (RM0032 p.585) |
| A-021-5 | SPC56EL60 | Which LSM paragraphs apply as written | Note | RM0032 p.165 names MPC5643L in an SPC56EL60 manual; p.585 also notes "CF[20] is not supported in MPC5643L". Read as applying to SPC56EL60 but flagged |
| A-021-6 | SPC56EL60 | Errata | UNKNOWN | No errata sheet on hand |
| A-021-7 | SPC56EL60 | Exact INTC_0/INTC_1 to Core_0/Core_1 wiring in DPM | UNKNOWN | RM0032 gives the addresses and "replicated for each processor" (p.76) but this record found no table assigning each INTC's output to a core |
| A-022-1 | SPC58NH92 | PVR and SVR values | UNKNOWN | RM0452 p.126 Table 20 gives "—" |
| A-022-2 | SPC58NH92 | PIR p_cpuid per core | UNKNOWN | Not given |
| A-022-3 | SPC58NH92 | Core endianness support | UNKNOWN | Not stated in RM0452 |
| A-022-4 | SPC58NH92 | Core name conflict e200z4256n3 / e200z425n3 / e200z420n3 | Note | See "Cores"; e200z4256n3 adopted from the defining tables |
| A-022-5 | SPC58NH92 | HSM (e200z0 core, HSM flash use, HSM interrupts, SHE firmware registers) | BLOCKED | Needs the "SPC58xHx Microcontroller Security Reference Manual" (RM0452 p.121 §7.2, p.169 §7.3.6.4); not on hand, document number not given in RM0452 |
| A-022-6 | SPC58NH92 | Core reference manual for e200z4256n3 / e200z4246 / e200z0 (full SPR and instruction behaviour) | BLOCKED | Not on hand; RM0452 §14-15 is an overview |
| A-022-7 | SPC58NH92 | IP block revisions | UNKNOWN | Not stated in RM0452 |
| A-022-8 | SPC58NH92 | Memory-map table defects (p.79, p.83, p.84, p.89, p.90) | UNKNOWN | Listed under "Peripherals" and "Memory map"; resolving them needs a later revision or errata |
| A-022-9 | SPC58NH92 | XBAR_1 master M3 | UNKNOWN | Text says eight masters, Table 27 lists seven (RM0452 p.132) |
| A-022-10 | SPC58NH92 | Errata | UNKNOWN | DS12304 p.6 refers to one; none on hand |
| A-022-11 | SPC58NH92 | Manifest mcus note omits SPC58NH92C5 | Note | DS12304 p.2 Table 1; manifest correction is a separate commit |
| B-017 | S32R274 | Entire SoC | BLOCKED | See MCU-017 |
| B-018 | S32R372 | Entire SoC | BLOCKED | See MCU-018 |
