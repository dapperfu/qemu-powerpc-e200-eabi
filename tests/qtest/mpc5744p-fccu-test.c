/*
 * qtest for the MPC5744P fault collection and control unit (FCCU)
 *
 * e200 fork only (github.com/dapperfu/qemu, branch e200-vle-mpc5744p).
 * Written with AI assistance; under docs/devel/code-provenance.rst it must
 * never be submitted to upstream QEMU. Plan: plans/qemu-mpc5744p.md, Q10.
 *
 * Expected values come from the MPC5744P RM Addendum Rev. 2 chapter 3
 * (registers 3.8, state machine 3.7.2, EOUT protocols 3.7.8) and the
 * chip-specific reset values of 2.4.13 and 2.4.14. CLKSAFE is 16 MHz.
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"

#define FCCU_PATH       "/machine/soc/fccu"
#define FCCU_BASE       0xFBF58000
#define CTRL            (FCCU_BASE + 0x000)
#define CTRLK           (FCCU_BASE + 0x004)
#define CFG             (FCCU_BASE + 0x008)
#define NCF_CFG0        (FCCU_BASE + 0x01C)
#define NCF_S0          (FCCU_BASE + 0x080)
#define NCFK            (FCCU_BASE + 0x090)
#define NCF_E0          (FCCU_BASE + 0x094)
#define NCF_E1          (FCCU_BASE + 0x098)
#define NCF_E2          (FCCU_BASE + 0x09C)
#define NCF_TOE0        (FCCU_BASE + 0x0A4)
#define NCF_TO          (FCCU_BASE + 0x0B4)
#define CFG_TO          (FCCU_BASE + 0x0B8)
#define STAT            (FCCU_BASE + 0x0C0)
#define N2AF            (FCCU_BASE + 0x0C4)
#define A2FF            (FCCU_BASE + 0x0C8)
#define N2FF            (FCCU_BASE + 0x0CC)
#define NCFF            (FCCU_BASE + 0x0DC)
#define IRQ_STAT        (FCCU_BASE + 0x0E0)
#define IRQ_EN          (FCCU_BASE + 0x0E4)
#define TRANS_LOCK      (FCCU_BASE + 0x0F0)
#define IRQ_ALARM_EN0   (FCCU_BASE + 0x0FC)
#define EOUT_SIG_EN0    (FCCU_BASE + 0x11C)

#define OPS_MASK        0xC0
#define OPS_ABORTED     0x80
#define OPS_SUCCESS     0xC0

#define ST_NORMAL       0
#define ST_CONFIG       1
#define ST_ALARM        2
#define ST_FAULT        3

#define CFG_SET_AFTER_RESET 0x01000000
#define CFG_FOM_BISTABLE    0x00000080

/* Fault-output timer T_min with DELTA_T = 0 (3.8.25) */
#define TMIN_NS         250000

static void run_op(QTestState *qts, uint32_t key, uint32_t op)
{
    if (key) {
        qtest_writel(qts, CTRLK, key);
    }
    qtest_writel(qts, CTRL, op);
}

static uint32_t fccu_state(QTestState *qts)
{
    run_op(qts, 0, 3);
    g_assert_cmphex(qtest_readl(qts, CTRL) & OPS_MASK, ==, OPS_SUCCESS);
    return qtest_readl(qts, STAT) & 7;
}

static void enter_config(QTestState *qts)
{
    qtest_writel(qts, TRANS_LOCK, 0xBC);
    run_op(qts, 0x913756AF, 1);
    g_assert_cmphex(qtest_readl(qts, CTRL) & OPS_MASK, ==, OPS_SUCCESS);
    g_assert_cmpuint(fccu_state(qts), ==, ST_CONFIG);
}

static void leave_config(QTestState *qts)
{
    run_op(qts, 0x825A132B, 2);
    g_assert_cmphex(qtest_readl(qts, CTRL) & OPS_MASK, ==, OPS_SUCCESS);
}

static void clear_ncf(QTestState *qts, uint32_t bits)
{
    qtest_writel(qts, NCFK, 0xAB3498FE);
    qtest_writel(qts, NCF_S0, bits);
    g_assert_cmphex(qtest_readl(qts, CTRL) & OPS_MASK, ==, OPS_SUCCESS);
}

static void test_reset_values(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    g_assert_cmphex(qtest_readl(qts, CTRL), ==, 0x000000C0);
    g_assert_cmphex(qtest_readl(qts, CTRLK), ==, 0);
    g_assert_cmphex(qtest_readl(qts, CFG), ==, 0x0000003F);
    g_assert_cmphex(qtest_readl(qts, NCF_CFG0), ==, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, NCF_E0), ==, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, NCF_E1), ==, 0x0778003F);
    g_assert_cmphex(qtest_readl(qts, NCF_E2), ==, 0x00000720);
    g_assert_cmphex(qtest_readl(qts, NCF_TO), ==, 0x0000FFFF);
    g_assert_cmphex(qtest_readl(qts, CFG_TO), ==, 6);
    g_assert_cmphex(qtest_readl(qts, NCF_S0), ==, 0);
    g_assert_cmphex(qtest_readl(qts, STAT), ==, 0x00000010);
    g_assert_cmphex(qtest_readl(qts, IRQ_STAT), ==, 0);
    /* EOUT inactive after reset: STAT shows only the state */
    g_assert_cmpuint(fccu_state(qts), ==, ST_NORMAL);
    g_assert_cmphex(qtest_readl(qts, STAT), ==, ST_NORMAL);
    qtest_quit(qts);
}

static void test_config_keys(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* Transiently locked after reset: OP1 aborts even with its key */
    run_op(qts, 0x913756AF, 1);
    g_assert_cmphex(qtest_readl(qts, CTRL) & OPS_MASK, ==, OPS_ABORTED);
    g_assert_cmpuint(fccu_state(qts), ==, ST_NORMAL);

    /* Unlocked but without the CTRLK key: aborted */
    qtest_writel(qts, TRANS_LOCK, 0xBC);
    run_op(qts, 0, 1);
    g_assert_cmphex(qtest_readl(qts, CTRL) & OPS_MASK, ==, OPS_ABORTED);

    /* Configuration registers are not writable in NORMAL state */
    qtest_writel(qts, NCF_TO, 0x1234);
    g_assert_cmphex(qtest_readl(qts, NCF_TO), ==, 0xFFFF);

    enter_config(qts);
    qtest_writel(qts, NCF_TO, 0x1234);
    g_assert_cmphex(qtest_readl(qts, NCF_TO), ==, 0x1234);

    /* OP2 without its key is aborted and FCCU stays in CONFIG */
    run_op(qts, 0, 2);
    g_assert_cmphex(qtest_readl(qts, CTRL) & OPS_MASK, ==, OPS_ABORTED);
    g_assert_cmpuint(fccu_state(qts), ==, ST_CONFIG);

    leave_config(qts);
    g_assert_cmpuint(fccu_state(qts), ==, ST_NORMAL);
    g_assert_cmphex(qtest_readl(qts, NCF_TO), ==, 0x1234);
    g_assert_cmphex(qtest_readl(qts, IRQ_STAT), ==, 0);

    /* OP15 sets OPS to idle */
    run_op(qts, 0, 15);
    g_assert_cmphex(qtest_readl(qts, CTRL) & OPS_MASK, ==, 0);
    qtest_quit(qts);
}

static void test_config_timeout(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* CFG_TO = 0: T_max = 2^10 / 16 MHz = 64 us (3.8.11) */
    qtest_writel(qts, CFG_TO, 0);
    qtest_writel(qts, IRQ_EN, 1);
    enter_config(qts);
    qtest_writel(qts, NCF_TO, 0x1234);
    qtest_writel(qts, CFG, 0x3F | CFG_SET_AFTER_RESET);

    qtest_clock_step(qts, 60000);
    g_assert_cmpuint(fccu_state(qts), ==, ST_CONFIG);
    qtest_clock_step(qts, 5000);
    g_assert_cmpuint(fccu_state(qts), ==, ST_NORMAL);

    /* Configuration registers back to reset, CFG to its C value */
    g_assert_cmphex(qtest_readl(qts, NCF_TO), ==, 0xFFFF);
    g_assert_cmphex(qtest_readl(qts, CFG), ==, 0x00000008);
    g_assert_cmphex(qtest_readl(qts, CFG_TO), ==, 6);
    g_assert_cmphex(qtest_readl(qts, IRQ_STAT), ==, 1);
    qtest_writel(qts, IRQ_STAT, 1);
    g_assert_cmphex(qtest_readl(qts, IRQ_STAT), ==, 0);
    qtest_quit(qts);
}

static void test_fake_fault(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* NCF[7]: alarm enabled by reset, 100 us timeout, alarm IRQ */
    enter_config(qts);
    qtest_writel(qts, NCF_TO, 1600);
    qtest_writel(qts, IRQ_ALARM_EN0, 1u << 7);
    leave_config(qts);

    qtest_writel(qts, NCFF, 7);
    g_assert_cmphex(qtest_readl(qts, NCF_S0), ==, 1u << 7);
    g_assert_cmpuint(fccu_state(qts), ==, ST_ALARM);
    g_assert_cmphex(qtest_readl(qts, N2AF), ==, 8);
    g_assert_cmphex(qtest_readl(qts, IRQ_STAT), ==, 2);

    qtest_clock_step(qts, 90000);
    g_assert_cmpuint(fccu_state(qts), ==, ST_ALARM);
    qtest_clock_step(qts, 20000);
    g_assert_cmpuint(fccu_state(qts), ==, ST_FAULT);
    g_assert_cmphex(qtest_readl(qts, STAT) & 8, ==, 8);
    g_assert_cmphex(qtest_readl(qts, A2FF), ==, 0x208);

    /* Without the NCFK key the clear is aborted */
    qtest_writel(qts, NCF_S0, 1u << 7);
    g_assert_cmphex(qtest_readl(qts, CTRL) & OPS_MASK, ==, OPS_ABORTED);
    g_assert_cmphex(qtest_readl(qts, NCF_S0), ==, 1u << 7);

    clear_ncf(qts, 1u << 7);
    g_assert_cmphex(qtest_readl(qts, NCF_S0), ==, 0);
    g_assert_cmpuint(fccu_state(qts), ==, ST_NORMAL);
    g_assert_cmphex(qtest_readl(qts, IRQ_STAT), ==, 0);

    /* OP13 clears the freeze registers */
    run_op(qts, 0, 13);
    g_assert_cmphex(qtest_readl(qts, N2AF), ==, 0);
    g_assert_cmphex(qtest_readl(qts, A2FF), ==, 0);
    qtest_quit(qts);
}

static void test_external_ncf(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* NCF[14] (SWT_0), software-recoverable: stays latched */
    qtest_set_irq_in(qts, FCCU_PATH, "ncf", 14, 1);
    g_assert_cmpuint(fccu_state(qts), ==, ST_ALARM);
    qtest_set_irq_in(qts, FCCU_PATH, "ncf", 14, 0);
    g_assert_cmphex(qtest_readl(qts, NCF_S0), ==, 1u << 14);
    clear_ncf(qts, 1u << 14);
    g_assert_cmpuint(fccu_state(qts), ==, ST_NORMAL);

    /* Hardware-recoverable: the status follows the input */
    enter_config(qts);
    qtest_writel(qts, NCF_CFG0, ~(1u << 14));
    leave_config(qts);
    qtest_set_irq_in(qts, FCCU_PATH, "ncf", 14, 1);
    g_assert_cmpuint(fccu_state(qts), ==, ST_ALARM);
    qtest_set_irq_in(qts, FCCU_PATH, "ncf", 14, 0);
    g_assert_cmphex(qtest_readl(qts, NCF_S0), ==, 0);
    g_assert_cmpuint(fccu_state(qts), ==, ST_NORMAL);
    qtest_quit(qts);
}

static void test_eout(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_irq_intercept_out_named(qts, FCCU_PATH, "eout");

    /* Bistable, NCF[7] straight to FAULT with EOUT signalling */
    enter_config(qts);
    qtest_writel(qts, CFG, 0x3F | CFG_SET_AFTER_RESET | CFG_FOM_BISTABLE);
    qtest_writel(qts, NCF_TOE0, ~(1u << 7));
    qtest_writel(qts, EOUT_SIG_EN0, 1u << 7);
    leave_config(qts);

    /* Non-faulty: EOUT[1:0] = 01 */
    g_assert_true(qtest_get_irq(qts, 0));
    g_assert_false(qtest_get_irq(qts, 1));

    qtest_writel(qts, NCFF, 7);
    g_assert_cmpuint(fccu_state(qts), ==, ST_FAULT);
    g_assert_cmphex(qtest_readl(qts, N2FF), ==, 0x208);
    /* Faulty: EOUT[1:0] = 10, also in STAT[PhysicErrorPin] */
    g_assert_false(qtest_get_irq(qts, 0));
    g_assert_true(qtest_get_irq(qts, 1));
    g_assert_cmphex(qtest_readl(qts, STAT), ==, 0x20 | 8 | ST_FAULT);

    /* Cleared at once: the faulty indication lasts T_min */
    clear_ncf(qts, 1u << 7);
    g_assert_cmpuint(fccu_state(qts), ==, ST_NORMAL);
    g_assert_false(qtest_get_irq(qts, 0));
    qtest_clock_step(qts, TMIN_NS + 1000);
    g_assert_true(qtest_get_irq(qts, 0));
    g_assert_false(qtest_get_irq(qts, 1));

    /* Dual-rail, prescaler 0: 10/01 every 2048 / 16 MHz = 128 us */
    enter_config(qts);
    qtest_writel(qts, CFG, CFG_SET_AFTER_RESET);
    leave_config(qts);
    g_assert_cmpint(qtest_get_irq(qts, 0), !=, qtest_get_irq(qts, 1));
    {
        bool e0 = qtest_get_irq(qts, 0);

        qtest_clock_step(qts, 128000);
        g_assert_cmpint(qtest_get_irq(qts, 0), ==, !e0);
        g_assert_cmpint(qtest_get_irq(qts, 1), ==, e0);
    }
    qtest_quit(qts);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/mpc5744p-fccu/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-fccu/config-keys", test_config_keys);
    qtest_add_func("/mpc5744p-fccu/config-timeout", test_config_timeout);
    qtest_add_func("/mpc5744p-fccu/fake-fault", test_fake_fault);
    qtest_add_func("/mpc5744p-fccu/external-ncf", test_external_ncf);
    qtest_add_func("/mpc5744p-fccu/eout", test_eout);

    return g_test_run();
}
