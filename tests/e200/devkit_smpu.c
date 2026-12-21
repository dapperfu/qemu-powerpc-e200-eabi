/*
 * SMPU_0 test for devkit-mpc5744p: a store the system memory protection
 * unit refuses to the core (logical master 0).
 * e200 fork only; this is not an upstream QEMU file and not for upstream
 * (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * It builds as Book E code (e200z446n3, e200z760n3) and as VLE code
 * (e200z4251n3), and runs with -M devkit-mpc5744p,test-device=on. The
 * last line is "devkit-mpc5744p smpu: PASS" or "... FAIL".
 *
 *   - SMPU_0 reset values: CESR0 0x8002 (disabled), CESR1 NRGD 4;
 *   - three descriptors: all of memory read/write for master 0 except a
 *     32-byte block, which descriptor 2 makes read-only;
 *   - with CESR0[GVLD] set, a load from the block passes, a store to it
 *     is refused: the block keeps its value, EAR0 holds its address,
 *     EDR0 names descriptor 2, a supervisor data write by master 0, and
 *     CESR0[MERR0] is set until it is written with 1;
 *   - a second refused store before that sets CESR1[MEOVR0] and leaves
 *     EAR0 alone.
 *
 * The core is not told of the refusal yet: e200 does nothing in
 * ppc_cpu_do_transaction_failed, so the store is dropped and execution
 * goes on. MPC5744PRM Table 15-27 (MCSR) has a load or store bus
 * error end in a machine check (MCSR[LD]/[ST], BUS_DRERR/BUS_WRERR);
 * 20.1.2 says DSI/ISI. When that is modelled, the store below has to be
 * caught (the machine check slot is fatal in devkit_crt0.S today).
 *
 * Register layouts cite MPC5744PRM Rev. 6 chapter 20.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "devkit.h"

#if DEVKIT_VLE
#define TEST_NAME   "VLE"
#else
#define TEST_NAME   "Book E"
#endif

#define SMPU_0          0xFC010000u
#define SMPU_CESR0      (SMPU_0 + 0x000)
#define SMPU_CESR1      (SMPU_0 + 0x004)
#define SMPU_EAR(n)     (SMPU_0 + 0x100 + 8 * (n))
#define SMPU_EDR(n)     (SMPU_0 + 0x104 + 8 * (n))
#define SMPU_RGD(n, w)  (SMPU_0 + 0x400 + 16 * (n) + 4 * (w))

#define CESR0_GVLD      0x00000001u
#define CESR_MASTER(n)  (0x80000000u >> (n))    /* MERR/MEOVR, bits 0-15 */
#define RGD_M0_RW       0xC0000000u             /* M0P r, w */
#define RGD_M0_R        0x80000000u
#define RGD_VLD         0x00000001u
/* EDR: EACD bit n = descriptor n, bit 24 reads 1, supervisor data write */
#define EDR_EACD(n)     (0x80000000u >> (n))
#define EDR_FIXED       0x00000080u
#define EDR_SUPER_DATA  0x00000060u
#define EDR_ERW         0x00000010u

/* The protected block; volatile: each access has to reach the bus */
static volatile uint32_t victim[8] __attribute__((aligned(32))) = {
    0x600DF00Du,
};

static void rgd_set(unsigned n, uint32_t start, uint32_t end, uint32_t perm)
{
    REG32(SMPU_RGD(n, 0)) = start;
    REG32(SMPU_RGD(n, 1)) = end;
    REG32(SMPU_RGD(n, 2)) = perm;
    REG32(SMPU_RGD(n, 3)) = RGD_VLD;
}

int main(void)
{
    uint32_t block = (uint32_t)(uintptr_t)victim;

    uart_init();
    uart_puts("devkit-mpc5744p " TEST_NAME " SMPU test\n");

    check_eq("CESR0 at reset", REG32(SMPU_CESR0), 0x00008002u);
    check_eq("CESR1 at reset", REG32(SMPU_CESR1), 0x00008004u);

    rgd_set(0, 0, block - 1, RGD_M0_RW);
    rgd_set(1, block + 32, 0xFFFFFFFFu, RGD_M0_RW);
    rgd_set(2, block, block + 31, RGD_M0_R);
    REG32(SMPU_CESR0) = CESR0_GVLD;
    check_eq("CESR0[GVLD]", REG32(SMPU_CESR0) & CESR0_GVLD, CESR0_GVLD);

    check_eq("granted load", victim[0], 0x600DF00Du);
    check_eq("no error yet", REG32(SMPU_CESR0) & CESR_MASTER(0), 0);

    victim[0] = 0xBAD0BAD0u;
    check_eq("refused store dropped", victim[0], 0x600DF00Du);
    check_eq("CESR0[MERR0]", REG32(SMPU_CESR0) & CESR_MASTER(0),
             CESR_MASTER(0));
    check_eq("EAR0", REG32(SMPU_EAR(0)), block);
    check_eq("EDR0", REG32(SMPU_EDR(0)),
             EDR_EACD(2) | EDR_FIXED | EDR_SUPER_DATA | EDR_ERW);

    /* A second error before MERR0 is cleared is an overrun */
    victim[1] = 0xBAD0BAD0u;
    check_eq("CESR1[MEOVR0]", REG32(SMPU_CESR1) & CESR_MASTER(0),
             CESR_MASTER(0));
    check_eq("EAR0 kept", REG32(SMPU_EAR(0)), block);

    REG32(SMPU_CESR0) = CESR_MASTER(0) | CESR0_GVLD;
    check_eq("MERR0 cleared", REG32(SMPU_CESR0) & CESR_MASTER(0), 0);

    /* Disabled, everything passes again */
    REG32(SMPU_CESR0) = 0;
    victim[0] = 0x12345678u;
    check_eq("store with SMPU off", victim[0], 0x12345678u);

    uart_puts(failures ? "devkit-mpc5744p smpu: FAIL\n"
                       : "devkit-mpc5744p smpu: PASS\n");
    return failures;
}
