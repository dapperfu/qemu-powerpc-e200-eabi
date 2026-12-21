# Architecture matrix: MPC5534, MPC5553, MPC5554, MPC5565, MPC5566

e200 fork only. Not an upstream QEMU document and not for qemu-devel
(`AGENTS.md`, `docs/devel/code-provenance.rst`).

Covers MCU-001 to MCU-005 of the expansion
([`baseline.md`](../baseline.md)). Every populated cell carries a
citation. Status of all five parts stays NOT ASSESSED for
implementation; this file only records what the manuals say. Nothing
here has been compared with hardware.

## Sources

Only documents with an `APPLICABLE` disposition in
[`reference-manifest.tsv`](../reference-manifest.tsv) are cited. The
SHA-256 of each file was checked against the manifest before reading
(all match). Citations below name the doc_id; revision and date are
those in this table.

| doc_id | Revision as printed | Date | Used for |
| --- | --- | --- | --- |
| MPC5534RM | Set Rev. 2.1: MPC5534RMAD Rev. 3 (PDF 2-13) + RM Rev. 2 | 2012-04 | MCU-001 |
| MPC5553_MPC5554_RM | Set Rev. 5.1: MPC5553_MPC5554_RMAD Rev. 3 (PDF 2-3) + RM Rev. 5 | 2012-03 | MCU-002, MCU-003 |
| MPC5565RM | Set Rev. 1.1: MPC5565RMAD Rev. 2 (PDF 2-15) + RM Rev. 1.0 (see C-08) | 2012-05 | MCU-004 |
| MPC5566RM | Set Rev. 2.1: MPC5566RMAD Rev. 2 (PDF 2-10) + RM Rev. 2 | 2012-05 | MCU-005 |
| MPC5553 | Data sheet Rev. 4 | 2012-04 | MCU-002 |
| MPC5554 | Data sheet Rev. 4 | 2012-05 | MCU-003 |
| MPC5565 | Data sheet Rev. 3 | 2012-05 | MCU-004 |
| MPC5566 | Data sheet Rev. 3 | 2012-09 | MCU-005 |
| MPC5566_REV0 | Mask Set Errata for Mask REV0 (MPC55660CE), Rev. 30 APR 2013 | 2013-04-30 | MCU-005 |
| e200z3coreRM | Rev. 2 | 2008-06 | MCU-001 core |
| UM0434 | Rev. 2 | 2013-11 | MCU-001 core, cross-check only |
| e200z6RM | Rev. 0 (pages marked PRELIMINARY) | 2004-06 | MCU-002..005 core |
| e200z6RMAD | Rev. 0.2 (errata to e200z6RM Rev. 0) | 2006-10 | MCU-002..005 core |
| e200z6RMAD1 | Rev. 1 ("e200z6 with VLE" addendum) | 2006-10 | MCU-004, MCU-005 core |

The chip manuals are sets: the addendum comes first in the PDF and the
reference manual follows it. Printed page numbers below (`p. 1-4`) are
those of the reference manual part; the PDF page is always given too.
Addendum items were checked for each fact used here; none of them
changes a value in this matrix (they rename `PBRIDGEA_x` to
`PBRIDGE_A_x`, correct DMA source rows, INTC notes, eMIOS DMA support
and similar register-level detail, which belongs to the per-device
requirements).

No data sheet for the MPC5534 and no mask-set errata for the MPC5534,
MPC5553, MPC5554 or MPC5565 are on hand (see Blocked).

## 1. Core and ISA

| Item | MPC5534 | MPC5553 | MPC5554 | MPC5565 | MPC5566 |
| --- | --- | --- | --- | --- | --- |
| Core as the chip manual names it | e200z3. MPC5534RM §3.1 p. 3-1 (PDF 128) | e200z6. MPC5553_MPC5554_RM §3.1 p. 3-1 (PDF 116) | e200z6. Same | e200z6. MPC5565RM §3.1 p. 3-1 (PDF 108) | e200z6. MPC5566RM §3.1 p. 3-1 (PDF 136) |
| Core variant (see C-13, C-14) | e200z3, not e200z335: 16-entry TLB matches e200z3; e200z335 has 8. MPC5534RM §1.2.2 p. 1-6 (PDF 59); e200z3coreRM §1.2 p. 1-4 (PDF 36) | e200z6 without VLE. Table 1-1 p. 1-12 (PDF 33); RCHW bit 7 reserved, Table 4-9 p. 4-13 (PDF 156) | Same as MPC5553 | "e200z6 with VLE" (e200z6RMAD1 applies): RCHW bit 7 = VLE, Figure 4-3 p. 4-13 (PDF 154) | "e200z6 with VLE": RCHW bit 7 = VLE, Figure 4-3 p. 4-13 (PDF 182); MPC5566_REV0 e1581 p. 22 |
| Core revision | UNKNOWN (no manual states one) | UNKNOWN | UNKNOWN | UNKNOWN | UNKNOWN; MPC5566_REV0 e2044 p. 21 says only that the core was renamed from "e500z6" |
| Cores | 1. MPC5534RM Figure 1-1 / §1.2.2 (PDF 59) | 1. MPC5553_MPC5554_RM §3.1 (PDF 116) | 1. Same | 1. MPC5565RM §3.1 (PDF 108) | 1. MPC5566RM §3.1 (PDF 136) |
| Book E | Yes. MPC5534RM §3.1 p. 3-1 (PDF 128) | Yes ("Power Architecture embedded category"). MPC5553_MPC5554_RM §3.1 (PDF 116) | Yes. Same | Yes. MPC5565RM §3.1 (PDF 108) | Yes. MPC5566RM §3.1 (PDF 136) |
| VLE | Yes. MPC5534RM Table 1-1 p. 1-4 (PDF 57), §1.2.2 | **No.** MPC5553_MPC5554_RM Table 1-1 p. 1-12 (PDF 33) | **No.** Same (C-01) | Yes. MPC5565RM Table 1-1 p. 1-9 (PDF 44); MPC5565 DS p. 2 | Yes. MPC5566RM Table 1-1 p. 1-11 (PDF 68), §1.5.1 p. 1-14 (PDF 71); MPC5566 DS p. 2 |
| SPE | Yes, "SPE APU"; no version number given. MPC5534RM §3.1 (PDF 128); e200z3coreRM §1.2 p. 1-4 | Yes, "SPE APU"; no version. MPC5553_MPC5554_RM Figure 3-1 (PDF 117), §3.3.7 (PDF 142) | Same | Yes; no version. e200z6RM §1.2 p. 1-3 (PDF 29) | Yes; no version. Same |
| EFPU (embedded FP) | Scalar and vector single precision, incl. `efsmadd`/`evfsmadd` family. e200z3coreRM Table 1-1 p. 1-8 (PDF 40), §3.10.6 p. 3-15 (PDF 143) | Scalar and vector single precision. e200z6RM §3.6.4 p. 3-15 (PDF 135). Fused multiply-add forms not in e200z6RM | Same | Scalar and vector single precision (e200z6RM §3.6.4). Fused multiply-add forms: UNKNOWN for this part (C-15) | Scalar and vector single precision; adds `efsmadd`, `efsnmadd`, `efsmsub`, `efsnmsub` and the `evfs` forms, and drops the 64-bit alignment rule for SPE loads/stores. MPC5566_REV0 e779 p. 22 |
| Double-precision FP | Software only. MPC5534RM §1.2.2 p. 1-7 (PDF 60) | Not in hardware: floating point is the single-precision SIMD design sharing the GPRs. MPC5553_MPC5554_RM §3.1 p. 3-1 (PDF 116) | Same | Not in hardware; e200z6RM §1.2 p. 1-3 lists single-precision only | Same as MPC5565 |
| PVR | `0x8112_0000` derived: upper half Mfr 0b1000, Type 0b01_0001, Version 0b0010 (e200z3coreRM Figure 2-4 p. 2-10 (PDF 58); UM0434 Table 10 p. 45); lower half 0x0000 (MPC5534RM Table 3-1 p. 3-3 (PDF 130)) | `0x8112_0000` derived: upper half from e200z6RM Figure 2-4 / Table 2-3 p. 2-10 (PDF 54); lower half 0x0000 from MPC5553_MPC5554_RM Table 3-1 p. 3-12 (PDF 127) | Same as MPC5553 | Same; lower half MPC5565RM Table 3-1 p. 3-12 (PDF 119) | Same; lower half MPC5566RM Table 3-1 p. 3-14 (PDF 149) |
| SVR | `0x0000_0000`. MPC5534RM Table 3-1 p. 3-3 (PDF 130) | `0x0000_0000`. MPC5553_MPC5554_RM Table 3-1 p. 3-12 | `0x0000_0000`. Same | `0x0000_0000`. MPC5565RM Table 3-1 p. 3-12 | `0x0000_0000`. MPC5566RM Table 3-1 p. 3-14 |
| SIU_MIDR[PARTNUM] | `0x5534`. MPC5534RM §6.4.1.1 p. 6-11 (PDF 194) | `0x0053` (text: "0x53"). MPC5553_MPC5554_RM Figure 6-2, Table 6-4 p. 6-9/6-10 (PDF 188-189) | `0x0000`. Same, Figure 6-3 | `0x5565`. MPC5565RM Figure 6-2 p. 6-10 (PDF 185) | `0x5566`. MPC5566RM Figure 6-2 p. 6-10 (PDF 213); MPC5566_REV0 e1149 p. 16 |
| Other IDs | — | — | — | — | NPC_DID/JTAGC_ID PIN `0x166` (MPC5566_REV0 e1149 p. 16); core JTAG ID/DID `0x07C0501D` for e200z6 with VLE (e655 p. 21) |
| Core features removed in the device | Doze/nap/sleep, halted/stopped states, MSR[WE], machine-check pin, DEVT2/UDE, CTXCR/ALTCXTCR, external reservation logic; DEC always enabled; timer external clock not connected. MPC5534RM Table 3-1 p. 3-2/3-3 (PDF 129-130) | Same list. MPC5553_MPC5554_RM Table 3-1 p. 3-12 (PDF 127) | Same | Same list. MPC5565RM Table 3-1 p. 3-12/3-13 (PDF 119-120) | Same list. MPC5566RM Table 3-1 p. 3-13/3-14 (PDF 148-149) |
| Endianness | Big- and little-endian per page (TLB E bit); BAM sets the boot TLB entries big-endian. MPC5534RM §1.2.2 (PDF 59), Table 15-2 p. 15-4 (PDF 511); e200z3coreRM §1.2 p. 1-4 | Per page; BAM entries big-endian. e200z6RM §1.2 p. 1-3; MPC5553_MPC5554_RM Table 16-2 p. 16-3/16-4 (PDF 626-627) | Same | Same. MPC5565RM Table 15-2 p. 15-4 (PDF 563) | Same. MPC5566RM Table 16-2 p. 16-4 (PDF 663) |

## 2. MMU and cache

| Item | MPC5534 | MPC5553 | MPC5554 | MPC5565 | MPC5566 |
| --- | --- | --- | --- | --- | --- |
| TLB | 16 entries, fully associative, 9 page sizes. MPC5534RM §1.2.2 (PDF 59), §3.4 p. 3-5 (PDF 132) | 32 entries, fully associative, 4 KB-256 MB. MPC5553_MPC5554_RM §3.3.1 p. 3-13 (PDF 128) | Same | 32 entries. MPC5565RM §3.3.1 p. 3-13 (PDF 120) | 32 entries. MPC5566RM §3.3.1 (PDF 149); MPC5566_REV0 e1729 p. 21 |
| Cache | None. MPC5534RM Table 1-1 p. 1-4 (PDF 57) | 8 KB unified, 2-way, 32-byte line. MPC5553_MPC5554_RM §3.3.2 p. 3-20 (PDF 135) | 32 KB unified, 8-way, 32-byte line. Same | 8 KB unified, 2-way, 32-byte line; L1CFG0 CNWAY=0x01, CSIZE=0x008. MPC5565RM §3.3.2 p. 3-22 (PDF 129), Table 3-10 p. 3-29 (PDF 136) | 32 KB unified, 4- or 8-way selected by L1CSR0[CORG]; CNWAY 0x03 or 0x07, CSIZE 0x020. MPC5566RM §3.3.2 p. 3-22 (PDF 157), Table 3-10 p. 3-30 (PDF 165) |
| Cache coherency | n/a | None in hardware for other masters. MPC5553_MPC5554_RM §3.3.2 (PDF 135) | Same | MPC5565RM §3.3.2 | MPC5566RM §3.3.2 (PDF 157) |

## 3. Memory map

All five share the same top-level layout: flash at `0x0000_0000`,
shadow block at `0x00FF_FC00` (1 KB), flash emulation mapping at
`0x0100_0000`, external memory at `0x2000_0000` (512 MB window), SRAM
at `0x4000_0000` with the first 32 KB standby-powered, bridge A at
`0xC3F0_0000`, bridge B at `0xFFF0_0000`, BAM at the top of memory.
MPC5534RM Table 1-2 p. 1-18/1-19 (PDF 71-72); MPC5553_MPC5554_RM
Table 1-2 p. 1-21 to 1-23 (PDF 42-44); MPC5565RM Table 1-3 p. 1-18 to
1-20 (PDF 53-55); MPC5566RM Table 1-2 p. 1-20 to 1-22 (PDF 77-79).

| Item | MPC5534 | MPC5553 | MPC5554 | MPC5565 | MPC5566 |
| --- | --- | --- | --- | --- | --- |
| Flash | 1 MB at `0x0000_0000`. Table 1-2 (PDF 71) | 1.5 MB. Table 1-2 (PDF 42) | 2 MB. Table 1-2 (PDF 42) | 2 MB. Table 1-3 (PDF 53) | 3 MB. Table 1-2 (PDF 77) |
| Flash organisation | LAS 256 KB (L0 16, L1 48, L2 48, L3 16, L4 64, L5 64 KB), MAS 256 KB (2 x 128 KB), HAS 512 KB (4 x 128 KB). MPC5534RM Tables 13-3/13-4 p. 13-6 (PDF 473) | LAS/MAS as MPC5534; HAS 1.0 MB (H0-H7). MPC5553_MPC5554_RM Tables 13-3/13-4 p. 13-6/13-7 (PDF 529-530) | LAS/MAS as MPC5534; HAS 1.5 MB (H0-H11, H8-H11 "MPC5554 only"). Same | LAS/MAS as MPC5534; HAS 1.5 MB (H0-H11). MPC5565RM Tables 13-2/13-3 p. 13-5 to 13-7 (PDF 520-522) | LAS/MAS as MPC5534; HAS 2.5 MB (H0-H19). MPC5566RM Tables 13-3/13-4 p. 13-6 to 13-8 (PDF 571-573) |
| Flash programming page | 16 bytes. MPC5534RM Table 1-1 fn. 3 (PDF 58) | 32 bytes. MPC5553_MPC5554_RM Table 1-1 fn. 5 (PDF 34) | 32 bytes. Same | 32 bytes. MPC5565RM Table 1-1 fn. 3 (PDF 45) | 32 bytes. MPC5566RM Table 1-1 fn. 3 (PDF 69) |
| Shadow block | 1 KB at `0x00FF_FC00`; censorship word `0x00FF_FDE0`, serial passcode `0x00FF_FDD8`. MPC5534RM Table 13-4 (PDF 473) | 1 KB, same layout. MPC5553_MPC5554_RM Table 13-4 (PDF 530) | Same | 1 KB. MPC5565RM Table 1-3 (PDF 53) | 1 KB. MPC5566RM Table 1-2 (PDF 77) |
| SRAM | 64 KB: `0x4000_0000`-`0x4000_7FFF` standby, `0x4000_8000`-`0x4000_FFFF`. Table 1-2 (PDF 71) | 64 KB, same split. Table 1-2 (PDF 42) | 64 KB. Same | 80 KB: 32 KB standby + 48 KB to `0x4001_3FFF`. Table 1-3 (PDF 53-54) | 128 KB: 32 KB standby + 96 KB to `0x4001_FFFF`. Table 1-2 (PDF 77) |
| External bus | 16-bit data, 24-bit address. MPC5534RM Table 1-1 (PDF 57) | 32-bit data, 24-bit address; calibration bus "Partial". MPC5553_MPC5554_RM Table 1-1 (PDF 33) | 32-bit data, 24-bit address; no calibration bus. Same | 32-bit data (16 on 324 package), 24-bit address selectable as ADDR[8:31] or [6:29]; calibration bus. MPC5565RM Table 1-1 (PDF 44-45) | 32-bit data, 24-bit address (same selection); calibration bus. MPC5566RM Table 1-1 (PDF 68-69) |
| BAM | 4 KB used at `0xFFFF_F000`; 16 KB window at `0xFFFF_C000`. MPC5534RM Table 1-2 (PDF 72) | 4 KB at `0xFFFF_F000` in 16 KB window. MPC5553_MPC5554_RM Table 1-2 fn. 4 (PDF 44) | Same | 4 KB at `0xFFFF_F000` (fn. 3); window given as `0xFFFF_0000`-`0xFFFF_FFFF` (C-09). MPC5565RM Table 1-3 (PDF 55) | 4 KB at `0xFFFF_F000` in 16 KB window. MPC5566RM Table 1-2 fn. 4 (PDF 79) |
| Crossbar | 4 masters x 5 slaves (CPU I, CPU D, eDMA, EBI). MPC5534RM §1.2.3 p. 1-7 (PDF 60) | 4x5. MPC5553_MPC5554_RM Table 1-1 (PDF 33) | 3x5. Same | 3x5. MPC5565RM Table 1-1 (PDF 44) | 4x5. MPC5566RM Table 1-1 (PDF 68) |

### Peripheral base addresses

Bridge A (`0xC3F0_0000`) and bridge B (`0xFFF0_0000`) slots, from the
memory map tables cited above. "—" = not present on the part.

| Base | Module | MPC5534 | MPC5553 | MPC5554 | MPC5565 | MPC5566 |
| --- | --- | --- | --- | --- | --- | --- |
| `0xC3F0_0000` | PBRIDGE_A registers | Y | Y | Y | Y | Y |
| `0xC3F8_0000` | FMPLL | Y | Y | Y | Y | Y |
| `0xC3F8_4000` | EBI configuration | Y | Y | Y | Y | Y |
| `0xC3F8_8000` | Flash configuration | Y | Y | Y | Y | Y |
| `0xC3F9_0000` | SIU | Y | Y | Y | Y | Y |
| `0xC3FA_0000` | eMIOS | Y | Y | Y | Y | Y |
| `0xC3FC_0000` | eTPU registers | Y | Y | Y | Y | Y |
| `0xC3FC_8000` | eTPU parameter RAM (mirror at `0xC3FC_C000`) | 2.5 KB | 2.5 KB | 3 KB | 2.5 KB | 4 KB (C-11) |
| `0xC3FD_0000` | eTPU code RAM | 12 KB | 12 KB | 16 KB | 12 KB | 20 KB |
| `0xFFF0_0000` | PBRIDGE_B registers | Y | Y | Y | Y | Y |
| `0xFFF0_4000` | XBAR | Y | Y | Y | Y | Y |
| `0xFFF4_0000` | ECSM ("Memory Control Management" in MPC5534RM Table 1-2) | Y | Y | Y | Y | Y |
| `0xFFF4_4000` | eDMA | Y | Y | Y | Y | Y |
| `0xFFF4_8000` | INTC | Y | Y | Y | Y | Y |
| `0xFFF4_C000` | FEC | — | Y | — | — | Y (1 KB used) |
| `0xFFF8_0000` | eQADC | Y | Y | Y | Y | Y |
| `0xFFF9_0000` | DSPI_A | — | — | Y | — | Y |
| `0xFFF9_4000` | DSPI_B | Y | Y | Y | Y | Y |
| `0xFFF9_8000` | DSPI_C | Y | Y | Y | Y | Y |
| `0xFFF9_C000` | DSPI_D | Y | Y | Y | Y | Y |
| `0xFFFB_0000` | eSCI_A | Y | Y | Y | Y | Y |
| `0xFFFB_4000` | eSCI_B | Y | Y | Y | Y | Y |
| `0xFFFC_0000` | FlexCAN_A | Y | Y | Y | Y | Y |
| `0xFFFC_4000` | FlexCAN_B | — | — | Y | Y | Y |
| `0xFFFC_8000` | FlexCAN_C | Y | Y | Y | Y | Y |
| `0xFFFC_C000` | FlexCAN_D | — | — | — | — | Y |
| `0xFFFF_C000` | BAM | Y | Y | Y | Y (C-09) | Y |

## 4. Interrupts, reset, clocks, DMA, debug

| Item | MPC5534 | MPC5553 | MPC5554 | MPC5565 | MPC5566 |
| --- | --- | --- | --- | --- | --- |
| INTC vector slots | 212 (vectors 0-211; 210-211 reserved). MPC5534RM Table 10-9 ends p. 10-22 (PDF 367); Figure 10-4 p. 10-3 (PDF 348). Text says 210 (C-05) | 212 per §10.1.3 p. 10-5 (PDF 374): 191 peripheral, 8 software, 13 reserved. Table 1-1 says 210 (C-04) | 308 per §10.1.3 p. 10-5 (PDF 374): 278 peripheral, 8 software, 22 reserved; Table 10-9 ends at 307 p. 10-28 (PDF 397). Table 1-1 says 300 (C-03) | BLOCKED (C-06): §10.1.3 p. 10-4 (PDF 377) says 232; Table 10-9 assigns FlexCAN_B to vectors 280-300 (PDF 396) | 332 (0-331; 329-331 reserved). MPC5566RM §10.1.3 fn. p. 10-5 (PDF 418), Table 10-9 p. 10-28 (PDF 441). Breakdown does not sum (C-07) |
| INTC modes | Software vector and hardware vector (INTC_MCR[HVEN]); 9-bit vector; 16 priorities; 8 software-settable. MPC5534RM §10.1.3/10.1.4 p. 10-4 (PDF 349) | Same. MPC5553_MPC5554_RM §10.1.3/10.1.4 p. 10-5 (PDF 374) | Same | Same. MPC5565RM §10.1.3 p. 10-4 (PDF 377) | Same. MPC5566RM §10.1.3 p. 10-4/10-5 (PDF 417-418) |
| Reset vector | Core starts the BAM at `0xFFFF_FFFC`; BAM code repeats every 4 KB in the window. MPC5534RM §15.3.1 p. 15-3 (PDF 510). User reset vector = word after the first valid RCHW (`0x0000_0004`, `0x0000_4004`, ...). Table 4-4 p. 4-7 (PDF 162) | `0xFFFF_FFFC`. MPC5553_MPC5554_RM §16.3 p. 16-2 (PDF 625), Table 3-11 p. 3-24 (PDF 139); user vector Table 4-4 p. 4-7 (PDF 150) | Same | `0xFFFF_FFFC`. MPC5565RM §15.3 p. 15-3 (PDF 562); user vector Table 4-4 p. 4-6 (PDF 147) | `0xFFFF_FFFC`. MPC5566RM §16.3 p. 16-3 (PDF 662), Table 3-11 p. 3-30 (PDF 165); user vector Table 4-4 p. 4-6 (PDF 175) |
| BOOTCFG[0:1] | 00 internal flash; 01 FlexCAN/eSCI serial; 10 external memory (324 package only); 11 invalid. MPC5534RM Table 6-4 p. 6-6 (PDF 189) | 00 internal flash; 01 FlexCAN/eSCI; 10 external, no arbitration; 11 external, external arbitration. MPC5553_MPC5554_RM Table 6-2 p. 6-5 (PDF 184) | Same | Same as MPC5553. MPC5565RM Table 6-4 p. 6-6 (PDF 181) | Same. MPC5566RM Table 6-4 p. 6-6 (PDF 209) |
| RCHW | Boot ID `0x5A` in bits 8-15; bit 5 WTE, bit 6 PS0, bit 7 VLE. MPC5534RM Figure 4-3, Table 4-9 p. 4-15 (PDF 170) | Boot ID `0x5A`; WTE, PS0; bit 7 reserved. MPC5553_MPC5554_RM Figure 4-3, Table 4-9 p. 4-13 (PDF 156) | Same | Boot ID `0x5A`; WTE, PS0, VLE. MPC5565RM Figure 4-3 p. 4-13 (PDF 154) | Same. MPC5566RM Figure 4-3 p. 4-13 (PDF 182) |
| Boot modes and censorship | Censorship word `0x00FF_FDE0`, serial boot control `0x00FF_FDE2`. MPC5534RM Table 15-3 p. 15-5 (PDF 512) | MPC5553_MPC5554_RM Table 16-3 p. 16-4 (PDF 627) | Same | MPC5565RM Table 15-3 p. 15-5 (PDF 564) | MPC5566RM Table 16-3 p. 16-5 (PDF 664) |
| BAM boot TLB setup | Entries 0-3: bridge B + BAM 1 MB, flash 16 MB, EBI 16 MB, SRAM 256 KB; no bridge A entry listed. MPC5534RM Table 15-2 p. 15-4 (PDF 511) | Entries 0-4: as MPC5534 plus bridge A 1 MB. MPC5553_MPC5554_RM Table 16-2 p. 16-3 (PDF 626) | Same | Entries 0-4. MPC5565RM Table 15-2 p. 15-4 (PDF 563) | Entries 0-4. MPC5566RM Table 16-2 p. 16-4 (PDF 663) |
| FMPLL modes | Crystal reference (default), external reference, bypass, dual-controller (1:1); set by RSTCFG/PLLCFG[0:1]. 208 package has no RSTCFG and no bypass. MPC5534RM Table 11-1 p. 11-9 (PDF 390) | Same four modes; 208 package (no RSTCFG) uses Table 11-2; MPC5553 has a pre-divider. MPC5553_MPC5554_RM Tables 11-1/11-2 p. 11-9/11-10 (PDF 424-425) | Same four modes, Table 11-1 | Same four modes. MPC5565RM Table 11-1 p. 11-9 (PDF 420) | Same four modes. MPC5566RM Table 11-1 p. 11-9 (PDF 464) |
| Crystal / max system clock | 8-20 MHz; 80 MHz (+2% FM). MPC5534RM Table 1-1 (PDF 58) | 8-20 MHz; 132 MHz. MPC5553_MPC5554_RM Table 1-1 (PDF 34); grades 80/112/132 MHz, MPC5553 DS p. 3 | 8-20 MHz; 132 MHz; grades 80/112/132, MPC5554 DS p. 3 | 8-20 MHz (MPC5553_MPC5554_RM Table 1-1); grades 80/112/132, MPC5565 DS p. 3 | 8-20 MHz; 147 MHz incl. FM. MPC5566RM Table 1-1 (PDF 69); grades up to 144 MHz, MPC5566 DS p. 3 |
| eDMA | 32 channels. MPC5534RM §9.1 p. 9-1 (PDF 298) | 32 channels. MPC5553_MPC5554_RM §9.1 p. 9-1 (PDF 320) | 64 channels. Same (C-02) | 32 channels. MPC5565RM §9.1 p. 9-1 (PDF 326) | 64 channels. MPC5566RM §9.1 p. 9-1 (PDF 362) |
| Nexus | IEEE-ISTO 5001-2003 class 3; clients NPC, NZ3C3, NSEDI; no DMA Nexus. MPC5534RM §24.1 p. 24-1 (PDF 928), Table 1-1 (PDF 57) | Class 3; NPC, NZ6C3, NDEDI (one eTPU engine), NXDM. MPC5553_MPC5554_RM §25.1 p. 25-1/25-2 (PDF 1040-1041) | Same (two eTPU engines) | Class 3; NPC, NZ6C3, NSEDI, NXDM. MPC5565RM §24.1 p. 24-1 (PDF 994) | Class 3; NPC, NZ6C3, NDEDI, NXDM. MPC5566RM §25.1 p. 25-1 (PDF 1094) |
| JTAG | JTAGC, IEEE 1149.1. MPC5534RM Chapter 23 | Chapter 24 | Chapter 24 | MPC5565RM Chapter 23 | MPC5566RM Chapter 24 |

## 5. Peripherals by MCU

Instance counts from Table 1-1 of each chip manual and the memory maps
above. IP revision: the manuals give no version register or revision
number for these modules; the only versioned names are the chapter
titles. "Ch." is the chapter in that part's manual.

| Module | IP name in the manual | MPC5534 | MPC5553 | MPC5554 | MPC5565 | MPC5566 |
| --- | --- | --- | --- | --- | --- | --- |
| SIU | SIU | Ch. 6 | Ch. 6 | Ch. 6 | Ch. 6 | Ch. 6 |
| ECSM | ECSM | Ch. 8 | Ch. 8 | Ch. 8 | Ch. 8 | Ch. 8 |
| XBAR | XBAR | 4x5, Ch. 7 | 4x5 | 3x5 | 3x5 | 4x5 |
| eDMA | eDMA ("second-generation", MPC5566RM §1.5.3 p. 1-14) | 32 ch | 32 ch | 64 ch | 32 ch | 64 ch |
| INTC | INTC | 212 slots | 212 | 308 | BLOCKED | 332 |
| FMPLL | FMPLL | Y | Y (pre-divider) | Y | Y | Y |
| EBI | EBI | 16-bit | 32-bit | 32-bit, external arbitration (BR/BG) | 32-bit | 32-bit |
| Calibration bus | via EBI | Y (MPC5534RM Table 1-1) | Partial | — | Y | Y |
| Flash | "H7Fa" in the data sheets' §3.11 (MPC5553, MPC5554, MPC5565, MPC5566 DS); not named for MPC5534 | 1 MB | 1.5 MB | 2 MB | 2 MB | 3 MB |
| BAM | BAM | Ch. 15 | Ch. 16 | Ch. 16 | Ch. 15 | Ch. 16 |
| eMIOS | eMIOS | 24 ch, Ch. 16 | 24 ch, Ch. 17 | 24 ch | 24 ch, Ch. 16 | 24 ch, Ch. 17 |
| eTPU | eTPU | A only, 32 ch, Ch. 17 | A only, 32 ch, Ch. 18 | A + B, 64 ch | A only, 32 ch, Ch. 17 | A + B, 64 ch, Ch. 18 |
| eQADC | eQADC | 40 ch (34 on 208 pkg), ADC0+ADC1, Ch. 18 | 40 ch, Ch. 19 | 40 ch | 40 ch, Ch. 18 | 40 ch, Ch. 19 |
| DSPI | DSPI | B, C, D; Ch. 19 | B, C, D; Ch. 20 | A, B, C, D | B, C, D; Ch. 19 | A, B, C, D; Ch. 20 |
| eSCI | eSCI | A, B; Ch. 20 | A, B; Ch. 21 | A, B | A, B; Ch. 20 | A, B; Ch. 21 |
| FlexCAN | "FlexCAN2" (all five chapter titles) | A, C (64 message buffers each); Ch. 21 | A, C; Ch. 22 | A, B, C | A, B, C, with optional individual Rx filters (MPC5565RM Table 1-1 fn. 6); Ch. 21 | A, B, C, D, with individual Rx filters (MPC5566RM Table 1-1 fn. 6); Ch. 22 |
| FEC | FEC (PowerQUICC-compatible, MPC5566RM §1.5.21) | — | Y, shares DATA[16:31]; Ch. 14 | — | — | Y, muxed with DATA[16:31]; Ch. 15 |
| VRC / POR | VRC | Ch. 22 | Ch. 23 | Ch. 23 | Ch. 22 | Ch. 23 |
| JTAGC | JTAGC | Ch. 23 | Ch. 24 | Ch. 24 | Ch. 23 | Ch. 24 |
| Nexus | NDI | Ch. 24 | Ch. 25 | Ch. 25 | Ch. 24 | Ch. 25 |

Chapter numbers come from each manual's table of contents (MPC5534RM
PDF 17-51; MPC5553_MPC5554_RM PDF 6-19; MPC5565RM PDF 17-32; MPC5566RM
PDF 18-55). MPC5553 and MPC5554 share chapter numbering.

## 6. MPC5553 versus MPC5554

They share MPC5553_MPC5554_RM, but are different parts. Differences
the manual states:

| Area | MPC5553 | MPC5554 | Citation (MPC5553_MPC5554_RM) |
| --- | --- | --- | --- |
| Cache | 8 KB, 2-way | 32 KB, 8-way | §3.1 p. 3-1, §3.3.2 p. 3-20 |
| Flash | 1.5 MB (HAS H0-H7) | 2 MB (HAS H0-H11) | Table 1-2 p. 1-21; Table 13-4 p. 13-6/13-7 |
| eDMA | 32 channels | 64 channels | §9.1 p. 9-1 |
| INTC | 212 slots | 308 slots | §10.1.3 p. 10-5 |
| eTPU | eTPU_A, 32 ch, 12 KB code, 2.5 KB PRAM | eTPU_A + B, 64 ch, 16 KB code, 3 KB PRAM | Table 1-1, Table 1-2 p. 1-21/1-22 |
| DSPI_A | absent | present | Table 1-2 fn. 3 p. 1-23 |
| FlexCAN_B | absent | present | Table 1-2 fn. 3 |
| FEC | present (`0xFFF4_C000`) | absent | Table 1-2 fn. 2 |
| Calibration bus | partial (up to three calibration chip selects) | none; BR/BG external arbitration instead | Table 1-1; §1.2 p. 1-7 (PDF 28); Table 2-1 notes (PDF 68, 88-90) |
| Crossbar | 4x5 | 3x5 | Table 1-1 |
| FMPLL | pre-divider; 208 package has no RSTCFG (Table 11-2) | no 208 package | §11.1.4 p. 11-9/11-10 |
| SIU_MIDR[PARTNUM] | `0x0053` | `0x0000` | Figures 6-2/6-3, Table 6-4 p. 6-9/6-10 |
| Nexus | NDEDI with one engine | NDEDI with two | §25.1 p. 25-1 |

## 7. Silicon errata and mask sets on hand

| MCU | Errata on hand | Notes |
| --- | --- | --- |
| MPC5534 | none | BLOCKED for errata |
| MPC5553 | none | BLOCKED for errata |
| MPC5554 | none | BLOCKED for errata |
| MPC5565 | none | BLOCKED for errata |
| MPC5566 | MPC5566_REV0 (mask REV0, MPC55660CE) | SIU_MIDR[MASKNUM] reads 0x00 on this mask (e1149 p. 16). Whether REV0 is the production mask is UNKNOWN. Items that bear on a model: e1581 (VLE added), e779 (fused SPE FP ops, SPE alignment relaxed), e1729 (32 TLB entries), e860 Way Access Mode bit added to the cache (p. 23), e3421 cache returns data when disabled (p. 23), e846 IVOR15 taken erroneously with DBCR0[ICMP] (p. 21), e2116 single step near VLE page (p. 22), e1031 cache invalidate aborted by masked interrupt (p. 20), e1136 eDMA BWC ignored (p. 24). Index on p. 1-4 |

## 8. Conflicts between documents

| ID | Conflict | Resolution used here |
| --- | --- | --- |
| C-01 | MPC5554 VLE: MPC5565RM Table 1-1 p. 1-9 (PDF 44) says "Y". MPC5553_MPC5554_RM Table 1-1 p. 1-12 says "No", its RCHW bit 7 is reserved (Table 4-9 p. 4-13), and MPC5534RM Table 1-1 and MPC5566RM Table 1-1 both show "—". The MPC5554 DS does not mention VLE. | No VLE on MPC5553/MPC5554. The part's own manual governs. |
| C-02 | MPC5554 eDMA: MPC5565RM Table 1-1 (PDF 44) says 32; MPC5553_MPC5554_RM §9.1 and Table 1-1, MPC5534RM Table 1-1 and MPC5566RM Table 1-1 say 64. | 64. |
| C-03 | MPC5554 INTC: MPC5553_MPC5554_RM Table 1-1 (PDF 34) and MPC5565RM Table 1-1 say 300; the same RM §10.1.3 and the MPC5566RM Table 1-1 say 308; Table 10-9 runs to vector 307. | 308 slots, from §10.1.3 and Table 10-9. |
| C-04 | MPC5553 INTC: Table 1-1 says 210; §10.1.3 says 212 (191 + 8 + 13). The shared Table 10-9 does not mark which rows are MPC5554-only in a form checked here. | 212, from §10.1.3. Which vector numbers exist on MPC5553 is open (see Blocked). |
| C-05 | MPC5534 INTC: §10.1.3 says 210 vectors with 8 software and 12 reserved; Figure 10-4 shows vector 211 at IVPR + 0x0D30, and Table 10-9 lists vectors 0-211. | 212 slots (0-211). |
| C-06 | MPC5565 INTC: §10.1.3 says 232 vectors (208 + 8 + 16), N = 231, INTC_PSR0-231; Table 10-9 lists 210-279 reserved and FlexCAN_B at 280-300 (PDF 395-396), beyond 231. MPC5565RMAD p. 3 (PDF 4) corrects only DSPI_B rows. | BLOCKED. |
| C-07 | MPC5566 INTC: footnote says 332 = 298 + 8 + 16, which is 322. Table 1-1 says 329 (fn. 332); Table 10-9 runs to 331. | 332 slots (0-331), from Table 10-9; the per-kind breakdown is left open. |
| C-08 | MPC5565RM revisions: the set cover (PDF 1) lists "Addendum, Rev 1" and "Reference Manual, Rev 2". The addendum itself is MPC5565RMAD Rev. 2, 05/2012 (PDF 2), says the current RM is Rev. 1.0 and calls it "Preliminary"; the RM footers read Rev. 1.0. The manifest copied the cover. | Cite as RM Rev. 1.0 + RMAD Rev. 2. The manifest row should be corrected in its own commit (not done here). |
| C-09 | MPC5565 BAM window: Table 1-3 (PDF 55) gives `0xFFFF_0000`-`0xFFFF_FFFF` (16 KB) while a reserved row runs to `0xFFFF_BFFF`; other rows in that block also overlap (`0xFFFE_4000`-`0xFFFF_7FFF`, `0xFFFE_0000`-`0xFFFF_BFFF`). The footnote places the 4 KB BAM at `0xFFFF_F000`. | BAM at `0xFFFF_F000` (4 KB). The allocated window and the reserved rows at `0xFFFC_C000`-`0xFFFF_BFFF` are uncertain. |
| C-10 | MPC5553_MPC5554_RM Table 1-2 (PDF 43) has a row "`0xFFFC_0000`-`0xFFF4_FFFF` 15 K Reserved -- MPC5554 only", which is an impossible range. It sits where the MPC5553 FEC slot (`0xFFF4_C000`) is. | Read as the FEC slot being reserved on MPC5554. |
| C-11 | MPC5566RM Table 1-2: eTPU PRAM 4 KB used but its mirror 3 KB; flash emulation mapping "2 MB" used for a 3 MB array (PDF 77-78). Table 13-3 gives the HAS end as `0x2F00_FFFF` (PDF 571). | 4 KB PRAM (Table 1-1 also says 4 KB); 3 MB flash; HAS end `0x002F_FFFF` from Table 13-4 block list. |
| C-12 | Cache: e200z6RM Rev. 0 describes only a 32 KB 8-way cache (§1.2 p. 1-3, Chapter 4). MPC5553 and MPC5565 use 8 KB 2-way; MPC5566 32 KB 4- or 8-way (L1CSR0[CORG]). e200z6RMAD adds WAM and way-disable bits but no 8 KB geometry. | Chip manuals govern geometry; register detail for 8 KB and CORG must come from them. |
| C-13 | e200z3coreRM covers e200z3 and e200z335 (8-entry TLB, NMI, wait APU). MPC5534RM never names e200z335 and gives a 16-entry TLB. | MPC5534 core is e200z3. |
| C-14 | PVR: e200z3coreRM, UM0434 and e200z6RM give the same upper halfword (Type 0b01_0001, Version 0b0010 = 0x8112) for e200z3 and e200z6, and each chip RM gives lower halfword 0x0000. So the PVR does not tell the two cores apart. e200z6RMAD1 does not change it for "e200z6 with VLE". | `0x8112_0000` for all five, marked derived from documents; not checked on silicon. |
| C-15 | Fused SPE FP instructions (`efsmadd` etc.) and relaxed SPE alignment are stated for "e200z6 cores that support VLE" only in MPC5566_REV0 e779; e200z6RM and e200z6RMAD1 do not list them. They are in e200z3coreRM Table 1-1. | Present on MPC5534 and MPC5566. UNKNOWN on MPC5565. Not documented for MPC5553/MPC5554 and treated as absent; e779's workaround ("for backwards compatibility to devices that do not support VLE") points the same way but is not a statement about those parts. |

## 9. Blocked and unknown

| Item | Parts | Status | Reason |
| --- | --- | --- | --- |
| Core revision (e.g. `n3`-style suffix, major rev) | all | UNKNOWN | No chip or core manual on hand states one; PVR major-rev bits are tied to `p_pvrin` and the chip RMs give 0. |
| MPC5565 INTC vector space | MPC5565 | BLOCKED | C-06: text and source table disagree by 69 vectors. Needs a later MPC5565RM or errata, or silicon. |
| MPC5553 vector numbers present | MPC5553 | UNKNOWN | C-04: the shared Table 10-9 has to be read row by row for MPC5553/MPC5554 markings before a vector table can be built. |
| MPC5565 fused SPE FP | MPC5565 | UNKNOWN | C-15. |
| MPC5534 BAM bridge A TLB entry | MPC5534 | UNKNOWN | Table 15-2 lists entries 0-3 only; whether peripherals on bridge A are reachable before user code maps them is not stated there. |
| SPE version number | all | UNKNOWN | The manuals call it "SPE APU" and give no version; mapping to QEMU's SPE feature flags has to be done from the instruction lists. |
| Silicon errata | MPC5534, MPC5553, MPC5554, MPC5565 | BLOCKED | No errata document on hand. |
| Production mask for MPC5566 | MPC5566 | UNKNOWN | MPC5566_REV0 covers mask REV0 only; nothing on hand says whether REV0 is the production mask. |
| MPC5534 data sheet | MPC5534 | BLOCKED | Not in the reference set; speed grades and package options come only from the RM. |

## 10. Next steps

- Correct the MPC5565RM revision in `reference-manifest.tsv` (C-08) in
  its own `eabivle:` commit.
- Decide C-06 before any MPC5565 INTC model is written.
- The per-device requirement tables should take register-level detail
  from the RM chapters cited above together with the addenda.
