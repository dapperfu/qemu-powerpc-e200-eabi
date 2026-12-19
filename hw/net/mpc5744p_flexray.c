/*
 * MPC5744P FlexRay communication controller (FLEXRAY_0)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst).
 *
 * Reference: MPC5744PRM Rev. 6 chapter 50 (the CC, FlexRay protocol 2.1
 * Rev A, channels A and B, 64 message buffers) and section 7.10.4 (its
 * interrupts). The registers are 16 bits wide and big-endian.
 *
 * Modelled:
 *   - the register file with its reset values and write masks; MCR[MEN]
 *     leaves the disabled mode and clears the message buffer registers
 *     (CHI LRAM initialisation, 50.8.2.3); the PCRs are written in
 *     POC:config only;
 *   - the message buffers in system memory (50.7.4, FR_MCR[FAM] = 0 and
 *     1): the header of the physical buffer i is 8 bytes at SYMBADR + 8i
 *     (frame header, then slot status at +6), its data at SYMBADR +
 *     MBDOR[i]; all accesses go through address_space_memory, big-endian;
 *   - the protocol commands of POCR[POCCMD] (50.8.6) and the POC state in
 *     PSR0: default config, config, ready, startup, normal active, halt.
 *     A command the state does not allow sets PIFR1[IPC_IF]. Commands are
 *     taken at once, so POCR[BSY] reads 0. CONFIG_COMPLETE with a zero
 *     listen time-out (PCR14/15) sets PIFR0[ILCF_IF] and halts;
 *   - startup, simplified: RUN starts the schedule at cycle 0. A node
 *     that may coldstart (ALLOW_COLDSTART, PCR11 key_slot_used_for_startup
 *     and coldstart attempts left) sends a startup null frame, or its key
 *     slot buffer, in the key slot (PCR18) of every cycle. When a valid
 *     sync and startup frame of another node is received, the node goes
 *     to POC:normal active at the end of that cycle, PSR1[CSP] telling
 *     whether it was leading. The protocol does not let a coldstart node
 *     start a cluster alone, and the RM has no single-node allowance: a
 *     lone coldstarter fails each attempt after five cycles (PSR1[CSAA],
 *     REMCSAT counting down, PIFR0[CSA_IF] when none is left), unless the
 *     "coldstart-alone" property is set, an e200 fork convenience with
 *     which it reaches POC:normal active on the leading path alone;
 *   - the communication cycle in QEMU_CLOCK_VIRTUAL: the macrotick is
 *     pMicroPerCycle (PCR22/23) microticks of pdMicrotick (25 ns, 50 ns
 *     at 2.5 Mbit/s, Table 50-55) over gMacroPerCycle (PCR10); a cycle
 *     is gNumberOfStaticSlots (PCR2) slots of gdStaticSlot (PCR0), then
 *     gNumberOfMinislots (PCR9/29) minislots of gdMinislot (PCR2/3),
 *     then the rest of gMacroPerCycle. MTCTR, CYCTR, SLTCTAR and SLTCTBR
 *     follow the clock; PIFR0[CYS_IF] is set at each cycle start;
 *   - the static segment: at the end of each slot the buffer search of
 *     50.7.7 by frame ID, cycle counter filter (MBCCFR CCFE, CCFMSK,
 *     CCFVAL) and channel assignment. A committed transmit buffer goes on
 *     the wire (gPayloadLengthStatic words, PCR19), one that is assigned
 *     but not ready sends a null frame. Event mode clears CMT, state mode
 *     sets DVAL. Receive buffers get the frame header, data (no more than
 *     MBDSR allows) and slot status, DUP, DVAL and MBIF as in Table 50-49;
 *     a locked one loses the frame (CHIERFR FRLA_EF/FRLB_EF);
 *   - the dynamic segment, basic: at its end the committed transmit
 *     buffers with frame IDs in it go out in frame ID order (channel A
 *     only for buffers on both channels, Table 50-17), then the frames of
 *     other nodes there are received; LDTXSLAR/LDTXSLBR;
 *   - receive FIFOs A and B (50.7.9): a valid non-null frame no buffer
 *     takes goes to the FIFO of its channel unless the frame ID rejection
 *     filter (RFFIDRFVR/RFFIDRFMR) rejects it; RFFLPCR fill levels and pop
 *     counts, FUM = 0 pops through GIFER[FAFAIF/FAFBIF], the watermark
 *     sets FAFAIF/FAFBIF, a full FIFO sets FOVA_EF/FOVB_EF;
 *   - received frames with injected errors set the syntax error bits of
 *     the slot status, PSR3 and the channel status error counters
 *     (CASERCR, CBSERCR). A CRC error is a decoding error, which the
 *     protocol reports as vSS!SyntaxError, so the two cannot be told
 *     apart, as on a real node;
 *   - the interrupt flags and enables: GIFER, PIFR0/1 with PIER0/1,
 *     CHIERFR, MBCCSRn MBIF/MBIE, MBIVEC, CIFR.
 *
 * Interrupt outputs, in this order (INTC vectors 453-462): LRNEIF|DRNEIF,
 * LRCEIF|DRCEIF (no ECC is modelled: always low), FNEAIF, FNEBIF (FIFO A
 * or B not empty), WUPIF, PRIF, CHIF, TBIF, RBIF and MIF, each with its
 * enable in GIFER.
 *
 * The bus: with "flexraybus" linked to a flexray-bus the CC sends its
 * frames there and takes those of other nodes when its schedule reaches
 * their slot (include/net/flexray_emu.h). Without one it runs its own
 * schedule and receives nothing. Frames are whole; there are no bits,
 * symbols or clock synchronisation.
 *
 * Not modelled (LOG_UNIMP where the guest asks for them): the wakeup
 * symbol (WAKEUP completes at once with PSR0 WAKEUPSTATUS TRANSMITTED
 * and sends nothing), CAS and MTS symbols, the symbol window, clock
 * synchronisation (rate and offset correction, sync frame tables,
 * external correction), POC:normal passive and the error modes, receive
 * shadow buffers (frames are written into the buffer's own header and
 * data), the FIFO message ID and range filters and periodic timer, the
 * timers TI1 and TI2, slot status monitoring (SSR, SSCR), network
 * management vectors, strobe signals, the PE DRAM and ECC, the system bus
 * time-out, single channel mode details (CHA/CHB select the channels
 * directly).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qapi/error.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "hw/net/mpc5744p_flexray.h"
#include "migration/vmstate.h"
#include "system/address-spaces.h"
#include "system/dma.h"

#define R(off)          ((off) / 2)

#define A_MVR           0x00
#define A_MCR           0x02
#define A_SYMBADHR      0x04
#define A_SYMBADLR      0x06
#define A_STBSCR        0x08
#define A_MBDSR         0x0C
#define A_MBSSUTR       0x0E
#define A_PEDRAR        0x10
#define A_PEDRDR        0x12
#define A_POCR          0x14
#define A_GIFER         0x16
#define A_PIFR0         0x18
#define A_PIFR1         0x1A
#define A_PIER0         0x1C
#define A_PIER1         0x1E
#define A_CHIERFR       0x20
#define A_MBIVEC        0x22
#define A_CASERCR       0x24
#define A_CBSERCR       0x26
#define A_PSR0          0x28
#define A_PSR1          0x2A
#define A_PSR2          0x2C
#define A_PSR3          0x2E
#define A_MTCTR         0x30
#define A_CYCTR         0x32
#define A_SLTCTAR       0x34
#define A_SLTCTBR       0x36
#define A_RTCORVR       0x38
#define A_OFCORVR       0x3A
#define A_CIFR          0x3C
#define A_SYMATOR       0x3E
#define A_SFCNTR        0x40
#define A_SFTOR         0x42
#define A_SFTCCSR       0x44
#define A_SFIDRFR       0x46
#define A_SFIDAFVR      0x48
#define A_SFIDAFMR      0x4A
#define A_NMVR0         0x4C
#define A_NMVLR         0x58
#define A_TICCR         0x5A
#define A_TI1CYSR       0x5C
#define A_TI1MTOR       0x5E
#define A_TI2CR0        0x60
#define A_TI2CR1        0x62
#define A_SSSR          0x64
#define A_SSCCR         0x66
#define A_SSR0          0x68
#define A_SSCR0         0x78
#define A_MTSACFR       0x80
#define A_MTSBCFR       0x82
#define A_RSBIR         0x84
#define A_RFWMSR        0x86
#define A_RFSIR         0x88
#define A_RFDSR         0x8A
#define A_RFARIR        0x8C
#define A_RFBRIR        0x8E
#define A_RFMIDAFVR     0x90
#define A_RFMIDAFMR     0x92
#define A_RFFIDRFVR     0x94
#define A_RFFIDRFMR     0x96
#define A_RFRFCFR       0x98
#define A_RFRFCTR       0x9A
#define A_LDTXSLAR      0x9C
#define A_LDTXSLBR      0x9E
#define A_PCR(n)        (0xA0 + 2 * (n))
#define A_PEOER         0xE2
#define A_RFSDOR        0xE6
#define A_RFSYMBADHR    0xE8
#define A_RFSYMBADLR    0xEA
#define A_RFPTR         0xEC
#define A_RFFLPCR       0xEE
#define A_EEIFER        0xF0
#define A_EERICR        0xF2
#define A_EERAR         0xF4
#define A_EERDR         0xF6
#define A_EERCR         0xF8
#define A_EEIAR         0xFA
#define A_EEIDR         0xFC
#define A_EEICR         0xFE

#define A_MB_BASE       0x800
#define A_MB_END        (A_MB_BASE + 8 * MPC5744P_FLEXRAY_NUM_MB)
#define A_MBDOR_BASE    0x1000
#define A_MBDOR_END     (A_MBDOR_BASE + 2 * MPC5744P_FLEXRAY_NUM_MBDOR)
#define A_LEETR_BASE    0x1090
#define A_LEETR_END     (A_LEETR_BASE + 2 * 6)

/* MCR */
#define MCR_MEN         0x8000
#define MCR_SCM         0x2000
#define MCR_CHB         0x1000
#define MCR_CHA         0x0800
#define MCR_FAM         0x0040
#define MCR_FUM         0x0080
#define MCR_BITRATE(v)  (((v) >> 1) & 7)
#define MCR_WMASK       0xFEDE

/* POCR */
#define POCR_WME        0x8000
#define POCR_EXT_CORR   0x0F00
#define POCR_WMC        0x0080
#define POCR_POCCMD     0x000F

enum {
    CMD_ALLOW_COLDSTART,
    CMD_ALL_SLOTS,
    CMD_CONFIG,
    CMD_FREEZE,
    CMD_READY,
    CMD_RUN,
    CMD_DEFAULT_CONFIG,
    CMD_HALT,
    CMD_WAKEUP,
};

/* PSR0 PROTSTATE */
enum {
    POC_DEFAULT_CONFIG,
    POC_CONFIG,
    POC_WAKEUP,
    POC_READY,
    POC_NORMAL_PASSIVE,
    POC_NORMAL_ACTIVE,
    POC_HALT,
    POC_STARTUP,
};

/* PSR0 STARTUPSTATE */
#define SS_COLDSTART_COLLISION  0x2
#define SS_COLDSTART_LISTEN     0x3
#define SS_INTEGRATION_LISTEN   0x5
#define SS_COLDSTART_CONSIST    0xA
#define SS_INTEGRATION_CS_CHECK 0xD
#define SS_COLDSTART_GAP        0xE

#define SLOTMODE_SINGLE         0
#define SLOTMODE_ALL            2
#define WAKEUP_TRANSMITTED      6

/* GIFER */
#define GIFER_MIF       0x8000
#define GIFER_PRIF      0x4000
#define GIFER_CHIF      0x2000
#define GIFER_WUPIF     0x1000
#define GIFER_FAFBIF    0x0800
#define GIFER_FAFAIF    0x0400
#define GIFER_RBIF      0x0200
#define GIFER_TBIF      0x0100
#define GIFER_MIE       0x0080
#define GIFER_PRIE      0x0040
#define GIFER_CHIE      0x0020
#define GIFER_WUPIE     0x0010
#define GIFER_FAFBIE    0x0008
#define GIFER_FAFAIE    0x0004
#define GIFER_RBIE      0x0002
#define GIFER_TBIE      0x0001
#define GIFER_W1C       (GIFER_WUPIF | GIFER_FAFBIF | GIFER_FAFAIF)

/* PIFR0 / PIFR1 */
#define PIFR0_ILCF_IF   0x2000
#define PIFR0_CSA_IF    0x1000
#define PIFR0_CYS_IF    0x0001
#define PIFR1_IPC_IF    0x4000
#define PIFR1_PSC_IF    0x1000

/* CHIERFR */
#define CHIERFR_FRLB_EF 0x8000
#define CHIERFR_FRLA_EF 0x4000
#define CHIERFR_FOVB_EF 0x1000
#define CHIERFR_FOVA_EF 0x0800

/* PSR1 */
#define PSR1_CSAA       0x8000
#define PSR1_CSP        0x4000
#define PSR1_REMCSAT    0x1F00
#define PSR1_HHR        0x0040
#define PSR1_FRZ        0x0020

/* PSR3, channel A in the low byte, B in the high byte */
#define PSR3_AVF        0x01
#define PSR3_ASE        0x02
#define PSR3_ACE        0x04

/* MBCCSRn */
#define MBCCSR_MTD      0x1000
#define MBCCSR_CMT      0x0800
#define MBCCSR_EDT      0x0400
#define MBCCSR_LCKT     0x0200
#define MBCCSR_MBIE     0x0100
#define MBCCSR_DUP      0x0010
#define MBCCSR_DVAL     0x0008
#define MBCCSR_EDS      0x0004
#define MBCCSR_LCKS     0x0002
#define MBCCSR_MBIF     0x0001

/* MBCCFRn */
#define MBCCFR_MTM      0x8000
#define MBCCFR_CHA      0x4000
#define MBCCFR_CHB      0x2000
#define MBCCFR_CCFE     0x1000

/* Frame header words in system memory (Tables 50-18 to 50-20) */
#define FH_PPI          0x4000
#define FH_NUF          0x2000
#define FH_SYF          0x1000
#define FH_SUF          0x0800
#define FH_FID          0x07FF
#define FH_CYCCNT_SHIFT 8
#define FH_PLDLEN       0x007F
#define FH_HDCRC        0x07FF

/*
 * Slot status (Tables 50-25 to 50-33): one byte per channel, B high,
 * A low; CH (receive) and TCB share bit 8, TCA is bit 0
 */
#define SS_VF           0x80
#define SS_SY           0x40
#define SS_NF           0x20
#define SS_SU           0x10
#define SS_SE           0x08
#define SS_CE           0x04
#define SS_BV           0x02
#define SS_CH           0x0100
#define SS_TCB          0x0100
#define SS_TCA          0x0001

/* timer events after the static slots */
#define EV_DYNAMIC      0xFFFE
#define EV_CYCLE_END    0xFFFF

/* Register flags */
#define RF_VALID        0x01
#define RF_PCR          0x02    /* written in POC:config only */
#define RF_UNIMP        0x04    /* stored, function not modelled */

typedef struct FRRegInfo {
    const char *name;
    uint16_t reset;
    uint16_t wmask;
    uint16_t w1c;
    uint8_t flags;
} FRRegInfo;

#define REG(a, n, rst, wm, wc, f) \
    [R(a)] = { .name = n, .reset = rst, .wmask = wm, .w1c = wc, \
               .flags = RF_VALID | (f) }

static const FRRegInfo fr_regs[0x80] = {
    REG(A_MVR,       "MVR",       0xA468, 0, 0, 0),
    REG(A_MCR,       "MCR",       0, MCR_WMASK, 0, 0),
    REG(A_SYMBADHR,  "SYMBADHR",  0, 0xFFFF, 0, 0),
    REG(A_SYMBADLR,  "SYMBADLR",  0, 0xFFF0, 0, 0),
    REG(A_STBSCR,    "STBSCR",    0, 0x0F13, 0, RF_UNIMP),
    REG(A_MBDSR,     "MBDSR",     0, 0x7F7F, 0, 0),
    REG(A_MBSSUTR,   "MBSSUTR",   0x3F3F, 0x3F3F, 0, 0),
    REG(A_PEDRAR,    "PEDRAR",    0, 0xFFFE, 0, RF_UNIMP),
    REG(A_PEDRDR,    "PEDRDR",    0, 0xFFFF, 0, RF_UNIMP),
    REG(A_POCR,      "POCR",      0, 0, 0, 0),
    REG(A_GIFER,     "GIFER",     0, 0x00FF, GIFER_W1C, 0),
    REG(A_PIFR0,     "PIFR0",     0, 0, 0xFFFF, 0),
    REG(A_PIFR1,     "PIFR1",     0, 0, 0xF030, 0),
    REG(A_PIER0,     "PIER0",     0, 0xFFFF, 0, 0),
    REG(A_PIER1,     "PIER1",     0, 0xF030, 0, 0),
    REG(A_CHIERFR,   "CHIERFR",   0, 0, 0xFFFF, 0),
    REG(A_MBIVEC,    "MBIVEC",    0, 0, 0, 0),
    REG(A_CASERCR,   "CASERCR",   0, 0, 0, 0),
    REG(A_CBSERCR,   "CBSERCR",   0, 0, 0, 0),
    REG(A_PSR0,      "PSR0",      0, 0, 0, 0),
    REG(A_PSR1,      "PSR1",      0, 0, PSR1_CSAA, 0),
    REG(A_PSR2,      "PSR2",      0, 0, 0, 0),
    REG(A_PSR3,      "PSR3",      0, 0, 0x3F3F, 0),
    REG(A_MTCTR,     "MTCTR",     0, 0, 0, 0),
    REG(A_CYCTR,     "CYCTR",     0, 0, 0, 0),
    REG(A_SLTCTAR,   "SLTCTAR",   0, 0, 0, 0),
    REG(A_SLTCTBR,   "SLTCTBR",   0, 0, 0, 0),
    REG(A_RTCORVR,   "RTCORVR",   0, 0, 0, 0),
    REG(A_OFCORVR,   "OFCORVR",   0, 0, 0, 0),
    REG(A_CIFR,      "CIFR",      0, 0, 0, 0),
    REG(A_SYMATOR,   "SYMATOR",   0x0006, 0x00FF, 0, 0),
    REG(A_SFCNTR,    "SFCNTR",    0, 0, 0, 0),
    REG(A_SFTOR,     "SFTOR",     0, 0xFFFE, 0, RF_UNIMP),
    REG(A_SFTCCSR,   "SFTCCSR",   0, 0x00F3, 0, RF_UNIMP),
    REG(A_SFIDRFR,   "SFIDRFR",   0, 0x03FF, 0, RF_UNIMP),
    REG(A_SFIDAFVR,  "SFIDAFVR",  0, 0x03FF, 0, RF_UNIMP),
    REG(A_SFIDAFMR,  "SFIDAFMR",  0, 0x03FF, 0, RF_UNIMP),
    REG(A_NMVR0,     "NMVR0",     0, 0, 0, 0),
    REG(A_NMVR0 + 2, "NMVR1",     0, 0, 0, 0),
    REG(A_NMVR0 + 4, "NMVR2",     0, 0, 0, 0),
    REG(A_NMVR0 + 6, "NMVR3",     0, 0, 0, 0),
    REG(A_NMVR0 + 8, "NMVR4",     0, 0, 0, 0),
    REG(A_NMVR0 + 10, "NMVR5",    0, 0, 0, 0),
    REG(A_NMVLR,     "NMVLR",     0, 0x000F, 0, RF_UNIMP),
    REG(A_TICCR,     "TICCR",     0, 0xFFFF, 0, RF_UNIMP),
    REG(A_TI1CYSR,   "TI1CYSR",   0, 0x3F3F, 0, RF_UNIMP),
    REG(A_TI1MTOR,   "TI1MTOR",   0, 0x3FFF, 0, RF_UNIMP),
    REG(A_TI2CR0,    "TI2CR0",    0, 0xFFFF, 0, RF_UNIMP),
    REG(A_TI2CR1,    "TI2CR1",    0, 0xFFFF, 0, RF_UNIMP),
    REG(A_SSSR,      "SSSR",      0, 0xFFFF, 0, RF_UNIMP),
    REG(A_SSCCR,     "SSCCR",     0, 0xFFFF, 0, RF_UNIMP),
    REG(A_SSR0,      "SSR0",      0, 0, 0, 0),
    REG(A_SSR0 + 2,  "SSR1",      0, 0, 0, 0),
    REG(A_SSR0 + 4,  "SSR2",      0, 0, 0, 0),
    REG(A_SSR0 + 6,  "SSR3",      0, 0, 0, 0),
    REG(A_SSR0 + 8,  "SSR4",      0, 0, 0, 0),
    REG(A_SSR0 + 10, "SSR5",      0, 0, 0, 0),
    REG(A_SSR0 + 12, "SSR6",      0, 0, 0, 0),
    REG(A_SSR0 + 14, "SSR7",      0, 0, 0, 0),
    REG(A_SSCR0,     "SSCR0",     0, 0, 0, 0),
    REG(A_SSCR0 + 2, "SSCR1",     0, 0, 0, 0),
    REG(A_SSCR0 + 4, "SSCR2",     0, 0, 0, 0),
    REG(A_SSCR0 + 6, "SSCR3",     0, 0, 0, 0),
    REG(A_MTSACFR,   "MTSACFR",   0, 0xBF3F, 0, RF_UNIMP),
    REG(A_MTSBCFR,   "MTSBCFR",   0, 0xBF3F, 0, RF_UNIMP),
    REG(A_RSBIR,     "RSBIR",     0, 0xB0FF, 0, 0),
    REG(A_RFWMSR,    "RFWMSR",    0, 0, 0, 0),
    REG(A_RFSIR,     "RFSIR",     0, 0, 0, 0),
    REG(A_RFDSR,     "RFDSR",     0, 0, 0, 0),
    REG(A_RFARIR,    "RFARIR",    0, 0, 0, 0),
    REG(A_RFBRIR,    "RFBRIR",    0, 0, 0, 0),
    REG(A_RFMIDAFVR, "RFMIDAFVR", 0, 0, 0, 0),
    REG(A_RFMIDAFMR, "RFMIDAFMR", 0, 0, 0, 0),
    REG(A_RFFIDRFVR, "RFFIDRFVR", 0, 0, 0, 0),
    REG(A_RFFIDRFMR, "RFFIDRFMR", 0, 0, 0, 0),
    REG(A_RFRFCFR,   "RFRFCFR",   0, 0, 0, 0),
    REG(A_RFRFCTR,   "RFRFCTR",   0, 0, 0, 0),
    REG(A_LDTXSLAR,  "LDTXSLAR",  0, 0, 0, 0),
    REG(A_LDTXSLBR,  "LDTXSLBR",  0, 0, 0, 0),
    REG(A_PCR(0),  "PCR0",  0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(1),  "PCR1",  0, 0x3FFF, 0, RF_PCR),
    REG(A_PCR(2),  "PCR2",  0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(3),  "PCR3",  0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(4),  "PCR4",  0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(5),  "PCR5",  0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(6),  "PCR6",  0, 0x7FFF, 0, RF_PCR),
    REG(A_PCR(7),  "PCR7",  0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(8),  "PCR8",  0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(9),  "PCR9",  0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(10), "PCR10", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(11), "PCR11", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(12), "PCR12", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(13), "PCR13", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(14), "PCR14", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(15), "PCR15", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(16), "PCR16", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(17), "PCR17", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(18), "PCR18", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(19), "PCR19", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(20), "PCR20", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(21), "PCR21", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(22), "PCR22", 0, 0x7FFF, 0, RF_PCR),
    REG(A_PCR(23), "PCR23", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(24), "PCR24", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(25), "PCR25", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(26), "PCR26", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(27), "PCR27", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(28), "PCR28", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(29), "PCR29", 0, 0xFFFF, 0, RF_PCR),
    REG(A_PCR(30), "PCR30", 0, 0x000F, 0, RF_PCR),
    REG(A_PEOER,     "PEOER",     0, 0x0007, 0, RF_UNIMP),
    REG(A_RFSDOR,    "RFSDOR",    0, 0, 0, 0),
    REG(A_RFSYMBADHR, "RFSYMBADHR", 0, 0xFFFF, 0, 0),
    REG(A_RFSYMBADLR, "RFSYMBADLR", 0, 0xFFF0, 0, 0),
    REG(A_RFPTR,     "RFPTR",     0, 0x3FFF, 0, RF_UNIMP),
    REG(A_RFFLPCR,   "RFFLPCR",   0, 0, 0, 0),
    REG(A_EEIFER,    "EEIFER",    0, 0x000F, 0xF000, RF_UNIMP),
    REG(A_EERICR,    "EERICR",    0, 0x0333, 0, RF_UNIMP),
    REG(A_EERAR,     "EERAR",     0x7000, 0, 0, 0),
    REG(A_EERDR,     "EERDR",     0, 0, 0, 0),
    REG(A_EERCR,     "EERCR",     0, 0, 0, 0),
    REG(A_EEIAR,     "EEIAR",     0, 0xFFFF, 0, RF_UNIMP),
    REG(A_EEIDR,     "EEIDR",     0, 0xFFFF, 0, RF_UNIMP),
    REG(A_EEICR,     "EEICR",     0, 0x00FF, 0, RF_UNIMP),
};

static inline uint16_t fr_reg(MPC5744PFlexRayState *s, hwaddr a)
{
    return s->regs[R(a)];
}

/* Protocol parameters (Table 50-13) */

static uint32_t fr_macro_per_cycle(MPC5744PFlexRayState *s)
{
    uint32_t v = fr_reg(s, A_PCR(10)) & 0x3FFF;

    return v ? v : 5000;
}

static uint32_t fr_static_slot_len(MPC5744PFlexRayState *s)
{
    uint32_t v = fr_reg(s, A_PCR(0)) & 0x3FF;

    return v ? v : 1;
}

static uint32_t fr_num_static(MPC5744PFlexRayState *s)
{
    return fr_reg(s, A_PCR(2)) & 0x3FF;
}

static uint32_t fr_minislot_len(MPC5744PFlexRayState *s)
{
    return (fr_reg(s, A_PCR(2)) >> 10) + ((fr_reg(s, A_PCR(3)) >> 5) & 0x1F)
           + 2;
}

static uint32_t fr_num_minislots(MPC5744PFlexRayState *s)
{
    if (!(fr_reg(s, A_PCR(9)) & 0x8000)) {
        return 0;
    }
    return (fr_reg(s, A_PCR(29)) & 0x1FFF) + 1;
}

static uint16_t fr_key_slot(MPC5744PFlexRayState *s)
{
    return fr_reg(s, A_PCR(18)) & 0x3FF;
}

static bool fr_key_startup(MPC5744PFlexRayState *s)
{
    return fr_reg(s, A_PCR(11)) & 0x8000;
}

static bool fr_key_sync(MPC5744PFlexRayState *s)
{
    return fr_reg(s, A_PCR(11)) & 0x4000;
}

static uint8_t fr_payload_static(MPC5744PFlexRayState *s)
{
    return fr_reg(s, A_PCR(19)) & 0x7F;
}

static uint32_t fr_listen_timeout(MPC5744PFlexRayState *s)
{
    return ((fr_reg(s, A_PCR(14)) & 0x1F) << 16) | fr_reg(s, A_PCR(15));
}

/* Length of the cycle in ns */
static int64_t fr_cycle_ns(MPC5744PFlexRayState *s)
{
    static const uint32_t utick_ps[8] = {
        25000, 25000, 50000, 25000, 25000, 25000, 25000, 25000
    };
    uint64_t upc = ((fr_reg(s, A_PCR(22)) & 0xF) << 16) |
                   fr_reg(s, A_PCR(23));

    if (upc == 0) {
        return fr_macro_per_cycle(s) * 1000LL;      /* 1 us macroticks */
    }
    return upc * utick_ps[MCR_BITRATE(fr_reg(s, A_MCR))] / 1000;
}

static int64_t fr_mt_to_ns(MPC5744PFlexRayState *s, uint64_t mt)
{
    return muldiv64(mt, fr_cycle_ns(s), fr_macro_per_cycle(s));
}

/* The channels this CC drives, bit 0 for A, bit 1 for B */
static unsigned int fr_channels(MPC5744PFlexRayState *s)
{
    uint16_t mcr = fr_reg(s, A_MCR);

    return (mcr & MCR_CHA ? 1 : 0) | (mcr & MCR_CHB ? 2 : 0);
}

static unsigned int fr_mb_channels(MPC5744PFlexRayState *s, int n)
{
    return (s->mbccfr[n] & MBCCFR_CHA ? 1 : 0) |
           (s->mbccfr[n] & MBCCFR_CHB ? 2 : 0);
}

static int fr_last_mb(MPC5744PFlexRayState *s)
{
    return fr_reg(s, A_MBSSUTR) & 0x3F;
}

static bool fr_running(MPC5744PFlexRayState *s)
{
    return s->poc_state == POC_STARTUP ||
           s->poc_state == POC_NORMAL_ACTIVE ||
           s->poc_state == POC_NORMAL_PASSIVE;
}

static bool fr_normal(MPC5744PFlexRayState *s)
{
    return s->poc_state == POC_NORMAL_ACTIVE ||
           s->poc_state == POC_NORMAL_PASSIVE;
}

/* System memory */

static hwaddr fr_base(MPC5744PFlexRayState *s)
{
    return ((hwaddr)fr_reg(s, A_SYMBADHR) << 16) | fr_reg(s, A_SYMBADLR);
}

static hwaddr fr_fifo_base(MPC5744PFlexRayState *s)
{
    if (fr_reg(s, A_MCR) & MCR_FAM) {
        return ((hwaddr)fr_reg(s, A_RFSYMBADHR) << 16) |
               fr_reg(s, A_RFSYMBADLR);
    }
    return fr_base(s);
}

static uint16_t fr_ldw(hwaddr addr)
{
    return address_space_lduw_be(&address_space_memory, addr,
                                 MEMTXATTRS_UNSPECIFIED, NULL);
}

static void fr_stw(hwaddr addr, uint16_t val)
{
    address_space_stw_be(&address_space_memory, addr, val,
                         MEMTXATTRS_UNSPECIFIED, NULL);
}

/* Interrupts */

static bool fr_mbif(MPC5744PFlexRayState *s, bool tx, bool enabled_only)
{
    int n;

    for (n = 0; n < MPC5744P_FLEXRAY_NUM_MB; n++) {
        uint16_t c = s->mbccsr[n];

        if (!!(c & MBCCSR_MTD) == tx && (c & MBCCSR_MBIF) &&
            (!enabled_only || (c & MBCCSR_MBIE))) {
            return true;
        }
    }
    return false;
}

static int fr_mbivec(MPC5744PFlexRayState *s, bool tx)
{
    int n;

    for (n = 0; n < MPC5744P_FLEXRAY_NUM_MB; n++) {
        uint16_t c = s->mbccsr[n];

        if (!!(c & MBCCSR_MTD) == tx &&
            (c & (MBCCSR_MBIF | MBCCSR_MBIE)) ==
            (MBCCSR_MBIF | MBCCSR_MBIE)) {
            return n;
        }
    }
    return 0;
}

static uint16_t fr_gifer(MPC5744PFlexRayState *s)
{
    uint16_t g = fr_reg(s, A_GIFER) & (GIFER_W1C | 0x00FF);
    bool prif = (fr_reg(s, A_PIFR0) & fr_reg(s, A_PIER0)) ||
                (fr_reg(s, A_PIFR1) & fr_reg(s, A_PIER1));
    bool chif = fr_reg(s, A_CHIERFR) && (g & GIFER_CHIE);

    if (prif) {
        g |= GIFER_PRIF;
    }
    if (chif) {
        g |= GIFER_CHIF;
    }
    if (fr_mbif(s, false, true)) {
        g |= GIFER_RBIF;
    }
    if (fr_mbif(s, true, true)) {
        g |= GIFER_TBIF;
    }
    if (((g & GIFER_PRIF) && (g & GIFER_PRIE)) ||
        (g & GIFER_CHIF) ||
        ((g & GIFER_WUPIF) && (g & GIFER_WUPIE)) ||
        ((g & GIFER_FAFBIF) && (g & GIFER_FAFBIE)) ||
        ((g & GIFER_FAFAIF) && (g & GIFER_FAFAIE)) ||
        ((g & GIFER_RBIF) && (g & GIFER_RBIE)) ||
        ((g & GIFER_TBIF) && (g & GIFER_TBIE))) {
        g |= GIFER_MIF;
    }
    return g;
}

static uint16_t fr_cifr(MPC5744PFlexRayState *s)
{
    uint16_t g = fr_reg(s, A_GIFER);
    uint16_t c = 0;

    if (fr_reg(s, A_PIFR0) || fr_reg(s, A_PIFR1)) {
        c |= 0x40;
    }
    if (fr_reg(s, A_CHIERFR)) {
        c |= 0x20;
    }
    c |= (g & GIFER_W1C) >> 8;
    if (fr_mbif(s, false, false)) {
        c |= 0x02;
    }
    if (fr_mbif(s, true, false)) {
        c |= 0x01;
    }
    if (c) {
        c |= 0x80;
    }
    return c;
}

static void fr_update_irq(MPC5744PFlexRayState *s)
{
    uint16_t g = fr_gifer(s);

    qemu_set_irq(s->irq[MPC5744P_FLEXRAY_IRQ_NCERR], 0);
    qemu_set_irq(s->irq[MPC5744P_FLEXRAY_IRQ_CERR], 0);
    qemu_set_irq(s->irq[MPC5744P_FLEXRAY_IRQ_FNEA], s->fifo[0].fill > 0);
    qemu_set_irq(s->irq[MPC5744P_FLEXRAY_IRQ_FNEB], s->fifo[1].fill > 0);
    qemu_set_irq(s->irq[MPC5744P_FLEXRAY_IRQ_WUP],
                 (g & GIFER_WUPIF) && (g & GIFER_WUPIE));
    qemu_set_irq(s->irq[MPC5744P_FLEXRAY_IRQ_PRI],
                 (g & GIFER_PRIF) && (g & GIFER_PRIE));
    qemu_set_irq(s->irq[MPC5744P_FLEXRAY_IRQ_CHI], !!(g & GIFER_CHIF));
    qemu_set_irq(s->irq[MPC5744P_FLEXRAY_IRQ_TB],
                 (g & GIFER_TBIF) && (g & GIFER_TBIE));
    qemu_set_irq(s->irq[MPC5744P_FLEXRAY_IRQ_RB],
                 (g & GIFER_RBIF) && (g & GIFER_RBIE));
    qemu_set_irq(s->irq[MPC5744P_FLEXRAY_IRQ_MI],
                 (g & GIFER_MIF) && (g & GIFER_MIE));
}

/* POC state */

static void fr_set_state(MPC5744PFlexRayState *s, uint8_t state)
{
    if (s->poc_state != state) {
        s->poc_state = state;
        s->regs[R(A_PIFR1)] |= PIFR1_PSC_IF;
    }
    if (!fr_running(s)) {
        timer_del(s->timer);
    }
}

static unsigned int fr_remaining_coldstarts(MPC5744PFlexRayState *s)
{
    return (fr_reg(s, A_PSR1) & PSR1_REMCSAT) >> 8;
}

static bool fr_coldstarter(MPC5744PFlexRayState *s)
{
    return s->coldstart_allowed && fr_key_startup(s) &&
           fr_remaining_coldstarts(s) > 0;
}

/* The communication cycle */

static int64_t fr_event_ns(MPC5744PFlexRayState *s, uint16_t ev)
{
    uint64_t stat = (uint64_t)fr_num_static(s) * fr_static_slot_len(s);
    uint64_t dyn = (uint64_t)fr_num_minislots(s) * fr_minislot_len(s);
    uint64_t mt;

    if (ev == EV_CYCLE_END) {
        mt = MAX(fr_macro_per_cycle(s), stat + dyn);
    } else if (ev == EV_DYNAMIC) {
        mt = stat + dyn;
    } else {
        mt = (uint64_t)ev * fr_static_slot_len(s);
    }
    return s->cycle_start_ns + fr_mt_to_ns(s, mt);
}

static void fr_arm(MPC5744PFlexRayState *s)
{
    timer_mod(s->timer, fr_event_ns(s, s->next_slot));
}

static void fr_cycle_begin(MPC5744PFlexRayState *s, int64_t start)
{
    s->cycle_start_ns = start;
    if (fr_num_static(s)) {
        s->next_slot = 1;
    } else if (fr_num_minislots(s)) {
        s->next_slot = EV_DYNAMIC;
    } else {
        s->next_slot = EV_CYCLE_END;
    }
    fr_arm(s);
}

static bool fr_ccf_match(MPC5744PFlexRayState *s, int n)
{
    uint16_t f = s->mbccfr[n];
    uint8_t mask = (f >> 6) & 0x3F;

    if (!(f & MBCCFR_CCFE)) {
        return true;
    }
    return (s->cycle & mask) == (f & mask);
}

static bool fr_mb_matches(MPC5744PFlexRayState *s, int n, uint16_t fid,
                          bool tx)
{
    uint16_t c = s->mbccsr[n];

    return (c & MBCCSR_EDS) && !!(c & MBCCSR_MTD) == tx &&
           (s->mbfidr[n] & FH_FID) == fid;
}

/*
 * The transmit buffer for @slot (Table 50-50): the lowest numbered
 * committed, unlocked one that matches the cycle. *@assigned gets the
 * first buffer assigned to the slot at all (null frame), or -1.
 */
static int fr_find_tx(MPC5744PFlexRayState *s, uint16_t slot, int *assigned)
{
    int n;

    *assigned = -1;
    for (n = 0; n <= fr_last_mb(s); n++) {
        if (!fr_mb_matches(s, n, slot, true)) {
            continue;
        }
        if (*assigned < 0) {
            *assigned = n;
        }
        if ((s->mbccsr[n] & (MBCCSR_CMT | MBCCSR_LCKS)) == MBCCSR_CMT &&
            fr_ccf_match(s, n)) {
            return n;
        }
    }
    return -1;
}

/* The receive buffer for @fid on @ch; *@locked when only a locked one */
static int fr_find_rx(MPC5744PFlexRayState *s, uint16_t fid, int ch,
                      bool dynamic, bool *locked)
{
    int n, found_locked = -1;

    *locked = false;
    for (n = 0; n <= fr_last_mb(s); n++) {
        unsigned int chans = fr_mb_channels(s, n);

        if (!fr_mb_matches(s, n, fid, false) || !fr_ccf_match(s, n)) {
            continue;
        }
        /* In the dynamic segment, a buffer on both takes channel A only */
        if (dynamic && chans == 3) {
            chans = 1;
        }
        if (!(chans & (1 << ch))) {
            continue;
        }
        if (!(s->mbccsr[n] & MBCCSR_LCKS)) {
            return n;
        }
        if (found_locked < 0) {
            found_locked = n;
        }
    }
    if (found_locked >= 0) {
        *locked = true;
        return found_locked;
    }
    return -1;
}

static uint16_t fr_header_w0(const FlexRayFrame *f)
{
    return (f->flags & FLEXRAY_F_PPI ? FH_PPI : 0) |
           (f->flags & FLEXRAY_F_NULL ? 0 : FH_NUF) |
           (f->flags & FLEXRAY_F_SYNC ? FH_SYF : 0) |
           (f->flags & FLEXRAY_F_STARTUP ? FH_SUF : 0) |
           (f->frame_id & FH_FID);
}

static void fr_write_frame(hwaddr hdr, hwaddr data, unsigned int max_bytes,
                           const FlexRayFrame *f)
{
    unsigned int len = MIN(2u * f->length, max_bytes);

    fr_stw(hdr, fr_header_w0(f));
    fr_stw(hdr + 2, (f->cycle << FH_CYCCNT_SHIFT) | f->length);
    fr_stw(hdr + 4, f->header_crc & FH_HDCRC);
    address_space_write(&address_space_memory, data,
                        MEMTXATTRS_UNSPECIFIED, f->data, len);
}

/* The slot status bits a frame on @ch gives */
static uint16_t fr_slot_status(const FlexRayFrame *f)
{
    uint16_t ss;

    if (f->flags & FLEXRAY_F_ERR_MASK) {
        ss = SS_SE;
    } else {
        ss = SS_VF |
             (f->flags & FLEXRAY_F_SYNC ? SS_SY : 0) |
             (f->flags & FLEXRAY_F_NULL ? 0 : SS_NF) |
             (f->flags & FLEXRAY_F_STARTUP ? SS_SU : 0);
    }
    return f->channel == FLEXRAY_CH_B ? ss << 8 : ss;
}

static bool fr_valid(const FlexRayFrame *f)
{
    return !(f->flags & FLEXRAY_F_ERR_MASK);
}

/* Bookkeeping for any frame seen on a channel: PSR3, counters, startup */
static void fr_account(MPC5744PFlexRayState *s, const FlexRayFrame *f)
{
    int shift = f->channel == FLEXRAY_CH_B ? 8 : 0;

    if (fr_valid(f)) {
        s->regs[R(A_PSR3)] |= PSR3_AVF << shift;
        if (s->poc_state == POC_STARTUP &&
            (f->flags & (FLEXRAY_F_SYNC | FLEXRAY_F_STARTUP)) ==
            (FLEXRAY_F_SYNC | FLEXRAY_F_STARTUP)) {
            s->startup_rx = true;
            s->cycle = f->cycle & FLEXRAY_MAX_CYCLE;
        }
    } else {
        s->regs[R(A_PSR3)] |= PSR3_ASE << shift;
        s->regs[R(f->channel == FLEXRAY_CH_B ? A_CBSERCR : A_CASERCR)]++;
    }
}

static void fr_fifo_receive(MPC5744PFlexRayState *s, const FlexRayFrame *f)
{
    int ch = f->channel;
    unsigned int depth = s->fifo[ch].dsr >> 8;
    unsigned int entry = s->fifo[ch].dsr & 0x7F;
    uint16_t mask = s->fifo[ch].fidrfmr & FH_FID;
    hwaddr base = fr_fifo_base(s), hdr;

    if (!fr_valid(f) || (f->flags & FLEXRAY_F_NULL) || depth == 0 ||
        (f->frame_id & mask) == (s->fifo[ch].fidrfvr & mask)) {
        return;
    }
    if (s->fifo[ch].fill >= depth) {
        s->regs[R(A_CHIERFR)] |= ch ? CHIERFR_FOVB_EF : CHIERFR_FOVA_EF;
        return;
    }
    hdr = base + 8 * (s->fifo[ch].sir + s->fifo[ch].wr);
    fr_write_frame(hdr, base + s->fifo[ch].sdor + 2 * entry * s->fifo[ch].wr,
                   2 * entry, f);
    fr_stw(hdr + 6, fr_slot_status(f));
    s->fifo[ch].wr = (s->fifo[ch].wr + 1) % depth;
    s->fifo[ch].fill++;
    if (s->fifo[ch].fill > (s->fifo[ch].wm >> 8)) {
        s->regs[R(A_GIFER)] |= ch ? GIFER_FAFBIF : GIFER_FAFAIF;
    }
}

static void fr_fifo_pop(MPC5744PFlexRayState *s, int ch, unsigned int count)
{
    unsigned int depth = s->fifo[ch].dsr >> 8;

    count = MIN(count, s->fifo[ch].fill);
    if (depth) {
        s->fifo[ch].rd = (s->fifo[ch].rd + count) % depth;
    }
    s->fifo[ch].fill -= count;
}

/*
 * A frame of another node on f->channel: into receive buffer, FIFO or
 * nowhere. @seen collects the buffers updated in this slot, whose slot
 * status the other channel adds to.
 */
static void fr_receive_frame(MPC5744PFlexRayState *s, const FlexRayFrame *f,
                             bool dynamic, uint64_t *seen)
{
    bool locked;
    uint16_t ss, ss_old, c;
    hwaddr hdr;
    int n, idx;

    fr_account(s, f);
    if (!fr_normal(s)) {
        return;
    }
    n = fr_find_rx(s, f->frame_id, f->channel, dynamic, &locked);
    if (n < 0) {
        fr_fifo_receive(s, f);
        return;
    }
    if (locked) {
        if (fr_valid(f)) {
            s->regs[R(A_CHIERFR)] |= f->channel ? CHIERFR_FRLB_EF
                                                : CHIERFR_FRLA_EF;
        }
        return;
    }

    idx = s->mbidxr[n] & 0x7F;
    hdr = fr_base(s) + 8 * idx;
    c = s->mbccsr[n];
    ss = fr_slot_status(f);
    ss_old = (*seen & (1ULL << n)) ? fr_ldw(hdr + 6) : 0;
    if (fr_valid(f) && !(f->flags & FLEXRAY_F_NULL) &&
        !(ss_old & ((SS_VF | SS_NF) | ((SS_VF | SS_NF) << 8)))) {
        unsigned int ds = fr_reg(s, A_MBDSR);

        ds = n <= ((fr_reg(s, A_MBSSUTR) >> 8) & 0x3F) ? ds & 0x7F
                                                       : (ds >> 8) & 0x7F;
        fr_write_frame(hdr, fr_base(s) + s->mbdor[idx], 2 * ds, f);
        c |= MBCCSR_DUP | MBCCSR_DVAL;
        if (f->channel == FLEXRAY_CH_B && !dynamic &&
            fr_mb_channels(s, n) == 3) {
            ss |= SS_CH;
        }
    } else if (!(*seen & (1ULL << n))) {
        c &= ~MBCCSR_DUP;
    }
    fr_stw(hdr + 6, ss_old | ss);
    s->mbccsr[n] = c | MBCCSR_MBIF;
    *seen |= 1ULL << n;
}

static void fr_receive(FlexRayBusClientState *client, const FlexRayFrame *f)
{
    MPC5744PFlexRayState *s = container_of(client, MPC5744PFlexRayState,
                                           client);
    uint64_t seen = 0;

    if (!fr_running(s) || !(fr_channels(s) & (1 << f->channel))) {
        return;
    }
    fr_receive_frame(s, f, f->frame_id > fr_num_static(s), &seen);
    fr_update_irq(s);
}

static const FlexRayBusClientInfo fr_client_info = {
    .receive = fr_receive,
};

/* Send buffer @n, or a null frame for it, on @chans; -1: no buffer */
static void fr_transmit(MPC5744PFlexRayState *s, int n, uint16_t slot,
                        unsigned int chans, bool null, bool dynamic)
{
    FlexRayFrame f = { 0 };
    hwaddr hdr = 0;
    uint16_t w0 = 0, w1 = 0, w2 = 0, ss = 0;
    bool key = slot == fr_key_slot(s);
    int ch, idx = 0;

    if (n >= 0) {
        idx = s->mbidxr[n] & 0x7F;
        hdr = fr_base(s) + 8 * idx;
        w0 = fr_ldw(hdr);
        w1 = fr_ldw(hdr + 2);
        w2 = fr_ldw(hdr + 4);
    }
    f.cycle = s->cycle;
    f.frame_id = slot;
    f.length = dynamic ? (w1 & FH_PLDLEN) : fr_payload_static(s);
    f.header_crc = key ? fr_reg(s, A_PCR(12)) & FH_HDCRC : w2 & FH_HDCRC;
    f.flags = (null ? FLEXRAY_F_NULL : 0) |
              (!null && (w0 & FH_PPI) ? FLEXRAY_F_PPI : 0) |
              (key && fr_key_sync(s) ? FLEXRAY_F_SYNC : 0) |
              (key && fr_key_startup(s) ? FLEXRAY_F_STARTUP : 0);
    if (!null) {
        address_space_read(&address_space_memory, fr_base(s) + s->mbdor[idx],
                           MEMTXATTRS_UNSPECIFIED, f.data, 2 * f.length);
    }

    for (ch = 0; ch < FLEXRAY_NUM_CHANNELS; ch++) {
        FlexRayFrame other;

        if (!(chans & (1 << ch))) {
            continue;
        }
        f.channel = ch;
        if (s->client.bus) {
            /* Another node's frame for our slot collides with ours */
            while (flexray_bus_take(&s->client, ch, s->cycle, slot, slot,
                                    &other)) {
                qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-flexray: frame of "
                              "another node in our slot %u, channel %c\n",
                              slot, 'A' + ch);
            }
            flexray_bus_send(&s->client, &f);
        }
        ss |= ch ? SS_TCB : SS_TCA;
        if (dynamic) {
            s->regs[R(ch ? A_LDTXSLBR : A_LDTXSLAR)] = slot;
        }
    }

    if (n < 0 || null) {
        return;
    }
    fr_stw(hdr + 6, ss);
    if (s->mbccfr[n] & MBCCFR_MTM) {
        s->mbccsr[n] |= MBCCSR_DVAL;
    } else {
        s->mbccsr[n] &= ~MBCCSR_CMT;
    }
    s->mbccsr[n] |= MBCCSR_MBIF;
}

static void fr_static_slot(MPC5744PFlexRayState *s, uint16_t slot)
{
    unsigned int chans = fr_channels(s);
    bool key = slot == fr_key_slot(s);
    int n, assigned, ch;
    uint64_t seen = 0;

    n = fr_find_tx(s, slot, &assigned);
    if (assigned >= 0 && fr_normal(s) &&
        (s->slot_mode == SLOTMODE_ALL || key)) {
        bool null = n < 0;

        if (null) {
            n = assigned;
        }
        fr_transmit(s, n, slot, chans & fr_mb_channels(s, n), null, false);
        return;
    }
    if (key && s->poc_state == POC_STARTUP && fr_coldstarter(s)) {
        /* Startup frames: the key slot buffer, or a null frame */
        fr_transmit(s, n, slot, chans, n < 0, false);
        s->leading |= !s->startup_rx;
        return;
    }

    for (ch = 0; ch < FLEXRAY_NUM_CHANNELS; ch++) {
        FlexRayFrame f;

        if ((chans & (1 << ch)) && s->client.bus &&
            flexray_bus_take(&s->client, ch, s->cycle, slot, slot, &f)) {
            f.channel = ch;
            fr_receive_frame(s, &f, false, &seen);
        }
    }

    /* Receive buffers of the slot that nothing valid reached */
    if (!fr_normal(s)) {
        return;
    }
    for (n = 0; n <= fr_last_mb(s); n++) {
        if (!(seen & (1ULL << n)) && fr_mb_matches(s, n, slot, false) &&
            fr_ccf_match(s, n) && (fr_mb_channels(s, n) & chans) &&
            !(s->mbccsr[n] & MBCCSR_LCKS)) {
            fr_stw(fr_base(s) + 8 * (s->mbidxr[n] & 0x7F) + 6, 0);
            s->mbccsr[n] = (s->mbccsr[n] & ~MBCCSR_DUP) | MBCCSR_MBIF;
        }
    }
}

static void fr_dynamic_segment(MPC5744PFlexRayState *s)
{
    uint32_t lo = fr_num_static(s) + 1;
    uint32_t hi = MIN(fr_num_static(s) + fr_num_minislots(s),
                      FLEXRAY_MAX_FRAME_ID);
    unsigned int chans = fr_channels(s);
    uint64_t seen = 0;
    int ch;

    if (fr_normal(s) && s->slot_mode == SLOTMODE_ALL) {
        uint32_t slot;

        /* In frame ID order, as the minislots come */
        for (slot = lo; slot <= hi; slot++) {
            int assigned, n = fr_find_tx(s, slot, &assigned);
            unsigned int mbch;

            if (n < 0) {
                continue;
            }
            mbch = fr_mb_channels(s, n);
            if (mbch == 3) {
                mbch = 1;
            }
            fr_transmit(s, n, slot, chans & mbch, false, true);
        }
    }

    for (ch = 0; ch < FLEXRAY_NUM_CHANNELS; ch++) {
        FlexRayFrame f;

        if (!(chans & (1 << ch)) || !s->client.bus) {
            continue;
        }
        while (flexray_bus_take(&s->client, ch, s->cycle, lo, hi, &f)) {
            f.channel = ch;
            fr_receive_frame(s, &f, true, &seen);
        }
    }
}

static void fr_cycle_end(MPC5744PFlexRayState *s)
{
    int64_t next = fr_event_ns(s, EV_CYCLE_END);

    if (s->halt_pending) {
        s->halt_pending = false;
        fr_set_state(s, POC_HALT);
        return;
    }
    if (s->poc_state == POC_STARTUP) {
        if (s->startup_rx) {
            s->regs[R(A_PSR1)] = (fr_reg(s, A_PSR1) & ~PSR1_CSP) |
                                 (s->leading ? PSR1_CSP : 0);
            fr_set_state(s, POC_NORMAL_ACTIVE);
        } else if (fr_coldstarter(s)) {
            s->startup_state = s->coldstart_cycles < 4 ?
                               SS_COLDSTART_COLLISION : SS_COLDSTART_CONSIST;
            if (++s->coldstart_cycles >= 5) {
                s->coldstart_cycles = 0;
                if (s->coldstart_alone) {
                    s->regs[R(A_PSR1)] |= PSR1_CSP;
                    fr_set_state(s, POC_NORMAL_ACTIVE);
                } else {
                    unsigned int left = fr_remaining_coldstarts(s) - 1;

                    s->regs[R(A_PSR1)] = (fr_reg(s, A_PSR1) &
                                          ~PSR1_REMCSAT) |
                                         PSR1_CSAA | (left << 8);
                    s->startup_state = SS_COLDSTART_GAP;
                    s->leading = false;
                    if (!left) {
                        s->regs[R(A_PIFR0)] |= PIFR0_CSA_IF;
                        s->startup_state = SS_INTEGRATION_LISTEN;
                    }
                }
            }
        }
        s->startup_rx = false;
    }
    s->cycle = (s->cycle + 1) & FLEXRAY_MAX_CYCLE;
    s->regs[R(A_PIFR0)] |= PIFR0_CYS_IF;
    fr_cycle_begin(s, next);
}

static void fr_timer(void *opaque)
{
    MPC5744PFlexRayState *s = opaque;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int guard = 4096;

    while (fr_running(s) && fr_event_ns(s, s->next_slot) <= now &&
           guard--) {
        uint16_t ev = s->next_slot;

        if (ev == EV_CYCLE_END) {
            fr_cycle_end(s);
            continue;
        }
        if (ev == EV_DYNAMIC) {
            fr_dynamic_segment(s);
            s->next_slot = EV_CYCLE_END;
        } else {
            fr_static_slot(s, ev);
            if (ev < fr_num_static(s)) {
                s->next_slot = ev + 1;
            } else {
                s->next_slot = fr_num_minislots(s) ? EV_DYNAMIC
                                                   : EV_CYCLE_END;
            }
        }
    }
    if (fr_running(s)) {
        fr_arm(s);
    }
    fr_update_irq(s);
}

/* The macrotick in the cycle, and the slot counter */
static uint32_t fr_macrotick(MPC5744PFlexRayState *s)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    uint64_t mt;

    if (!fr_running(s) || now < s->cycle_start_ns) {
        return 0;
    }
    mt = muldiv64(now - s->cycle_start_ns, fr_macro_per_cycle(s),
                  fr_cycle_ns(s));
    return MIN(mt, fr_macro_per_cycle(s) - 1);
}

static uint16_t fr_slot_counter(MPC5744PFlexRayState *s)
{
    uint32_t mt = fr_macrotick(s);
    uint32_t stat = fr_num_static(s) * fr_static_slot_len(s);
    uint32_t nmini = fr_num_minislots(s);

    if (!fr_running(s)) {
        return 0;
    }
    if (mt < stat) {
        return mt / fr_static_slot_len(s) + 1;
    }
    if (mt < stat + nmini * fr_minislot_len(s)) {
        return fr_num_static(s) + 1 + (mt - stat) / fr_minislot_len(s);
    }
    return MIN(fr_num_static(s) + nmini, FLEXRAY_MAX_FRAME_ID);
}

/* Protocol commands (POCR[POCCMD], 50.8.6) */

static void fr_enter_startup(MPC5744PFlexRayState *s)
{
    s->startup_state = fr_coldstarter(s) ? SS_COLDSTART_LISTEN
                                         : SS_INTEGRATION_LISTEN;
    s->startup_rx = false;
    s->leading = false;
    s->coldstart_cycles = 0;
    s->halt_pending = false;
    s->cycle = 0;
    fr_set_state(s, POC_STARTUP);
    fr_cycle_begin(s, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL));
}

static void fr_command(MPC5744PFlexRayState *s, unsigned int cmd)
{
    uint8_t st = s->poc_state;
    bool ok = true;

    switch (cmd) {
    case CMD_ALLOW_COLDSTART:
        ok = st == POC_READY || fr_running(s);
        if (ok) {
            s->coldstart_allowed = true;
        }
        break;
    case CMD_ALL_SLOTS:
        ok = st == POC_READY || fr_running(s);
        if (ok) {
            s->slot_mode = SLOTMODE_ALL;
        }
        break;
    case CMD_CONFIG:
        ok = st == POC_DEFAULT_CONFIG || st == POC_READY;
        if (ok) {
            fr_set_state(s, POC_CONFIG);
        }
        break;
    case CMD_FREEZE:
        s->regs[R(A_PSR1)] |= PSR1_FRZ;
        s->halt_pending = false;
        fr_set_state(s, POC_HALT);
        break;
    case CMD_READY:
        if (st == POC_CONFIG) {
            if (fr_listen_timeout(s) == 0) {
                s->regs[R(A_PIFR0)] |= PIFR0_ILCF_IF;
                fr_set_state(s, POC_HALT);
                break;
            }
            s->regs[R(A_PSR1)] = (fr_reg(s, A_PSR1) & ~PSR1_REMCSAT) |
                                 ((fr_reg(s, A_PCR(3)) & 0x1F) << 8);
            s->slot_mode = fr_reg(s, A_PCR(10)) & 0x8000 ? SLOTMODE_SINGLE
                                                         : SLOTMODE_ALL;
            s->coldstart_allowed = false;
            fr_set_state(s, POC_READY);
        } else if (st == POC_WAKEUP || fr_running(s)) {
            fr_set_state(s, POC_READY);
        } else {
            ok = false;
        }
        break;
    case CMD_RUN:
        ok = st == POC_READY;
        if (ok) {
            fr_enter_startup(s);
        }
        break;
    case CMD_DEFAULT_CONFIG:
        ok = st == POC_HALT || st == POC_DEFAULT_CONFIG;
        if (ok) {
            s->regs[R(A_PSR1)] &= ~(PSR1_HHR | PSR1_FRZ);
            fr_set_state(s, POC_DEFAULT_CONFIG);
        }
        break;
    case CMD_HALT:
        ok = fr_running(s);
        if (ok) {
            s->regs[R(A_PSR1)] |= PSR1_HHR;
            s->halt_pending = true;
        }
        break;
    case CMD_WAKEUP:
        ok = st == POC_READY;
        if (ok) {
            qemu_log_mask(LOG_UNIMP, "mpc5744p-flexray: no wakeup symbol is "
                          "sent\n");
            fr_set_state(s, POC_WAKEUP);
            fr_set_state(s, POC_READY);
            s->regs[R(A_PSR0)] = WAKEUP_TRANSMITTED;
        }
        break;
    default:
        ok = false;
        break;
    }
    if (!ok) {
        s->regs[R(A_PIFR1)] |= PIFR1_IPC_IF;
    }
}

/* Register access */

static uint16_t *fr_fifo_reg(MPC5744PFlexRayState *s, hwaddr a,
                             uint16_t *mask)
{
    int sel = fr_reg(s, A_RFWMSR) & 1;

    switch (a) {
    case A_RFSIR:
        *mask = 0x03FF;
        return &s->fifo[sel].sir;
    case A_RFDSR:
        *mask = 0xFF7F;
        return &s->fifo[sel].dsr;
    case A_RFMIDAFVR:
        *mask = 0xFFFF;
        return &s->fifo[sel].midafvr;
    case A_RFMIDAFMR:
        *mask = 0xFFFF;
        return &s->fifo[sel].midafmr;
    case A_RFFIDRFVR:
        *mask = 0x07FF;
        return &s->fifo[sel].fidrfvr;
    case A_RFFIDRFMR:
        *mask = 0x07FF;
        return &s->fifo[sel].fidrfmr;
    case A_RFRFCFR:
        *mask = 0x37FF;
        return &s->fifo[sel].rfcfr;
    case A_RFRFCTR:
        *mask = 0x0F0F;
        return &s->fifo[sel].rfctr;
    case A_RFSDOR:
        *mask = 0xFFFF;
        return &s->fifo[sel].sdor;
    }
    return NULL;
}

static uint16_t fr_reg_read(MPC5744PFlexRayState *s, hwaddr a)
{
    uint16_t mask, *p;

    switch (a) {
    case A_POCR:
        return fr_reg(s, A_POCR) & (POCR_EXT_CORR | POCR_POCCMD);
    case A_GIFER:
        return fr_gifer(s);
    case A_MBIVEC:
        return (fr_mbivec(s, true) << 8) | fr_mbivec(s, false);
    case A_PSR0:
        return (s->slot_mode << 12) | (s->poc_state << 8) |
               (s->poc_state == POC_STARTUP ? s->startup_state << 4 : 0) |
               (fr_reg(s, A_PSR0) & 7);
    case A_MTCTR:
        return fr_macrotick(s) & 0x3FFF;
    case A_CYCTR:
        return fr_running(s) ? s->cycle : 0;
    case A_SLTCTAR:
    case A_SLTCTBR:
        return fr_slot_counter(s);
    case A_CIFR:
        return fr_cifr(s);
    case A_PEDRAR:
        return fr_reg(s, A_PEDRAR) | 1;          /* DAD: access done */
    case A_RFWMSR:
        return (s->fifo[fr_reg(s, A_RFWMSR) & 1].wm & 0xFF00) |
               (fr_reg(s, A_RFWMSR) & 1);
    case A_RFARIR:
    case A_RFBRIR: {
        int ch = a == A_RFBRIR;

        return s->fifo[ch].sir + s->fifo[ch].rd;
    }
    case A_RFFLPCR:
        return (s->fifo[1].fill << 8) | s->fifo[0].fill;
    }
    p = fr_fifo_reg(s, a, &mask);
    if (p) {
        return *p;
    }
    return fr_reg(s, a);
}

static void fr_mcr_write(MPC5744PFlexRayState *s, uint16_t val)
{
    uint16_t mcr = fr_reg(s, A_MCR);

    if (!(mcr & MCR_MEN)) {
        s->regs[R(A_MCR)] = val & MCR_WMASK;
        if (val & MCR_MEN) {
            /* CHI LRAM initialisation (50.8.2.3) */
            memset(s->mbccsr, 0, sizeof(s->mbccsr));
            memset(s->mbccfr, 0, sizeof(s->mbccfr));
            memset(s->mbfidr, 0, sizeof(s->mbfidr));
            memset(s->mbidxr, 0, sizeof(s->mbidxr));
            memset(s->mbdor, 0, sizeof(s->mbdor));
            memset(s->leetr, 0, sizeof(s->leetr));
            s->poc_state = POC_DEFAULT_CONFIG;
        }
        return;
    }
    if (!(val & MCR_MEN)) {
        if (s->poc_state == POC_DEFAULT_CONFIG) {
            s->regs[R(A_MCR)] &= ~MCR_MEN;
        } else {
            qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-flexray: MCR[MEN] "
                          "cleared outside POC:default config\n");
        }
    }
    if ((val ^ mcr) & MCR_WMASK & ~MCR_MEN) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-flexray: MCR written "
                      "while enabled\n");
    }
}

static void fr_reg_write(MPC5744PFlexRayState *s, hwaddr a, uint16_t val)
{
    const FRRegInfo *ri = &fr_regs[R(a)];
    uint16_t mask, *p;

    if (!(ri->flags & RF_VALID)) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-flexray: write to "
                      "reserved offset 0x%" HWADDR_PRIx "\n", a);
        return;
    }
    if (ri->flags & RF_UNIMP) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p-flexray: %s is not modelled\n",
                      ri->name);
    }
    if ((ri->flags & RF_PCR) && s->poc_state != POC_CONFIG) {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-flexray: %s written "
                      "outside POC:config\n", ri->name);
        return;
    }

    switch (a) {
    case A_MCR:
        fr_mcr_write(s, val);
        return;
    case A_POCR:
        if (!(fr_reg(s, A_MCR) & MCR_MEN)) {
            qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-flexray: POCR written "
                          "in disabled mode\n");
            return;
        }
        if (!(val & POCR_WME)) {
            s->regs[R(A_POCR)] = (fr_reg(s, A_POCR) & ~POCR_EXT_CORR) |
                                 (val & POCR_EXT_CORR);
            if (val & POCR_EXT_CORR) {
                qemu_log_mask(LOG_UNIMP, "mpc5744p-flexray: external clock "
                              "correction is not modelled\n");
            }
        }
        if (!(val & POCR_WMC)) {
            s->regs[R(A_POCR)] = (fr_reg(s, A_POCR) & ~POCR_POCCMD) |
                                 (val & POCR_POCCMD);
            fr_command(s, val & POCR_POCCMD);
        }
        return;
    case A_GIFER:
        if (!(fr_reg(s, A_MCR) & MCR_FUM)) {
            if (val & GIFER_FAFAIF) {
                fr_fifo_pop(s, 0, 1);
            }
            if (val & GIFER_FAFBIF) {
                fr_fifo_pop(s, 1, 1);
            }
        }
        break;
    case A_RFWMSR:
        s->regs[R(A_RFWMSR)] = val & 1;
        s->fifo[val & 1].wm = val & 0xFF00;
        return;
    case A_RFFLPCR:
        fr_fifo_pop(s, 0, val & 0xFF);
        fr_fifo_pop(s, 1, val >> 8);
        return;
    case A_RFMIDAFMR:
    case A_RFRFCTR:
        if (val) {
            qemu_log_mask(LOG_UNIMP, "mpc5744p-flexray: %s: only the FIFO "
                          "frame ID rejection filter is modelled\n",
                          ri->name);
        }
        break;
    }

    p = fr_fifo_reg(s, a, &mask);
    if (p) {
        *p = val & mask;
        return;
    }
    s->regs[R(a)] = (fr_reg(s, a) & ~ri->wmask) | (val & ri->wmask);
    s->regs[R(a)] &= ~(val & ri->w1c);
}

static void fr_mbccsr_write(MPC5744PFlexRayState *s, int n, uint16_t val)
{
    uint16_t c = s->mbccsr[n];

    if (val & MBCCSR_EDT) {
        if (c & MBCCSR_EDS) {
            c &= ~MBCCSR_EDS;
        } else {
            c |= MBCCSR_EDS;
            if (c & MBCCSR_MTD) {
                c |= MBCCSR_MBIF;   /* a transmit buffer just enabled */
            }
        }
    } else if (val & MBCCSR_LCKT) {
        c ^= MBCCSR_LCKS;
    } else {
        uint16_t wm = MBCCSR_CMT | MBCCSR_MBIE;

        if (!(c & MBCCSR_EDS)) {
            wm |= MBCCSR_MTD;
        }
        c = (c & ~wm) | (val & wm);
        c &= ~(val & MBCCSR_MBIF);
    }
    s->mbccsr[n] = c;
}

static uint64_t fr_read(void *opaque, hwaddr addr, unsigned size)
{
    MPC5744PFlexRayState *s = opaque;

    if (addr < 0x100) {
        if (!(fr_regs[R(addr)].flags & RF_VALID)) {
            qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-flexray: read of "
                          "reserved offset 0x%" HWADDR_PRIx "\n", addr);
            return 0;
        }
        return fr_reg_read(s, addr);
    }
    if (addr >= A_MB_BASE && addr < A_MB_END) {
        int n = (addr - A_MB_BASE) / 8;

        switch (addr & 6) {
        case 0:
            return s->mbccsr[n];
        case 2:
            return s->mbccfr[n];
        case 4:
            return s->mbfidr[n];
        default:
            return s->mbidxr[n];
        }
    }
    if (addr >= A_MBDOR_BASE && addr < A_MBDOR_END) {
        return s->mbdor[(addr - A_MBDOR_BASE) / 2];
    }
    if (addr >= A_LEETR_BASE && addr < A_LEETR_END) {
        return s->leetr[(addr - A_LEETR_BASE) / 2];
    }
    qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-flexray: read of reserved "
                  "offset 0x%" HWADDR_PRIx "\n", addr);
    return 0;
}

static void fr_write(void *opaque, hwaddr addr, uint64_t val64,
                     unsigned size)
{
    MPC5744PFlexRayState *s = opaque;
    uint16_t val = val64;

    if (addr < 0x100) {
        fr_reg_write(s, addr, val);
    } else if (addr >= A_MB_BASE && addr < A_MB_END) {
        int n = (addr - A_MB_BASE) / 8;

        switch (addr & 6) {
        case 0:
            fr_mbccsr_write(s, n, val);
            break;
        case 2:
            s->mbccfr[n] = val;
            break;
        case 4:
            s->mbfidr[n] = val & FH_FID;
            break;
        default:
            s->mbidxr[n] = val & 0x7F;
            break;
        }
    } else if (addr >= A_MBDOR_BASE && addr < A_MBDOR_END) {
        s->mbdor[(addr - A_MBDOR_BASE) / 2] = val;
    } else if (addr >= A_LEETR_BASE && addr < A_LEETR_END) {
        qemu_log_mask(LOG_UNIMP, "mpc5744p-flexray: LEETR is not "
                      "modelled\n");
        s->leetr[(addr - A_LEETR_BASE) / 2] = val;
    } else {
        qemu_log_mask(LOG_GUEST_ERROR, "mpc5744p-flexray: write to reserved "
                      "offset 0x%" HWADDR_PRIx "\n", addr);
    }
    fr_update_irq(s);
}

static const MemoryRegionOps fr_ops = {
    .read = fr_read,
    .write = fr_write,
    .endianness = DEVICE_BIG_ENDIAN,
    .impl = {
        .min_access_size = 2,
        .max_access_size = 2,
    },
    .valid = {
        .min_access_size = 2,
        .max_access_size = 4,
    },
};

static void fr_reset_hold(Object *obj, ResetType type)
{
    MPC5744PFlexRayState *s = MPC5744P_FLEXRAY(obj);
    int i;

    for (i = 0; i < ARRAY_SIZE(fr_regs); i++) {
        s->regs[i] = fr_regs[i].reset;
    }
    memset(s->mbccsr, 0, sizeof(s->mbccsr));
    memset(s->mbccfr, 0, sizeof(s->mbccfr));
    memset(s->mbfidr, 0, sizeof(s->mbfidr));
    memset(s->mbidxr, 0, sizeof(s->mbidxr));
    memset(s->mbdor, 0, sizeof(s->mbdor));
    memset(s->leetr, 0, sizeof(s->leetr));
    memset(s->fifo, 0, sizeof(s->fifo));
    s->poc_state = POC_DEFAULT_CONFIG;
    s->startup_state = 0;
    s->slot_mode = SLOTMODE_SINGLE;
    s->coldstart_allowed = false;
    s->halt_pending = false;
    s->startup_rx = false;
    s->leading = false;
    s->coldstart_cycles = 0;
    s->cycle = 0;
    s->cycle_start_ns = 0;
    s->next_slot = 0;
    timer_del(s->timer);
}

static void fr_reset_exit(Object *obj, ResetType type)
{
    fr_update_irq(MPC5744P_FLEXRAY(obj));
}

static void fr_init(Object *obj)
{
    MPC5744PFlexRayState *s = MPC5744P_FLEXRAY(obj);
    int i;

    memory_region_init_io(&s->iomem, obj, &fr_ops, s, "mpc5744p-flexray",
                          MPC5744P_FLEXRAY_MMIO_SIZE);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->iomem);
    for (i = 0; i < MPC5744P_FLEXRAY_NUM_IRQS; i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq[i]);
    }
    s->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, fr_timer, s);
}

static void fr_realize(DeviceState *dev, Error **errp)
{
    MPC5744PFlexRayState *s = MPC5744P_FLEXRAY(dev);

    s->client.info = &fr_client_info;
    if (s->bus) {
        flexray_bus_insert_client(s->bus, &s->client);
    }
}

static void fr_unrealize(DeviceState *dev)
{
    MPC5744PFlexRayState *s = MPC5744P_FLEXRAY(dev);

    flexray_bus_remove_client(&s->client);
    timer_del(s->timer);
}

static const VMStateDescription vmstate_fr = {
    .name = TYPE_MPC5744P_FLEXRAY,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16_ARRAY(regs, MPC5744PFlexRayState, 0x80),
        VMSTATE_UINT16_ARRAY(mbccsr, MPC5744PFlexRayState,
                             MPC5744P_FLEXRAY_NUM_MB),
        VMSTATE_UINT16_ARRAY(mbccfr, MPC5744PFlexRayState,
                             MPC5744P_FLEXRAY_NUM_MB),
        VMSTATE_UINT16_ARRAY(mbfidr, MPC5744PFlexRayState,
                             MPC5744P_FLEXRAY_NUM_MB),
        VMSTATE_UINT16_ARRAY(mbidxr, MPC5744PFlexRayState,
                             MPC5744P_FLEXRAY_NUM_MB),
        VMSTATE_UINT16_ARRAY(mbdor, MPC5744PFlexRayState,
                             MPC5744P_FLEXRAY_NUM_MBDOR),
        VMSTATE_UINT16_ARRAY(leetr, MPC5744PFlexRayState, 6),
        VMSTATE_UINT8(poc_state, MPC5744PFlexRayState),
        VMSTATE_UINT8(startup_state, MPC5744PFlexRayState),
        VMSTATE_UINT8(slot_mode, MPC5744PFlexRayState),
        VMSTATE_BOOL(coldstart_allowed, MPC5744PFlexRayState),
        VMSTATE_BOOL(halt_pending, MPC5744PFlexRayState),
        VMSTATE_BOOL(startup_rx, MPC5744PFlexRayState),
        VMSTATE_BOOL(leading, MPC5744PFlexRayState),
        VMSTATE_UINT8(coldstart_cycles, MPC5744PFlexRayState),
        VMSTATE_INT64(cycle_start_ns, MPC5744PFlexRayState),
        VMSTATE_UINT8(cycle, MPC5744PFlexRayState),
        VMSTATE_UINT16(next_slot, MPC5744PFlexRayState),
        VMSTATE_TIMER_PTR(timer, MPC5744PFlexRayState),
        VMSTATE_END_OF_LIST()
    },
};

static const Property fr_properties[] = {
    DEFINE_PROP_LINK("flexraybus", MPC5744PFlexRayState, bus,
                     TYPE_FLEXRAY_BUS, FlexRayBusState *),
    DEFINE_PROP_BOOL("coldstart-alone", MPC5744PFlexRayState,
                     coldstart_alone, false),
};

static void fr_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    dc->desc = "MPC5744P FlexRay communication controller";
    dc->realize = fr_realize;
    dc->unrealize = fr_unrealize;
    dc->vmsd = &vmstate_fr;
    rc->phases.hold = fr_reset_hold;
    rc->phases.exit = fr_reset_exit;
    device_class_set_props(dc, fr_properties);
    set_bit(DEVICE_CATEGORY_NETWORK, dc->categories);
}

static const TypeInfo fr_info = {
    .name = TYPE_MPC5744P_FLEXRAY,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(MPC5744PFlexRayState),
    .instance_init = fr_init,
    .class_init = fr_class_init,
};

static void fr_register_types(void)
{
    type_register_static(&fr_info);
}

type_init(fr_register_types)
