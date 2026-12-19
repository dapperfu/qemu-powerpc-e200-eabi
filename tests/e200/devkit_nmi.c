/*
 * NMI test for devkit-mpc5744p: an FCCU fault with the NMI reaction
 * reaches the core as a non-maskable machine check.
 *
 * e200 fork only; this is not an upstream QEMU file and not for upstream
 * (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md, Q7.
 *
 * It builds as Book E code (e200z446n3, e200z760n3) and as VLE code
 * (e200z4251n3), and runs with -M devkit-mpc5744p,test-device=on. The
 * last line is "devkit-mpc5744p nmi: PASS" or "... FAIL".
 *
 *   - FCCU NCF[7] with its NMI reaction (FCCU_NMI_EN0) and no alarm
 *     timeout (NCF_TOE0), so a fake fault (NCFF) puts the FCCU in its
 *     Fault state and asserts NMIOUT (MPC5744PRM Addendum 3.6, 3.8.27);
 *   - NMIOUT is masked while the chip is in the DRUN mode it entered
 *     from reset and software has requested no other mode (Addendum
 *     3.7.5): the fault is not taken until a DRUN request;
 *   - p_nmi_b is a machine check that sets MCSR[NMI] (e200z4RM
 *     5.7.2.1.2, Table 2-7) and that MSR[ME] = 0 does not hold back.
 * The handler clears the fault, which takes NMIOUT down for the next
 * edge.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "devkit.h"

#if DEVKIT_VLE
#define TEST_NAME   "VLE"
#else
#define TEST_NAME   "Book E"
#endif

#define FCCU            0xFBF58000u
#define FCCU_CTRL       (FCCU + 0x000)
#define FCCU_CTRLK      (FCCU + 0x004)
#define FCCU_NCF_S0     (FCCU + 0x080)
#define FCCU_NCFK       (FCCU + 0x090)
#define FCCU_NCF_TOE0   (FCCU + 0x0A4)
#define FCCU_STAT       (FCCU + 0x0C0)
#define FCCU_NCFF       (FCCU + 0x0DC)
#define FCCU_TRANS_LOCK (FCCU + 0x0F0)
#define FCCU_NMI_EN0    (FCCU + 0x10C)
#define OPS_MASK        0xC0u
#define OPS_SUCCESS     0xC0u
#define STAT_FAULT      3u
#define NCF             7

#define ME_MCTL         0xFFFB8004u
#define ME_GS           0xFFFB8000u
#define ME_GS_MTRANS    0x08000000u

#define SPR_MCSR        572
#define MCSR_NMI        0x00100000u
#define MSR_ME          0x00001000u

/* volatile: written by the machine check handler, read by main */
static volatile uint32_t mchecks;
static volatile uint32_t mcsr_seen;     /* volatile: as mchecks */

static void mtspr_mcsr(uint32_t v)
{
    __asm__ volatile("mtspr %0, %1" : : "i"(SPR_MCSR), "r"(v));
}

static void mtmsr(uint32_t v)
{
#if DEVKIT_VLE
    __asm__ volatile("mtmsr %0; se_isync" : : "r"(v) : "memory");
#else
    __asm__ volatile("mtmsr %0; isync" : : "r"(v) : "memory");
#endif
}

static void fccu_op(uint32_t key, uint32_t op)
{
    int i;

    REG32(FCCU_CTRLK) = key;
    REG32(FCCU_CTRL) = op;
    for (i = 0; (REG32(FCCU_CTRL) & OPS_MASK) != OPS_SUCCESS; i++) {
        if (i == POLL_LIMIT) {
            die(0x7d);
        }
    }
}

static void clear_fault(void)
{
    REG32(FCCU_NCFK) = 0xAB3498FEu;
    REG32(FCCU_NCF_S0) = 1u << NCF;
}

static void mcheck(unsigned slot, struct exc_frame *f)
{
    mcsr_seen = mfspr(SPR_MCSR);
    mtspr_mcsr(mcsr_seen);
    clear_fault();
    mchecks++;
}

static void spin(void)
{
    volatile int i;     /* volatile: a delay loop the compiler keeps */

    for (i = 0; i < 1000; i++) {
    }
}

int main(void)
{
    int i;

    uart_init();
    uart_puts("devkit-mpc5744p " TEST_NAME " NMI test\n");
    __exc_handlers[EXC_MCHECK] = mcheck;

    /* CONFIG: NMI for NCF[7], straight to Fault; back to NORMAL */
    REG32(FCCU_TRANS_LOCK) = 0xBC;
    fccu_op(0x913756AFu, 1);
    REG32(FCCU_NMI_EN0) = 1u << NCF;
    REG32(FCCU_NCF_TOE0) &= ~(1u << NCF);
    fccu_op(0x825A132Bu, 2);

    /* Masked: no mode request since the reset */
    REG32(FCCU_NCFF) = NCF;
    fccu_op(0, 3);
    check_eq("FCCU in Fault", REG32(FCCU_STAT) & 7, STAT_FAULT);
    spin();
    check_eq("no NMI while masked", mchecks, 0);

    /* A DRUN request unmasks NMIOUT */
    REG32(ME_MCTL) = 0x30005AF0u;
    REG32(ME_MCTL) = 0x3000A50Fu;
    for (i = 0; REG32(ME_GS) & ME_GS_MTRANS; i++) {
        if (i == POLL_LIMIT) {
            die(0x7e);
        }
    }
    spin();
    check_eq("NMI taken after the mode request", mchecks, 1);
    check_eq("MCSR[NMI]", mcsr_seen, MCSR_NMI);
    check_eq("MCSR cleared", mfspr(SPR_MCSR), 0);
    fccu_op(0, 3);
    check_eq("FCCU back to Normal", REG32(FCCU_STAT) & 7, 0);

    /* MSR[ME] = 0 does not hold an NMI back */
    mtmsr(mfmsr() & ~MSR_ME);
    REG32(FCCU_NCFF) = NCF;
    spin();
    check_eq("NMI taken with MSR[ME] = 0", mchecks, 2);
    check_eq("MCSR[NMI] again", mcsr_seen, MCSR_NMI);
    mtmsr(mfmsr() | MSR_ME);

    uart_puts(failures ? "devkit-mpc5744p nmi: FAIL\n"
                       : "devkit-mpc5744p nmi: PASS\n");
    return failures;
}
