/*
 * qtest for the S32R SoCs: memory map and boot location search
 *
 * e200 fork only; not an upstream QEMU file and never to be submitted
 * there (docs/devel/code-provenance.rst). Architecture record:
 * plans/e200/arch/spc56el-spc58-s32r.md.
 *
 * Expected values:
 *   - RCHW: BOOT_ID 0x5A in bits 8-15, VLE in bit 7, start address at
 *     offset 4; the lowest valid boot location wins.
 *     Reference: S32R372RM Rev. 3.2 (2018-11), p. 2324 (PDF 2332),
 *     54.5.5.2-54.5.5.3.
 *   - Boot locations, mirrors, SRAM and DMEM addresses.
 *     Reference: S32R372RM Rev. 3.2 (2018-11), attachment
 *     S32R372_memory_map.xlsx, sheet "NVM-Overlay, RAM & Local Memory".
 *
 * Copyright (c) 2026 the e200 fork authors.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "libqtest.h"
#include "qobject/qdict.h"

#define SOC "/machine/soc"

/* RCHW halfword, a reserved halfword, then the start address */
static char *make_sector(uint16_t rchw, uint32_t start)
{
    uint8_t s[8] = {
        rchw >> 8, rchw, 0, 0, start >> 24, start >> 16, start >> 8, start,
    };
    GError *err = NULL;
    char *path;
    int fd;

    fd = g_file_open_tmp("s32r-boot-XXXXXX.bin", &path, &err);
    g_assert_no_error(err);
    g_assert_cmpint(write(fd, s, sizeof(s)), ==, sizeof(s));
    close(fd);
    return path;
}

static uint32_t soc_get_u32(QTestState *qts, const char *prop)
{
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

/* No RCHW anywhere: erased flash, nothing starts */
static void test_s32r372_no_image(void)
{
    QTestState *qts = qtest_init("-M s32r372");

    g_assert_false(qtest_qom_get_bool(qts, SOC, "booted"));
    g_assert_false(core_running(qts, 0));
    g_assert_false(core_running(qts, 1));

    /* Erased flash and its mirrors read as all ones */
    g_assert_cmphex(qtest_readl(qts, 0x00400000), ==, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, 0x00800000), ==, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, 0x00A00000), ==, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, 0x00F98000), ==, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, 0x010FFFFC), ==, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, 0x08FA0000), ==, 0xFFFFFFFF);
    g_assert_cmphex(qtest_readl(qts, 0x090FFFFC), ==, 0xFFFFFFFF);

    /* Flash is read-only */
    qtest_writel(qts, 0x01000000, 0);
    g_assert_cmphex(qtest_readl(qts, 0x01000000), ==, 0xFFFFFFFF);

    /* SRAM, from first to last word, and the DMEM of both cores */
    qtest_writel(qts, 0x40000000, 0x12345678);
    qtest_writel(qts, 0x400FFFFC, 0x9ABCDEF0);
    qtest_writel(qts, 0x50810000, 0x11111111);
    qtest_writel(qts, 0x5082FFFC, 0x22222222);
    g_assert_cmphex(qtest_readl(qts, 0x40000000), ==, 0x12345678);
    g_assert_cmphex(qtest_readl(qts, 0x400FFFFC), ==, 0x9ABCDEF0);
    g_assert_cmphex(qtest_readl(qts, 0x50810000), ==, 0x11111111);
    g_assert_cmphex(qtest_readl(qts, 0x5082FFFC), ==, 0x22222222);
    qtest_quit(qts);
}

/*
 * A deactivated BOOT_ID (0x5B) at location 0 does not boot; the VLE
 * sector at location 2 wins over the one at location 4. Core_1 boots,
 * Core_2 stays halted.
 */
static void test_s32r372_search_order(void)
{
    g_autofree char *bad = make_sector(0x015B, 0x00F98010);
    g_autofree char *vle = make_sector(0x015A, 0x00FA0010);
    g_autofree char *later = make_sector(0x005A, 0x01000010);
    QTestState *qts;

    qts = qtest_initf("-M s32r372 "
        "-device loader,file=%s,addr=0x00F98000,force-raw=on "
        "-device loader,file=%s,addr=0x00FA0000,force-raw=on "
        "-device loader,file=%s,addr=0x01000000,force-raw=on",
        bad, vle, later);
    g_assert_true(qtest_qom_get_bool(qts, SOC, "booted"));
    g_assert_true(qtest_qom_get_bool(qts, SOC, "boot-vle"));
    g_assert_cmphex(soc_get_u32(qts, "boot-address"), ==, 0x00FA0010);
    g_assert_true(core_running(qts, 0));
    g_assert_false(core_running(qts, 1));

    /* The mirrors show the same bytes */
    g_assert_cmphex(qtest_readl(qts, 0x08FA0000), ==, 0x015A0000);
    g_assert_cmphex(qtest_readl(qts, 0x08FA0004), ==, 0x00FA0010);
    g_assert_cmphex(qtest_readl(qts, 0x09000000), ==, 0x005A0000);

    /* A system reset searches again */
    qtest_qmp_assert_success(qts, "{'execute': 'system_reset'}");
    qtest_qmp_eventwait(qts, "RESET");
    g_assert_cmphex(soc_get_u32(qts, "boot-address"), ==, 0x00FA0010);
    g_assert_true(core_running(qts, 0));
    g_assert_false(core_running(qts, 1));
    qtest_quit(qts);
    unlink(bad);
    unlink(vle);
    unlink(later);
}

/* boot-core=1 starts Core_2 instead; an RCHW without VLE still boots */
static void test_s32r372_boot_core(void)
{
    g_autofree char *sector = make_sector(0x005A, 0x010C0100);
    QTestState *qts;

    qts = qtest_initf("-M s32r372,boot-core=1 "
        "-device loader,file=%s,addr=0x010C0000,force-raw=on", sector);
    g_assert_true(qtest_qom_get_bool(qts, SOC, "booted"));
    g_assert_false(qtest_qom_get_bool(qts, SOC, "boot-vle"));
    g_assert_cmphex(soc_get_u32(qts, "boot-address"), ==, 0x010C0100);
    g_assert_false(core_running(qts, 0));
    g_assert_true(core_running(qts, 1));
    qtest_quit(qts);
    unlink(sector);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);

    qtest_add_func("/s32r-boot/s32r372/no-image", test_s32r372_no_image);
    qtest_add_func("/s32r-boot/s32r372/search-order",
                   test_s32r372_search_order);
    qtest_add_func("/s32r-boot/s32r372/boot-core", test_s32r372_boot_core);

    return g_test_run();
}
