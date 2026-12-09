# Architecture matrix: SPC56EL60, SPC58NH92, S32R274, S32R372

e200 fork only. Not an upstream QEMU document and not for qemu-devel.

Part of the expansion's architecture matrix (brief section 6,
`plans/computer_add_more_chips.md`). Covers:

| ID | MCU | Status after this record |
| --- | --- | --- |
| MCU-021 | SPC56EL60 | Architecture established from RM0032; implementation NOT ASSESSED |
| MCU-022 | SPC58NH92 | Architecture established from RM0452; HSM BLOCKED; implementation NOT ASSESSED |
| MCU-017 | S32R274 | Architecture established from S32R274RM; implementation NOT ASSESSED |
| MCU-018 | S32R372 | Architecture established from S32R372RM; implementation NOT ASSESSED |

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

## MCU-017 S32R274

### Identity and document coverage

| Cite as | Manifest doc_id | Document | Revision | Date | Manifest SHA-256 (prefix) |
| --- | --- | --- | --- | --- | --- |
| S32R274RM | S32R274RM | NXP S32R274/S32R264 Series Reference Manual, set of addendum S32R274RMAD Rev. 1 and RM Rev. 5 (09/2019) | Rev. 5.1 (set) | 2021-06 | `3fd78ed02a24` |

The PDF holds the addendum on PDF pages 1-10 and the manual from PDF
page 11; in the manual printed page = PDF page - 10. Both are given as
"p.N (PDF M)". The addendum (PDF 4, Table 1-1) only corrects the AFE
initialisation and AFE_ADCCTRL1[MM_BYP]; nothing below is affected.

The manual covers S32R274 and S32R264. S32R264 drops the SD-ADCs and
DAC and has an AFE PLL in place of the SDPLL (§2.1.2, p.124 (PDF 134)).
This record is for S32R274. Table 2-1 lists two grades: S32R274K and
S32R274J (p.124 (PDF 134)).

The memory map, interrupt sources, DMAMUX sources, fault map and DCF
records exist only as embedded xlsx files. They are cited as
"attachment <file>, sheet <name>". Revisions per Title sheet:
- `S32R274_Memory_map_Rev15.xlsx`: Rev. 15.
- `S32R274_Interrupt_sheet_Rev8.xlsx`: Rev. 8, 2017-04-06.
- `S32R274_UTest_Memory_Map_DCF_Rev11.xlsx`: Rev. 11, 2016-12-10.

The truncated "Rev 4" download (baseline D-002) has been removed from
e200_references and replaced by this file.

Not on hand: S32R274 data sheet, safety manual, errata, and separate
core reference manuals. Chapters 14-16 are the only core description.

### Cores

| Core | Type | Other name | INTC processor | MC_ME control | Source |
| --- | --- | --- | --- | --- | --- |
| Main Core_0 | e200z4201n3 | z4a | 0 | CCTL1 / CADDR1 | §14.1 p.337 (PDF 347); Table 9-1 p.237 (PDF 247); §67.3.56, §67.3.59 p.3509-3514 (PDF 3519-3524) |
| Checker Core_0s | e200z419 | — | — | — (lockstep with Core_0) | §14.1, §14.15 p.346 (PDF 356) |
| Main Core_1 | e200z7260n3 | z7a | 1 | CCTL2 / CADDR2 | §14.1; Table 14-2 note 5 p.350 (PDF 360); §67.3.57, §67.3.60 |
| Main Core_2 | e200z7260n3 | z7b | 2 | CCTL3 / CADDR3 | same; §67.3.58, §67.3.61 |

- **Core_0 name conflict.** The manual uses three names for Core_0:
  - "e200z4201n3" in chapters 14-15;
  - "e200z420" in Table 2-1;
  - "e200z420n3" in Table 9-1.

  This record uses e200z4201n3, from the chapters that define it
  (A-017-2).
- **Checker Core_0s.** It runs two-cycle delayed lockstep with Core_0
  (§2.1.2, p.121 (PDF 131)). It has no system bus, no caches and no
  local memory, and cannot run code on its own (§14.15).
- **Lockstep.** Core_1 and Core_2 have none (§14.1).
- **Boot core.** Selected by the DCF:
  - `dcl_soc_conf_1` bit "Default_core": 0 = Z4, 1 = Z7a.
  - Its sibling bit "Lock_stp_en" enables lockstep.
  - Sources: DCF attachment, sheet "Reg Bit Description";
    SSCM_UOPS[BOOT_CORE] and [LOCK_STEP_EN], Table 64-3 p.3363 (PDF
    3373).
  - The "UTEST DCF Clients" sheet gives the client's reset value as
    0x005F9801. Default_core is 0 (Z4) whichever end the bit position
    counts from. Lock_stp_en depends on that bit order: UNKNOWN
    (A-017-3).

### ISA

From §14.2-§14.3 and Table 14-1 (p.338-339 (PDF 348-349)):

- **All cores.** Power ISA 2.06 VLE, dual issue. "The base PowerISA 2.06
  fixed-length 32-bit instruction set is not directly supported."
  Table 14-1: "Book E support: No" for all three core types. All have
  EFPU2.
- **e200z7260n3.** SPE2 and 64-bit GPRs.
- **e200z4201n3 and e200z419.** 32-bit GPRs and no SPE2.
- **SPRs.** Table 14-2, p.347-350 (PDF 357-360): MAS0-MAS3
  (624-627), MPU0CFG (692), MMUCFG (1015). SVR (1023) exists on the
  z7 cores only and mirrors SPT_COREn_VER_EVT.

### MPU, caches, local memory, endianness

| Item | e200z4201n3 (Core_0) | e200z7260n3 (Core_1, Core_2) | Source |
| --- | --- | --- | --- |
| MMU | None: MMUCFG[NTLBS]=00 | None | p.409 (PDF 419); p.487 (PDF 497) |
| Core MPU | 24 entries (6 I, 12 D, 6 shared), MAS0-3 | same | Table 14-1; §15.10, §16.9 |
| I-cache / D-cache | 8 KB / 4 KB, 2-way | 16 KB / 16 KB, 2-way | Table 14-1; §14.11 p.345 (PDF 355) |
| DMEM | 64 KB at 0x5080_0000 | 64 KB at 0x5081_0000 (Core_1), 0x5082_0000 (Core_2) | §14.12; memory map attachment, sheet "System_memory_map" ("D-MEM core_0/1/2") |
| DMEM slave wait states | 1 | 2 | §14.12 p.345 (PDF 355) |

Endianness: UNKNOWN, not stated in chapters 14-16 (A-017-4).

### Reset state and exception vectors

- **Reset state.** Table 14-3 (p.351-352 (PDF 361-362)) gives:
  - PC = p_rstbase[0:29] || 2'b001;
  - MSR = 0;
  - PIR = 0x000000 || p_cpuid[0:7];
  - PVR and SVR as "—".
- **PVR, SVR and the PIR value per core.** Not given (A-017-1).
- **Exception vectors.** These are IVPR[0:23] || fixed offset. The
  same table is in both the z4 chapter (§15.9.5, p.397-406 (PDF
  407-416)) and the z7 chapter (§16.8.5, p.474-483 (PDF 484-493)):
  - Critical input: 0x00
  - Machine check: 0x10
  - DSI: 0x20
  - ISI: 0x30
  - External input: 0x40
  - Alignment: 0x50
  - Program: 0x60
  - Performance monitor: 0x70
  - System call: 0x80
  - Debug: 0x90
  - EFP data: 0xA0
  - EFP round: 0xB0
- **Non-autovectored mode.** Critical and external input can instead
  use the p_voffset form.
- **Conflict.** The interrupt attachment lists Debug at 0x00F0
  (A-017-5).

### Memory map

Attachment S32R274_Memory_map_Rev15.xlsx, sheet "System_memory_map":

| Range | Contents |
| --- | --- |
| 0x0040_0000-0x0040_3FFF | UTest block (DCF records) |
| 0x0080_0000-0x0080_FFFF | EEPROM (data flash) blocks, 4 × 16 KB; the sheet orders them 0, 2, 1, 3 by address |
| 0x00A0_0000-0x00A0_7FFF | CSE2 flash blocks 0-1 |
| 0x00F9_8000-0x00FF_FFFF | Flash blocks 0-7; boot locations 0-3 at 0x00F9_8000, 0x00F9_C000, 0x00FA_0000, 0x00FB_0000 |
| 0x0100_0000-0x0117_FFFF | Code flash blocks 8-13 (6 × 256 KB); boot locations 4-7 at 0x0100_0000, 0x0104_0000, 0x0108_0000, 0x010C_0000 |
| 0x08F9_8000-0x08FF_FFFF | Mirror of 0x00F9_8000-0x00FF_FFFF |
| 0x0900_0000-0x0917_FFFF | Mirror of 0x0100_0000-0x0117_FFFF |
| 0x4000_0000-0x4017_FFFF | SRAM, 1.5 MB in banks 0-7 (4 × 128 KB, 4 × 256 KB); bank 7 at 0x4014_0000 is overlay-enabled |
| 0x5080_0000 / 0x5081_0000 / 0x5082_0000 | DMEM Core_0 / Core_1 / Core_2, 64 KB each |
| 0xF800_0000 | AIPS_1 (PBRIDGE_B) |
| 0xFC00_0000 | AIPS_0 |
| 0xFFFF_C000 | BAM ROM, 8 KB (Table 8-2 p.225 (PDF 235)) |

Totals: 2 MB flash with 64 KB EEPROM emulation; 1.5 MB SRAM (Table 2-1).

### Peripherals

Attachment S32R274_Memory_map_Rev15.xlsx, sheet "Peripheral_map". All
slots are 16 KB. Names are as printed, apart from the sheet typos
noted below.

| Block | Base | PCTL | Block | Base | PCTL |
| --- | --- | --- | --- | --- | --- |
| XBAR_0 / XBAR_1 / PRAM_XBAR | 0xFC00_4000 / 8000 / C000 | — | SMPU_0 / SMPU_1 | 0xFC01_0000 / 0xFC01_4000 | — |
| XBIC_1 / XBIC_0 / XBIC_2 | 0xFC01_8000 / 1_C000 / 2_4000 | — | XBIC_3 (DMA/SIPI) / XBIC_4 (TCM) | 0xFC03_4000 / 0xFC04_4000 | — |
| PRAM controller | 0xFC02_0000 | — | PCM | 0xFC02_8000 | — |
| Flash controller | 0xFC03_0000 | — | SEMA42 | 0xFC03_C000 | — |
| INTC_0 | 0xFC04_0000 | — | SWT_0 / SWT_1 / SWT_2 | 0xFC05_0000 / 5_4000 / 5_8000 | — |
| STM_0 / STM_1 / STM_2 | 0xFC06_8000 / 6_C000 / 7_0000 | — | CSE / TDM / EIM | 0xFC07_4000 / 7_8000 / 7_C000 | — |
| eDMA | 0xFC0A_0000 | — | ENET | 0xFC0B_0000 | 12 |
| MCB | 0xFFC0_C000 | — | eTimer_1 | 0xFFC2_4000 | 137 |
| CTE | 0xFFD0_C000 | 188 | SPT | 0xFFD1_0000 | 187 |
| SAR_ADC_1 | 0xFFE0_4000 | 126 | FlexRay_0 | 0xFFE5_0000 | 107 |
| DSPI_1 | 0xFFE7_4000 | 98 | LINFlexD_1 | 0xFFE9_0000 | 91 |
| FlexCAN_0 / FlexCAN_1 | 0xFFEC_0000 / 0xFFEC_4000 | 79 / 78 | DTS | 0xFFF3_8000 | 49 |
| STCU2 | 0xFFF4_4000 | — | JTAGM | 0xFFF4_8000 | 45 |
| MEMU | 0xFFF5_0000 | — | CRC_0 | 0xFFF6_4000 | 38 |
| DMAMUX_0 | 0xFFF6_C000 | 36 | PIT_1 / PIT_0 | 0xFFF8_0000 / 0xFFF8_4000 | 31 / 30 |
| WKPU | 0xFFF9_8000 | — | MC_PCU / PMC | 0xFFFA_0000 (PMC at +0x400) | — |
| MC_RGM | 0xFFFA_8000 | — | MC_CGM | 0xFFFB_0000 | — |
| MC_ME | 0xFFFB_8000 | — | SIUL2 | 0xFFFC_0000 | — |
| SIPI_0 | 0xFFFD_0000 (second slot 0xFFFD_4000) | 11 | LFAST_0 | 0xFFFD_8000 | 9 |
| c55fmc | 0xFFFE_0000 | — | PASS / SSCM / BAM | 0xFFFF_4000 / 8000 / C000 | — |
| FlexPWM_0 | 0xFBC0_0000 | 255 | CTU_0 | 0xFBC1_0000 | 251 |
| eTimer_2 | 0xFBC2_8000 | 245 | WGM_0 | 0xFBC4_4000 | 238 |
| SAR_ADC_0 | 0xFBE0_0000 | 237 | I2C_1 / I2C_2 | 0xFBE6_8000 / 0xFBE6_C000 | 102 / 100 |
| DSPI_2 | 0xFBE7_0000 | 209 | FlexCAN_2 | 0xFBEC_0000 | 77 |
| CSI (MIPICSI2) | 0xFBF0_8000 | 61 | AFE | 0xFBF0_C000 | — |
| FCCU | 0xFBF5_8000 | — | CRC_1 | 0xFBF6_4000 | 148 |
| DMAMUX_1 | 0xFBF6_C000 | 146 | CGM-mapped (CMUs) | 0xFBFB_0000 | — |

Notes on the sheet:
- **Typos.** The sheet prints "SWT_02" for SWT_2 and "Cyclic Redundancy
  Check 0 (CRC_1)" for CRC_1. The second SIPI_0 slot is named only
  "(SIPI_0)".
- **Unnamed and internal slots.** "dcl_ips_0/1/2" (0xFFC0_0000,
  0xFFC0_8000, 0xFFC1_8000) and "ATX- (non-cust)" (0xFFF7_4000) are
  listed without a function.
- **CGM-mapped sheet.** IRC is at MC_CGM + 0x000 and the FM dual PLL
  at + 0x100. CMU_0-CMU_12 are at "CGM mapped peripherals" + 0x200
  + 0x40 × n.

The radar blocks (SPT, CTE, WGM, AFE, CSI) and the SDADC/DAC are NOT
ASSESSED here.

### Interrupts

- **Controller.** One INTC (INTC_0, 0xFC04_0000) serving processor 0
  (Core_0), 1 (Core_1) and 2 (Core_2), with up to three monitors per
  core (§9.1, §9.3, p.237 (PDF 247)).
- **Sources.** Attachment S32R274_Interrupt_sheet_Rev8.xlsx, sheet
  "Interrupt_sources":
  - 247 numbered entries, not contiguous, up to IRQ 754 (JTAGM_INT).
  - Vector offset 0x1000 + 4 × IRQ.

### Reset, boot and core release

- **Boot mode.** Selection follows the same rules as S32R372:
  lifecycle, FAB and ABS select flash boot, serial boot over
  LINFlex_1 UART or FlexCAN_0, or static mode (§8.2.1, Table 8-1,
  p.223-224 (PDF 233-234)).
- **RCHW.** BOOT_ID = 0x5A at offset 0x00 of a boot location (§64,
  p.3373 (PDF 3383)). Boot locations are listed under "Memory map".
- **BAM.**
  - Entry 0xFFFF_C000.
  - It uses SRAM 0x4000_0000-0x4000_00FF and downloads from
    0x4000_0100.
  - Public password 0xFEEDFACECAFEBEEF.
  - Source: §8.2.4-§8.2.6, p.225-233 (PDF 235-243).
- **Secure boot.** CSE secure boot, concurrent or sequential (§8.3).
  It is not modelled.
- **Boot core.** z4 or z7a, set by DCF (see "Cores").
- **Core release (MC_ME).** Sources: §67.3.56-§67.3.61, p.3509-3516
  (PDF 3519-3526).

  | Core | CCTL | CADDR | Reset value |
  | --- | --- | --- | --- |
  | z4a (Core_0) | CCTL1 at 0x1C6 | CADDR1 at 0x1E4 | Run-mode fields and ADDR "loaded from flash during reset sequence" |
  | z7a (Core_1) | CCTL2 at 0x1C8 | CADDR2 at 0x1E8 | Same as CCTL1/CADDR1 |
  | z7b (Core_2) | CCTL3 at 0x1CA | CADDR3 at 0x1EC | CADDR3 ADDR from flash; CCTL3 reset row printed as 0 |

  - A secondary core enabled without CADDR set and RMC=1 starts at the
    BAM.
  - Enabling z4 with RMC set raises NCF[64] (lockstep disablement),
    which software is to clear.

### Clocking

- **Clock sources.** 16 MHz IRCOSC and 40 MHz XOSC (Table 2-1, p.125
  (PDF 135)).
- **PLLs.** Dual system PLL, one of them FM-modulated. The SDPLL
  clocks the SD-ADC and DAC (§2.1.2, p.122 (PDF 132)).
- **Maximum frequency** (Table 2-1, p.124 (PDF 134)):

  | Grade | z7 | z4 |
  | --- | --- | --- |
  | S32R274K | 240 MHz | 180 MHz |
  | S32R274J | 266 MHz | 133 MHz |

### DMA

- One eDMA (0xFC0A_0000): "safe eDMA with 32 channels, 64 triggers"
  (Table 2-1).
- Two DMAMUXes, DMAMUX_0 and DMAMUX_1. Their sources are in the
  attachment `S32R274_DMAMUX_sources_Rev2.xlsx`, not read (A-017-6).

### Safety modules

- **Target.** ISO 26262 SEooC, ASIL-B to ASIL-D (Table 2-1, p.126 (PDF
  136)). The safety function is the z4 lockstep pair.
- **Modules.** FCCU, MEMU, STCU2, CMUs, SWT_0-2, CRC_0-1, EIM,
  XBIC_0-4, SMPU_0-1, PASS, TDM.
- **Fault map.** In the attachment
  `S32R274_Fault_mapping_sheet_rev9.xlsx`, not read (A-017-6).

### Debug

JTAGC, JTAGM, cJTAG, Nexus 3+ on Core_0, Core_1 and Core_2 (not the
checker), Aurora; DTS (§2.1.2, p.123-124 (PDF 133-134); Table 14-1).

### Errata on hand

None (A-017-7).

## MCU-018 S32R372

### Identity and document coverage

| Cite as | Manifest doc_id | Document | Revision | Date | Manifest SHA-256 (prefix) |
| --- | --- | --- | --- | --- | --- |
| S32R372RM | S32R372RM | NXP S32R372 Reference Manual, set of addendum S32R372RMAD Rev. 1 and RM Rev. 3.1 | Rev. 3.2 (set) | 2018-11 | `7455d920ed14` |

The PDF holds the addendum on PDF pages 1-8 and the manual from PDF page
9; printed page = PDF page - 8. Both are given as "p.N (PDF M)". The
addendum (PDF 6, Table 1-1) changes only the IO signal attachment, so
nothing below is affected by it.

The memory map, interrupt sources, DMAMUX sources, FCCU fault map and
DCF records exist only as xlsx files embedded in the PDF. They are
cited as "attachment <file>, sheet <name>"; all carry "Rev 3.1,
2018-05-11" on their Title sheet.

Not on hand: S32R372 data sheet (S32R372DS), safety manual
(S32R372SM), errata, and a separate e200z7260n3 core reference manual.
S32R372RM chapters 13-14 are the only core description.

### Cores

| Core | Type | Other name | INTC processor | MC_ME control | Source |
| --- | --- | --- | --- | --- | --- |
| Core_1 | e200z7260n3 | z7a | 1 | CCTL2 / CADDR2 | p.275 (PDF 283) §13.1; p.287 (PDF 295) Table 13-2 note 5; p.175 (PDF 183) Table 8-1; p.2448-2452 (PDF 2456-2460) §57.3.49, §57.3.51 |
| Core_2 | e200z7260n3 | z7b | 2 | CCTL3 / CADDR3 | same; §57.3.50, §57.3.52 |

- No lockstep or checker core is described; the chip targets ASIL B
  (p.94-96 (PDF 102-104) §2).
- The part boots "from one of the z7 cores" and can keep the second
  "clocked off" (p.94 (PDF 102)). Which core runs first is not stated:
  see A-018-2.
- Core_1/Core_2 clocks are CORE1_CLK (z7a) and CORE2_CLK (z7b), divided
  from PLL0_PHI_CLK (p.124 (PDF 132)).

### ISA

From Table 13-1 (p.276-277 (PDF 284-285)) and §13.2 (p.275 (PDF 283)):

- Power ISA 2.06 VLE, dual issue. "The base PowerISA 2.06 fixed-length
  32-bit instruction set is not directly supported." Table 13-1:
  "Book E support: No".
- EFPU2: single-precision scalar and vector FP in the GPRs, half
  precision for conversion only (§13.8, p.280 (PDF 288)).
- SPE2: SIMD on 64-bit GPRs, 8/16/32-bit vectors and 64-bit scalar
  (§13.9, p.281 (PDF 289)).
- GPRs are 64 bits wide (Table 13-1).
- SPR list: Table 13-2, p.283-287 (PDF 291-295). It includes MAS0-MAS3
  (624-627) for the MPU, MPU0CFG (692), MPU0CSR0 (1014), MMUCFG
  (1015), DMEMCFG0 (694, §14.10.2.1), and SVR (1023).

### MPU, caches, local memory, endianness

- **No MMU.** MMUCFG[NTLBS] = 00, "no TLB structures" (p.350 (PDF
  358) §14.9).
- **Core MPU.** 24 entries: 6 instruction, 12 data and 6 shared
  (Table 13-1). Programmed through MAS0-MAS3 with `mpure`/`mpuwe`
  (§14.9, p.347-359 (PDF 355-367)). MAS3 is the lower bound and MAS2
  the upper bound (Tables 14-49 and 14-50, p.358-359 (PDF 366-367)).
- **Caches.** 16 KB I-cache and 16 KB D-cache per core, 2-way
  (§13.11, p.282 (PDF 290)).
- **DMEM.** 64 KB per core, ECC (Table 13-1, §13.12). The base comes
  from external port inputs or from DMEMCTL0 (§14.10.2.1, p.361 (PDF
  369)). Addresses:
  - Core_1: 0x5081_0000-0x5081_FFFF.
  - Core_2: 0x5082_0000-0x5082_FFFF.
  - Sources: STCU2 Table 68-1, p.2748 (PDF 2756), "CORE1 DTCM" and
    "CORE2 DTCM". The memory map attachment, sheet "NVM-Overlay, RAM &
    Local Memory", gives two 64 KB "D-MEM CPU" ranges without naming
    the core.
- **No instruction local memory.** Table 13-1 lists DMEM only.
- **Endianness.** UNKNOWN: chapters 13-14 were searched for "endian"
  and "byte order" with no hit (A-018-3).

### Reset state and exception vectors

- **Reset state.** Table 13-3 (p.287-289 (PDF 295-297)) gives:
  - PC = p_rstbase[0:29] || 2'b001;
  - MSR = 0;
  - PIR = 0x000000 || p_cpuid[0:7];
  - PVR, SVR, MMUCFG, MPU0CFG and L1CFG0/1 as "—" (read-only).
- **PVR, SVR and the PIR value per core.** Not given (A-018-1).
- **Exception vectors.** These are IVPR[0:23] || fixed offsets, not
  IVORs:
  - Critical input: 0x00
  - Machine check: 0x10
  - DSI: 0x20
  - ISI: 0x30
  - External input: 0x40
  - Alignment: 0x50
  - Program: 0x60
  - Performance monitor: 0x70
  - System call: 0x80
  - Debug: 0x90
  - Embedded floating-point data: 0xA0
  - Embedded floating-point round: 0xB0
  - Source: §14.8.5.1-§14.8.5.12, p.338-347 (PDF 346-355).
  - Conflict: attachment S32R372_Interrupt_Sources.xlsx, sheet
    "Interrupt_sources", lists Debug at 0x00F0 and has no rows for
    0xA0/0xB0. The core chapter is taken as authoritative (A-018-7).
- **Non-autovectored mode.** Critical and external input can instead
  use IVPR[0:15] || (IVPR[16:29] | p_voffset) || 00 (p.338, p.341).

### Memory map

Attachment S32R372_memory_map.xlsx, sheets "Overview Memory Map" and
"NVM-Overlay, RAM & Local Memory":

| Range | Contents |
| --- | --- |
| 0x0040_0000-0x0040_3FFF | UTEST NVM block (DCF records) |
| 0x0080_0000-0x0080_7FFF | EE emulation blocks 0-1 (2 × 16 KB) |
| 0x00A0_0000-0x00A0_7FFF | CSE flash blocks 0-1 |
| 0x00F9_8000-0x00FD_FFFF | Boot flash blocks 0-5; boot locations 0-3 at 0x00F9_8000, 0x00F9_C000, 0x00FA_0000, 0x00FB_0000 |
| 0x0100_0000-0x010F_FFFF | Code flash blocks 6-9 (4 × 256 KB) = boot locations 4-7 |
| 0x08FA_0000-0x08FD_FFFF | Mirror of 0x00FA_0000-0x00FD_FFFF |
| 0x0900_0000- | Mirror of large (code) flash blocks |
| 0x4000_0000-0x400B_FFFF | SRAM, 768 KB |
| 0x400C_0000-0x400F_FFFF | SRAM, 256 KB, overlay enabled |
| 0x5081_0000, 0x5082_0000 | DMEM, 64 KB each (see above) |
| 0xF800_0000-0xFBFF_FFFF | PBRIDGE_1 |
| 0xFC00_0000-0xFFFF_FFFF | PBRIDGE_0 |
| 0xFFFF_C000 | BAM ROM, 8 KB (also p.163 (PDF 171) Table 7-2) |

Totals per §2 (p.95 (PDF 103)): 1.3 MB code flash (data flash is part
of it) and 1 MB SRAM, both with ECC.

### Peripherals

Attachment S32R372_memory_map.xlsx, sheet "Peripheral Memory Map", rows
marked present for S32R372. Every slot is 16 KB. "MC_ME PCTL" is
blank where the sheet is blank.

| Block | Base | PCTL | Block | Base | PCTL |
| --- | --- | --- | --- | --- | --- |
| FlexPWM_0 | 0xFBC0_0000 | 255 | XBAR_0/1/2 | 0xFC00_4000 / 8000 / C000 | — |
| CTU_0 | 0xFBC1_0000 | 251 | SMPU_0 / SMPU_1 | 0xFC01_0000 / 0xFC01_4000 | — |
| SAR_ADC_0 | 0xFBE0_0000 | 237 | XBIC_1 / XBIC_0 / XBIC_2 / XBIC_4 | 0xFC01_8000 / 1_C000 / 2_4000 / 4_4000 | — |
| I2C_1 / I2C_2 | 0xFBE6_8000 / 0xFBE6_C000 | 102 / 100 | PRAMC | 0xFC02_0000 | — |
| DSPI_2 | 0xFBE7_0000 | 209 | PCM | 0xFC02_8000 | — |
| FlexCAN_2 | 0xFBEC_0000 | 77 | PFLASH (controller) | 0xFC03_0000 | — |
| MIPICSI2 | 0xFBF0_8000 | 61 | SEMA42 | 0xFC03_C000 | — |
| AFE | 0xFBF0_C000 | — | INTC_0 | 0xFC04_0000 | — |
| FCCU | 0xFBF5_8000 | — | SWT_1 / SWT_2 | 0xFC05_4000 / 0xFC05_8000 | — |
| CRC_1 | 0xFBF6_4000 | 148 | STM_1 / STM_2 | 0xFC06_C000 / 0xFC07_0000 | — |
| DMAMUX_1 | 0xFBF6_C000 | 146 | CSE / TDM / EIM | 0xFC07_4000 / 7_8000 / 7_C000 | — |
| CMUs | 0xFBFB_0000 | — | eDMA_0 | 0xFC0A_0000 | — |
| MCB | 0xFFC0_C000 | — | eTimer_1 | 0xFFC2_4000 | 137 |
| CTE | 0xFFD0_C000 | 188 | SPT | 0xFFD1_0000 | 187 |
| SAR_ADC_1 | 0xFFE0_4000 | 126 | DSPI_1 | 0xFFE7_4000 | 98 |
| LINFlexD_1 | 0xFFE9_0000 | 91 | FlexCAN_0 | 0xFFEC_0000 | 79 |
| DTS | 0xFFF3_8000 | 49 | STCU2 | 0xFFF4_4000 | — |
| JTAGM | 0xFFF4_8000 | 45 | MEMU | 0xFFF5_0000 | — |
| CRC_0 | 0xFFF6_4000 | 38 | DMAMUX_0 | 0xFFF6_C000 | 36 |
| PIT_1 / PIT_0 | 0xFFF8_0000 / 0xFFF8_4000 | 31 / 30 | WKPU | 0xFFF9_8000 | — |
| MC_PCU/PMC | 0xFFFA_0000 (PMC at +0x400) | — | MC_RGM | 0xFFFA_8000 | — |
| IRCOSC/PLLDIG/MC_CGM | 0xFFFB_0000 | — | MC_ME | 0xFFFB_8000 | — |
| SIUL2 | 0xFFFC_0000 | — | c55fmc | 0xFFFE_0000 | — |
| PASS | 0xFFFF_4000 | — | SSCM | 0xFFFF_8000 | — |
| BAM | 0xFFFF_C000 | — | | | |

The sheet also lists unnamed "dcl_ips_0/1/2" slots at 0xFFC0_0000,
0xFFC0_8000 and 0xFFC1_8000. The "Clocking Memory Map" sheet puts
CMU_0, 2-4, 6-12 at 0xFBFB_0200 + 0x40 × n, IRCOSC at 0xFFFB_0000 and
PLLDIG at 0xFFFB_0100.

The radar blocks (SPT, CTE, MIPICSI2, AFE) have no counterpart in any
other part in this record; their register models are NOT ASSESSED.

### Interrupts

- **Controller.** One INTC (INTC_0, 0xFC04_0000) serving processors 1
  (Core_1) and 2 (Core_2), with up to three monitors per core (§8.1,
  §8.3, p.175 (PDF 183)).
- **Sources.** Attachment S32R372_Interrupt_Sources.xlsx, sheet
  "Interrupt_sources":
  - IRQ 0-754, vector offset 0x1000 + 4 × IRQ.
  - 181 numbered entries; the numbers are not contiguous, and only
    the listed numbers are sources.
  - The first entries are software-settable flags; the last is
    IRQ 754, JTAGM_INT.

### Reset, boot and core release

- **Boot mode.** SSCM_STATUS[BMODE] is decided by the lifecycle and the
  FAB and ABS pins (§7.2.1, Table 7-1, p.161-162 (PDF 169-170)):
  - flash boot;
  - serial boot via BAM, over LINFlex_1 UART (ABS=0) or FlexCAN_0
    (ABS=1), only in MCU_PROD and CUST_DEL;
  - static mode in FA, or when no boot ID is found.
- **RCHW.** At offset 0x00 of a boot location, with BOOT_ID = 0x5A and
  a VLE bit. The start address is at offset 0x04, and the lowest valid
  location wins (§54.5.5, p.2323-2324 (PDF 2331-2332)). Locations 0-7
  are listed under "Memory map".
- **BAM.** Entry 0xFFFF_C000. It uses SRAM 0x4000_0000-0x4000_00FF, and
  code is downloaded from 0x4000_0100. Public password
  0xFEEDFACECAFEBEEF; VLE code only (§7.2.4-§7.2.6, p.163-171 (PDF
  171-179)).
- **Secure boot.** CSE secure boot is configured by DCF, concurrent or
  sequential (§7.3, p.171-173 (PDF 179-181)). It is not modelled.
- **Reset sequence.** SSCM reads the DCF records and runs the boot
  location search in PHASE3 (§6.2, p.147-160 (PDF 155-168)).
- **Core release.**
  - MC_ME_CCTL2 (offset 0x1C8) and CADDR2 (0x1E8) control z7a (Core_1).
    The run-mode fields of CCTL2 and the ADDR field of CADDR2 reset to
    values "loaded from flash during reset sequence".
  - MC_ME_CCTL3 (0x1CA) and CADDR3 (0x1EC) control z7b (Core_2).
    CCTL3 resets to 0.
  - A secondary core enabled without CADDR set and RMC=1 starts at the
    BAM.
  - Source: §57.3.49-§57.3.52, p.2448-2452 (PDF 2456-2460).

### Clocking

- **Clock sources.** 16 MHz IRCOSC is the boot and backup clock (p.145
  (PDF 153)); 40 MHz XOSC (p.96 (PDF 104)).
- **Core clock.** 240 MHz maximum (Table 2-1, p.97 (PDF 105)).
- **PLLs.** PLL0 and PLL1 are disabled out of reset per the DRUN
  configuration (p.135 (PDF 143)).
- **Sequential secure boot.** It runs at IRCOSC/2 (p.172 (PDF 180)).

### DMA

- One eDMA (eDMA_0, 0xFC0A_0000): "safe eDMA with 32 channels, 64
  triggers" (Table 2-1, p.98 (PDF 106)).
- There are two DMAMUXes, DMAMUX_0 and DMAMUX_1. Their source mapping is
  in attachment S32R372_DMAMUX_Sources.xlsx, not yet read (A-018-5).

### Safety modules

- **Target.** ISO 26262 SEooC, ASIL B (Table 2-1, p.99 (PDF 107); §9.1,
  p.177 (PDF 185)).
- **Modules present** (per the peripheral sheet): FCCU, MEMU, STCU2
  (LBIST/MBIST), CMUs, SWT_1/2, CRC_0/1, EIM, XBIC_0/1/2/4, SMPU_0/1,
  PASS, TDM.
- **FCCU fault map.** In attachment
  S32R372_FCCU_Fault_Mapping_Tables.xlsx, not yet read (A-018-5).

### Debug

JTAGC, JTAGM, cJTAG, Nexus 3+ per core and Aurora; DTS
(Table 2-1, p.99 (PDF 107); §2, p.97 (PDF 105)).

### Errata on hand

None. No S32R372 errata sheet is in the reference set (A-018-4).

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
| A-017-1 | S32R274 | PVR, SVR and per-core PIR values | UNKNOWN | S32R274RM Table 14-3 p.352 (PDF 362) gives "—" |
| A-017-2 | S32R274 | Core_0 name e200z4201n3 / e200z420 / e200z420n3 | Note | §14.1 vs Table 2-1 vs Table 9-1; e200z4201n3 adopted |
| A-017-3 | S32R274 | Lockstep default (dcl_soc_conf_1 Lock_stp_en) | UNKNOWN | DCF attachment bit numbering direction not stated; reset value 0x005F9801 |
| A-017-4 | S32R274 | Core endianness support | UNKNOWN | Not stated in chapters 14-16 |
| A-017-5 | S32R274 | Debug interrupt offset | CONFLICTING | §15.9.5.10 / §16.8.5.10: 0x90; interrupt attachment: 0xF0. Matrix uses 0x90 |
| A-017-6 | S32R274 | DMAMUX source map, FCCU fault map, radar/SDADC/DAC blocks | NOT ASSESSED | Attachments and chapters not read for this record |
| A-017-7 | S32R274 | Data sheet, safety manual, errata, core reference manuals | BLOCKED | Not on hand |
| A-018-1 | S32R372 | PVR, SVR and per-core PIR values | UNKNOWN | S32R372RM Table 13-3 p.288-289 (PDF 296-297) gives "—" |
| A-018-2 | S32R372 | Which core runs first after reset | UNKNOWN | p.94 (PDF 102) says one z7 boots; CCTL2 (z7a) reset fields come from flash, CCTL3 resets to 0 (p.2448-2450 (PDF 2456-2458)), but no sentence names the boot core |
| A-018-3 | S32R372 | Core endianness support | UNKNOWN | Not stated in chapters 13-14 |
| A-018-4 | S32R372 | Data sheet, safety manual, errata, core reference manual | BLOCKED | Not on hand |
| A-018-5 | S32R372 | DMAMUX source map, FCCU fault map, DCF records | NOT ASSESSED | In xlsx attachments to S32R372RM, not read for this record |
| A-018-6 | S32R372 | Radar blocks SPT, CTE, MIPICSI2, AFE | NOT ASSESSED | Register models not reviewed for this record |
| A-018-7 | S32R372 | Debug interrupt offset | CONFLICTING | Core chapter §14.8.5.10 p.344 (PDF 352): 0x90; interrupt-sources attachment: 0xF0. Matrix uses 0x90 |
