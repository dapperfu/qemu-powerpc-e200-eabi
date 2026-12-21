.. SPDX-License-Identifier: GPL-2.0-or-later

NXP DEVKIT-MPC5744P (``devkit-mpc5744p``)
=========================================

This page belongs to the e200 fork of QEMU and is not an upstream QEMU
document.

The ``devkit-mpc5744p`` machine is the NXP DEVKIT-MPC5744P board with
its MPC5744P (144 LQFP) as revision E1 of the board is wired. The wiring
comes from the board's schematic, SCH-29333 Rev. E1 of 23 May 2019
(``reference/DEVKIT-MPC5744P_RevE1_Schematic_SCH-29333.pdf``),
transcribed into ``plans/devkit-mpc5744p-nets.tsv``. The board model's
tables and the pin map below are generated from that file by
``plans/tools/devkit_nets.py``, so the model and this page say the same.

Rev. B, whose LIN, CAN, FlexRay and power circuits differ, has no
schematic among the reference documents; ``rev=B`` is refused rather than
guessed.

Starting it
-----------

::

  qemu-system-e200 -M devkit-mpc5744p -serial stdio -kernel firmware.elf

The default core is e200z4251n3, the DEVKIT's core; ``-cpu e200z446n3``
and ``-cpu e200z760n3`` run the same SoC with a core that also executes
Book E code and SPE, which no such chip has.

What the board wires where
--------------------------

``serial0``
  LINFlexD_0, PB2 TX and PB3 RX: the OpenSDA virtual COM port (sheet 8,
  U12 and U14).

``serial1``
  LINFlexD_1, PD9 TX and PD12 RX, through J175 to the LIN transceiver of
  the MC33FS6522 SBC (sheet 11), which echoes what it sends. Not
  connected without 12 V, or with J175 moved to the headers.

``canbus0``
  FlexCAN_0, PB0 TX and PB1 RX, through J174 to the SBC's CAN
  transceiver, under the same conditions.

``canbus1``, ``canbus2``
  CAN_1 and CAN_2, which have no transceiver on the board: a ``can-bus``
  there stands for one wired to their pins.

LED D7
  PC11 red, PC12 green, PC13 blue; cathodes through 270 ohm, common
  anode on 3V3_SR2: lit while the pad is low. QOM ``led-red``,
  ``led-green``, ``led-blue`` (read-only).

SW1, SW2
  PF12, PF13, to 3V3_SR2 while pressed, 10 kohm to ground. QOM ``sw1``,
  ``sw2``.

RV1
  5 kohm from VDD_AREF (3.3 V) to ground, wiper on PE12, ADC1_AN6. QOM
  ``potentiometer``, its travel, 0 to 4095.

The NXP examples for the board say that LINFlexD_1 on PD9 and PD12 is
the USB serial port. That is not true of Rev. E1, where it is LINFlexD_0;
the examples' comments are not a source for this model.

On-chip modules
---------------

The MPC5744P modules that the machine models, with the QOM paths under
``/machine/soc`` and the limits of each. Modules not listed are
unimplemented-device slots: their accesses are logged with
``-d unimp`` and read 0. Module clocks are fixed until MC_CGM is
modelled: 40 MHz for PIT_0 and STM_0 (``clock-frequency``), 80 MHz for
the ADCs, 16 MHz (IRCOSC) for SWT_0. eTimer, CTU and FlexPWM run on
MOTC_CLK and SGEN on SGEN_CLK, both from MC_CGM.

INTC_0 (``intc_0``)
  Software vector mode: the handler reads ``INTC_IACKR0``, which
  acknowledges the highest request above ``INTC_CPR0`` and pushes the
  priority on the LIFO, and ends with a write of ``INTC_EOIR0``.
  Hardware vector mode (``INTC_BCR[HVEN0]``): the core acknowledges as it
  takes the external input and branches to ``IVPR | vector << 2``; the
  vector table must be 64 KB aligned. Software interrupts through
  ``INTC_SSCIR0-31``. Not modelled: the latency monitor, ``INTC_MMRC``.

PIT_0 (``pit_0``)
  Four channels, vectors 226-229, period ``LDVAL + 1`` cycles; a new
  ``LDVAL`` applies at the next reload. Chained channels
  (``TCTRL[CHN]``, channels 1-3) count the expiries of the channel
  before. The usual RTOS tick source of the NXP examples.

STM_0 (``stm_0``)
  32-bit counter with the ``CR[CPS]`` prescaler and four compare
  channels, vectors 36-39. ``CR[FRZ]`` has no effect.

SWT_0 (``swt_0``)
  Runs from reset as the chip does. A time-out resets the machine
  (``-action watchdog=...``), or with ``CR[ITR]`` raises vector 32 first
  and resets on the second consecutive time-out.

ADC_0 to ADC_3 (``adc_0`` ... ``adc_3``)
  Normal (one-shot and scan) and injected chains, software, external
  and CTU triggers, ``CDR`` with ``VALID`` and ``OVERW``, presampling,
  the 16 analog watchdogs, the DMA request, and the EOC, ER and WD
  interrupts at vectors ``496 + 4n``, ``+ 1``, ``+ 2``. The analog inputs
  are QOM properties ``input[0]`` to ``input[15]``, 12-bit codes, and
  each analog pad is also ``ain-PXn`` on ``/machine/soc`` (Table 35-1;
  a pad shared by two ADCs sets both); on the board RV1 drives
  ``adc_1`` ``input[6]``. CTU_0 drives ADC_0 and ADC_1, CTU_1 ADC_2 and
  ADC_3. The ``dma-ack`` input and ``dma-req`` output stand for eDMA,
  which is not modelled.
  Calibration and the self test end at once and pass; ``ADC_ER`` is never
  raised.

eTimer_0 to eTimer_2 (``etimer_0`` ... ``etimer_2``)
  Six channels each: the counting modes, compare with the ``CMPLDn``
  preloads, the output modes onto the ETC pads through SIUL2 (``OEN``
  0 leaves the pad to the pull), capture with the two FIFOs, cascading,
  ``MSTR``/``COFRC``/``COINIT``, and the channel interrupts at 611-616,
  622-627 and 633-638 (eTimer_0's watchdog vector 619 is wired but the
  watchdog is not modelled). Channel 2 of eTimer_0 and eTimer_1 triggers
  CTU_0, channels 2 and 5 of eTimer_2 trigger CTU_1. Not modelled: the
  watchdog, redundant channel checks, ``OUTMODE`` 15 and DMA.

CTU_0 and CTU_1 (``ctu_0``, ``ctu_1``)
  The trigger generator in triggered and sequential mode from the
  FlexPWM reload and ``OUT_TRIG0/1``, the eTimer channels above and the
  EXT_IN pad, the eight triggers, the command lists in single and dual
  conversion, the four result FIFOs with thresholds, and the
  double-buffered registers. Interrupts at 700-714 and 716-730. The
  ETIMERx_TRG outputs go nowhere. Not modelled: the self test, the
  reload DMA and the safety counters.

SGEN_0 (``sgen_0``)
  The registers, ``LDOS``, the error flags and vector 732. There is no
  waveform: the I/O frequency and amplitude are read-only QOM properties
  ``iofreq`` and ``amplitude-mv``.

FCCU (``fccu``)
  NORMAL, CONFIG, ALARM and FAULT with the ``CTRLK``/``NCFK`` keys, the
  operations of ``CTRL[OPR]``, the configuration time-out, the NCF
  status, the fake faults of ``NCFF``, the alarm time-out, and the alarm
  and configuration time-out interrupts (vectors 488 and 489). The 75 NCF
  inputs are GPIO inputs ``ncf[0-74]``; MEMU, STCU2 and XBIC_0/1 drive
  theirs, and a SIL harness can assert any of them (``fccu:ncf:N``,
  :doc:`e200-sil`). EOUT drives the FCCU_F0 and FCCU_F1 nets (dual-rail,
  time switching, bistable and the test modes), which J171 takes to the
  SBC. A reset reaction (short or long functional reset, chosen per NCF
  in ``NCFS_CFG``) resets the machine. On the chip an SWT_0 reset is
  NCF[14] with a reset reaction; here SWT_0 is not yet wired to the
  FCCU and resets the machine itself (``-action watchdog``), so NCF[14]
  is raised only by a harness or ``NCFF``. Clocked at
  16 MHz (IRCOSC). Not modelled: the NMI to the core, high impedance on
  EOUT (driven low), the glitch filter, slow switching.

MEMU (``memu``), EIM (``eim``)
  The system RAM, peripheral RAM and flash reporting tables, their
  overflow flags, and NCF[15-23]. RAM and flash ECC are not modelled, so
  errors come only from EIM: enabling an EIM channel that flips bits
  reports one error against peripheral RAM at once (one bit correctable,
  more uncorrectable), instead of on the next access.

STCU2 (``stcu2``)
  The keys and registers. Self-test passes at once: there are no gates or
  RAM cells in QEMU that LBIST or MBIST could find faulty, so every
  signature matches, as on a good chip. The results of the startup test
  read as passed out of reset; a shutdown test run by ``RUNSW`` ends at
  once, passed. The reset at the end of a shutdown test is not wired.

CRC_0 (``crc``)
  Three contexts, CRC-CCITT, CRC-32 and CRC-8, the input and output swaps
  and the output inversion, bit-exact, fed 8, 16 or 32 bits at a time.

SMPU_0 (``smpu_0``)
  Region descriptors and per-master rights, enforced on the core's
  accesses (qtest's included): a refused access sets ``CESR0[MERR]``,
  ``EAR``/``EDR`` and gives a bus error, which the e200 model does not yet
  turn into a machine check (a load reads 0, a store is dropped). The
  loader and the boot search are not checked.

XBIC_0, XBIC_1 (``xbic_0``, ``xbic_1``)
  Registers; the crossbar never corrupts a transfer, so only the error
  injection of ``EIR`` reports an error, to NCF[38] and NCF[59].

Also modelled: SIUL2 (GPIO, pad muxing, external interrupts), LINFlexD_0
and LINFlexD_1, FlexCAN_0 to FlexCAN_2, DSPI_0 to DSPI_3, FlexPWM_0 and
FlexPWM_1 (with ``OUT_TRIG0/1`` to the CTUs), and SSCM's boot search.

Supplies and jumpers
--------------------

``ext-12v=on|off``
  12 V at the barrel jack, which feeds the SBC and so its CAN and LIN
  transceivers. On by default.

``jumpers=J174=3-5+4-6,J29=fitted``
  Jumper positions other than the schematic's defaults. The jumpers are
  those of the netlist: J174 and J175 (MCU to the SBC, or to the headers),
  J176, J178 and J180 (MCU to the FlexRay transceivers, or to the
  headers), the level translator enables J21, J23, J25, J27, J29 (a shunt
  turns the translator off) and their supply selectors J20, J22, J24,
  J179, J28, the header supplies J31 and J39, J171, and the board supply
  selectors J43, J44 and J45.

J43, J44 and J45 are drawn on 1-2 with pin 1 on the USB regulators and
pin 3 on the SBC, while the note beside them says that 1-2 is the SBC.
Which supply the board uses by default is therefore unresolved; the model
keeps the drawing, and refuses J45 at 2-3 without 12 V, since the MCU
would have no supply.

Signals for a harness
---------------------

With ``sil=<chardev>`` a harness drives and watches the board's nets
(:doc:`e200-sil`): the connector pins below by name (``J1-2``), the nets
by label (``net:LED_RED``), the parts (``part:SW1``, ``part:RV1``,
``led:D7-red``), and the pads to watch (``pad:PC11``).

Fidelity limits
---------------

Beyond those of :doc:`e200-sil`:

- The SBC is its routes, its 12 V supply and the idle level of its
  receivers. Its watchdog, its SPI registers (PC4 to PC7), its fail-safe
  outputs and its CAN and LIN modes are not modelled; its data sheet is
  not among the reference documents.
- The FlexRay transceivers are routes only; FLEXRAY_0 is not modelled.
- The OpenSDA bridge always has its USB supply.
- The level translators' 5 V option (J20 and the others at 2-3) changes
  nothing in the model.

Unresolved
----------

- Rev. B of the board (no schematic).
- The default supply of J43 to J45 (the schematic disagrees with itself).
- Pins 3 and 4 of P111, which the schematic does not show legibly.
- Numbers and bits not yet checked against MPC5744PRM in this tree: the
  vectors of SWT_0 (32), STM_0 (36-39) and ADC_0, ADC_2, ADC_3; the ADC's
  ``CWSELR`` field order, ``PSCR[PREVAL0]`` encoding and ``MCR[EDGE]``
  polarity; and, in INTC hardware vector mode, whether vectors 0-47
  really share offsets with the fixed exception entries 0x00-0xBF.
- Pads that the netlist does not place on any net (PB4, PB5, and every
  pad that the 144 LQFP does not bond out) are on no net of the model.

Connector pins
--------------

.. include:: devkit-mpc5744p-pins.rst.inc
