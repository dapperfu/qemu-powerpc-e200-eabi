/*
 * SPE 1.1 / EFPU scalar smoke test (plans/qemu-mpc5xxx-spc5.md Phase 1).
 * e200 fork only; not for upstream (docs/devel/code-provenance.rst).
 *
 * Runs as Book E on e200z446n3 / e200z760n3 / e200z4204n3. efsadd uses
 * GPRs as 32-bit IEEE754 singles (SPEPEM / e200z4RM ch. 6). Host SIMD
 * fast paths are not enabled here; this is the reference path.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "lib.h"

static uint32_t efsadd(uint32_t a, uint32_t b)
{
    uint32_t r;

    __asm__ volatile("efsadd %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
    return r;
}

static uint32_t efsmul(uint32_t a, uint32_t b)
{
    uint32_t r;

    __asm__ volatile("efsmul %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
    return r;
}

static uint32_t efsmax(uint32_t a, uint32_t b)
{
    uint32_t r;

    __asm__ volatile("efsmax %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
    return r;
}

static uint32_t efsmin(uint32_t a, uint32_t b)
{
    uint32_t r;

    __asm__ volatile("efsmin %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
    return r;
}

static uint32_t efsmadd(uint32_t d, uint32_t a, uint32_t b)
{
    __asm__ volatile("efsmadd %0, %1, %2" : "+r"(d) : "r"(a), "r"(b));
    return d;
}

static uint32_t efsmsub(uint32_t d, uint32_t a, uint32_t b)
{
    __asm__ volatile("efsmsub %0, %1, %2" : "+r"(d) : "r"(a), "r"(b));
    return d;
}

static uint32_t efsnmadd(uint32_t d, uint32_t a, uint32_t b)
{
    __asm__ volatile("efsnmadd %0, %1, %2" : "+r"(d) : "r"(a), "r"(b));
    return d;
}

static uint32_t efsnmsub(uint32_t d, uint32_t a, uint32_t b)
{
    __asm__ volatile("efsnmsub %0, %1, %2" : "+r"(d) : "r"(a), "r"(b));
    return d;
}

static uint32_t efssqrt(uint32_t a)
{
    uint32_t r;

    __asm__ volatile("efssqrt %0, %1" : "=r"(r) : "r"(a));
    return r;
}

static uint32_t efscfh(uint32_t a)
{
    uint32_t r;

    __asm__ volatile("efscfh %0, %1" : "=r"(r) : "r"(a));
    return r;
}

static uint32_t efscth(uint32_t a)
{
    uint32_t r;

    __asm__ volatile("efscth %0, %1" : "=r"(r) : "r"(a));
    return r;
}

static void test_efs(void)
{
    /* 1.0f + 2.0f = 3.0f ; 2.0f * 4.0f = 8.0f */
    const uint32_t one = 0x3f800000u;
    const uint32_t two = 0x40000000u;
    const uint32_t four = 0x40800000u;
    const uint32_t three = 0x40400000u;
    const uint32_t eight = 0x41000000u;

    test_begin("efs");
    CHECK_EQ(efsadd(one, two), three);
    CHECK_EQ(efsmul(two, four), eight);
    test_end();
}

static void test_efsmax(void)
{
    test_begin("efsmax");
    /* 2.0f; +0 over -0; a NaN loses; Infinity gives pmax */
    CHECK_EQ(efsmax(0x3f800000u, 0x40000000u), 0x40000000u);
    CHECK_EQ(efsmax(0x80000000u, 0x00000000u), 0x00000000u);
    CHECK_EQ(efsmax(0x7fc00000u, 0x3f800000u), 0x3f800000u);
    CHECK_EQ(efsmax(0x7f800000u, 0x3f800000u), 0x7f7fffffu);
    /* A selected denormal gives a zero of its sign */
    CHECK_EQ(efsmax(0xbf800000u, 0x00000001u), 0x00000000u);
    test_end();
}

static void test_efsmin(void)
{
    test_begin("efsmin");
    /* 1.0f; -0 under +0; -Infinity gives nmax */
    CHECK_EQ(efsmin(0x3f800000u, 0x40000000u), 0x3f800000u);
    CHECK_EQ(efsmin(0x00000000u, 0x80000000u), 0x80000000u);
    CHECK_EQ(efsmin(0xff800000u, 0x3f800000u), 0xff7fffffu);
    CHECK_EQ(efsmin(0x3f800000u, 0x7fc00000u), 0x3f800000u);
    test_end();
}

static void test_efsmadd(void)
{
    test_begin("efsmadd");
    /* rD = 2*4+1 = 9 */
    CHECK_EQ(efsmadd(0x3f800000u, 0x40000000u, 0x40800000u), 0x41100000u);
    test_end();
}

static void test_efsmsub(void)
{
    test_begin("efsmsub");
    /* rD = 2*4-1 = 7 */
    CHECK_EQ(efsmsub(0x3f800000u, 0x40000000u, 0x40800000u), 0x40e00000u);
    test_end();
}

static void test_efsnmadd(void)
{
    test_begin("efsnmadd");
    /* rD = -(2*4+1) = -9 */
    CHECK_EQ(efsnmadd(0x3f800000u, 0x40000000u, 0x40800000u), 0xc1100000u);
    test_end();
}

static void test_efsnmsub(void)
{
    test_begin("efsnmsub");
    /* rD = -(2*4-1) = -7 */
    CHECK_EQ(efsnmsub(0x3f800000u, 0x40000000u, 0x40800000u), 0xc0e00000u);
    test_end();
}

static void test_efssqrt(void)
{
    test_begin("efssqrt");
    /* 2.0f; -4.0f gives -0, +Infinity pmax, -0 itself */
    CHECK_EQ(efssqrt(0x40800000u), 0x40000000u);
    CHECK_EQ(efssqrt(0xc0800000u), 0x80000000u);
    CHECK_EQ(efssqrt(0x7f800000u), 0x7f7fffffu);
    CHECK_EQ(efssqrt(0x80000000u), 0x80000000u);
    test_end();
}

static void test_efscfh(void)
{
    test_begin("efscfh");
    /* 1.0, -2.0; the high half of rB is ignored; Infinity gives pmax */
    CHECK_EQ(efscfh(0x00003c00u), 0x3f800000u);
    CHECK_EQ(efscfh(0x0000c000u), 0xc0000000u);
    CHECK_EQ(efscfh(0xdead3c00u), 0x3f800000u);
    CHECK_EQ(efscfh(0x00007c00u), 0x7f7fffffu);
    test_end();
}

static void test_efscth(void)
{
    test_begin("efscth");
    /* 1.0; 65536.0 saturates; 1e-10 flushes; -Infinity gives -max */
    CHECK_EQ(efscth(0x3f800000u), 0x00003c00u);
    CHECK_EQ(efscth(0x47800000u), 0x00007bffu);
    CHECK_EQ(efscth(0x2edbe6ffu), 0x00000000u);
    CHECK_EQ(efscth(0xff800000u), 0x0000fbffu);
    test_end();
}

int main(void)
{
    test_efs();
    test_efsmax();
    test_efsmin();
    test_efsmadd();
    test_efsmsub();
    test_efsnmadd();
    test_efsnmsub();
    test_efssqrt();
    test_efscfh();
    test_efscth();
    return failures;
}
