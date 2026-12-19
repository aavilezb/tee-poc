/* board.h: X300 (Arty A7-100T) board support for the PMP TEE PoC.
 *
 * Replaces htif.c from tee-poc (Spike only). Provides the UART console,
 * the GPIO trigger for the Husky, and a "finish" that prints the result
 * and halts (there is no simulator to exit to).
 */
#ifndef BOARD_H
#define BOARD_H

#include <stdint.h>

/* Core clock = Husky clkgen_freq. Set at compile time (make CPU_HZ=65000000).
 * Must match the Husky, or the UART prints garbage. */
#ifndef CPU_HZ
#define CPU_HZ 10000000u
#endif
/* UART speed, set at compile time (make BAUD=1000000). 1 Mbaud is used for the
 * long glitch sweeps: printing is most of each run's time. */
#ifndef BAUD
#define BAUD   115200u
#endif

/* ---- GPIO (0x10012000, from the X300 .dts) ---- */
#define GPIO_BASE        0x10012000u
#define GPIO_REG(off)    (*(volatile uint32_t *)(GPIO_BASE + (off)))
#define GPIO_OUTPUT_EN   GPIO_REG(0x08)
#define GPIO_OUTPUT_VAL  GPIO_REG(0x0C)
#define GPIO_IOF_EN      GPIO_REG(0x38)   /* 1 = pin owned by a peripheral */
#define GPIO_IOF_SEL     GPIO_REG(0x3C)   /* 0 = IOF0 (UART)               */

#define TRIG             (1u << 8)        /* GPIO 8 = Pmod JA pin 1 -> Husky TIO4 */
#define UART0_PINS       ((1u << 16) | (1u << 17))   /* RX, TX */

/* ---- UART0 (0x10013000) ---- */
#define UART0_BASE       0x10013000u
#define UART_REG(off)    (*(volatile uint32_t *)(UART0_BASE + (off)))
#define UART_TXDATA      UART_REG(0x00)   /* read bit 31: TX FIFO full */
#define UART_TXCTRL      UART_REG(0x08)
#define UART_RXCTRL      UART_REG(0x0C)
#define UART_DIV         UART_REG(0x18)   /* baud = CPU_HZ / (div + 1) */

/* Trigger around the glitch target. Inline so only a few instructions
 * (lw / or / sw) sit between the edge and the csrc. M-mode only. */
static inline void trigger_high(void) { GPIO_OUTPUT_VAL |=  TRIG; }
static inline void trigger_low(void)  { GPIO_OUTPUT_VAL &= ~TRIG; }

void board_init(void);                    /* UART + trigger pin (M-mode)   */
void print(const char *s);                /* safe from U-mode (UART only)  */
void print_hex(const unsigned char *b, int n);
void print_hex_word(unsigned long w);
void board_exit(int code) __attribute__((noreturn));

#endif
