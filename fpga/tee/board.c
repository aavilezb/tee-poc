/* board.c: X300 console, trigger pin and exit. Replaces tee-poc's htif.c.
 *
 * print*() only touch the UART, so U-mode apps can call them as long as
 * PMP gives U-mode R/W on the UART page (tee.c: PMP entry 3).
 */
#include "board.h"

void board_init(void)
{
    /* Trigger pin: plain GPIO, LOW before enabling the driver, so the
     * Husky never sees a false edge at boot (same as testC). */
    GPIO_IOF_EN     &= ~TRIG;
    GPIO_OUTPUT_VAL &= ~TRIG;
    GPIO_OUTPUT_EN  |=  TRIG;

    /* UART0 on GPIO 16/17 (IOF0). */
    GPIO_IOF_SEL &= ~UART0_PINS;
    GPIO_IOF_EN  |=  UART0_PINS;
    UART_DIV    = CPU_HZ / BAUD - 1;   /* 10 MHz: 85, 65 MHz: 563 */
    UART_TXCTRL = 1;
    UART_RXCTRL = 1;
}

static void uart_putc(char c)
{
    while (UART_TXDATA & 0x80000000u)  /* wait while TX FIFO is full */
        ;
    UART_TXDATA = (uint8_t)c;
}

void print(const char *s)
{
    while (*s) {
        if (*s == '\n')
            uart_putc('\r');           /* terminals expect \r\n */
        uart_putc(*s++);
    }
}

static char hexd(unsigned n) { return n < 10 ? '0' + n : 'a' + (n - 10); }

void print_hex(const unsigned char *b, int n)
{
    for (int i = 0; i < n; i++) {
        uart_putc(hexd(b[i] >> 4));
        uart_putc(hexd(b[i] & 0xf));
    }
}

void print_hex_word(unsigned long w)
{
    uart_putc('0');
    uart_putc('x');
    for (int i = 28; i >= 0; i -= 4)
        uart_putc(hexd((w >> i) & 0xf));
}

/* Spike's htif_exit() ended the simulation. On the board: print a result
 * line a script can grep for, then halt until the next reset. */
void board_exit(int code)
{
    print(code ? "RESULT: FAIL\n" : "RESULT: PASS\n");
    for (;;)
        __asm__ volatile ("wfi");
}
