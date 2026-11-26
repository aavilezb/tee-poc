#include <stdint.h>

volatile uint64_t tohost   __attribute__((section(".htif"), aligned(8)));
volatile uint64_t fromhost __attribute__((section(".htif"), aligned(8)));

static void tohost_write(uint64_t v){
  while(tohost != 0) fromhost = 0;
  // two 32-bit stores, hi word first to shrink the window where spike could see
  // a half-written value, not atomic on rv32 but ok for this sim
  volatile uint32_t *w = (volatile uint32_t *)&tohost;
  w[1] = (uint32_t)(v >> 32);
  w[0] = (uint32_t)v;
}

void htif_putchar(char c){
  tohost_write(((uint64_t)1 << 56) | ((uint64_t)1 << 48) | (uint8_t)c);
}

void htif_exit(int code){
  tohost_write((uint64_t)(((unsigned)code << 1) | 1));
  for(;;);
}

void print(const char *s){
  while(*s) htif_putchar(*s++);
}

static char hexd(unsigned n){ return n < 10 ? '0' + n : 'a' + (n - 10); }

void print_hex(const unsigned char *b, int n){
  for(int i = 0; i < n; i++){
    htif_putchar(hexd(b[i] >> 4));
    htif_putchar(hexd(b[i] & 0xf));
  }
}

void print_hex_word(unsigned long w){
  htif_putchar('0');
  htif_putchar('x');
  for(int i = 28; i >= 0; i -= 4)
    htif_putchar(hexd((w >> i) & 0xf));
}
