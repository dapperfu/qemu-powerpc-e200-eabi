/*
 * MSR and SPR checks for the S32R274/S32R372 cores on e200-test.
 * e200 fork only; not an upstream QEMU file and not for qemu-devel
 * (docs/devel/code-provenance.rst).
 *
 * Built twice: with -DS32R_Z7 for the e200z7260n3, without for the
 * e200z4201n3. Exit status 0 is a pass; each failed check sets its own
 * bit (1: UCLE, 2: PMM, 4: SPV, 8: SVR).
 *
 * Expected values:
 *   - MSR fields: the core names SPV, WE, CE, EE, PR, FP, ME, FE0, DE,
 *     FE1, IS, DS, PMM and RI and nothing else, so UCLE (bit 37, 0x0400_0000)
 *     cannot be set and PMM (bit 61, 0x0000_0004) can.
 *     References:
 *       S32R274RM Rev. 5.1 (2021-06), p. 397 (PDF 407), Table 15-21.
 *       S32R274RM Rev. 5.1 (2021-06), p. 474 (PDF 484), Table 16-18.
 *   - SPV (bit 38, 0x0200_0000) enables the SPE2 APU of the z7; the z4 has
 *     no SPE2 (S32R274RM p. 339 (PDF 349), Table 14-1), and QEMU reads the
 *     bit as "64-bit GPRs", so the z4 model does not keep it.
 *   - SVR (SPR 1023) exists on the z7 cores only (S32R274RM p. 350 (PDF
 *     360), Table 14-2 note 5), so the z7 reads it without an interrupt.
 *     On the z4 the read is an undefined SPR, which the manual says is an
 *     Illegal Instruction program interrupt at IVPR + 0x60 (p. 401-402
 *     (PDF 411-412), 15.9.5.7). QEMU still treats a supervisor read of an
 *     undefined SPR with SPRN bit 0x10 set as a no-op, as Power ISA does,
 *     so the z4 half of this check is not built until that is fixed.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#define SPR_IVPR    63
#define SPR_SRR0    26
#define SPR_SVR     1023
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

    /* Try to set UCLE, SPV and PMM; read back what the core kept */
    mfmsr   %r3
    e_lis   %r4, 0x0600
    se_or   %r3, %r4
    se_bseti %r3, 29
    mtmsr   %r3
    mfmsr   %r4

    /* UCLE is not an MSR field of either core */
    e_lis   %r5, 0x0400
    se_and  %r5, %r4
    e_cmpi  %cr0, %r5, 0
    se_beq  1f
    se_addi %r31, 1
1:
    /* PMM is */
    e_andi. %r5, %r4, 0x0004
    se_bne  2f
    se_addi %r31, 2
2:
    /* SPV: kept on the z7 only */
    e_lis   %r5, 0x0200
    se_and  %r5, %r4
    e_cmpi  %cr0, %r5, 0
#ifdef S32R_Z7
    se_bne  3f
#else
    se_beq  3f
#endif
    se_addi %r31, 4
3:
    /* SVR: readable on the z7 (an illegal SPR on the z4: see above) */
#ifdef S32R_Z7
    e_lis   %r7, got_prog@ha
    e_add16i %r7, %r7, got_prog@l
    se_li   %r0, 0
    e_stw   %r0, 0(%r7)
    mfspr   %r5, SPR_SVR
    e_lwz   %r0, 0(%r7)
    se_cmpi %r0, 0
    se_beq  4f
    se_addi %r31, 8
4:
#endif
    e_lis   %r3, TEST_CTL@h
    e_add16i %r3, %r3, TEST_CTL@l
    e_stw   %r31, 0(%r3)
hang:
    se_b    hang

    .section .bss
    .align 2
got_prog:
    .long   0

    .section .vectors, "ax"
    .align 8
    /* Program interrupt: count it and step over the 32-bit mfspr */
    .space  0x60
prog_vec:
    e_lis   %r3, got_prog@ha
    e_add16i %r3, %r3, got_prog@l
    e_lwz   %r4, 0(%r3)
    se_addi %r4, 1
    e_stw   %r4, 0(%r3)
    mfspr   %r3, SPR_SRR0
    se_addi %r3, 4
    mtspr   SPR_SRR0, %r3
    se_rfi
