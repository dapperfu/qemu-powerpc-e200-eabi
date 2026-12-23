/*
 * VLE smoke test for e200-test (plans/qemu-mpc5xxx-spc5.md Phase 1).
 * e200 fork only; not for upstream (docs/devel/code-provenance.rst).
 *
 * Build with -mcpu=e200z4251n3 -mvle. se_* register fields only address
 * r0-r7 and r24-r31 (VLEPEM). ESR checks cite e200z4RM Table 2-6.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#define SPR_IVPR    63
#define SPR_SRR0    26
#define SPR_ESR     62
#define TEST_CTL    0xF0001000

    .section .text.start, "ax"
    .globl _start
    .align 2
_start:
    e_lis   %r1, __stack_top@ha
    e_add16i %r1, %r1, __stack_top@l

    e_lis   %r3, __vectors@h
    mtspr   SPR_IVPR, %r3

    se_li   %r31, 0

    /* se_mr / se_add / se_cmpli */
    se_li   %r3, 2
    se_li   %r4, 5
    se_mr   %r5, %r3
    se_add  %r5, %r4
    se_cmpli %r5, 7
    se_beq  1f
    se_addi %r31, 1
1:
    /* e_add16i of a small SCI-friendly constant */
    e_lis   %r6, 0
    e_add16i %r6, %r6, 100
    e_cmpi  %cr0, %r6, 100
    se_beq  2f
    se_addi %r31, 1
2:
    /* se_illegal → program interrupt */
    e_lis   %r7, got_illegal@ha
    e_add16i %r7, %r7, got_illegal@l
    se_li   %r0, 0
    e_stw   %r0, 0(%r7)
    se_illegal
    se_addi %r31, 1
after_illegal:
    e_lis   %r7, got_illegal@ha
    e_add16i %r7, %r7, got_illegal@l
    e_lwz   %r0, 0(%r7)
    se_cmpli %r0, 1
    se_beq  3f
    se_addi %r31, 1
3:
    /*
     * e_b with a negative BD24. A wrong sign extension sends it 32 MB
     * forward instead, and the test never ends.
     */
    e_b     5f
4:
    e_b     6f
5:
    e_b     4b
    se_addi %r31, 1
6:
    /*
     * e_stwu with rS = rA, as in every stack frame: stores the old r1
     * and leaves r1 16 lower. Taken as an invalid form, it raises a
     * program interrupt and the test never ends.
     */
    mr      %r8, %r1
    e_stwu  %r1, -16(%r1)
    e_lwz   %r9, 0(%r1)
    subf    %r10, %r1, %r8
    mr      %r1, %r8
    cmplw   %r9, %r8
    se_beq  7f
    se_addi %r31, 1
7:
    e_cmpi  %cr0, %r10, 16
    se_beq  8f
    se_addi %r31, 1
8:
    /*
     * e_li (LI20) with the top four bits of the immediate set, which
     * share their place with the sub-opcode of the I16A/I16L forms.
     */
    e_li    %r8, -261496
    e_lis   %r9, 0xfffc
    e_or2i  %r9, 0x0288
    cmplw   %r8, %r9
    se_beq  9f
    se_addi %r31, 1
9:
    e_li    %r8, 0x5a5a5
    e_lis   %r9, 0x0005
    e_or2i  %r9, 0xa5a5
    cmplw   %r8, %r9
    se_beq  10f
    se_addi %r31, 1
10:
    e_lis   %r3, TEST_CTL@h
    e_add16i %r3, %r3, TEST_CTL@l
    e_stw   %r31, 0(%r3)
hang:
    se_b    hang

    .section .bss
    .align 2
got_illegal:
    .long   0

    .section .vectors, "ax"
    .align 8
    /* program interrupt at IVPR+0x60 (MPC5744PRM 15.8.5) */
    .space  0x60
prog_vec:
    e_lis   %r3, got_illegal@ha
    e_add16i %r3, %r3, got_illegal@l
    se_li   %r4, 1
    e_stw   %r4, 0(%r3)
    mfspr   %r3, SPR_ESR
    /* ESR_PIL = 0x08000000 */
    e_lis   %r4, 0x0800
    se_and  %r4, %r3
    e_cmpi  %cr0, %r4, 0
    se_beq  bad_esr
    /* ESR_VLEMI = 0x00000020 */
    e_andi. %r0, %r3, 0x0020
    se_beq  bad_esr
    e_lis   %r4, after_illegal@ha
    e_add16i %r4, %r4, after_illegal@l
    mtspr   SPR_SRR0, %r4
    se_rfi
bad_esr:
    e_lis   %r3, TEST_CTL@h
    e_add16i %r3, %r3, TEST_CTL@l
    se_li   %r4, 99
    e_stw   %r4, 0(%r3)
    se_b    bad_esr
