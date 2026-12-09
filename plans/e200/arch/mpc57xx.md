# Architecture matrix: MPC57xx (c55) family

e200 fork only. Not an upstream QEMU document and not for qemu-devel
(`AGENTS.md`, `docs/devel/code-provenance.rst`).

Covers MCU-011 MPC5743R, MCU-012 MPC5744P, MCU-013 MPC5746C, MCU-014
MPC5748G and MCU-016 MPC5777M (cut 2.0 production silicon), as listed
in [`../baseline.md`](../baseline.md). Each chip is judged on its own
manuals. The values are short summaries with a citation. The manuals
themselves stay in `e200_references/`.

## Sources and citation keys

Every row below is `APPLICABLE` in `reference-manifest.tsv`, except the
one marked `SUPERSEDED`, which is cited only to note a difference. A
citation in the tables is `key printed-page section/table`; the key
gives the document ID, revision and date. Where a file holds several
documents (an addendum in front of the manual), the key names the part
and the offset between printed and PDF page.

| Key | Document ID | Part | Revision | Date | Page offset |
| --- | --- | --- | --- | --- | --- |
| R-A3 | MPC5746RRM (set 6.2) | Addendum MPC5746RRMAD | Rev 3 | 06/2017 | PDF = printed + 1 |
| R-A2 | MPC5746RRM (set 6.2) | Addendum, previous issue | Rev 2 | 10/2016 | PDF ≈ printed + 84 |
| R-RM | MPC5746RRM (set 6.2) | Reference manual | Rev 6 | 03/2016 | PDF = printed + 597 |
| AN5234 | AN5234 (MPC5746R / MPC5743R boot and core use) | | Rev 2 | 05/2016 | PDF = printed |
| P-AD | MPC5744PRM (set 6.1, 10/2017) | Addendum MPC5744PRMAD | Rev 2 | 10/2017 | PDF 1–362 |
| P-RM | MPC5744PRM (set 6.1) | Reference manual | Rev 6 | 06/2016 | PDF = printed + 362 |
| AN12080 | AN12080 (MPC5744P CMU) | | Rev 0 | 11/2017 | PDF = printed |
| C-RM | MPC5746CRM | | Rev 6.1 | 01/2019 | PDF = printed |
| C-DS | MPC5746C data sheet | | Rev 6 | 11/2018 | PDF = printed |
| G-RM | MPC5748GRM | | Rev 7.1 | 01/2019 | PDF = printed |
| G-DS | MPC5748G data sheet | | Rev 6 | 11/2018 | PDF = printed |
| AN5392 | AN5392 (MPC574xG/C clocking) | | Rev 5 | 06/2020 | PDF = printed |
| M-A | MPC5777MRM (set 4.3) | Addenda 4.3, 4.2, 4.1 | 4.3 | 01/2017 | printed page of the addendum, PDF given |
| M-RM | MPC5777MRM (set 4.3) | Reference manual | Rev 4 | 04/2015 | PDF = printed + 56 |
| M-DS | MPC5777M data sheet | | Rev 6 | 06/2016 | PDF = printed |
| M-RM42 | MPC5777MRM Rev 4.2 file | | 4.2 | | `SUPERSEDED`; not cited for behaviour |
| AN4802 | AN4802 (c55 core comparison) | | Rev 0 | 10/2013 | comparison only |
| SPE2PIM | SPE2PIM | | Rev 1.0-2 | 08/2013 | |
| LSPAPURM | LSPAPURM | | Rev 3 | 12/2012 | |
| e200z4RM | e200z4RM | | Rev 0 | 10/2009 | covers e200z446n3 only (cover page) |

`UNKNOWN` means none of the documents on hand gives the value.
`BLOCKED` means the value needs a document that is not on hand.
`CONFLICT` means a manual contradicts itself or another applicable
manual; both sides are cited and nothing is chosen silently.

## 1. Cores and topology

| Item | MPC5743R | MPC5744P | MPC5746C | MPC5748G | MPC5777M (cut 2.0) |
| --- | --- | --- | --- | --- | --- |
| Main cores (implementation) | Main Core_0 and Main Core_1 are e200z425n3 (R-RM p.149–150 ch.7); only Core_0 is available to software, Core_1 runs the BAF at start-up only (R-A3 p.14 Table 1-2 note 1) | Main Core_0 e200z4251n3 (P-RM p.355 ch.14) | e200z4204n3 (C-RM p.2411 ff., core chapter); Table 2-1 calls it "e200z420n3" (C-RM p.103), see CONFLICT C-1 | Two e200z4204n3, up to 160 MHz (G-RM p.2867 ch.58); Table 2-1 "e200z420" ×2 (G-RM p.111) | Main Core_0 and Main Core_1 e200z710n3 (M-RM p.461 ch.13; Table 2-1 p.115) |
| Other independent cores | none usable (Core_1 BAF only, above) | none | Peripheral core e200z210n3 (C-RM p.103 Table 2-1) | Peripheral Core_2 e200z210n3, up to 80 MHz, single issue, no cache, no EFPU2 (G-RM p.2867 ch.58) | Peripheral Core_2 (IOP) e200z425Bn3 (M-RM p.461 ch.13) |
| Lockstep checker (never counted as a CPU) | Checker Core_0s e200z424, lockstep with Core_0, no system bus, cannot run on its own (R-RM p.149 ch.7); shares Core_0's I-cache, local memory and bus interfaces (AN5234 p.7–8 footnote) | Checker Core_0s e200z424, no caches, no DMEM (P-RM p.355); can be disabled by the soc_conf DCF record (P-RM p.355, as changed by P-AD) | none | none | Checker Core_0s e200z709, lockstep with Main Core_0 only, no caches or memories (M-RM p.461) |
| Security core | none stated | none stated | HSM (optional) with an e200z0 (C-RM p.243) | HSM with an e200z0 (G-RM p.267–271) | HSM with an e200z0 (M-RM p.116) |
| CPUs for the model | 1 | 1 | 2 | 3 | 3 (plus the HSM, BLOCKED B-6) |
| Topology | Single core with a checker | Single core with a checker | Heterogeneous Z4 + Z2 | Heterogeneous 2×Z4 + Z2 | Heterogeneous 2×Z7 + Z4 IOP, Core_0 with a checker |
| Issue width | Dual issue (R-RM p.150) | Dual issue (P-RM p.355) | Z4 dual, Z2 single (C-RM core chapter) | Z4 dual, Z2 single (G-RM p.2867) | z710n3 single issue (M-RM p.551, ch.15; M-DS p.1); z425Bn3 dual issue (M-RM p.473); CONFLICT M-1 |

### Boot core and release of the other cores

| Item | MPC5743R | MPC5744P | MPC5746C | MPC5748G | MPC5777M |
| --- | --- | --- | --- | --- | --- |
| Boot core | Core_1 (computational core), which runs the BAF and is then not available (AN5234 p.8 Table 5) | Core_0 (single core) | Z4 always (C-RM p.110) | Z4a always (G-RM p.117–119 feature list) | IOP (Core_2) starts after reset through the SSCM DCF and MC_ME and runs the BAF (M-RM p.117) |
| MC_ME core registers | CCTL0/CADDR0 = Core_1, CCTL1/CADDR1 = Core_0 (safety core), CCTL2/CADDR2 = Core_0s (R-RM p.2693 Table 62-94; §62.3.76–78 p.2695–2697); CCTL0 reset 00FEh, CADDR0 reset 0100_0010h (R-RM p.2617) | CCTL0/CADDR0 only (P-RM ch. MC_ME) | Z4 → CCTL1/CADDR1, Z2 → CCTL3/CADDR3 (C-RM p.1071) | Z4a CCTL1 (reset 0018h), Z4b CCTL2, Z2 CCTL3; CADDR1/2/3 at FFFB_81E4/E8/EC, ADDR[0:29] and RMC bit 31; reset values set by device configuration and boot (G-RM p.1083; §38.3.90–95 p.1210–1217) | CCTL0 = IOP, CCTL1 = Core_0, CCTL2 = Core_0s, CCTL3 = Core_1, CCTL4 = HSM, with CADDR0–4 (M-RM §65.3.90–99 p.3559–3569); CCTL0 reset 00FEh, the others 0000h (M-RM p.79 memory map) |
| Release by the BAF | BAF sets CCTLn[DRUN] and CADDRn from the boot header, sets PFCR3[BAF_DIS], then asks for a DRUN→DRUN mode change (R-RM p.2517–2518 ch.57) | n/a (single core) | Boot header CPU0 (Z4) and CPU2 (Z2) entries (C-RM ch.55 p.2249–2253) | Boot header CPU0, CPU1, CPU2 entries (G-RM ch.57 p.2839–2843) | Boot header CPU0, CPU1, CPUC, CPU2 entries (M-RM §7.11.2.3 p.288–289) |
| Software guidance | The boot header should enable core 0 only; core 1 local memory must not be accessed (AN5234 p.7–9) | | | | |
| Core-specific reset | MC_ME per-core control through CCTLn (above); no separate per-core reset documented beyond that (UNKNOWN U-7) | as left | as left | as left | as left |

## 2. ISA and core options

| Item | MPC5743R | MPC5744P | MPC5746C | MPC5748G | MPC5777M |
| --- | --- | --- | --- | --- | --- |
| Instruction set | VLE, PowerISA 2.06 (R-RM p.150) | VLE only; the fixed-length 32-bit Book E set is not supported (P-RM p.84; Table 2-1 p.86 "PPC No, VLE Yes") | VLE, PowerISA 2.06 (C-RM core chapter) | VLE, PowerISA 2.06, all three cores (G-RM p.2867); AN4802 Table 3 lists Book E "No" for e200z4204n3 | VLE, PowerISA 2.06 (M-RM p.461) |
| SPE / SPE2 | none | none | none | none | none |
| EFPU2 (SPE2PIM p.1-1 defines EFP2) | yes (R-RM p.150) | yes (P-RM p.355) | Z4 yes, Z2 no | Z4 yes, Z2 no (G-RM p.2867) | z710n3 and z425Bn3 yes (M-RM p.461) |
| LSP (LSPAPURM) | yes (R-RM p.157) | yes (P-RM p.355) | UNKNOWN U-8 | UNKNOWN U-8; saturation extension on Z4 (G-RM p.2867) | z425Bn3 yes (M-RM p.461); z710n3 UNKNOWN U-8 |
| Core MPU | 24 entries: 6 I, 12 D, 6 shared (R-RM p.150) | 24 entries (P-RM p.355) | not described (UNKNOWN U-9) | not described; Fig 62-1 SPR list has no MPU or MAS/TLB registers (G-RM p.3095) | 24 entries (M-RM p.461) |
| MMU / TLB | none (VLE-only MPU core) | none | none described | none: no MAS/TLB SPRs in Fig 62-1 (G-RM p.3095) | none described |
| Time base / DEC | UNKNOWN U-10 | UNKNOWN U-10 | UNKNOWN U-10 | Fig 62-1 shows no TBL/TBU/DEC SPRs (G-RM p.3095) | UNKNOWN U-10 |
| I-cache | 8 KB per core (R-A3 p.14 Table 1-2) | 8 KB (P-RM p.355) | Z4 8 KB, Z2 none | Z4 8 KB, Z2 none (G-RM p.2867) | z710n3 16 KB, z425Bn3 8 KB (M-RM p.461) |
| D-cache | none on any core (R-RM p.150) | 4 KB (P-RM p.355; p.84); Table 2-1 omits it, CONFLICT P-1 | Z4 4 KB | Z4 4 KB (G-RM p.2867) | z710n3 4 KB; z425Bn3 none (M-RM p.461); ch.2 says the IOP has one, CONFLICT M-2 |
| Debug | Nexus 3+ (R-RM p.150) | Nexus 3+, Aurora (P-RM p.86 Table 2-1) | Nexus 3+ on both cores | Nexus 3+ (G-RM p.2867) | Nexus 3+ (M-RM p.461) |

### Identification

| Item | MPC5743R | MPC5744P | MPC5746C | MPC5748G | MPC5777M |
| --- | --- | --- | --- | --- | --- |
| PVR / SVR | SPR 287 / SPR 1023, no values (R-RM p.159); values UNKNOWN U-1 | values UNKNOWN U-1 | UNKNOWN U-1 | Fig 62-1 lists PVR/SVR, no values (G-RM p.3095); UNKNOWN U-1 | UNKNOWN U-1 |
| SIUL2 MIDR1 | PARTNUM 0x5743 listed; MAJOR_MASK 0x1, MINOR_MASK 0x1 for cut 2.0B (R-RM §9.3.2 p.275–276) | 5744_3413h (1N15P, LQFP), 5744_4013h (1N15P, BGA), 5744_3412h / 5744_4012h (1N65H) (P-RM p.183 Table 7-3) | per mask, UNKNOWN U-2 | UNKNOWN U-2 (MAJOR_MASK values only via JTAG ID, below) | PARTNUM 0x5777; MAJOR_MASK 0x1 / MINOR 0x0 marked "varies per revision" (M-RM §16.2.1 p.736) |
| SIUL2 MIDR2 | 4000_5200h is the MPC5746R value; MPC5743R UNKNOWN U-3 (R-RM §9.3.3 p.277) | 3900_5000h (P-RM p.183) | 3A00_4300h (C-RM p.293) | 4200_4700h (G-RM p.317) | 4800_4D00h (M-RM §16.2.2 p.737) |
| JTAG ID | UNKNOWN U-4 | 1N15P 39B4_501Dh, 1N65H 19B4_501Dh (P-RM §2.7.1 p.110, PDF 111, as changed by P-AD) | MAJOR 0x0 → 1988_401Dh, 0x1 → 1988_501Dh (C-RM §12.11 p.261) | MAJOR_MASK 0x1 → 0988_101Dh, 0x2 → 0988_201Dh (G-RM §12.11 p.285) | UNKNOWN U-4 |
| Masks / BAF versions | | 1N15P and 1N65H production masks (P-RM p.183) | 1N06M BAF 02.02.00.02; 1N48S BAF 02.09.00.02 (C-RM p.2253) | N81M BAF 02.02.00.01; N78S BAF 02.08.00.01 (G-RM §57.1.8 p.2843) | see §6 |

## 3. Memory

| Item | MPC5743R | MPC5744P | MPC5746C | MPC5748G | MPC5777M |
| --- | --- | --- | --- | --- | --- |
| Code flash | 2208 KB + 16 KB (R-A3 p.14 Table 1-2) | 2.5 MB (P-RM p.86 Table 2-2); CFLASH 00F9_8000–011F_FFFF (P-RM p.159 Table 5-1) | 3 MB (C-RM p.105 Table 2-2); large blocks 0100_0000–0127_FFFF (C-RM p.117 Table 3-1) | 6 MB (G-RM p.117); large blocks 0100_0000–0157_FFFF (G-RM p.125 Table 3-1) | 8640 KB total; large 0100_0000 (3584 KB), small/medium 00A0_0000, mirrors 08A0_0000 / 0900_0000 (M-RM p.153–157 Tables 5-1/5-2) |
| Data flash / EEPROM | 2×64 KB + 8×16 KB (R-A3 p.14) | DFLASH 0080_0000, 96 KB (P-RM Table 5-1) | in the small/medium blocks (C-RM Table 3-1) | in the small/medium blocks (G-RM Table 3-1) | 0080_0000, 256 KB (M-RM Table 5-1); addendum says the used size is 512 KB, CONFLICT M-3 |
| UTEST / BAF | UNKNOWN U-5 | UTEST 0040_0000, 16 KB (P-RM Table 5-1) | UTEST 0040_0000 (C-RM Table 3-1) | UTEST 0040_0000; BAF 0040_4000–0040_7FFF, entry 0040_4100 (G-RM p.125; p.2839) | UTEST 0040_0000; BAF 0040_4000 (M-RM Table 5-1) |
| HSM flash | none stated | none | code 0061_0000 128 KB; data 00F8_0000 32 KB (C-RM Table 3-1) | code 0061_0000 128 KB; data 00F8_0000 32 KB (G-RM p.125) | code 0060_0000; data 0068_0000 (M-RM Table 5-1) |
| System SRAM | 128 KB including standby (R-A3 p.14) | 384 KB at 4000_0000 (P-RM Table 5-1) | 512 KB at 4000_0000–4007_FFFF (C-RM p.117 Table 3-1); Table 2-2 says 384 KB, optional 512 KB, CONFLICT C-2 | 768 KB at 4000_0000–400B_FFFF (G-RM p.125) | 404 KB total: standby 4000_0000 64 KB, system 4001_0000 (M-RM Tables 5-1/5-3) |
| Standby RAM | 32 KB (R-A3 p.14) | none stated | UNKNOWN U-5 | UNKNOWN U-5 | 64 KB (above) |
| Core-local memory | IMEM 16 KB + DMEM 32 KB per z425n3 (R-A3 p.14; R-A2 §1.3); other masters can reach it (R-RM p.108–109) | DMEM 64 KB at 5080_0000 (P-RM p.355; Table 5-1) | none described | none described | IMEM 16 KB / DMEM 64 KB per core: CPU0 5000_0000 / 5080_0000, CPU1 5100_0000 / 5180_0000, CPU2 5200_0000 / 5280_0000 (M-RM p.461; Table 5-1) |
| Overlay RAM | 16 KB at 0D00_0000 (R-RM p.108) | UNKNOWN U-5 | UNKNOWN U-5 | UNKNOWN U-5 | 16 KB at 0D00_0000; extended 0C00_0000 on ED parts (M-RM Table 5-1) |
| External bus | none stated | none | none | none | EBI 1000_0000 / 2000_0000 (M-RM Table 5-1) |
| SMPU | 2 (R-RM p.98–99 block diagram) | 1, 16 regions (P-RM p.86 Table 2-1) | SMPU_0 only at FC01_0000, 16 entries (C-RM p.105, p.122); feature list says two, CONFLICT C-3 | SMPU_0 (flash and peripherals) and SMPU_1 (RAM), 16 entries each (G-RM p.113; Table 21-1 p.477–478) | SMPU_0/1 at FC01_0000 / FC01_4000 (M-RM Table 5-5) |
| SMPU master IDs | UNKNOWN U-5 | UNKNOWN U-5 | Z4 0, Z2 1, HSM 3, eDMA 4, Z4 debug 8, Z2 debug 9 (C-RM p.435–436) | Z4a 0, Z4b 1, Z2 2, HSM 3, eDMA 4 (G-RM p.477–478) | UNKNOWN U-5 |

## 4. Interrupts, inter-core and DMA

| Item | MPC5743R | MPC5744P | MPC5746C | MPC5748G | MPC5777M |
| --- | --- | --- | --- | --- | --- |
| INTC processors | 2 (R-RM p.397); mapping to cores UNKNOWN U-6 | 1, processor 0; INTCM watches three interrupts (P-RM §7.4.6 p.192) | 2, processors 0 and 1 (C-RM p.481) | 3, processors 0, 1, 2 (G-RM p.525) | Functional cores 0, 1, 2 only; IACKR3/CPR3/EOIR3 give a bus error (M-A Rev 4.2 §3.1.3.3 p.17, PDF 18, correcting M-RM §7.3.7.1 p.224 "4 processors") |
| Priorities | 64 (R-RM p.411) | 32 (P-RM p.571 ch.21) | 16 (C-RM p.481) | 16 (G-RM p.525) | 64 (M-RM p.837 ch.23) |
| Software-settable | 32 (R-RM p.411–412) | 16; vectors 0–15, 16–31 reserved (P-RM p.573; Table 7-16 p.193) | UNKNOWN U-6 | 24 SSCIR (G-RM p.541) | 32 (M-RM p.837) |
| Highest vector | 937, DECFIL_1_Err (R-RM p.410, PDF 1007; R-A2 §1.4 p.43, PDF 127) | 733; 734–1023 reserved (P-RM Table 7-16) | 765, HFIF_3; PSR24–765 (C-RM p.493–494) | 753, eMIOS 2; PSR0–1023 (G-RM p.538–539) | 858, GTM_SPE3_IRQ (M-RM Table 7-23 p.244, PDF 300) |
| Vector table | UNKNOWN U-6 | 64 KB aligned (P-RM p.201) | UNKNOWN U-6 | UNKNOWN U-6 | UNKNOWN U-6; feature list says triple INTC (M-RM p.120) |
| Hardware semaphores | SEMA4, 16 gates (R-RM §16.2.1 p.391) | none (no SEMA42 in P-RM) | SEMA4 at FC03_C000, 16 gates (C-RM p.122; p.467) | SEMA4, 16 gates; base FC03_C000 (G-RM p.130 Table 3-5) against FC03_0000 in §19.2 (G-RM p.467), CONFLICT G-1 | SEMA4 at FC03_C000, 16 gates (M-RM p.830; Table 5-5) |
| Inter-processor interrupts | INTC software-settable flags (above); no other IPI block stated | n/a | as left | as left | as left |
| eDMA | 64 channels, 4 DMAMUX (R-A3 p.14; R-RM p.98–99) | 32 channels in delayed lockstep; DMAMUX_0 → ch 0–15, DMAMUX_1 → ch 16–31 (P-RM p.86; p.204) | 32 channels at FC0A_0000; DMAMUX_0/1 FFF6_C000 / FFF6_C200 (C-RM p.122–125) | 32 channels at FC0A_0000; DMAMUX_0/1 (G-RM p.117; Table 3-5) | 2 × 64 channels, DMA_0/1 FC0A_0000 / FC0A_4000; 10 DMAMUX at FFF6_C000–FFF6_D3FF (M-RM p.120; Table 5-5) |

## 5. Reset, boot and clocking

| Item | MPC5743R | MPC5744P | MPC5746C | MPC5748G | MPC5777M |
| --- | --- | --- | --- | --- | --- |
| Boot header locations | 00F9_C000, 00FA_0000, 00FA_4000, 00FA_8000, 00FA_C000, 0100_0000, 0104_0000, 0108_0000, 010C_0000 (R-RM p.2517 Table 57-1; AN5234 Table 6) | 8 locations of P-RM Table 5-4 (P-RM §7.11.1.5 p.232) | 11 locations; 00F8_C000 only when there is no HSM (C-RM Table 55-3) | 11 locations (G-RM Table 57-3) | 00FC_0000, 00FC_4000, 00FC_8000, 00FC_C000, 0100_0000, 0104_0000, 0108_0000, 010C_0000 (M-RM Table 7-63 p.288) |
| Header ID | 005Ah (R-RM Table 57-2) | RCHW BOOT_ID 5Ah, VLE bit, start address at +04h (P-RM ch.56 p.2233) | 005Ah (C-RM ch.55) | 005Ah (G-RM Table 57-4) | 005Ah (M-RM Table 7-64) |
| Start addresses | CPU0 +10h, CPU1 +14h, CPUC +18h (must equal CPU0) (R-RM Tables 57-2..57-4) | +04h | CPU0 (Z4) +10h, CPU2 (Z2) +04h; config bits CPU0 bit 30, CPU2 bit 31 (C-RM Table 55-7) | CPU0 +10h, CPU1 +14h, CPU2 +04h (G-RM Tables 57-4/57-5, 57-7) | CPU2 +04h, CPU0 +10h, CPU1 +14h, CPUC +18h (M-RM Tables 7-64..7-66) |
| Boot ROM | BAF (R-RM ch.57) | BAM (P-RM ch.55) | BAF (C-RM ch.55) | BAF; services SWT_0 (G-RM ch.57) | BAF on the IOP (M-RM §8.1.4 p.347) |
| Clock sources | XOSC, RCOSC, PLLs (R-RM p.98–99) | IRC 16 MHz; MC_CGM at FFFB_0000 (P-RM Table 5-1) | FIRC FFFB_0000, PLLDIG FFFB_0080, CMU FFFB_0140 (C-RM p.122–125) | FIRC, FXOSC, PLLDIG, SIRC, SXOSC, CMU at FFFB_0000 + 40h steps, CMU FFFB_0140 (G-RM Table 3-7); PLL two outputs up to 160 MHz (AN5392 p.1–2) | RCOSC/XOSC/PLL at FFFB_0000 / +80h / +100h, CMU_PLL FFFB_0200; 12 CMUs at FBFB_0200–FBFB_04FF; dual PLL (M-RM Table 5-5; p.120) |
| CMU | 1 (R-RM p.98–99) | CMU_0..4 at FBFB_0200 (P-RM Table 5-1); CMU0 MOTC_CLK/XOSC/IRCOSC, CMU1 SYS_CLK, CMU2 PBRIDGE, CMU3 ADC, CMU4 SENT (AN12080 p.1–2 Table 1) | 1 | 1 | 12 (above) |
| Core clock | 200 MHz (R-A3 p.14) | UNKNOWN in this record | UNKNOWN in this record | Z4 160 MHz, Z2 80 MHz (G-RM p.2867) | UNKNOWN in this record |

## 6. Safety

| Item | MPC5743R | MPC5744P | MPC5746C | MPC5748G | MPC5777M |
| --- | --- | --- | --- | --- | --- |
| FCCU | yes (R-RM p.98–99) | not checked (U-11) | FBF5_8000 (C-RM p.126–128) | FBF5_8000 (G-RM Table 3-6) | FBF5_8000 (M-RM Table 5-5) |
| MEMU | yes | not checked (U-11) | MEMU_0 FFF5_0000, MEMU_1 FFFE_C000 | MEMU_0 FFF5_0000, MEMU_1 FFFE_C000 | MEMU FFF5_0000 |
| STCU | STCU2 | not checked (U-11) | STCU2 FFF4_4000 | STCU FFF4_4000 | STCU2 FFF4_4000 |
| Watchdogs | 3 SWT | SWT_0 FC05_0000 (others U-11) | SWT_0/1 | SWT_0–2 FC05_0000–FC05_8000 | SWT_0–3 FC05_0000–FC05_C000 |
| Lockstep | Core_0/Core_0s | Core_0/Core_0s; eDMA in delayed lockstep | none | none (ASIL-B per G-RM p.117–119) | Core_0/Core_0s |

Citations for the table: the block diagram in R-RM p.98–99, P-RM Table
5-1 p.159–163, C-RM Table 3-4/3-5 p.122–128, G-RM Tables 3-5/3-6
p.130–134 and M-RM Table 5-5 p.160–165.

## 7. MPC5743R: what differs from MPC5746R

From R-A3 p.14 Table 1-2 (PDF 15), with R-RM Table 2-1 p.102–103 (PDF
699–700) as the older issue. Everything not listed is the same in both
columns of that table (EEPROM, caches, local memories, standby and
overlay RAM, SAR/SD ADC, decimation filters, eTPU 2×32, REACM 10, DMA
64, FlexCAN 4, Ethernet, SENT 6).

| Feature | MPC5746R | MPC5743R |
| --- | --- | --- |
| Main cores | 2 | 1; note 1: Core0 and the lockstep core are supported, Core 1 runs the BAF at start-up only |
| Lockstep core | 1 | 1 |
| Flash | 4256 KB + 16 KB | 2208 KB + 16 KB |
| System RAM (with standby) | 256 KB | 128 KB |
| LINFlexD | 4 + 2 MSB | 3 + 2 MSB; LINFlex 3 not supported |
| DSPI | 5 + 2 MSB | 4 + 2 MSB; DSPI 4 not supported, and DSPI M1 not supported on LQFP144 (earlier addendum issues gave 3 + 2) |
| Packages | | LQFP176, LQFP144 |
| Core frequency | 200/150 MHz | 200 MHz |
| MIDR2 | 4000_5200h | UNKNOWN U-3 |

Software consequence (AN5234 p.7–9): the boot header enables core 0
only, and core 1's local memory must not be used.

## 8. MPC5777M: cut 2.0

- M-DS p.135 Fig 61: the ordering suffix "A" means cut 2.0. The data
  sheet revision history (M-DS p.160–161) removes the cut 1 footnotes,
  so Rev 6 describes cut 2.0 only.
- AN4802 Table 2: rev 1 silicon had e200z720n3 cores and was not for
  production; rev 2 has e200z710n3 with an e200z709 checker and an
  e200z425Bn3 IOP. The RM's core chapter (M-RM p.461) matches rev 2.
- M-RM §16.2.1 p.736 does not tie a MAJOR_MASK value to cut 2.0; the
  reset value shown is starred "varies per revision". UNKNOWN U-2.
- Items in this record that might only apply to the earlier cut: the
  "dual issue (e200z7)" text in the chapter 2 feature list (M-RM p.119)
  is the z720n3 behaviour on rev 1 per AN4802 Table 3, and differs from
  the cut 2.0 z710n3 (CONFLICT M-1).
- Nothing here is taken from M-RM42 (`SUPERSEDED`).

## 9. In-tree model compared with the manuals

A note only. No code is changed by this record. Each item names the
file and the manual reference; fixing it is gap-analysis work.

| # | Model | Manual | Difference |
| --- | --- | --- | --- |
| X-1 | `target/ppc/cpu_init.c` e200z4204n3: BOOKE206 MMU with a 16-entry TLB1, Book E + VLE (`PPC2_VLE`, not VLE-only), citing AN4802; `hw/ppc/mpc5748g_soc.c` writes a TLB1 boot map and calls `ppc_booke_timers_init` | G-RM p.2867 ch.58 (VLE PowerISA 2.06), p.3095 Fig 62-1 (no MAS/TLB, no TBL/TBU/DEC), AN4802 Table 3 (Book E "No") | The modelled MMU, Book E decode and time base are not in the chip manual. e200z4RM, which the model leans on, covers e200z446n3 only |
| X-2 | e200z4204n3 has no core MPU | G-RM: none described either | consistent, but see U-9 |
| X-3 | e200z4251n3: `POWERPC_MMU_REAL`, no MPU | P-RM p.355: 24-entry MPU | MPU not modelled |
| X-4 | e200z4251n3: no D-cache model | P-RM p.355: 4 KB D-cache | timing/coherence only; noted |
| X-5 | PVRs 0x81500000 (z4251n3), 0x81540000 (z4204n3), 0x81100000 (z210n3) in `target/ppc/cpu-models.h` | no chip manual gives a PVR value (U-1) | placeholders with no manual source |
| X-6 | `hw/gpio/mpc57xx_siul2.c` MPC5748G MIDR1 0x57484400 (MAJOR_MASK 0, MINOR_MASK 0) | G-RM §12.11 p.285 lists MAJOR_MASK 0x1 and 0x2 only | the modelled mask matches no listed production mask |
| X-7 | `include/hw/ppc/mpc5748g_soc.h` SEMA42 at 0xFC03C000 | G-RM Table 3-5 p.130 (FC03_C000) vs §19.2 p.467 (FC03_0000) | model follows Table 3-5; manual conflict G-1 |
| X-8 | MPC5748G FlexCAN with 64 message buffers | 96 on the chip (the model's own comment says so) | known shortfall |
| X-9 | `hw/ppc/mpc5748g_soc.c` unimplemented-device map: one `smpu` at FC01_0000, one `pram` at FC02_0000 | G-RM Tables 3-5/3-6: SMPU_1 FC01_4000, XBAR_1 FC00_8000, PRAM_1 FC02_4000, PRAM_2 FC02_C000, PCM FC02_8000, FCCU FBF5_8000, MEMU_0/1, STCU, CRC, DMAMUX and others | accesses to those blocks are not logged as unimplemented |
| X-10 | `include/hw/intc/mpc5744p_intc.h`: 754 vectors, 32 software vectors | P-RM Table 7-16 p.193: 16 software-settable (0–15), 16–31 reserved, highest 733, PSR space to 1023 | software vector count and vector count differ |
| X-11 | `include/hw/intc/mpc5744p_intc.h` LIFO depth 32 | P-RM p.571: 32 priorities | not checked further; listed for the gap analysis |
| X-12 | `hw/ppc/mpc5744p_soc.c` CMU slot FBFB_0200, size 0x140 | P-RM Table 5-1 gives CMU_4 as FBFB_0300–FBFB_03FF but labels it 64 bytes | manual conflict P-2; model takes the smaller span |
| X-13 | `hw/ppc/mpc5744p_soc.c` starts Book E timers only for MMU CPU models | U-10 | e200z4251n3 gets none; consistent with the lack of evidence |
| X-14 | `include/hw/ppc/mpc5748g_mc_me.h`: 3 cores, CADDR RMC = bit 0x1 | G-RM §38.3.93–95: RMC bit 31 (IBM numbering), i.e. LSB | consistent |

Checked and found to agree: the MPC5744P memories and peripheral bases
in `include/hw/ppc/mpc5744p_soc.h` against P-RM Tables 5-1/5-4/5-5; the
MPC5744P MIDR1/MIDR2 against P-RM Table 7-3 (1N15P,
LQFP144); the MPC5744P boot locations against Table 5-4; the MPC5748G
memories, the bases of INTC, LINFlexD0–2, FlexCAN0, PIT, MC_ME and SIUL2,
the INTC shape (3 processors, 24 SSCIR, 1024 PSR), the 16 SEMA42 gates,
the 11 boot header locations and the CPU0/1/2 header fields against
G-RM.

## 10. Peripheral IP across the five chips

"Rev" is the IP revision as the chip manual states it; none of the
five manuals gives a version number for most blocks, so the column
records the module name the manual uses. Instances come from the
memory map tables cited in §3–§6.

| IP | 5743R | 5744P | 5746C | 5748G | 5777M | Shared-IP note |
| --- | --- | --- | --- | --- | --- | --- |
| INTC | 2 proc, 64 pri | 1 proc, 32 pri | 2 proc, 16 pri | 3 proc, 16 pri | 3 proc, 64 pri | Same register model with PRCn fields per chip; counts differ |
| SEMA4 (SEMA42) | 16 gates | — | 16 | 16 | 16 | |
| SMPU | 2 | 1 (16 regions) | 1 (CONFLICT C-3) | 2 | 2 | |
| XBAR | U-11 | U-11 | U-11 | XBAR_0/1 | XBAR_0/1 | |
| PRAM | U-11 | U-11 | PRAM_0/1 | PRAM_0/1/2 | PRAM_0 | |
| eDMA | 64 ch | 32 ch, lockstep | 32 ch | 32 ch | 2 × 64 ch | |
| DMAMUX | 4 | 2 | 2 | 2 | 10 | |
| SIUL2 | yes | yes | yes | yes | yes | `hw/gpio/mpc57xx_siul2.c` shared by 5744P and 5748G |
| MC_ME | 3 core regs | 1 | 2 (CCTL1/3) | 3 (CCTL1–3) | 5 (CCTL0–4) | core numbering differs per chip, §1 |
| MC_CGM / PLLDIG / CMU | 1 CMU | 5 CMU | 1 CMU | 1 CMU | 12 CMU | AN5392: MPC574xC structurally identical to MPC574xG |
| PIT | yes | PIT_0 | PIT_RTI | PIT_RTI, 16 ch | PIT_0/1 | |
| STM | 2 | 4 ch | 2 | 3 | 3 | |
| SWT | 3 | SWT_0 at least | 2 | 3 | 4 | |
| FlexCAN | 4 | 3 | 8 | yes (96 MB) | MCAN/TTCAN subsystem (M-RM Table 5-5) | |
| LINFlexD | 3 + 2 MSB | 2 | 16 | LIN_0/1/2 at least | yes | |
| DSPI | 4 + 2 MSB | 4 | yes | yes | yes | |
| eTPU / GTM | eTPU 2×32 | — | — | — | GTM | |
| FCCU / MEMU / STCU2 | yes | U-11 | yes | yes | yes | |
| HSM (with e200z0) | — | — | optional | yes | yes | security manual BLOCKED (B-6) |
| BAF boot header | 9 locations | BAM RCHW | 11 locations | 11 locations | 8 locations | 5746C and 5748G search the same 11 locations |
| e200z424 checker | yes | yes | — | — | — | z709 on 5777M |

Where a cell says "yes" without a count, the block is in the chip's
block diagram or memory map but this record did not count instances.
LINFlexD count for MPC5748G and the DSPI/LINFlexD counts for MPC5746C
and MPC5777M are from the feature lists cited in §3 and are not
cross-checked against the memory map (U-11).

## 11. BLOCKED and UNKNOWN

| ID | Item | Chips | Reason |
| --- | --- | --- | --- |
| U-1 | PVR and SVR values | all | The chip manuals give only SPR numbers (287, 1023). No core manual for these exact variants is on hand; e200z4RM Rev 0 covers e200z446n3 only. Needs silicon readout or a variant core manual |
| U-2 | MIDR1 MAJOR/MINOR mask for production silicon | 5746C, 5748G, 5777M | The manuals list the field, not the value per mask (5777M starred "varies per revision") |
| U-3 | MIDR2 value | 5743R | R-RM §9.3.3 gives 4000_5200h for MPC5746R and refers MPC5743R to a description not extracted here |
| U-4 | JTAG ID | 5743R, 5777M | Not found in the manuals on hand |
| U-5 | MPC5743R peripheral base table, UTEST, master IDs; standby/overlay RAM on 5744P/5746C/5748G | various | R-RM ch.5 memory map not extracted for this record; to be done in the MPC5743R follow-up |
| U-6 | INTC processor-to-core mapping, vector table alignment, software interrupt count | 5743R, 5746C, 5748G | Not stated in the sections read |
| U-7 | Per-core reset other than MC_ME CCTLn | all | Not established from MC_RGM chapters |
| U-8 | LSP on e200z4204n3 and e200z710n3 | 5746C, 5748G, 5777M | Not stated in the core chapters read |
| U-9 | Core MPU on e200z4204n3 / e200z210n3 | 5746C, 5748G | Core chapters do not describe one; absence not confirmed |
| U-10 | Time base and decrementer | all | Only G-RM Fig 62-1 was checked, and it shows none; the other chips not checked |
| U-11 | Peripheral instance counts and IP revision numbers; MPC5744P safety blocks | all | Most manuals give no IP revision; counts partly from feature lists only |
| U-12 | MPC5744P IRQ numbers used by the SoC (PIT0 226, EIRQ0 243, DSPI0 259, LINFlexD0 376, ADC1 500, CAN0 520, FlexPWM0 655, FlexPWM1 670) | 5744P | Only the range of P-RM Table 7-16 was checked, not each entry |
| B-6 | HSM e200z0 core and HSM firmware interface | 5746C, 5748G, 5777M | The HSM security reference is not on hand |

### Manual conflicts

| ID | Conflict |
| --- | --- |
| C-1 | MPC5746CRM Table 2-1 p.103 "e200z420n3" against the core chapter p.2411 ff. "e200z4204n3" |
| C-2 | MPC5746CRM Table 2-2 p.105 RAM 384 KB (optional 512 KB) against Table 2-7 p.109 and Table 3-1 p.117 (512 KB) |
| C-3 | MPC5746CRM feature list (two SMPUs) against Table 3-4 (SMPU_0 only) |
| G-1 | MPC5748GRM Table 3-5 p.130 SEMA42 FC03_C000 against §19.2 p.467 FC03_0000 |
| P-1 | MPC5744PRM p.84 text and ch.14 p.355 (4 KB D-cache) against Table 2-1 p.86 (I-cache only) |
| P-2 | MPC5744PRM Table 5-1 CMU_4 FBFB_0300–FBFB_03FF labelled 64 bytes |
| M-1 | MPC5777MRM p.119 "dual issue (e200z7)" against ch.15 p.551, M-DS p.1 and AN4802 Table 3 (z710n3 single issue) |
| M-2 | MPC5777MRM ch.2 p.118 (IOP has a data cache) against ch.13 p.461 (no data cache) |
| M-3 | MPC5777MRM Table 5-1 data flash 256 KB against M-A 4.2 (used size 512 KB) |
| M-4 | MPC5777MRM §7.3.7.1 p.224 "4 processors" against M-A Rev 4.2 §3.1.3.3 (3 functional cores) |
