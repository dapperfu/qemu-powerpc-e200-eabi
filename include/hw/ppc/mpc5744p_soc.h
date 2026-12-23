/*
 * NXP MPC5744P system on chip
 *
 * e200 fork only; not for upstream (docs/devel/code-provenance.rst).
 * Plan: plans/qemu-mpc5744p.md, D6 and Q2.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_PPC_MPC5744P_SOC_H
#define HW_PPC_MPC5744P_SOC_H

#include "qemu/units.h"
#include "hw/core/sysbus.h"
#include "hw/core/clock.h"
#include "hw/adc/mpc5744p_adc.h"
#include "hw/char/mpc5744p_linflexd.h"
#include "hw/dma/mpc5744p_dmamux.h"
#include "hw/dma/mpc5744p_edma.h"
#include "hw/gpio/mpc57xx_siul2.h"
#include "hw/intc/mpc5744p_intc.h"
#include "hw/misc/e200_testdev.h"
#include "hw/misc/mpc5744p_cgm.h"
#include "hw/misc/mpc5744p_ctu.h"
#include "hw/misc/mpc5744p_sgen.h"
#include "hw/misc/mpc5744p_crc.h"
#include "hw/misc/mpc5744p_eim.h"
#include "hw/misc/mpc5744p_fccu.h"
#include "hw/misc/mpc5744p_memu.h"
#include "hw/misc/mpc5744p_stcu2.h"
#include "hw/misc/mpc5744p_smpu.h"
#include "hw/misc/mpc5744p_xbic.h"
#include "hw/misc/mpc5744p_sscm.h"
#include "hw/net/imx_fec.h"
#include "hw/net/mpc5744p_flexray.h"
#include "hw/misc/mpc5744p_cmu.h"
#include "hw/misc/mpc5744p_mc_me.h"
#include "hw/misc/mpc5744p_pcu.h"
#include "hw/misc/mpc5744p_platform.h"
#include "hw/misc/mpc5744p_rgm.h"
#include "hw/misc/mpc5744p_wkpu.h"
#include "hw/net/mpc5744p_flexcan.h"
#include "hw/net/mpc5744p_lfast.h"
#include "hw/net/mpc5744p_sipi.h"
#include "hw/net/mpc5744p_srx.h"
#include "hw/ssi/mpc57xx_dspi.h"
#include "hw/timer/mpc5744p_etimer.h"
#include "hw/timer/mpc5744p_flexpwm.h"
#include "hw/timer/mpc5744p_pit.h"
#include "hw/timer/mpc5744p_stm.h"
#include "hw/watchdog/mpc5744p_swt.h"
#include "target/ppc/cpu-qom.h"
#include "qom/object.h"

#define TYPE_MPC5744P_SOC "mpc5744p-soc"
OBJECT_DECLARE_SIMPLE_TYPE(MPC5744PSoCState, MPC5744P_SOC)

/* Memories (MPC5744PRM Tables 5-1 and 5-4) */
#define MPC5744P_UTEST_BASE         0x00400000
#define MPC5744P_UTEST_SIZE         (16 * KiB)
#define MPC5744P_DFLASH_BASE        0x00800000
#define MPC5744P_DFLASH_SIZE        (96 * KiB)
#define MPC5744P_CFLASH_BASE        0x00F98000
#define MPC5744P_CFLASH_SIZE        0x00268000  /* to 0x011FFFFF */
#define MPC5744P_CFLASH_MIRROR      0x08F98000
#define MPC5744P_SRAM_BASE          0x40000000
#define MPC5744P_SRAM_SIZE          (384 * KiB)
#define MPC5744P_DMEM_BASE          0x50800000
#define MPC5744P_DMEM_SIZE          (64 * KiB)

/* Peripheral bridge windows */
#define MPC5744P_PBRIDGE1_BASE      0xF8000000
#define MPC5744P_PBRIDGE0_BASE      0xFC000000
#define MPC5744P_PBRIDGE_SIZE       (64 * MiB)

/* Modelled peripherals */
#define MPC5744P_LINFLEXD0_BASE     0xFBE84000
#define MPC5744P_LINFLEXD1_BASE     0xFFE90000
#define MPC5744P_FLEXPWM0_BASE      0xFBC00000
#define MPC5744P_EDMA0_BASE         0xFC0A0000
#define MPC5744P_DMAMUX0_BASE       0xFFF6C000
#define MPC5744P_DMAMUX1_BASE       0xFBF6C000
#define MPC5744P_INTC_BASE          0xFC040000
#define MPC5744P_SWT0_BASE          0xFC050000
#define MPC5744P_ADC0_BASE          0xFBE00000
#define MPC5744P_ADC1_BASE          0xFFE04000
#define MPC5744P_ADC2_BASE          0xFBE08000
#define MPC5744P_ADC3_BASE          0xFFE0C000
#define MPC5744P_NUM_ADC            4
#define MPC5744P_DSPI0_BASE         0xFFE70000
#define MPC5744P_DSPI1_BASE         0xFFE74000
#define MPC5744P_DSPI2_BASE         0xFBE70000
#define MPC5744P_DSPI3_BASE         0xFBE74000
#define MPC5744P_CAN0_BASE          0xFFEC0000
#define MPC5744P_CAN_STRIDE         0x4000
#define MPC5744P_ENET0_BASE         0xFC0B0000
#define MPC5744P_FLEXPWM1_BASE      0xFFC04000
#define MPC5744P_ETIMER0_BASE       0xFBC20000
#define MPC5744P_ETIMER1_BASE       0xFFC24000
#define MPC5744P_ETIMER2_BASE       0xFBC28000
#define MPC5744P_NUM_ETIMER         3
#define MPC5744P_CTU0_BASE          0xFBC10000
#define MPC5744P_CTU1_BASE          0xFFC14000
#define MPC5744P_NUM_CTU            2
#define MPC5744P_SGEN0_BASE         0xFBC40000
#define MPC5744P_PIT0_BASE          0xFFF84000
#define MPC5744P_STM0_BASE          0xFC068000
#define MPC5744P_WKPU_BASE          0xFFF98000
#define MPC5744P_PCU_BASE           0xFFFA0000
/* PBRIDGE_1, PBRIDGE_0, XBAR, PRAMC, PCM and PFLASH */
#define MPC5744P_NUM_PLATFORM       6
#define MPC5744P_CMU0_BASE          0xFBFB0200
#define MPC5744P_CMU_STRIDE         0x40
#define MPC5744P_NUM_CMU            5
#define MPC5744P_RGM_BASE           0xFFFA8000
#define MPC5744P_CGM_BASE           0xFFFB0000
#define MPC5744P_MC_ME_BASE         0xFFFB8000
#define MPC5744P_SIUL2_BASE         0xFFFC0000
#define MPC5744P_FCCU_BASE          0xFBF58000
#define MPC5744P_SMPU0_BASE         0xFC010000
#define MPC5744P_XBIC0_BASE         0xFC018000
#define MPC5744P_EIM_BASE           0xFC07C000
#define MPC5744P_STCU2_BASE         0xFFF44000
#define MPC5744P_MEMU_BASE          0xFFF50000
#define MPC5744P_NCF_STCU2          7       /* 7-9 */
#define MPC5744P_NCF_MEMU           15      /* 15-23 */
#define MPC5744P_XBIC1_BASE         0xFC034000
#define MPC5744P_IRQ_FCCU_ALARM     488
#define MPC5744P_IRQ_FCCU_CFG_TO    489
/* FCCU NCF inputs (RM Addendum Table 2-22) */
#define MPC5744P_NCF_XBIC0          38
#define MPC5744P_NCF_XBIC1          59
#define MPC5744P_NUM_XBIC           2
#define MPC5744P_CRC_BASE           0xFFF64000
#define MPC5744P_SSCM_BASE          0xFFFF8000
#define MPC5744P_BAM_BASE           0xFFFFC000
/* Emulator-only test device, in a slot Table 5-1 lists as reserved */
#define MPC5744P_TESTDEV_BASE       0xFFF70000

#define MPC5744P_IRCOSC_HZ          16000000
/* The DEVKIT-MPC5744P crystal (plan D7) */
#define MPC5744P_XOSC_HZ            40000000

#define MPC5744P_NUM_LINFLEXD       2
#define MPC5744P_NUM_FLEXCAN        3
#define MPC5744P_NUM_FLEXPWM        2
#define MPC5744P_NUM_DSPI           4

/* SRX_0 and SRX_1 (7.10.5), vectors 570-575 and 582-587 (Table 7-16) */
#define MPC5744P_SRX0_BASE          0xFFE5C000
#define MPC5744P_SRX1_BASE          0xFBE5C000
#define MPC5744P_NUM_SRX            2
#define MPC5744P_IRQ_SRX0           570
#define MPC5744P_IRQ_SRX1           582

/* INTC vectors (MPC5744PRM Table 7-16) */
/* SWT_0 and STM_0 vectors: not checked against Table 22-x locally */
#define MPC5744P_IRQ_SWT0           32
#define MPC5744P_IRQ_STM0_CH0       36
#define MPC5744P_IRQ_ENET0_TIMER    216     /* then TX, RX, error */
#define MPC5744P_IRQ_FLEXRAY0       453     /* 10 vectors, Table 7-28 */
#define MPC5744P_FLEXRAY0_BASE      0xFFE50000
#define MPC5744P_IRQ_EDMA_ERR       52
#define MPC5744P_IRQ_EDMA_CH0       53
#define MPC5744P_IRQ_PIT0_CH0       226
#define MPC5744P_IRQ_XOSC           242
#define MPC5744P_IRQ_MC_ME_SAFE     251     /* to 254 */
#define MPC5744P_IRQ_MC_RGM         255
#define MPC5744P_IRQ_SIUL2_EIRQ0     243
#define MPC5744P_IRQ_DSPI0          259
#define MPC5744P_IRQ_DSPI_STRIDE    9
#define MPC5744P_IRQ_LINFLEXD0      376
#define MPC5744P_IRQ_LINFLEXD_STRIDE 4
/*
 * ADC_n: EOC, ER, WD at 496 + 4n + 0/1/2. ADC_1 EOC = 500 is checked; the
 * rest follows the stride and is not checked against the RM's table here.
 */
#define MPC5744P_IRQ_ADC0_EOC        496
#define MPC5744P_IRQ_ADC_STRIDE      4
#define MPC5744P_IRQ_ADC1_EOC        500
#define MPC5744P_IRQ_CAN0           520
#define MPC5744P_IRQ_CAN_STRIDE     13
#define MPC5744P_IRQ_FLEXPWM0       655
#define MPC5744P_IRQ_FLEXPWM1       670
#define MPC5744P_IRQ_ETIMER0        611     /* TC0IR-TC5IR, then WTIF 619 */
#define MPC5744P_IRQ_ETIMER0_WTIF   619
#define MPC5744P_IRQ_ETIMER0_RCF    621
#define MPC5744P_IRQ_ETIMER1        622
#define MPC5744P_IRQ_ETIMER1_RCF    632
#define MPC5744P_IRQ_ETIMER2        633
#define MPC5744P_IRQ_ETIMER2_RCF    643
#define MPC5744P_IRQ_CTU0           700     /* MRS, T0-7, FIFO0-3, ADC, ERR */
#define MPC5744P_IRQ_CTU1           716
#define MPC5744P_IRQ_SGEN           732
#define MPC5744P_IRQ_SIPI0_CH0      594     /* channels 0-3 */
#define MPC5744P_IRQ_SIPI0_ERR1     602     /* then ERR2, trigger */
#define MPC5744P_IRQ_LFAST0_TX      605     /* then five in a row */
#define MPC5744P_NO_KERNEL_ENTRY    UINT64_MAX

struct MPC5744PSoCState {
    SysBusDevice parent_obj;

    /* Properties */
    char *cpu_type;
    bool test_device;
    bool boot_tlb_map;

    /*
     * Start address used when no boot sector holds a valid RCHW, set by
     * the board from -kernel (MPC5744P_NO_KERNEL_ENTRY when none).
     */
    uint64_t kernel_entry;

    PowerPCCPU *cpu;
    Clock *ircosc;
    Clock *xosc;

    MemoryRegion utest;
    MemoryRegion dflash;
    MemoryRegion cflash;
    MemoryRegion cflash_mirror;
    MemoryRegion sram;
    MemoryRegion dmem;
    MemoryRegion cpu_view;
    MemoryRegion dmem_cpu_port;

    MPC5744PLinFlexDState linflexd[MPC5744P_NUM_LINFLEXD];
    MPC5744PSWTState swt;
    MPC5744PINTCState intc;
    MPC5744PPITState pit;
    MPC5744PSTMState stm;
    MPC5744PFlexCANState flexcan[MPC5744P_NUM_FLEXCAN];
    IMXFECState enet;
    MPC57xxDSPIState dspi[MPC5744P_NUM_DSPI];
    MPC5744PSRXState srx[MPC5744P_NUM_SRX];
    MPC5744PADCState adc[MPC5744P_NUM_ADC];
    MPC5744PEDMAState edma;
    MPC5744PDMAMUXState dmamux[2];
    MPC5744PFlexPWMState flexpwm[MPC5744P_NUM_FLEXPWM];
    MPC5744PETimerState etimer[MPC5744P_NUM_ETIMER];
    MPC5744PCTUState ctu[MPC5744P_NUM_CTU];
    MPC5744PSGENState sgen;
    MPC5744PCGMState cgm;
    MPC5744PMCMEState mc_me;
    MPC5744PRGMState rgm;
    MPC5744PPCUState pcu;
    MPC5744PPlatformState platform[MPC5744P_NUM_PLATFORM];
    MPC5744PWKPUState wkpu;
    MPC5744PCMUState cmu[MPC5744P_NUM_CMU];
    MPC57xxSIUL2State siul2;
    MPC5744PSSCMState sscm;
    MPC5744PFlexRayState flexray;
    MPC5744PSIPIState sipi;
    MPC5744PLFastState lfast;
    MPC5744PCRCState crc;
    MPC5744PFCCUState fccu;
    MPC5744PMEMUState memu;
    MPC5744PEIMState eim;
    MPC5744PSTCU2State stcu2;
    MPC5744PSMPUState smpu;
    MPC5744PXBICState xbic[MPC5744P_NUM_XBIC];
    E200TestDevState testdev;

    /* NMIOUT of the FCCU (Addendum Figure 3-6), by MPC5744P_NMI_* */
    bool nmi_in[3];
};

#endif
