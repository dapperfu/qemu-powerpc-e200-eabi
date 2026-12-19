/*
 * qtest for the MPC5744P Reset Generation Module (MC_RGM)
 *
 * e200 fork only; not an upstream QEMU file, and never to be submitted
 * there (docs/devel/code-provenance.rst). Plan: plans/qemu-mpc5744p.md,
 * Q6.
 *
 * Expected values come from MPC5744PRM Rev. 6: the MC_RGM memory map and
 * 54.3 (reset values, write-once and write-1-to-clear registers), 54.4.4-
 * 54.4.6 (functional resets, alternate events, escalation) and 59.4.2.1
 * (the RESET modes of MC_ME).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"
#include "qobject/qdict.h"

#define RGM         0xFFFA8000
#define DES         (RGM + 0x000)
#define DERD        (RGM + 0x010)
#define FES         (RGM + 0x300)
#define FERD        (RGM + 0x310)
#define FEAR        (RGM + 0x320)
#define FBRE        (RGM + 0x330)
#define FESS        (RGM + 0x340)
#define FRET        (RGM + 0x604)
#define DRET        (RGM + 0x608)

#define ME_GS       0xFFFB8000
#define ME_MCTL     0xFFFB8004
#define ME_IS       0xFFFB800C

#define DES_POR         0x00000001
#define DES_SOFT_DEST   0x00000008
#define DES_EDR         0x00000100
#define FES_EXR         0x00000001
#define FES_SOFT_FUNC   0x00000008

static void request(QTestState *qts, unsigned mode)
{
    qtest_writel(qts, ME_MCTL, (mode << 28) | 0x5AF0);
    qtest_writel(qts, ME_MCTL, (mode << 28) | 0xA50F);
}

static void system_reset(QTestState *qts)
{
    qtest_qmp_assert_success(qts, "{'execute': 'system_reset'}");
    qtest_qmp_eventwait(qts, "RESET");
}

static void test_reset_values(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    g_assert_cmphex(qtest_readl(qts, DES), ==, DES_POR);
    g_assert_cmphex(qtest_readl(qts, DERD), ==, 0);
    g_assert_cmphex(qtest_readl(qts, FES), ==, 0);
    g_assert_cmphex(qtest_readl(qts, FERD), ==, 0);
    g_assert_cmphex(qtest_readl(qts, FEAR), ==, 0);
    g_assert_cmphex(qtest_readl(qts, FBRE), ==, 0x01800468);
    g_assert_cmphex(qtest_readl(qts, FESS), ==, 0x00000040);
    g_assert_cmphex(qtest_readb(qts, FRET), ==, 0x0F);
    g_assert_cmphex(qtest_readb(qts, DRET), ==, 0);
    /* F_POR clears on a write of 1 */
    qtest_writel(qts, DES, DES_POR);
    g_assert_cmphex(qtest_readl(qts, DES), ==, 0);
    qtest_quit(qts);
}

static void test_reset_causes(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* A reset nothing asked for is the RESET_B pin */
    system_reset(qts);
    g_assert_cmphex(qtest_readl(qts, DES), ==, DES_POR);
    g_assert_cmphex(qtest_readl(qts, FES), ==, FES_EXR);
    qtest_writel(qts, FES, FES_EXR);
    qtest_writel(qts, DES, DES_POR);

    /* MC_ME RESET: a software 'functional' reset */
    request(qts, 0);
    qtest_qmp_eventwait(qts, "RESET");
    g_assert_cmphex(qtest_readl(qts, FES), ==, FES_SOFT_FUNC);
    g_assert_cmphex(qtest_readl(qts, DES), ==, 0);
    qtest_writel(qts, FES, FES_SOFT_FUNC);

    /* 1111: a software 'destructive' reset, which also resets FEAR */
    qtest_writel(qts, FEAR, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, FEAR), ==, 0x01800400);
    request(qts, 0xF);
    qtest_qmp_eventwait(qts, "RESET");
    g_assert_cmphex(qtest_readl(qts, DES), ==, DES_SOFT_DEST);
    g_assert_cmphex(qtest_readl(qts, FES), ==, 0);
    g_assert_cmphex(qtest_readl(qts, FEAR), ==, 0);
    qtest_quit(qts);
}

static void test_alternate_safe(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    /* FERD is written once: the second write is lost */
    qtest_writel(qts, FERD, FES_SOFT_FUNC);
    qtest_writel(qts, FERD, 0);
    g_assert_cmphex(qtest_readl(qts, FERD), ==, FES_SOFT_FUNC);

    /* A disabled reset with FEAR 0 is a SAFE mode request (Table 54-2) */
    request(qts, 0);
    g_assert_cmphex(qtest_readl(qts, FES), ==, FES_SOFT_FUNC);
    g_assert_cmphex(qtest_readl(qts, ME_GS) >> 28, ==, 2);
    g_assert_cmphex(qtest_readl(qts, ME_IS) & 0x02, ==, 0x02);
    /* I_SAFE cannot clear while the request stays (59.4.6.3) */
    qtest_writel(qts, ME_IS, 0x02);
    g_assert_cmphex(qtest_readl(qts, ME_IS) & 0x02, ==, 0x02);
    /* Nor can SAFE be left for DRUN (S_SEA) */
    request(qts, 3);
    g_assert_cmphex(qtest_readl(qts, 0xFFFB8014), ==, 0x01);
    qtest_writel(qts, FES, FES_SOFT_FUNC);
    qtest_writel(qts, ME_IS, 0x02);
    g_assert_cmphex(qtest_readl(qts, ME_IS) & 0x02, ==, 0);
    request(qts, 3);
    g_assert_cmphex(qtest_readl(qts, ME_GS) >> 28, ==, 3);
    qtest_quit(qts);
}

static void test_escalation(void)
{
    QTestState *qts = qtest_init("-M devkit-mpc5744p");

    qtest_writeb(qts, FRET, 2);
    qtest_writel(qts, DES, DES_POR);
    system_reset(qts);
    g_assert_cmphex(qtest_readl(qts, DES), ==, 0);
    system_reset(qts);
    g_assert_cmphex(qtest_readl(qts, DES), ==, DES_EDR);
    /* The 'destructive' reset puts FRET back to its reset value */
    g_assert_cmphex(qtest_readb(qts, FRET), ==, 0x0F);
    qtest_quit(qts);
}

static char *boot_image;

static void test_swt_reset(void)
{
    static const uint8_t img[8] = {
        0x00, 0x5A, 0x00, 0x00, 0x00, 0xFA, 0x00, 0x08,
    };
    GError *err = NULL;
    int fd = g_file_open_tmp("mpc5744p-rgm-XXXXXX.bin", &boot_image, &err);
    QTestState *qts;

    g_assert_no_error(err);
    g_assert_cmpint(write(fd, img, sizeof(img)), ==, sizeof(img));
    close(fd);
    qts = qtest_initf("-M devkit-mpc5744p -cpu e200z446n3 "
                      "-device loader,file=%s,addr=0x00FA0000,force-raw=on "
                      "-action watchdog=reset", boot_image);
    /* The SWT runs from reset and times out after 0x3FDE0 cycles */
    qtest_clock_step(qts, 20 * 1000 * 1000);
    qtest_qmp_eventwait(qts, "RESET");
    /* Not the RESET_B pin; the FCCU flag is an Open item of the plan */
    g_assert_cmphex(qtest_readl(qts, FES), ==, 0);
    qtest_quit(qts);
    unlink(boot_image);
    g_free(boot_image);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    qtest_add_func("/mpc5744p-rgm/reset-values", test_reset_values);
    qtest_add_func("/mpc5744p-rgm/reset-causes", test_reset_causes);
    qtest_add_func("/mpc5744p-rgm/alternate-safe", test_alternate_safe);
    qtest_add_func("/mpc5744p-rgm/escalation", test_escalation);
    qtest_add_func("/mpc5744p-rgm/swt-reset", test_swt_reset);
    return g_test_run();
}
