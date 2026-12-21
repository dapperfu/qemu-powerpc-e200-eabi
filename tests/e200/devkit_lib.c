/*
 * Console and checks for the firmware tests on devkit-mpc5744p: a polled
 * LINFlexD_0 UART and one line per check.
 * e200 fork only; not for upstream (docs/devel/code-provenance.rst).
 *
 * LINFlexD_0 runs in UART buffer mode, polled (MPC5744PRM Rev. 6
 * 52.3.4.7, 52.5.5), on PB2 (TXD, MSCR18 SSS 1) and PB3 (RXD, IMCR165
 * SSS 1) of Table 4-7, which the board's OpenSDA bridge uses (SCH-29333
 * E1 sheet 8).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "devkit.h"

/* LINFlexD registers (52.4) */
#define LINCR1      0x00
#define LINSR       0x08
#define UARTCR      0x10
#define UARTSR      0x14
#define LINFBRR     0x24
#define LINIBRR     0x28
#define BDRL        0x38

#define LINCR1_INIT     0x00000001u
#define LINCR1_SLEEP    0x00000002u
#define LINS_INIT       0x1
#define UARTCR_UART     0x00000001u
#define UARTCR_WL0      0x00000002u     /* WL1:WL0 = 01: 8 data bits */
#define UARTCR_TXEN     0x00000010u
#define UARTCR_RXEN     0x00000020u
#define UARTSR_DTF      0x00000002u     /* w1c */
#define BDRL_DATA0      (BDRL + 3)      /* bits 24-31 (52.4.15) */

#define PB2             PAD('B', 2)
#define PB3             PAD('B', 3)

int failures;

void die(int code)
{
    REG32(TESTDEV) = code;
    for (;;) {
    }
}

uint32_t linflexd0_lins(void)
{
    return LINSR_LINS(REG32(LINFLEXD_0 + LINSR));
}

void uart_init(void)
{
    uint32_t v = REG32(LINFLEXD_0 + LINCR1);
    int i;

    /* LIN0TX on PB2, LIN0RX from PB3 */
    REG32(MSCR(PB2)) = MSCR_OBE | 1;
    REG32(MSCR(PB3)) = MSCR_IBE;
    REG32(IMCR(165)) = 1;

    /* Leave Sleep for Init mode */
    REG32(LINFLEXD_0 + LINCR1) = (v & ~LINCR1_SLEEP) | LINCR1_INIT;
    for (i = 0; linflexd0_lins() != LINS_INIT; i++) {
        if (i == POLL_LIMIT) {
            die(EXIT_UART_STUCK);
        }
    }

    /* UART must be set before the other UARTCR bits (52.4.5) */
    REG32(LINFLEXD_0 + UARTCR) = UARTCR_UART;
    REG32(LINFLEXD_0 + UARTCR) = UARTCR_UART | UARTCR_WL0 |
                                 UARTCR_TXEN | UARTCR_RXEN;

    /*
     * 19200 baud from the baud clock out of reset, HALFSYS_CLK = IRCOSC / 2
     * = 8 MHz (13.4, Figure 13-3): 8e6 / (16 * 19200) = 26.04
     */
    REG32(LINFLEXD_0 + LINIBRR) = 26;
    REG32(LINFLEXD_0 + LINFBRR) = 1;

    REG32(LINFLEXD_0 + LINCR1) &= ~LINCR1_INIT;
}

static void uart_putc(char c)
{
    int i;

    /* Buffer mode with TDFL = 0: one byte per write of DATA0 */
    REG8(LINFLEXD_0 + BDRL_DATA0) = (uint8_t)c;
    for (i = 0; !(REG32(LINFLEXD_0 + UARTSR) & UARTSR_DTF); i++) {
        if (i == POLL_LIMIT) {
            die(EXIT_UART_STUCK);
        }
    }
    REG32(LINFLEXD_0 + UARTSR) = UARTSR_DTF;
}

void uart_puts(const char *s)
{
    while (*s) {
        if (*s == '\n') {
            uart_putc('\r');
        }
        uart_putc(*s++);
    }
}

void uart_puthex(uint32_t v)
{
    static const char digits[] = "0123456789abcdef";
    int i;

    uart_puts("0x");
    for (i = 28; i >= 0; i -= 4) {
        uart_putc(digits[(v >> i) & 0xf]);
    }
}

void check_eq(const char *what, uint32_t got, uint32_t want)
{
    uart_puts(got == want ? "ok   " : "FAIL ");
    uart_puts(what);
    uart_puts(": ");
    uart_puthex(got);
    if (got != want) {
        uart_puts(", expected ");
        uart_puthex(want);
        failures++;
    }
    uart_puts("\n");
}

/* MC_ME and MC_CGM registers (59.3, 27.3, 25.5) */
#define ME_GS           0xFFFB8000u
#define ME_MCTL         0xFFFB8004u
#define ME_DRUN_MC      0xFFFB802Cu
#define ME_GS_MTRANS    0x08000000u
#define CGM_SC_DC0      0xFFFB07E8u
#define CGM_AC3_SC      0xFFFB0860u
#define CGM_AC4_SC      0xFFFB0880u
#define PLLDIG_PLL0DV   0xFFFB0108u
#define PLLDIG_PLL1DV   0xFFFB0128u

/* Request DRUN again with the key, and wait until the transition ends */
static void drun_transition(void)
{
    int i;

    REG32(ME_MCTL) = 0x30005AF0u;
    REG32(ME_MCTL) = 0x3000A50Fu;
    for (i = 0; REG32(ME_GS) & ME_GS_MTRANS; i++) {
        if (i == POLL_LIMIT) {
            die(EXIT_CLOCK_STUCK);
        }
    }
}

void system160mhz(void)
{
    /* PBRIDGEx_CLK = system clock / 4, under 50 MHz (Table 13-2) */
    REG32(CGM_SC_DC0) = 0x80030000u;

    /* XOSC as PLL0's reference; PHI = 40 MHz x 20 / 2 / 2, PHI1 / 2 */
    REG32(CGM_AC3_SC) = 0x01000000u;
    REG32(PLLDIG_PLL0DV) = 0x50022014u;
    /* DRUN: XOSC and PLL0 on, system clock PLL0 PHI (200 MHz) */
    REG32(ME_DRUN_MC) = 0x00130072u;
    drun_transition();

    /* PLL1 from PLL0 PHI1: 40 MHz x 16 / 2 / 2 = 160 MHz */
    REG32(CGM_AC4_SC) = 0x03000000u;
    REG32(PLLDIG_PLL1DV) = 0x00020010u;
    REG32(ME_DRUN_MC) = 0x001300F4u;
    drun_transition();
}
