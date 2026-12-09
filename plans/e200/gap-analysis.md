# e200 microcontroller expansion: gap analysis of the existing implementation

e200 fork only. Not an upstream QEMU document and not for qemu-devel
(`AGENTS.md`, `docs/devel/code-provenance.rst`).

Phase 3 of the expansion brief (`plans/computer_add_more_chips.md` §9):
an audit of the e200 code already in the tree, made on 2026-12-09 on
branch `claude/e200-gap-analysis-4832e9` at `1e5a86b70b`. Nothing was
taken as correct because it is in the tree or because a test passes.
Nothing was fixed; each finding has a suggested disposition for a later
commit.

## Method and limits

- References: the `e200_references` submodule at `63955f216dd3`. The
  PDFs read were checked against `reference-manifest.tsv` (SHA-256
  prefixes match) and read with `pdftotext -layout`. Only documents with
  disposition APPLICABLE or CONFLICTING are cited. Citations give the
  manifest doc_id and revision, then the printed page; "PDF n" is added
  where the printed page and the PDF page differ by a large offset
  (MPC5744PRM: printed page + 361 or 362 = PDF page).
- Documents used: MPC5744PRM 6.1 (2017-10; its body pages print "Rev. 6,
  06/2016", and chapter 2 is the RM Addendum), MPC5748GRM 7.1 (2019-01),
  e200z4RM 0 (2009-10), e200z760RM 2 (2012-06), VLEPEM 0 (2007-07),
  AN4802 0 (2013-10).
- Sampling, not exhaustive: each device model had a handful of registers
  compared with its RM table; VLE decoding was read in full against
  VLEPEM Appendix A and Table B-2, and checked by a small probe program.
  A finding is only as wide as the sample that found it.
- Not covered here: every register of every model, the SIL protocol
  against an external harness, cycle timing, Nexus/debug behaviour.

## Build and test record

Build in this worktree:

```text
mkdir build && cd build
../configure --target-list=ppc-softmmu --disable-docs
ninja                     # 2941/2941, EXIT 0
```

Suites (the baseline's D-001 abort is gone since `2cbf1b07cac0`):

```text
make -C build check-qtest-ppc
  -> Ok 30, Fail 0, Skipped 2 (cdrom-test, qos-test)
make -C tests/e200 check check-devkit \
    LLVM_TOOLCHAIN_DIR=/tun/projects/llvm-project/build-e200 \
    QEMU=$PWD/build/qemu-system-ppc
  -> 14 PASS, 8 UNSUPPORTED, EXIT 0
     PASS booke_q1 on e200z446n3 / e200z760n3 / e200z4204n3
     PASS spe_q1   on e200z446n3 / e200z760n3 / e200z4204n3
     PASS vle_q1   on e200z4251n3 / e200z210n3
     PASS devkit_boot, devkit_irq on e200z446n3 / e200z760n3
     PASS devkit_boot-vle, devkit_irq-vle on e200z4251n3
     UNSUPPORTED SPI: no model, dspi_0-3 are unimplemented slots
     UNSUPPORTED PWM: no model, flexpwm_0/1 are unimplemented slots
     (and six more, see GAP-025)
```

Register probes, `qemu-system-ppc -M devkit-mpc5744p -display none
-qtest stdio` (no boot image, so the SoC is in static mode):

```text
readw 0xfc040060   -> 0x0000        INTC_PSR0
readl 0xfc040010   -> 0x0000001f    INTC_CPR0
readl 0xfff84000   -> 0x00000002    PIT_MCR
readl 0xfffb8000   -> 0x00000000    MC_ME_GS (unimplemented slot)
readl 0xfffb0100   -> 0x00000000    PLLDIG (unimplemented slot)
writel 0x60000000 0x12345678; readl 0x60000000 -> 0 (reserved, no log)
readl 0xffe04000   -> 0x00000101    ADC_MCR    (RM 0000_0101h)
readl 0xffe04004   -> 0x00000001    ADC_MSR    (RM 0000_0001h)
readl 0xffec0000   -> 0xd890000f    CAN_MCR    (RM D890_000Fh)
readl 0xffe70000   -> 0x00004001    SPI_MCR    (RM 0000_4001h)
readl 0xffe7002c   -> 0x02000000    SPI_SR     (RM 0200_0000h)
readl 0xfc050008   -> 0x0003fde0    SWT_TO     (RM 0003_FDE0h)
readl 0xfffc0004   -> 0x57443413    SIUL2_MIDR1 (RM 5744_3413h, 1N15P 144LQFP)
readl 0xfffc0008   -> 0x39005000    SIUL2_MIDR2 (RM 3900_5000h)
```

`-M devkit-mpc5748g`: `INTC_PSR0` 0x8000, `INTC_CPR0` 0xF.

VLE probe (scratch program, not committed): a VLE image for `-M
e200-test` that executes five 32-bit words and records, in a mask,
which of them raise the program interrupt (IVPR + 0x60):

| Bit | Word | Instruction | Expected from the manuals |
| --- | --- | --- | --- |
| 1 | `7C0002E6` | `mftb r0` | illegal on e200z4251n3 (no time base; MPC5744PRM 15.8.5) |
| 2 | `7C00029C` | `mfpmr r0,0` | executes (VLEPEM 0 Table B-2; MPC5744PRM 6.1 14.4.9 p. 362) |
| 4 | `100002B0` | `efsmax r0,r0,r0` | executes on EFPU2 cores (e200z4RM 0 ch. 6) |
| 8 | `100002C2` | `efsmadd r0,r0,r0` | executes on EFPU2 cores (e200z4RM 0 ch. 6) |
| 16 | `10000200` | `evaddw r0,r0,r0` | illegal (no SPE on e200z4251n3) |

Result: exit 31 on both e200z4251n3 and e200z210n3, i.e. all five raised
the program interrupt. Bits 2, 4 and 8 are wrong on e200z4251n3 (GAP-009,
GAP-010).

## Findings

Severity: **defect** (behaviour contradicts a manual), **missing**
(documented behaviour not modelled), **stale** (text in the tree that is
no longer true), **traceability** (behaviour or citation that does not
resolve to an APPLICABLE or CONFLICTING manifest document).

| ID | Area | File:line | Finding | Evidence | Severity | Suggested disposition |
| --- | --- | --- | --- | --- | --- | --- |
| GAP-001 | Core identity | `target/ppc/cpu_init.c:3223` | e200z4204n3 is modelled as a Book E + VLE core with a BOOKE206 MMU (16-entry TLB1, MAS registers), IVOR vectors and `PPC2_VLE` without `PPC2_VLE_ONLY`. The MPC5748G core is VLE only, has no MMU and no MPU, and uses fixed IVPR offsets. | MPC5748GRM 7.1 58.3.1 p. 2873 ("PowerISA 2.06 VLE compliant"); Figure 62-1 p. 3095 lists no TLB, MAS, IVOR, TB or DEC registers; 62.8.4/62.8.5 p. 3131 (IVPR, fixed offsets); AN4802 0 Table 3 p. 4 (Book E: No), Table 5 p. 6 (MPU: No). Test: `booke_q1 on e200z4204n3` PASSes, i.e. a `-mno-vle` Book E image runs on this core. | defect | Remodel as VLE-only, `init_excp_e200_fixed`, `POWERPC_MMU_REAL`; drop e200z4204n3 from `BOOKE_CPUS` |
| GAP-002 | Core identity | `target/ppc/cpu_init.c:3225` | e200z4204n3 L1CFG0 = 0 (no data cache) and L1CFG1 copied from the e200z446n3 (4 KB I-cache). The core has an 8 KB I-cache and a 4 KB D-cache. | MPC5748GRM 7.1 58.3.1 p. 2873; 62.7.4 p. 3117, 62.7.5 p. 3118 | defect | Take L1CFG0/1 from 62.7.4/62.7.5 |
| GAP-003 | Core timers | `hw/ppc/mpc5748g_soc.c:429` | Book E time base, decrementer, FIT and watchdog are attached to the e200z4204n3 because its model is an MMU core. Its register model has none of TBL/TBU/DEC/DECAR/TCR/TSR. | MPC5748GRM 7.1 Figure 62-1 p. 3095 | defect | Follows GAP-001: no `ppc_booke_timers_init` on MPC5748G cores |
| GAP-004 | Core identity | `target/ppc/cpu-models.h:131` | PVR values of e200z4251n3 (0x8150), e200z4204n3 (0x8154) and e200z210n3 (0x8110) are placeholders, as the comment says; no manual on hand gives PVR[0:15] for these cores. The e200z446n3 (0x8155) and e200z760n3 (0x8163) values do match their manuals. | e200z4RM 0 2.4.3 Table 2-3 p. 2-12 (Type 010101, Version 0101 for e200z446n3); e200z760RM 2 2.4.3 Table 2-3 p. 2-11 to 2-12 (Type 010110, Version 0011). No PVR value in MPC5744PRM 6.1, MPC5748GRM 7.1 or AN4802 0 (text search). | traceability | Mark UNKNOWN in the code; BLOCKED until a core manual or a board read-out gives the value |
| GAP-005 | Core config | `target/ppc/cpu_init.c:3142` | e200z4251n3 L1CFG0, L1CFG1, MPU0CFG, DMEMCFG0 and MMUCFG read 0 ("probe on the board"). The RM gives fixed read-only values for L1CFG0/1 and MPU0CFG. | MPC5744PRM 6.1 15.7.4 Figure 15-9 p. 392 (PDF 754), 15.7.5 p. 393, 15.9.7 p. 420 | defect | Encode the documented values; DMEMCFG0/MMUCFG to be read from the RM in the same change |
| GAP-006 | MPU | `target/ppc/cpu_init.c:3209` | e200z4251n3 memory is untranslated and unprotected (`POWERPC_MMU_REAL`); MAS0-3 and MPU0CSR0 are plain storage. The core has a 24-entry MPU. | MPC5744PRM 6.1 15.9 p. 417; AN4802 0 Table 5 p. 6 (MPU 24) | missing | Implement the MPU (region table, MPU0CSR0, faults as DSI/ISI) with guest tests |
| GAP-007 | Core config | `target/ppc/cpu_init.c:3052` | e200z760n3 L1CFG0/L1CFG1 are 0 (placeholder); the core has I and D caches. | e200z760RM 2 9.4.3 p. 9-10 (L1CFG0); comment cites AN4802 Table 5, which does not list the e200z760n3 | defect | Take values from e200z760RM ch. 9 |
| GAP-008 | Core config | `target/ppc/cpu_init.c:3273` (e200z210n3) | e200z210n3 end-to-end ECC control register E2ECTL0 is not registered (no `E2ECTL` in `cpu_init.c`); an `mfspr` of it is an illegal SPR access in the model. | MPC5748GRM 7.1 59.6.1.1 p. 2913 | missing | Register E2ECTL0 (storage first, behaviour with the ECC work) |
| GAP-009 | EFPU2/LSP/SPE2 | `target/ppc/cpu.h:2661` | `PPC2_EFPU2`, `PPC2_SPE2` and `PPC2_LSP` are set on the models but no decoder tests them: the EFPU2 additions (`efsmax`, `efsmin`, `efsmadd`, `efsmsub`, `efsnmadd`, `efssqrt`, ...), all LSP and all SPE2 instructions are undecoded. Probe: `efsmax` and `efsmadd` raise the program interrupt on e200z4251n3. | e200z4RM 0 ch. 6, opcode table 6.6.2 p. 6-116; MPC5744PRM 6.1 14.4.5 p. 361 (LSP); probe above | missing | Implement EFPU2 first (MPC5744P, MPC5748G), then LSP; SPE2 with the e200z760n3 work |
| GAP-010 | Instructions | `target/ppc/translate.c` (none) | `mfpmr`/`mtpmr` are not implemented anywhere in `target/ppc`; they raise the illegal-instruction interrupt. Both are in the VLE instruction set and the cores have a performance monitor. | VLEPEM 0 Table B-2 (from p. B-1); MPC5744PRM 6.1 14.4.9 p. 362; MPC5748GRM 7.1 Figure 59-2 p. 2881 (PMRs); probe above | missing | Implement mfpmr/mtpmr and the PMR set per core |
| GAP-011 | VLE decode | `target/ppc/translate/vle-impl.c.inc:957` | Primary opcodes 4 and 31 fall through to the Book E decoders without an allow-list (the file header says the tightening "remains"). VLE defines as illegal every opcode not in Table B-2, so a Book E opcode-31/opcode-4 form that QEMU accepts for the model's flags but that is absent from B-2 would execute instead of trapping. No such encoding was demonstrated in this audit (`mftb`, absent from B-2, did trap on e200z4251n3 because no TB SPR exists). | VLEPEM 0 B.1 p. B-1 ("Opcodes not listed below are treated as illegal by VLE"); code | missing | Build the B-2 allow-list for opcodes 4 and 31 and a guest test of each rejected form |
| GAP-012 | Exceptions | `target/ppc/tcg-excp_helper.c:529` | rfi/rfci/rfdi/rfmci clear address bits 30-31 on every core that is not `PPC2_VLE_ONLY`. On e200z446n3, e200z760n3 (and the e200z4204n3 as modelled) running VLE pages, a return to a halfword-aligned instruction lands 2 bytes early. | e200z4RM 0 rfdi p. 3-7 (PC ← DSRR0[0:30] ‖ 0), same form for rfmci; code | defect | Keep bit 30 on all e200 cores; guest test with an interrupt on a 16-bit VLE instruction at a 4n+2 address |
| GAP-013 | Exceptions | `target/ppc/mmu_helper.c:1379` | ESR[VLEMI] on the MMU cores comes from `env->booke_tlb_vle`, which every `tlb_fill` clears (data fills too) and only instruction-fetch fills set (`mmu-booke.c:393`). It reflects the last TLB fill, not the faulting instruction, and is stale when the TB was translated earlier. | e200z4RM 0 Table 2-6 p. 2-14 (ESR VLEMI); `excp_helper.c:1180,1224,1270` | defect | Record VLE in the TB flags / insn start data and use it at exception time |
| GAP-014 | Exceptions | `target/ppc/excp_helper.c:1157` | Machine check writes MCSRR0/1 and also overwrites CSRR0/1 (upstream "FIXME: choose one"). On e200 the machine check saves only to MCSRR0/1. | MPC5748GRM 7.1 59.5.5.2 p. 2903; e200z4RM 0 5.7.2, Table 5-13 p. 5-20 | defect | Skip the CSRR write for `POWERPC_FLAG_E200` |
| GAP-015 | Exceptions | `target/ppc/excp_helper.c:1255` | Debug interrupt writes DSRR0/1 and also overwrites CSRR0/1. | MPC5748GRM 7.1 59.5.5.10 p. 2909 | defect | As GAP-014 |
| GAP-016 | Exceptions | `target/ppc/excp_helper.c:1287` | Embedded FP data and round interrupts are never raised (no raise site in `target/ppc`) and, if raised, `cpu_abort` the emulator. SPEFSCR enable bits have no effect. | MPC5748GRM 7.1 59.5.5.11/59.5.5.12 p. 2911 (offsets 0xA0, 0xB0); e200z4RM 0 6.2.5 (EFPU exceptions) | missing | Raise EFPDI/EFPRI from the EFP helpers and deliver them |
| GAP-017 | Debug | `target/ppc/translate/vle-impl.c.inc:524` | `se_dnh` and `e_dnh` always raise illegal; EDBCR[DNH_EN] and the external debugger halt are not modelled. Debug SPRs (DBCRn, IACn, DACn, DVCn) are storage only (`cpu_init.c:2834`). | e200z4RM 0 3.11 (cited in the code) | missing | Keep as PARTIAL until the debug milestone; document in the CPU status |
| GAP-018 | INTC | `hw/intc/mpc5744p_intc.c:206`, `hw/intc/mpc5748g_intc.c:23` | Hardware vector mode (BCR[HVENn]) is stored and logged as unimplemented on both INTCs; the core's autovectored/non-autovectored external input with `p_voffset` is not modelled. | MPC5748GRM 7.1 59.5.5.5 p. 2905; MPC5744PRM 6.1 ch. 21 | missing | Implement hardware vector mode in INTC and the core external input path |
| GAP-019 | MMU | `target/ppc/mmu_helper.c:1381` | TLB pages smaller than 4 KB that change the offset within the 4 KB softmmu page go "to the wrong address" (logged LOG_UNIMP). The cores support 1 KB pages. | e200z4RM 0 10.2.1 p. 10-1 to 10-2 (page sizes from 1 KB); code comment | defect | Use `TARGET_PAGE_BITS_MIN`-sized fills or a slow path for sub-page entries |
| GAP-020 | MPC5744P INTC | `hw/intc/mpc5744p_intc.c:249` | INTC_PSRn reset to 0x0000; the RM gives 8000h (PRC_SELN0 = 1). A source enabled by a byte write of PRIN alone is never sent to the core in the model. The MPC5748G INTC model does reset to 0x8000. | MPC5744PRM 6.1 INTC memory map p. 577-579, 21.5.6 p. 608 (PDF 970); qtest `readw 0xfc040060` → 0x0000 | defect | Reset PSR to 0x8000; qtest for the reset value |
| GAP-021 | MPC5744P PIT | `hw/timer/mpc5744p_pit.c:44` | PIT_MCR resets to 0x2 (MDIS = 1); the RM figure and memory map give 0000_0000h. `tests/qtest/mpc5744p-pit-test.c:50` asserts the model's value, so the test holds the discrepancy in place. | MPC5744PRM 6.1 44.3.1 p. 1295 (PDF 1657) and PIT memory map; qtest `readl 0xfff84000` → 0x2 | defect | Confirm against a board read-out or an erratum; if none, reset to 0 and fix the test |
| GAP-022 | MPC5744P MC_ME | `hw/ppc/mpc5744p_soc.c:125` | MC_ME is an unimplemented slot: every register reads 0. MC_ME_GS resets to 0C13_0000h, so firmware that waits for a mode transition or checks the current mode sees the wrong value for ever. | MPC5744PRM 6.1 59.3.1 p. 2295 (PDF 2657), MC_ME memory map p. 2291; qtest `readl 0xfffb8000` → 0 | missing | Model MC_ME (modes, transitions, peripheral control) as on the MPC5748G |
| GAP-023 | MPC5744P clocks | `hw/ppc/mpc5744p_soc.c:124`, `hw/misc/mpc5744p_cgm.c` | Only MC_CGM auxiliary clock 0 is modelled. IRCOSC, XOSC and PLLDIG (0xFFFB0000-0xFFFB013F) read 0; every clocked model (SWT, DSPI, PIT bus clock) runs from the fixed 16 MHz IRCOSC whatever the firmware programs. | MPC5744PRM 6.1 Table 5-1 p. 159-165, ch. 13 (clocking), ch. 27 (MC_CGM); qtest `readl 0xfffb0100` → 0 | missing | Model XOSC, PLLDIG lock and the system clock selectors; connect the clock tree |
| GAP-024 | Memory map | `hw/ppc/mpc5744p_soc.c:647` | Reserved address ranges have no region: reads return 0 and writes are dropped with no log and no bus error. What the chip returns for a reserved access was not established from the manuals in this audit. | MPC5744PRM 6.1 Table 5-1 p. 159 (ranges marked Reserved); qtest at 0x60000000 | missing | Establish the error response (XBAR/PBRIDGE chapters), then add an error-returning catch-all region |
| GAP-025 | Tests | `tests/e200/Makefile:99` | The `check-devkit` UNSUPPORTED lines for SPI and PWM are stale. DSPI_0-3 and FlexPWM_0/1 are realized, mapped at their Table 5-1 addresses, clocked and wired to the INTC and to SIUL2 pads (`hw/ppc/mpc5744p_soc.c:563-620`, `289-300`, `378-407`), and have qtests (`mpc5744p-dspi-test`, `mpc5744p-flexpwm-test`, both OK). What is still true is that no firmware image exercises them. | Build/test record above; MPC5744PRM 6.1 Table 5-1 | stale | Reword to "no firmware test yet" or add devkit firmware tests |
| GAP-026 | Tests | `tests/e200/Makefile:68`, `:82` | Book E images run and count as PASS on the e200z446n3 and e200z760n3 on the MPC5744P board and on the e200-test machine, and on the e200z4204n3. None of these is a configuration of a chip in scope on that board (the MPC5744P core is e200z4251n3; e200z4204n3 is VLE only, GAP-001). | MPC5744PRM 6.1 ch. 15; AN4802 0 Table 3 p. 4 | traceability | Label what-if runs apart from chip configurations in the test report; do not count them as verification of a chip |
| GAP-027 | MPC5748G PIT | `hw/ppc/mpc5748g_soc.c:45` | PIT_RTI is the MPC5744P PIT model with four channels; the MPC5748G has 16 PIT channels and one RTI channel. | MPC5748GRM 7.1 p. 213 (PIT_RTI: 16 PIT channels and a single RTI channel); Table 3-5 p. 132 | missing | Parameterise the PIT (channels, RTI) |
| GAP-028 | MPC5748G FlexCAN | `hw/ppc/mpc5748g_soc.c:48` | FlexCAN_0 has 64 message buffers in the model; the MPC5748G instance has 96. | MPC5748GRM 7.1 p. 1695 ("supports 96 Message Buffers") | missing | Make the MB count a property |
| GAP-029 | MPC5748G devices | `hw/ppc/mpc5748g_soc.c:46` | LINFlexD, PIT and FlexCAN reuse the MPC5744P models on the stated assumption that their register layouts are the same; no comparison against MPC5748GRM is recorded. | Code comment; no MPC5748GRM citation | traceability | Compare each register map against MPC5748GRM and record the result, or split the models |
| GAP-030 | Tracing | `hw/adc/mpc5744p_adc.c`, `hw/intc/mpc5744p_intc.c`, `hw/intc/mpc5748g_intc.c`, `hw/timer/mpc5744p_pit.c`, `hw/misc/mpc5748g_mc_me.c`, `hw/misc/mpc5748g_sema42.c`, `hw/misc/e200_sil.c`, `hw/misc/e200_lab_i2c.c`, `hw/misc/e200_lab_spi.c` | No trace events (0 `trace_` calls each). The other device models have them. | `grep -c trace_` per file | missing | Add trace events for register access and state changes |
| GAP-031 | VMState | all device models in scope | Every stateful device model in scope has a VMStateDescription (checked by grep); SoCs and boards keep no state of their own outside child devices, except `mpc5748g_soc` core run state (`coreN-running`), whose migration was not checked. | grep `VMStateDescription`; `hw/ppc/mpc5748g_soc.c:33` | missing (to confirm) | Check that MC_ME core run state survives migration; add a migration qtest |
| GAP-032 | Errata | (none) | No silicon errata are modelled for the MPC5744P, MPC5748G or their cores, and `e200_references` holds no mask-set errata for them (only MPC5566 REV0, MPC5777C 2N45H/3N45H and the e200z6 core errata). | Manifest `reference-manifest.tsv` | missing | BLOCKED until the MPC5744P and MPC5748G errata sheets are added to the references |
| GAP-033 | Traceability | 7 files, 15 lines | Citations by `reference/…` path, which is not tracked and not a manifest doc_id: `hw/timer/mpc5744p_flexpwm.c:9,335,417,471,564,612,642,817`; `hw/gpio/mpc57xx_siul2.c:180,414`; `hw/misc/mpc5744p_cgm.c:9`; `hw/ppc/mpc5744p_soc.c:348`; `target/ppc/cpu_init.c:3269`; `docs/system/ppc/devkit-mpc5744p.rst:12` (pre-manifest schematic filename); `README.e200:171`. | `grep -n 'reference/'` over the files in scope | traceability | Replace with doc_id, revision, page and section |
| GAP-034 | Traceability | `hw/intc/mpc5744p_intc.c:8`, `hw/net/can/mpc5744p_flexcan.c:12`, `hw/timer/mpc5744p_pit.c:8`, `include/hw/timer/mpc5744p_pit.h:6` and others | 37 lines cite "MPC5744PRM Rev. 6" and 12 more "Revision: Rev. 6, 06/2016" (the manifest holds 6.1, whose body pages print Rev. 6, 06/2016). Chapter numbers in three models do not resolve in the manifest copy: INTC cited as ch. 22 (6.1: ch. 21), FlexCAN as ch. 37 (6.1: ch. 45, ch. 37 is TSENS), PIT as ch. 41 (6.1: ch. 44). Section numbers below them (e.g. INTC "22.5.6", "22.6.2.1.4") inherit the error. Chapters cited for SIUL2 (16), ADC (36), MC_CGM (27), FlexPWM (40), SWT (43), DSPI (49) and LINFlexD (52) do match. | MPC5744PRM 6.1 chapter headings | traceability | Re-cite against MPC5744PRM 6.1 with pages |
| GAP-035 | Traceability | `hw/ssi/mpc57xx_dspi.c:8,25`, `include/hw/ssi/mpc57xx_dspi.h:8,34`, `hw/misc/mpc5744p_sscm.c:14` | "MPC5744P RM Addendum Rev. 2" is cited as a document of its own (10 "Addendum" citations). It is not a manifest doc_id; its content is chapter 2 ("RM Addendum") of MPC5744PRM 6.1. | MPC5744PRM 6.1 ch. 2 | traceability | Cite as MPC5744PRM 6.1 §2.x |
| GAP-036 | Traceability | `target/ppc`, `hw/` (6 "PowerISA", 36 "Book E" mentions) | Behaviour is attributed to "PowerISA" or "Book E" with no doc_id. Power ISA 2.06, which MPC5748GRM names for its cores, is not in the references; the manifest has Book E 1.0 (APPLICABLE, no document number) and Power ISA 2.07 B (RELATED). | Manifest; MPC5748GRM 7.1 58.3.1 p. 2873 | traceability | Cite EREF_RM, RM0004 or the core RM instead; add Power ISA 2.06 to the references if it is needed |
| GAP-037 | Traceability | all files in scope | Citations give chapter, section or table but no page: no line in scope matches a page pattern (`p. N`, `page N`, `/NNN)`), against 116 MPC5744PRM, 50 e200z4RM and 26 MPC5748GRM mentions. | `grep` over the files in scope | traceability | Add pages when each area is next touched |

## Area summaries

Status uses the baseline vocabulary. Implementation status and
verification status are given separately; "verified" here means only
that a test in the tree checks the behaviour against a value taken from
a manual, not that the value is right.

### CPU models (`target/ppc/cpu_init.c`, `cpu-models.[ch]`)

| Core | Implementation | Verification | Main gaps |
| --- | --- | --- | --- |
| e200z4251n3 (MPC5744P) | PARTIAL | PARTIAL (vle_q1, devkit_*-vle) | GAP-004, -005, -006, -009, -010 |
| e200z4204n3 (MPC5748G) | PARTIAL, wrong architecture | NOT ASSESSED for the real core (tests run Book E code on it) | GAP-001, -002, -003, -004 |
| e200z210n3 (MPC5748G) | PARTIAL | PARTIAL (vle_q1) | GAP-004, -008, -010 |
| e200z446n3 | PARTIAL | PARTIAL (booke_q1, spe_q1) | GAP-009, -012, -013, -019 |
| e200z760n3 | PARTIAL | PARTIAL (booke_q1, spe_q1) | GAP-007, -009 (SPE2), -012, -013 |

The PVRs of e200z446n3 and e200z760n3 match their manuals; the MSR
masks were not compared bit by bit in this audit. No in-scope chip other
than the MPC5744P and MPC5748G has a CPU model; those are NOT
IMPLEMENTED and belong to the architecture matrix.

### VLE decoder (`target/ppc/translate/vle-impl.c.inc`)

Implementation PARTIAL, verification PARTIAL. All 16-bit forms (C,
R, RR, IM5, OIM5, IM7, SD4, BD8) and the 32-bit D, D8, SCI8, I16A, I16L,
LI20, M, BD15, BD24 and VLE opcode-31 forms were read against VLEPEM 0
Appendix A; field extraction, immediates (SCI8 SCL/F, LI20, I16A/I16L),
branch displacements and BO32/BI32 handling agree with it. Reserved
encodings inside the VLE-specific opcode space return false and raise the
illegal-instruction program interrupt (`translate.c:5119`); none was found
to execute as a no-op. Open: GAP-011 (opcode 4/31 allow-list), GAP-010,
GAP-009. Only `vle_q1.S` tests the decoder, with fewer than twenty instructions;
most VLE instructions have no guest test.

### SPE / EFPU

SPE 1.1 and EFPU scalar single are upstream code; `spe_q1` exercises
them on the MMU cores. EFPU2 extensions, LSP and SPE2: NOT IMPLEMENTED
(GAP-009). EFP data/round interrupts: NOT IMPLEMENTED (GAP-016).

### Exceptions (`target/ppc/excp_helper.c`, `tcg-excp_helper.c`)

PARTIAL. Fixed-offset vectors for e200z4251n3/e200z210n3 match
MPC5748GRM 59.5.5 offsets (0x00-0xB0) and the MPC5744PRM 15.8.5 list.
ESR[VLEMI] is set for program, alignment and SPE unavailable on
VLE-only cores (`vle_q1` checks the program case). Defects: GAP-012,
-013, -014, -015; missing: GAP-016, -018.

### MMU / MPU

Book E MMU (TLB1 only) on the MMU cores: PARTIAL (GAP-019). MPU on
e200z4251n3: NOT IMPLEMENTED (GAP-006).

### MPC5744P SoC and board (`hw/ppc/mpc5744p_soc.c`, `devkit_mpc5744p.c`)

Memory map: every modelled base address sampled (LINFlexD_0/1,
FlexPWM_0/1, INTC, SWT_0, ADC_1, DSPI_0-3, FlexCAN_0-2, PIT, MC_CGM,
SIUL2, SSCM, BAM) agrees with MPC5744PRM 6.1 Table 5-1, as do the
memories (UTEST, data flash, code flash and its 0x08F98000 mirror,
SRAM 384 KB, DMEM 64 KB) and the unimplemented-slot list. Interrupt
vector numbers sampled (PIT 226, SIUL2 243, DSPI_0 259, LINFlexD_0 376,
ADC_1 500, FlexCAN_0 520, FlexPWM_0 655) agree with the MPC5744PRM 6.1
interrupt table. Implementation PARTIAL; gaps GAP-022, -023, -024.

| Model | Implementation | Sample result |
| --- | --- | --- |
| INTC | PARTIAL | PSR reset wrong (GAP-020); CPR0 reset 0x1F matches; HW vector mode missing (GAP-018) |
| PIT | PARTIAL | PIT_MCR reset differs from RM (GAP-021) |
| SWT | PARTIAL | SWT_TO reset matches; SWT_CR differs only in WEN/SLK, which the static-mode boot clears on purpose |
| LINFlexD | PARTIAL | not contradicted by the sample |
| SIUL2 | PARTIAL | MIDR1/MIDR2 match Table 7-3 for 1N15P 144LQFP |
| FlexCAN | PARTIAL | CAN_MCR, CAN_CTRL1 reset match |
| ADC (ADC_1 only) | PARTIAL | ADC_MCR, ADC_MSR reset match; ADC_0/2/3 NOT IMPLEMENTED |
| SSCM | PARTIAL | not compared |
| MC_CGM | PARTIAL (aux clock 0) | GAP-023 |
| FlexPWM | PARTIAL | FlexPWM_MCTRL reset matches; wired (GAP-025) |
| DSPI | PARTIAL | SPI_MCR, SPI_SR reset match; wired (GAP-025) |
| MC_ME, MC_RGM, PLLDIG, XOSC, STM, eDMA, eTimer, CTU, FCCU, ... | NOT IMPLEMENTED (unimplemented slots; accesses are logged with `-d unimp`) | GAP-022, -023 |

### MPC5748G SoC and board (`hw/ppc/mpc5748g_soc.c`, `devkit_mpc5748g.c`)

Implementation PARTIAL, verification PARTIAL (`devkit-mpc5748g-test`
qtest only; no firmware images). Base addresses sampled (INTC,
SEMA42, LINFlexD_0/1/2, FlexCAN_0, PIT, MC_ME, SIUL2) agree with
MPC5748GRM 7.1 Tables 3-5/3-6; vector numbers sampled (PIT 226, SIUL
243, LINFlex_0 376, LINFlex_1 379, FlexCAN_0 565-567) agree with its
interrupt table. INTC PSR reset 0x8000 and CPR reset 0xF as the model
documents. Gaps: GAP-001 to -003 (cores), -027, -028, -029. Multicore
start through MC_ME is modelled; there is no guest test of it.

### SIL bridge (`hw/misc/e200_sil.c`, `e200_board.c`, `e200_lab*.c`)

Implementation PARTIAL, verification PARTIAL
(`devkit-mpc5744p-sil-test`, `devkit-mpc5744p-bus-test` and the
`devkit_sil` images pass). It is an emulator-only interface with no
manufacturer document to check against; the board nets come from
SCH-29333 E1 and SCH-29030 D. Gaps: no trace events (GAP-030); the
external host client is out of tree and was not exercised.

### Tests

`check-qtest-ppc` and `tests/e200` run green on this branch. The
coverage they give is narrow: reset values and side effects of a part of
each register map, fewer than twenty VLE instructions, and no EFPU2, MPU, debug or
multicore guest test. Two tests hold values that contradict or are not
from the manuals (GAP-021, GAP-026). The UNSUPPORTED list is partly
stale (GAP-025).

## Top ten

1. GAP-001: e200z4204n3 modelled as Book E + MMU + IVOR; the MPC5748G
   core is VLE only, no MMU, fixed offsets.
2. GAP-020: MPC5744P INTC_PSRn reset 0x0000 instead of 8000h.
3. GAP-012: rfi family drops address bit 30 on non-VLE-only cores.
4. GAP-009: EFPU2 extensions, LSP and SPE2 undecoded (efsmax/efsmadd
   trap on e200z4251n3).
5. GAP-006: no MPU on e200z4251n3.
6. GAP-022: MPC5744P MC_ME unimplemented; MC_ME_GS reads 0, not
   0C13_0000h.
7. GAP-021: PIT_MCR reset 0x2 against RM 0000_0000h, asserted by the
   qtest.
8. GAP-013: ESR[VLEMI] on MMU cores follows the last TLB fill.
9. GAP-014/-015: machine check and debug interrupts clobber CSRR0/1.
10. GAP-034: INTC, FlexCAN and PIT cite chapter numbers that do not
    exist in MPC5744PRM 6.1, with 15 more `reference/` path citations
    (GAP-033).
