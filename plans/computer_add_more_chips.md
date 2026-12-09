# QEMU e200 Microcontroller Expansion
## Reference-Driven Implementation and ISO 26262-Aligned Change Management

## 1. Objective

Fully implement system-level QEMU emulation support for the specified Power Architecture e200 microcontrollers using all applicable reference material contained in:

```text
e200_references/
```

The objective is to provide sufficiently complete microcontroller emulation for embedded software development, debugging, software-in-the-loop (SIL) testing, peripheral interaction, and multicore execution.

All development SHALL follow:

- Existing `.cursor/rules/`.
- Existing `CLAUDE.md` and `AGENTS.md` instructions, where present.
- Existing repository Git and commit-message conventions.
- Idiomatic QEMU coding and architectural conventions.
- ISO 26262:2018-aligned configuration and change management practices.
- Continuous, bidirectional reference traceability.
- Atomic, independently reviewable commits.
- Objective verification of implemented functionality.

**The Git history SHALL constitute a contemporaneous engineering record of the development effort.**

Documentation SHALL be established before implementation and maintained throughout development. It SHALL NOT be reconstructed at the conclusion of development.

## 2. Target Microcontrollers

All 22 microcontrollers SHALL be evaluated and implemented.

| ID | Microcontroller |
|---|---|
| MCU-001 | MPC5534 |
| MCU-002 | MPC5553 |
| MCU-003 | MPC5554 |
| MCU-004 | MPC5565 |
| MCU-005 | MPC5566 |
| MCU-006 | MPC5604P |
| MCU-007 | MPC5607B |
| MCU-008 | MPC5644A |
| MCU-009 | MPC5674F |
| MCU-010 | MPC5676R |
| MCU-011 | MPC5743R |
| MCU-012 | MPC5744P |
| MCU-013 | MPC5746C |
| MCU-014 | MPC5748G |
| MCU-015 | MPC5777C |
| MCU-016 | MPC5777M |
| MCU-017 | S32R274 |
| MCU-018 | S32R372 |
| MCU-019 | SPC560B50 |
| MCU-020 | SPC564A80 |
| MCU-021 | SPC56EL60 |
| MCU-022 | SPC58NH92 |

Each microcontroller SHALL be independently evaluated against its applicable reference material.

Target production silicon. Exclude preliminary and engineering-sample implementations unless explicitly authorized.

For MPC5777M, target documented 2.0 production silicon.

Do not assume architectural equivalence between NXP, Freescale, and STMicroelectronics devices.

## 3. Governing QEMU Development Practices

Read the repository's applicable QEMU development documentation before beginning implementation.

Relevant upstream references:

- https://www.qemu.org/docs/master/devel/style.html
- https://www.qemu.org/docs/master/devel/submitting-a-patch.html
- https://www.qemu.org/docs/master/devel/code-provenance.html
- https://www.qemu.org/docs/master/devel/llm-usage.html
- https://www.qemu.org/docs/master/devel/testing/index.html

Use the checked-out QEMU version's APIs and conventions rather than blindly introducing APIs from newer versions.

All implementation SHALL use idiomatic QEMU:

- QEMU Object Model (QOM).
- QDev.
- SysBus devices.
- MachineState and MachineClass.
- CPUState and CPUClass.
- PowerPC CPU architecture infrastructure.
- Tiny Code Generator (TCG).
- Decodetree, where appropriate.
- MemoryRegion and AddressSpace.
- QEMU IRQ infrastructure.
- QEMU clock and timer infrastructure.
- Resettable device infrastructure, where supported.
- VMState serialization.
- QEMU Character Devices.
- QEMU tracing and logging.
- Meson and Kconfig.
- QTest.
- TCG architecture tests.
- QEMU functional tests.

Do not introduce LLVM-specific coding conventions, TableGen infrastructure, compiler scheduling models, or compiler target-selection mechanisms.

Do not create parallel implementations of functionality already adequately provided by QEMU.

## 4. Phase 0: Establish the Engineering Baseline

Before modifying functional code:

1. Read all repository instructions.
2. Identify the current Git branch and HEAD.
3. Identify the upstream QEMU baseline.
4. Record all Git submodule revisions.
5. Inspect uncommitted changes.
6. Preserve all existing user modifications.
7. Identify existing e200 implementation.
8. Identify existing SIL infrastructure.
9. Determine existing build configuration.
10. Execute applicable baseline tests.
11. Record existing failures and limitations.
12. Establish the reference inventory and change-management approach.

Capture relevant configuration information:

```bash
git status --short
git branch --show-current
git rev-parse HEAD
git remote -v
git submodule status --recursive
git log -20 --oneline
```

Do not change branches, reset existing work, rewrite history, or modify global Git configuration without authorization.

### 4.1 Initial documentation

Create a development baseline containing:

- Project scope.
- Target microcontrollers.
- Baseline commit.
- Reference configuration.
- Development environment.
- Build configuration.
- Existing implementation status.
- Existing verification status.
- Known defects.
- Change-management rules.
- Verification strategy.
- Reference traceability requirements.

Use existing documentation locations and conventions.

If no appropriate location exists, use a dedicated directory under:

```text
docs/devel/e200/
```

Commit the baseline before functional implementation.

Suggested commit subject:

```text
docs/e200: establish microcontroller expansion baseline
```

## 5. Phase 1: Reference Inventory

Recursively inspect every file contained in:

```text
e200_references/
```

Include all applicable:

- Microcontroller reference manuals.
- Core reference manuals.
- Instruction set architecture manuals.
- Programming environment manuals.
- Application notes.
- Datasheets.
- Silicon errata.
- Reference manual addenda.
- SPE and SPE2 specifications.
- VLE specifications.
- EFPU and EFPU2 specifications.
- LSP specifications.
- Book E documentation.
- Debug architecture documentation.
- Peripheral specifications.
- Reset and boot documentation.
- Memory map documentation.
- Clock distribution documentation.
- Safety manuals.
- Electrical characteristics relevant to SIL.

Do not restrict reference discovery to filenames matching the microcontroller names.

### 5.1 Reference manifest

For every reference document, record:

| Field | Required |
|---|---|
| Exact relative filename | Yes |
| Manufacturer document number | If available |
| Document title | Yes |
| Revision | If available |
| Publication date | If available |
| SHA-256 checksum | Yes |
| Applicable microcontrollers | Yes |
| Applicable cores | Yes |
| Applicable silicon revisions | Yes |
| Applicable peripherals | Where relevant |
| Superseding documents | Where relevant |
| Applicable errata | Where relevant |
| Readability and completeness | Yes |

Every document SHALL receive a disposition identifying whether it is applicable, superseded, conflicting, incomplete, or unrelated to the current scope.

Use the manufacturer's document number as the compact reference identifier wherever possible.

Examples:

```text
UM0434
AN4341
e200z6RM
e200z6RMAD
e200z6RMAD1
SPE2PIM
S32R274RM
S32R372RM
```

These identifiers SHALL resolve to exact files in the reference manifest.

Do not invent document numbers, revisions, publication dates, or applicability.

### 5.2 Reference integrity

Calculate SHA-256 checksums for all reference files.

Reference changes SHALL be treated as configuration changes requiring impact analysis.

Do not redistribute proprietary or restricted reference material through the public Git repository.

Commit the inventory independently.

```text
docs/e200: inventory and baseline reference documentation
```

## 6. Phase 2: Architecture and SoC Identification

Create a complete microcontroller architecture matrix.

For each microcontroller, identify:

- Exact core implementation names.
- Number of physical cores.
- Number of independently executing cores.
- Lockstep relationships.
- Heterogeneous core configurations.
- Supported instruction encodings.
- Book E capabilities.
- VLE capabilities.
- SPE/SPE2 capabilities.
- EFPU/EFPU2 capabilities.
- LSP capabilities.
- General-purpose registers.
- Special-purpose registers.
- Exception architecture.
- Interrupt architecture.
- MMU and MPU implementation.
- Cache architecture.
- Endianness.
- Physical address space.
- Flash organization.
- SRAM organization.
- Peripheral address ranges.
- Reset vectors.
- Boot configuration.
- Clock architecture.
- DMA architecture.
- Debug architecture.
- Applicable silicon errata.

Every populated architectural assertion SHALL contain a reference citation.

### 6.1 Exact core identification

Never assume that a generalized core name fully identifies its implementation.

Distinguish exact documented implementations, such as:

```text
e200z4251n3
e200z759n3
e200z760n3
```

These are examples of identification granularity, not assignments to particular microcontrollers.

Never use feature masking to conceal selection of an incorrect core architecture.

Model the actual documented architecture.

### 6.2 Multicore identification

For every multicore microcontroller, determine:

- Independently executable cores.
- Lockstep execution pairs.
- Primary and secondary cores.
- Core-specific reset states.
- Core-specific address spaces.
- Shared memory.
- Private memory.
- Interprocessor interrupts.
- Secondary-core release mechanisms.
- Boot address configuration.
- Hardware semaphore mechanisms.
- Core-specific peripheral access restrictions.

Do not represent heterogeneous microcontrollers as homogeneous SMP machines.

Do not expose lockstep checker cores as independently programmable CPUs.

If an exact core or configuration cannot be established, mark that portion of implementation as blocked.

Commit the architecture matrix before introducing new CPU or machine definitions.

## 7. Mandatory Double-Reference Policy

Every addition or modification derived from a reference file SHALL reference that file in two locations:

1. A source-code comment immediately above the applicable implementation.
2. The Git commit introducing or modifying that implementation.

**Both references are mandatory.**

A reference appearing only in the commit message is insufficient.

A reference appearing only in the source code is insufficient.

A reference appearing only in a separate requirements document is insufficient.

### 7.1 QEMU-style source comments

Use conventional QEMU C block comments.

```c
/*
 * Reference Part Number: DOCUMENT-ID
 * Revision: X
 * Publication Date: YYYY-MM-DD
 * Location: Page N, Section X.Y, Table X-Y
 *
 * Explain the documented behavior when necessary.
 */
```

For compact, straightforward definitions:

```c
/* Reference: DOCUMENT-ID, Rev. X, p. N, Table X-Y. */
```

For implementations derived from multiple documents:

```c
/*
 * References:
 *   DOCUMENT-A, Rev. X, p. N, Section X.Y.
 *   DOCUMENT-B, Rev. X, p. N, Table X-Y.
 *   ERRATA-ID, Rev. X, Item N.
 */
```

All identifiers and locations above are illustrative placeholders.

Actual committed code SHALL contain verified document identifiers, revisions, and locations.

### 7.2 Reference granularity

Citations SHALL immediately precede the relevant:

- Function.
- TCG translation routine.
- Instruction decoder entry.
- Register definition.
- Bit-field definition.
- Reset value definition.
- Register access handler.
- Memory map entry.
- Interrupt mapping.
- Clock configuration.
- Timer implementation.
- Peripheral state machine.
- DMA behavior.
- Exception handling logic.
- Silicon erratum workaround.
- Machine configuration.
- Reference-derived test vector.

A single citation at the top of an entire source file SHALL NOT satisfy this requirement when multiple independent behaviors are implemented.

Group related definitions under one citation only when the cited material supports the entire group.

### 7.3 Document location requirements

Each citation SHALL identify:

- Manufacturer document number.
- Document revision.
- Publication date, where available.
- Printed page number.
- Section, table, or figure number, where applicable.
- PDF page number when necessary to resolve inconsistent pagination.

Do not cite the date a document was downloaded as its publication date.

### 7.4 Reference-derived tests

Tests SHALL follow the same citation policy as implementation code.

Expected register values, instruction encodings, exception states, reset values, and peripheral behavior SHALL be independently derived from the reference documentation.

Do not generate expected results exclusively from the implementation being tested.

## 8. Git Commit and Change Management Policy

### 8.1 Atomic changes

Every functional commit SHALL represent one coherent engineering change.

Each commit SHALL include:

- Implementation.
- Applicable verification tests.
- Source reference citations.
- Matching commit reference citations.
- Change rationale.
- Impact assessment.
- Verification results.
- Known limitations.

Do not defer all tests or reference documentation to a final commit.

Every completed functional commit SHALL leave the affected configuration buildable.

### 8.2 QEMU commit subject format

Use the existing repository commit format.

Where no more specific rule exists, use conventional QEMU subsystem prefixes:

```text
target/ppc: add documented e200 core definition
target/ppc: implement VLE instruction decoding
target/ppc: correct SPE2 exception handling
hw/ppc: add MPC5748G SoC model
hw/intc: implement e200 interrupt controller
hw/gpio: implement MPC5744P SIUL2 GPIO behavior
hw/timer: implement documented PIT behavior
hw/adc: implement documented ADC conversion behavior
tests/qtest: verify SIUL2 register reset values
docs/e200: record architecture verification results
```

Use imperative descriptions.

Do not introduce LLVM-style bracketed subsystem prefixes.

### 8.3 Mandatory commit body

For internal fork development, use the following structure where compatible with repository rules:

```text
subsystem: concise imperative description

Describe the existing deficiency and why the change is needed.

Describe the implemented behavior and the engineering rationale.

References:
  Document: MANUFACTURER-DOCUMENT-ID
  File: e200_references/path/to/document.pdf
  Revision: X
  Date: YYYY-MM-DD
  Location: Page N, Section X.Y, Table X-Y

Traceability:
  Requirement: E200-XXX-NNNN
  Affected cores: exact implementation names
  Affected SoCs: applicable microcontrollers

Impact:
  Describe affected behavior and regression risks.

Verification:
  Record actual build and test commands.
  Record actual results.

Safety impact:
  Describe the consequences of incorrect emulation for SIL
  verification and embedded software development.

Limitations:
  Identify unverified behavior and remaining constraints.
```

The reference citations in the commit SHALL collectively cover all reference-derived code included in that commit.

Use appropriately wrapped commit messages.

### 8.4 Defect correction commits

When correcting previously committed behavior, identify the original defective commit.

Use the QEMU convention:

```text
Fixes: COMMIT-SHA ("original commit subject")
```

Use a verified commit identifier.

Describe:

- Original defect.
- How it was discovered.
- Affected configurations.
- Correct reference interpretation.
- Corrected behavior.
- Regression verification.

### 8.5 AI provenance and upstream eligibility

Distinguish between internal fork development and contributions intended for upstream QEMU.

For internal development, follow the repository's authorized agent and commit-management rules.

For upstream contributions:

- Follow the applicable upstream AI contribution policy.
- Require human-authored commit messages and cover letters.
- Do not submit large, substantially AI-authored functional implementations as eligible upstream contributions.
- Use `AI-used-for:` where required and appropriate.
- Require genuine human review and DCO certification.
- Never fabricate `Signed-off-by:`, `Reviewed-by:`, `Acked-by:`, or `Tested-by:` trailers.

The project's internal engineering history SHALL remain accurate regardless of upstream eligibility.

### 8.6 Git history integrity

Prohibited without explicit authorization:

- Backdating commits.
- Fabricating historical development records.
- Fabricating author identities.
- Fabricating reviewer identities.
- Fabricating verification results.
- Force-pushing.
- Rewriting published history.
- Squashing away independently traceable engineering changes.
- Committing unrelated user modifications.
- Silently removing evidence of defects.

Corrections SHALL ordinarily be introduced as new atomic commits.

## 9. Phase 3: Existing Implementation Audit

Inspect relevant areas of the QEMU repository, including:

```text
target/ppc/
hw/ppc/
hw/intc/
hw/gpio/
hw/timer/
hw/adc/
hw/char/
hw/net/
hw/dma/
hw/misc/
include/hw/
tests/tcg/
tests/qtest/
tests/functional/
docs/
```

Also inspect the existing e200-specific SIL bridge and supporting infrastructure.

Directory availability and exact placement SHALL be determined from the checked-out repository.

Do not assume that existing functionality is correct.

Audit existing implementation for:

- Incorrect instruction decoding.
- Incorrect instruction semantics.
- Missing instructions.
- Incorrect register definitions.
- Incorrect reset values.
- Incorrect core identities.
- Incorrect memory maps.
- Incorrect interrupt behavior.
- Incorrect MMIO behavior.
- Incorrect peripheral state transitions.
- Incorrect clock behavior.
- Incorrect multicore behavior.
- Missing silicon errata.
- Unsupported assumptions.
- Silent unimplemented functionality.

Create and commit the gap analysis.

## 10. Phase 4: Core Architecture Implementation

Implement shared core capabilities before integrating dependent microcontrollers.

### 10.1 CPU architecture

Implement all applicable documented:

- General-purpose registers.
- Special-purpose registers.
- Machine state registers.
- Condition registers.
- Exception registers.
- Debug registers.
- Timer registers.
- MMU registers.
- MPU registers.
- Processor identification registers.
- Reset state.
- Privilege levels.
- Exception entry.
- Exception return.
- Interrupt masking.
- Memory protection.
- Endianness.
- Architectural synchronization operations.

Use existing PowerPC architecture infrastructure wherever appropriate.

### 10.2 Instruction set implementation

Fully evaluate and implement applicable:

- Book E.
- VLE.
- SPE.
- SPE2.
- EFPU.
- EFPU2.
- LSP.
- Other documented architectural extensions.

For every instruction, verify:

- Encoding.
- Instruction length.
- Operand extraction.
- Register accesses.
- Arithmetic semantics.
- Signedness.
- Overflow behavior.
- Saturation behavior.
- Rounding behavior.
- Condition register effects.
- Status register effects.
- Exceptions.
- Privilege restrictions.
- Core availability.
- Memory access side effects.
- Instruction-boundary behavior.

Implement instruction translation using idiomatic TCG and existing PowerPC translation infrastructure.

Use QEMU's existing floating-point infrastructure where applicable.

Do not substitute host-native arithmetic when it produces incorrect architectural rounding, NaN handling, exceptions, or overflow semantics.

### 10.3 VLE execution

Verify documented:

- 16-bit instruction decoding.
- 32-bit instruction decoding.
- Instruction alignment.
- VLE memory-page attributes.
- Mixed encoding behavior.
- Branch calculations.
- Translation block boundaries.
- Page-boundary instruction fetches.
- Exception handling.
- Debugger single-stepping.
- Self-modifying code behavior.

Where instruction translation depends on architectural mode, ensure the appropriate translation block state and invalidation behavior.

Unsupported encodings SHALL generate the documented guest exception.

Do not silently execute unsupported instructions as NOPs.

### 10.4 MMU, MPU, and cache behavior

Implement architecturally observable behavior.

Evaluate:

- TLB management.
- Address translation.
- Access permissions.
- Instruction versus data permissions.
- VLE page attributes.
- Protection faults.
- Cache control instructions.
- Cache maintenance effects.
- Translation invalidation.

Distinguish functional architectural behavior from physical cache timing.

Do not claim cycle-accurate cache emulation without evidence.

## 11. Phase 5: Shared Peripheral Infrastructure

Before introducing new SoC machines, identify reusable peripheral IP blocks.

Implement shared peripherals as independent QOM/SysBus devices.

Evaluate all applicable documented peripherals, including:

| Category | Peripheral examples |
|---|---|
| Interrupts | INTC and interrupt routing |
| GPIO | SIU, SIUL, SIUL2 |
| Timers | PIT, STM, eMIOS, eTPU, GTM |
| Serial | LINFlex, LINFlexD, eSCI |
| SPI | DSPI and applicable SPI variants |
| CAN | FlexCAN and other documented CAN controllers |
| Analog | ADC, eQADC, SAR ADC, BCTU |
| DMA | eDMA, DMAMUX |
| Ethernet | FEC, ENET and applicable variants |
| Clocking | MC_CGM, PLL and oscillator controllers |
| Reset | MC_RGM and reset controllers |
| Modes | MC_ME and power/mode controllers |
| Watchdog | SWT and applicable watchdogs |
| Memory | Flash controllers and SRAM controllers |
| Safety | FCCU, MEMU, ECC, ESM and applicable equivalents |
| Boot | Boot configuration and core startup controllers |
| Debug | Documented debug-accessible functionality |
| Security | Documented security modules and access-control logic |

This table is an evaluation inventory, not an assertion that every listed peripheral exists on every target.

Every peripheral SHALL be mapped to its actual applicable microcontrollers.

### 11.1 Peripheral implementation requirements

For each peripheral, implement documented:

- Register address offsets.
- Register widths.
- Register reset values.
- Read/write permissions.
- Read-only behavior.
- Write-only behavior.
- Reserved bits.
- Write-one-to-clear behavior.
- Write-one-to-set behavior.
- Read-to-clear behavior.
- Register locking.
- Unlock sequences.
- Configuration restrictions.
- State transitions.
- Interrupt generation.
- DMA request generation.
- Reset behavior.
- Clock dependencies.
- Timing behavior where relevant.
- Error and fault conditions.

Use `MemoryRegionOps` with appropriate access-size and endianness behavior.

Use QEMU IRQ connections rather than directly manipulating unrelated device internals.

Use virtual-time mechanisms instead of host wall-clock timing for modeled hardware behavior.

### 11.2 Unimplemented behavior

Do not create register-storage-only stubs and describe them as complete peripheral emulation.

Where a peripheral is partially implemented:

- Document the implemented subset.
- Identify missing functionality.
- Emit appropriate rate-limited unimplemented diagnostics.
- Preserve documented guest behavior where known.
- Do not fabricate successful hardware operations.

Do not terminate the QEMU host process for ordinary invalid guest register accesses.

## 12. Phase 6: SoC and Machine Integration

Create a distinct SoC configuration for each applicable microcontroller.

Separate:

- CPU architecture.
- SoC integration.
- Peripheral IP models.
- Physical development-board models.
- External SIL harness models.

Do not conflate a microcontroller with a particular development board.

For each SoC, implement:

- Exact CPU instances.
- Flash memory regions.
- SRAM regions.
- Memory aliases.
- Peripheral mappings.
- Interrupt routing.
- DMA routing.
- Clock distribution.
- Reset distribution.
- Boot configuration.
- Core startup behavior.
- Memory access restrictions.

### 12.1 Memory map correctness

Every memory region SHALL be traceable to the applicable microcontroller reference manual.

Verify:

- Base address.
- Region size.
- Access permissions.
- Aliases.
- Overlap behavior.
- Reset configuration.
- Core accessibility.
- Documented unmapped regions.

Never infer a memory map from a similar microcontroller.

### 12.2 Firmware loading

Support appropriate firmware-loading workflows for the modeled machines.

Evaluate:

- ELF loading.
- Raw binary loading.
- Flash image loading.
- Reset vector placement.
- Boot configuration.
- Multicore firmware placement.
- Core-specific entry points.

Keep firmware compilation and image-merging orchestration external to QEMU.

QEMU SHALL emulate the documented hardware startup behavior rather than compensate for incorrectly linked firmware.

### 12.3 Machine registration

Register supported SoCs and machine configurations through existing QEMU conventions.

Ensure documented configurations are discoverable through applicable command-line help.

Reject invalid or unsupported CPU substitutions.

A machine accepting firmware or appearing in `-machine help` SHALL NOT constitute evidence of complete emulation.

## 13. Phase 7: Multicore and Lockstep Emulation

Implement documented multicore behavior for all applicable microcontrollers.

### 13.1 Independent cores

Support:

- Independent CPU register state.
- Independent execution state.
- Core-specific reset.
- Core-specific boot addresses.
- Secondary-core release.
- Interprocessor interrupts.
- Shared-memory communication.
- Private-memory regions.
- Hardware semaphores.
- Memory ordering.
- Documented peripheral ownership.

### 13.2 Heterogeneous architectures

Instantiate the exact documented CPU implementation for each independently executing core.

Do not instantiate identical generalized cores merely to simplify development.

### 13.3 Lockstep architectures

Model the architecturally observable behavior of lockstep configurations.

Do not expose checker cores as additional guest-programmable processors.

Document whether implementation covers:

- Functional lockstep configuration.
- Lockstep status registers.
- Fault reporting.
- Fault injection.
- Comparator behavior.
- Independent redundant execution.

Do not claim physical lockstep diagnostic coverage without an appropriate model and verification evidence.

## 14. Phase 8: SIL Integration

Preserve and extend the existing QEMU SIL architecture.

Do not introduce a second incompatible IPC protocol if an appropriate interface already exists.

Inspect existing:

- GPIO bridges.
- Pin-level interfaces.
- Analog interfaces.
- Peripheral stimulus interfaces.
- Virtual-time synchronization.
- Fault-injection mechanisms.
- Trace capture.
- External harness integration.

For every newly implemented microcontroller, evaluate how its modeled peripherals can interact with the existing SIL environment.

Support applicable:

- Digital input stimulation.
- Digital output observation.
- GPIO direction changes.
- Interrupt-generating input transitions.
- Analog voltage stimulation.
- ADC conversion behavior.
- PWM generation.
- Input capture.
- Timer-driven output.
- CAN frame injection and observation.
- LIN communication.
- SPI communication.
- UART communication.
- Reset stimulation.
- Documented peripheral fault injection.

Separate:

- Internal SoC signal behavior.
- Pin multiplexing.
- Package pin assignments.
- Development-board wiring.
- External electrical simulation.

Do not present a digital behavioral model as a complete electrical simulation.

Where analog behavior is modeled, document voltage-to-code conversion, reference voltage, resolution, quantization, timing assumptions, and limitations.

## 15. Phase 9: Timing and Determinism

Use QEMU virtual time for modeled peripheral behavior.

Evaluate:

- Timer clock sources.
- Prescalers.
- Counter widths.
- Overflow behavior.
- Compare events.
- Capture events.
- Interrupt latency assumptions.
- DMA event ordering.
- Peripheral clock gating.
- Reset sequencing.
- Multicore event ordering.

Integrate with existing deterministic SIL execution mechanisms.

Evaluate QEMU instruction-counting and record/replay capabilities for applicability.

Explicitly document configurations where deterministic replay is unavailable.

Distinguish between:

| Model characteristic | Meaning |
|---|---|
| Functional accuracy | Documented architectural behavior |
| Register accuracy | Documented register-visible behavior |
| Event timing accuracy | Modeled event timing under stated assumptions |
| Deterministic execution | Repeatable behavior under controlled inputs |
| Cycle accuracy | Accurate physical processor-cycle behavior |
| Electrical accuracy | Physical electrical behavior |

Do not claim cycle accuracy merely because virtual-time execution is deterministic.

Do not present QEMU instruction counting as a validated processor pipeline or WCET model.

## 16. Phase 10: Verification

Verification SHALL occur continuously throughout implementation.

### 16.1 CPU verification

Use applicable QEMU TCG tests to verify:

- Instruction semantics.
- Boundary conditions.
- Illegal instruction handling.
- Privilege violations.
- Exception behavior.
- Register side effects.
- Floating-point behavior.
- SPE/SPE2 behavior.
- VLE execution.
- MMU and MPU behavior.
- Core feature isolation.

Verify each distinct documented instruction form.

Use independently derived golden results.

### 16.2 Peripheral verification

Use QTest to verify:

- Register reset values.
- Register accessibility.
- Reserved bits.
- Access-width restrictions.
- Register side effects.
- Interrupt assertion.
- Interrupt clearing.
- Timer expiration.
- Peripheral state transitions.
- DMA interactions.
- Reset propagation.
- Invalid configuration behavior.
- Clock gating.

### 16.3 Functional verification

Create minimal embedded firmware tests for applicable:

- CPU startup.
- Exception handling.
- GPIO operation.
- Timer interrupts.
- ADC conversions.
- PWM generation.
- UART communication.
- CAN communication.
- DMA transfers.
- Flash operations.
- Watchdog reset.
- Multicore startup.
- Interprocessor communication.

Do not modify guest firmware to hide emulator defects.

### 16.4 Reset verification

Verify documented reset behavior, including applicable:

- Power-on reset.
- Software reset.
- Watchdog reset.
- Functional reset.
- Destructive reset.
- Peripheral reset.
- Core-local reset.

Ensure pending timers, interrupts, DMA transactions, and device state are handled correctly.

### 16.5 Migration and snapshot verification

Where supported, evaluate:

- VMState definitions.
- Device state serialization.
- Pending timer state.
- Interrupt state restoration.
- Peripheral state restoration.
- CPU state restoration.
- SIL bridge synchronization.

Explicitly identify non-migratable configurations.

Do not claim snapshot correctness without verification.

### 16.6 Regression verification

Execute applicable repository-supported equivalents of:

```bash
git diff --check
ninja -C build
make check-unit
make check-qtest
make check-tcg
make check-functional
```

Use the commands supported by the actual checked-out QEMU version and build configuration.

Run QEMU `scripts/checkpatch.pl` against each applicable patch.

Run existing PowerPC regression tests to detect unintended changes outside e200.

### 16.7 Physical hardware comparison

Where physical hardware is available, compare QEMU behavior against documented silicon using identical or equivalent firmware tests.

Record:

- Physical board.
- Silicon revision.
- Firmware configuration.
- Test procedure.
- Input stimuli.
- Observed results.
- QEMU results.
- Deviations.
- Disposition.

Where hardware is unavailable, explicitly record physical verification as not performed.

## 17. Phase 11: Independent Double-Reference Audit

Use an independent reviewer or separate AI context to audit the implementation.

The reviewer SHALL directly inspect the original reference documents, source code, tests, and Git commits.

The reviewer SHALL NOT rely solely on the implementing agent's interpretation.

Verify:

| Audit criterion | Required |
|---|---|
| Referenced document exists | Yes |
| Document identifier is correct | Yes |
| Document revision is correct | Yes |
| Page and section are correct | Yes |
| Document applies to exact core | Yes |
| Document applies to exact silicon | Yes |
| Source implementation matches reference | Yes |
| Commit references match source references | Yes |
| Tests independently verify behavior | Yes |
| Applicable errata are addressed | Yes |
| Verification claims are supported | Yes |

Specifically search for:

- Hallucinated reference citations.
- Incorrect page references.
- Incorrect register values.
- Incorrect bit fields.
- Incorrect memory maps.
- Incorrect instruction semantics.
- Incorrect interrupt mappings.
- Incorrect peripheral assumptions.
- Undocumented register behavior.
- Unsupported timing claims.
- Incomplete implementations classified as complete.

Record every finding and its disposition.

Correct confirmed defects through new atomic commits.

An independent AI review SHALL NOT be represented as an independent functional safety assessment.

## 18. Phase 12: Automated Traceability Enforcement

Introduce automated traceability checks consistent with existing repository tooling.

Where technically feasible, verify:

- Reference identifiers resolve to actual documents.
- Document checksums match the baseline.
- Source citations identify known references.
- Commit citations identify known references.
- Source and commit references agree.
- Reference-derived tests contain citations.
- Requirement identifiers resolve correctly.
- New implementations contain verification coverage.
- All unresolved blockers remain visible.

A passing automated citation check SHALL NOT establish semantic correctness.

Semantic interpretation of the reference remains a mandatory review activity.

Do not install intrusive Git hooks or modify global Git configuration without authorization.

## 19. ISO 26262-Aligned Engineering Controls

Use ISO 26262-8:2018 as the supporting-process alignment baseline.

| Process area | Project implementation |
|---|---|
| Requirements management | Traceable engineering requirements |
| Configuration management | Git history and reference baselines |
| Change management | Atomic changes and impact assessments |
| Verification | Objective test evidence |
| Documentation management | Controlled reference provenance |
| Confidence in software tools | Defined use cases, limitations, and verification evidence |

Maintain bidirectional traceability:

```text
Reference document
    -> Document location
        -> Engineering requirement
            -> QEMU implementation
                -> Verification test
                    -> Git commit
                        -> Verification evidence
```

Given any implementation, a reviewer SHALL be able to identify its supporting documentation.

Given any reference-derived requirement, a reviewer SHALL be able to identify its implementation and verification status.

Git history SHALL support reconstruction of the engineering decisions from the project baseline onward.

These controls SHALL support potential future tool qualification.

They SHALL NOT independently establish:

- ISO 26262 compliance.
- ASIL-D qualification.
- A particular Tool Confidence Level.
- Qualification of QEMU for a specific safety lifecycle.
- Equivalence between SIL and physical hardware verification.

## 20. Missing Documentation and Blockers

When implementation cannot be completed due to missing documentation:

1. Identify the affected microcontroller.
2. Identify the exact affected core or peripheral.
3. Identify the missing capability.
4. Identify the missing reference document.
5. Identify its manufacturer document number and revision, if known.
6. Explain why available documentation is insufficient.
7. Identify dependent implementation work.
8. Mark the affected work as blocked.
9. Continue unrelated work supported by adequate documentation.

Do not implement speculative hardware behavior.

Do not conceal missing documentation through generic placeholder implementations.

Do not terminate the entire development effort because one target is blocked.

## 21. Required Commit Progression

The expected development progression is:

```text
Development baseline
    |
Reference inventory
    |
Architecture identification
    |
Existing implementation audit
    |
Traceability infrastructure
    |
Shared CPU architecture
    |
Exact core implementations
    |
Instruction set extensions
    |
Shared peripheral implementations
    |
SoC integration
    |
Multicore implementation
    |
SIL integration
    |
Independent reference audit
    |
Defect corrections
    |
Final verification
    |
Completion report
```

Each stage MAY require numerous atomic commits.

Adjust the sequence for technical dependencies where justified.

Do not accumulate the complete implementation into a single commit.

Commit completed engineering changes as they occur.

## 22. Completion Status

Maintain separate implementation and verification status.

| Status | Definition |
|---|---|
| NOT ASSESSED | Reference material not yet evaluated |
| BLOCKED | Required information or infrastructure unavailable |
| NOT IMPLEMENTED | Documented functionality absent |
| PARTIAL | Functionality incompletely modeled |
| IMPLEMENTED | Required functionality modeled |
| VERIFIED | Defined verification has passed |
| HARDWARE COMPARED | Applicable physical comparison performed |
| NOT APPLICABLE | Documented as outside target applicability |

Maintain status at the following levels:

- Microcontroller.
- Core.
- Instruction.
- Architectural extension.
- Peripheral.
- Register.
- Multicore capability.
- SIL interface.
- Verification requirement.

A partially implemented peripheral SHALL prevent an unconditional claim of complete microcontroller emulation.

## 23. Final Deliverables

Produce and maintain:

1. Development configuration baseline.
2. Complete reference inventory.
3. Microcontroller-to-core architecture matrix.
4. Instruction set implementation matrix.
5. Peripheral implementation matrix.
6. Register coverage inventory.
7. Memory map verification matrix.
8. Interrupt routing verification matrix.
9. Multicore implementation matrix.
10. SIL capability matrix.
11. Engineering requirements traceability.
12. Atomic Git commit history.
13. Verification evidence.
14. Independent reference audit findings.
15. Missing documentation report.
16. Known limitations report.
17. Final implementation status report.

The final report SHALL include every target microcontroller and every identified core implementation.

## 24. Execution Directive

Begin immediately by inspecting all repository instructions, existing implementation, Git history, and the complete contents of `e200_references/`.

Establish and commit the engineering baseline before implementing new functionality.

Perform development incrementally.

Use existing QEMU architecture and infrastructure.

Implement documented hardware behavior rather than approximate generic behavior.

Maintain source-code and commit-message reference traceability from the first functional change onward.

Do not stop at machine registration, CPU identification, or successful firmware startup.

The objective is a maintainable, reference-driven QEMU emulation platform suitable for rigorous embedded software development and SIL verification.

**Every architectural assertion SHALL have evidence.**

**Every reference-derived implementation SHALL have two references.**

**Every engineering change SHALL have a documented history.**

**Every verification claim SHALL have objective supporting evidence.**
