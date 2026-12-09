/*
 * qtest for the S32R274/S32R372 Mode Entry Module (MC_ME)
 *
 * e200 fork only; not an upstream QEMU file and never to be submitted
 * there (docs/devel/code-provenance.rst).
 *
 * Expected values, from S32R274RM Rev. 5.1 (2021-06), chapter 67, and
 * S32R372RM Rev. 3.2 (2018-11), chapter 57:
 *   - reset values of the memory map: GS 0x3013_0010, MCTL 0x3000_A50F,
 *     ME 0x0000_801D, SAFE_MC 0x0093_0010, the other mode
 *     configurations 0x0013_0010 (p. 3423-3427 (PDF 3433-3437));
 *   - MCTL reads the inverted key and takes word writes only (67.3.2);
 *   - invalid requests: S_NMA, S_DMA and S_MRI in IMTS, I_IMODE in IS
 *     (67.3.4, 67.3.6, 67.4.6.2); legal targets of 67.4.2;
 *   - CS bits: S_CORE1 z4a 0x2, S_CORE2 z7a 0x4, S_CORE3 z7b 0x8
 *     (67.3.55); CCTLn bit m enables the core in mode m (67.3.56);
 *   - CADDRn[RMC]: the core is reset at the next mode change that runs
 *     it, and starts at CADDRn[ADDR] (67.3.59); without RMC a core
 *     enabled for the first time starts at the BAM (67.3.56), and a
 *     disabled core is frozen, so it resumes;
 *   - the S32R372 has no CCTL1 and CADDR1 (S32R372RM, MC_ME memory map,
 *     p. 2371-2374 (PDF 2379-2382)).
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"
#include "qobject/qdict.h"

#define SOC         "/machine/soc"

#define MC_ME       0xFFFB8000
#define ME_GS       (MC_ME + 0x000)
#define ME_MCTL     (MC_ME + 0x004)
#define ME_ME       (MC_ME + 0x008)
#define ME_IS       (MC_ME + 0x00C)
#define ME_IMTS     (MC_ME + 0x014)
#define ME_SAFE_MC  (MC_ME + 0x028)
#define ME_DRUN_MC  (MC_ME + 0x02C)
#define ME_RUN0_MC  (MC_ME + 0x030)
#define ME_PCTL(n)  (MC_ME + 0x0C0 + (n))
#define ME_CS       (MC_ME + 0x1C0)
#define ME_CCTL(n)  (MC_ME + 0x1C4 + 2 * (n))
#define ME_CADDR(n) (MC_ME + 0x1E0 + 4 * (n))

#define MODE_TEST   0x1
#define MODE_SAFE   0x2
#define MODE_DRUN   0x3
#define MODE_RUN0   0x4
#define MODE_RUN1   0x5

#define IS_I_IMODE  0x04
#define IS_I_MTC    0x01
#define IMTS_S_MRI  0x08
#define IMTS_S_DMA  0x04
#define IMTS_S_NMA  0x02

#define BAM         0xFFFFC000
#define RMC         0x1

/* RCHW halfword, a reserved halfword, then the start address */
static char *make_sector(uint16_t rchw, uint32_t start)
{
    uint8_t s[8] = {
        rchw >> 8, rchw, 0, 0, start >> 24, start >> 16, start >> 8, start,
    };
    GError *err = NULL;
    char *path;
    int fd;

    fd = g_file_open_tmp("s32r-mc-me-XXXXXX.bin", &path, &err);
    g_assert_no_error(err);
    g_assert_cmpint(write(fd, s, sizeof(s)), ==, sizeof(s));
    close(fd);
    return path;
}

static uint32_t soc_core_u32(QTestState *qts, const char *fmt, int core)
{
    g_autofree char *prop = g_strdup_printf(fmt, core);
    QDict *rsp = qtest_qmp(qts, "{ 'execute': 'qom-get', 'arguments': "
                           "{ 'path': %s, 'property': %s } }", SOC, prop);
    uint32_t value;

    g_assert(qdict_haskey(rsp, "return"));
    value = qdict_get_int(rsp, "return");
    qobject_unref(rsp);
    return value;
}

static bool core_running(QTestState *qts, int core)
{
    g_autofree char *prop = g_strdup_printf("core%d-running", core);

    return qtest_qom_get_bool(qts, SOC, prop);
}

static void request_mode(QTestState *qts, uint32_t mode)
{
    qtest_writel(qts, ME_MCTL, (mode << 28) | 0x5AF0);
    qtest_writel(qts, ME_MCTL, (mode << 28) | 0xA50F);
}

/* An S32R274 that boots Core_0 (z4a) from boot location 0 */
static QTestState *boot_s32r274(char **img)
{
    *img = make_sector(0x015A, 0x00F98100);
    return qtest_initf("-M s32r274 "
        "-device loader,file=%s,addr=0x00F98000,force-raw=on", *img);
}

static void test_reset_values(void)
{
    g_autofree char *img = NULL;
    QTestState *qts = boot_s32r274(&img);

    g_assert_cmphex(qtest_readl(qts, ME_GS), ==, 0x30130010);
    g_assert_cmphex(qtest_readl(qts, ME_MCTL), ==, 0x3000A50F);
    g_assert_cmphex(qtest_readl(qts, ME_ME), ==, 0x0000801D);
    g_assert_cmphex(qtest_readl(qts, ME_IS), ==, 0);
    g_assert_cmphex(qtest_readl(qts, ME_SAFE_MC), ==, 0x00930010);
    g_assert_cmphex(qtest_readl(qts, ME_DRUN_MC), ==, 0x00130010);
    g_assert_cmphex(qtest_readl(qts, ME_RUN0_MC), ==, 0x00130010);

    /* The boot leaves the boot core running, as the reset sequence */
    g_assert_cmphex(qtest_readl(qts, ME_CS), ==, 0x2);
    g_assert_cmphex(qtest_readw(qts, ME_CCTL(1)), ==, 0x00FE);
    g_assert_cmphex(qtest_readl(qts, ME_CADDR(1)), ==, 0x00F98100);
    g_assert_cmphex(qtest_readw(qts, ME_CCTL(2)), ==, 0);
    g_assert_cmphex(qtest_readw(qts, ME_CCTL(3)), ==, 0);

    /* CCTL0 is reserved; RESET, HALT0 and STOP0 bits stay 0 */
    qtest_writel(qts, ME_CCTL(0), 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, ME_CCTL(0)), ==, 0x000000FE);

    /* PCTL0-255, by byte */
    qtest_writeb(qts, ME_PCTL(255), 0x5A);
    g_assert_cmphex(qtest_readb(qts, ME_PCTL(255)), ==, 0x5A);
    g_assert_cmphex(qtest_readl(qts, ME_PCTL(252)), ==, 0x0000005A);

    /* ME keeps RESET_FUNC, SAFE, DRUN, RUN0 and RESET_DEST on */
    qtest_writel(qts, ME_ME, 0);
    g_assert_cmphex(qtest_readl(qts, ME_ME), ==, 0x0000801D);
    qtest_writel(qts, ME_ME, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, ME_ME), ==, 0x000085FF);
    qtest_quit(qts);
    unlink(img);
}

static void test_invalid_requests(void)
{
    g_autofree char *img = NULL;
    QTestState *qts = boot_s32r274(&img);

    /* Mode 1001 does not exist, whatever the key */
    qtest_writel(qts, ME_MCTL, 0x90000000);
    g_assert_cmphex(qtest_readl(qts, ME_IMTS), ==, IMTS_S_NMA);
    g_assert_cmphex(qtest_readl(qts, ME_IS), ==, IS_I_IMODE);
    qtest_writel(qts, ME_IMTS, 0xFFFFFFFF);
    qtest_writel(qts, ME_IS, 0xFFFFFFFF);

    /* RUN1 is disabled at reset */
    request_mode(qts, MODE_RUN1);
    g_assert_cmphex(qtest_readl(qts, ME_IMTS), ==, IMTS_S_DMA);
    qtest_writel(qts, ME_IMTS, 0xFFFFFFFF);

    /* DRUN is not entered from DRUN */
    request_mode(qts, MODE_DRUN);
    g_assert_cmphex(qtest_readl(qts, ME_IMTS), ==, IMTS_S_MRI);
    qtest_writel(qts, ME_IMTS, 0xFFFFFFFF);

    /* TEST, once enabled, only from DRUN */
    qtest_writel(qts, ME_ME, 0x0000801F);
    request_mode(qts, MODE_RUN0);
    g_assert_cmphex(qtest_readl(qts, ME_GS) >> 28, ==, MODE_RUN0);
    request_mode(qts, MODE_TEST);
    g_assert_cmphex(qtest_readl(qts, ME_IMTS), ==, IMTS_S_MRI);
    g_assert_cmphex(qtest_readl(qts, ME_GS) >> 28, ==, MODE_RUN0);

    /* MCTL ignores halfword writes and a wrong second key */
    qtest_writew(qts, ME_MCTL + 2, 0x5AF0);
    qtest_writel(qts, ME_MCTL, (MODE_SAFE << 28) | 0x5AF0);
    qtest_writel(qts, ME_MCTL, (MODE_SAFE << 28) | 0x1234);
    qtest_writel(qts, ME_MCTL, (MODE_SAFE << 28) | 0xA50F);
    g_assert_cmphex(qtest_readl(qts, ME_GS) >> 28, ==, MODE_RUN0);

    /* SAFE from RUN0, DRUN from SAFE */
    request_mode(qts, MODE_SAFE);
    g_assert_cmphex(qtest_readl(qts, ME_GS), ==, 0x20930010);
    request_mode(qts, MODE_DRUN);
    g_assert_cmphex(qtest_readl(qts, ME_GS) >> 28, ==, MODE_DRUN);
    qtest_quit(qts);
    unlink(img);
}

/*
 * Core_0 (z4a) boots; z7a starts at its CADDR with RMC, stops when a
 * mode does not run it and resumes, without a reset, when one does;
 * z7b, enabled without RMC for the first time, starts at the BAM.
 */
static void test_core_release(void)
{
    g_autofree char *img = NULL;
    QTestState *qts = boot_s32r274(&img);

    g_assert_true(core_running(qts, 0));
    g_assert_false(core_running(qts, 1));
    g_assert_false(core_running(qts, 2));

    qtest_writel(qts, ME_CADDR(2), 0x01040000 | RMC);
    qtest_writew(qts, ME_CCTL(2), 1 << MODE_RUN0);
    qtest_writel(qts, ME_IS, 0xFFFFFFFF);
    request_mode(qts, MODE_RUN0);
    g_assert_cmphex(qtest_readl(qts, ME_GS) >> 28, ==, MODE_RUN0);
    g_assert_cmphex(qtest_readl(qts, ME_IS), ==, IS_I_MTC);
    g_assert_cmphex(qtest_readl(qts, ME_CS), ==, 0x6);
    g_assert_cmphex(qtest_readl(qts, ME_CADDR(2)), ==, 0x01040000);
    g_assert_true(core_running(qts, 0));
    g_assert_true(core_running(qts, 1));
    g_assert_cmphex(soc_core_u32(qts, "core%d-start", 1), ==, 0x01040000);
    g_assert_cmpuint(soc_core_u32(qts, "core%d-starts", 1), ==, 1);
    /* The boot core keeps running without a new start */
    g_assert_cmpuint(soc_core_u32(qts, "core%d-starts", 0), ==, 1);

    /* RUN1 does not run z7a; back in RUN0 it resumes */
    qtest_writel(qts, ME_ME, 0x0000803D);
    request_mode(qts, MODE_RUN1);
    g_assert_cmphex(qtest_readl(qts, ME_CS), ==, 0x2);
    g_assert_false(core_running(qts, 1));
    request_mode(qts, MODE_RUN0);
    g_assert_true(core_running(qts, 1));
    g_assert_cmpuint(soc_core_u32(qts, "core%d-starts", 1), ==, 1);

    /* z7b, first time, no RMC: the BAM */
    qtest_writew(qts, ME_CCTL(3), 1 << MODE_RUN1);
    request_mode(qts, MODE_RUN1);
    g_assert_cmphex(qtest_readl(qts, ME_CS), ==, 0xA);
    g_assert_true(core_running(qts, 2));
    g_assert_cmphex(soc_core_u32(qts, "core%d-start", 2), ==, BAM);

    /* RMC restarts a running core */
    qtest_writel(qts, ME_CADDR(3), 0x01080000 | RMC);
    request_mode(qts, MODE_RUN1);
    g_assert_cmphex(soc_core_u32(qts, "core%d-start", 2), ==, 0x01080000);
    g_assert_cmpuint(soc_core_u32(qts, "core%d-starts", 2), ==, 2);

    /* A system reset puts back the reset sequence's state */
    qtest_qmp_assert_success(qts, "{'execute': 'system_reset'}");
    qtest_qmp_eventwait(qts, "RESET");
    g_assert_cmphex(qtest_readl(qts, ME_GS), ==, 0x30130010);
    g_assert_cmphex(qtest_readl(qts, ME_CS), ==, 0x2);
    g_assert_false(core_running(qts, 1));
    g_assert_false(core_running(qts, 2));
    qtest_quit(qts);
    unlink(img);
}

/* S32R372: no CCTL1 or CADDR1; CCTL3 and CADDR3 drive Core_2 (z7b) */
static void test_s32r372(void)
{
    g_autofree char *img = make_sector(0x015A, 0x01000100);
    QTestState *qts;

    qts = qtest_initf("-M s32r372 "
        "-device loader,file=%s,addr=0x01000000,force-raw=on", img);
    g_assert_cmphex(qtest_readl(qts, ME_CS), ==, 0x4);
    g_assert_cmphex(qtest_readw(qts, ME_CCTL(2)), ==, 0x00FE);
    g_assert_cmphex(qtest_readl(qts, ME_CADDR(2)), ==, 0x01000100);

    qtest_writew(qts, ME_CCTL(1), 0x00FE);
    qtest_writel(qts, ME_CADDR(1), 0x01040000 | RMC);
    g_assert_cmphex(qtest_readw(qts, ME_CCTL(1)), ==, 0);
    g_assert_cmphex(qtest_readl(qts, ME_CADDR(1)), ==, 0);

    qtest_writel(qts, ME_CADDR(3), 0x010C0000 | RMC);
    qtest_writew(qts, ME_CCTL(3), 1 << MODE_RUN0);
    request_mode(qts, MODE_RUN0);
    g_assert_cmphex(qtest_readl(qts, ME_CS), ==, 0xC);
    g_assert_true(core_running(qts, 0));
    g_assert_true(core_running(qts, 1));
    g_assert_cmphex(soc_core_u32(qts, "core%d-start", 1), ==, 0x010C0000);
    qtest_quit(qts);
    unlink(img);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/s32r-mc-me/reset-values", test_reset_values);
    qtest_add_func("/s32r-mc-me/invalid-requests", test_invalid_requests);
    qtest_add_func("/s32r-mc-me/core-release", test_core_release);
    qtest_add_func("/s32r-mc-me/s32r372", test_s32r372);

    return g_test_run();
}
