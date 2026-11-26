#include <stdint.h>

void print(const char *s);
void print_hex(const unsigned char *b, int n);
void print_hex_word(unsigned long w);
void htif_exit(int code);
void launch_user(void (*entry)(void)) __attribute__((noreturn));
void aes128_encrypt(const unsigned char *key, const unsigned char *in, unsigned char *out);

extern char _secret_start[];
extern char _shared_start[];

#define SECRET_SIZE 64
#define RAM_BASE 0x80000000UL
#define RAM_SIZE 0x10000000UL
#define KEY_LEN 16

// aes-128 key, sits inside the pmp-protected region (fips-197 test key)
__attribute__((section(".secret"), aligned(SECRET_SIZE), used))
const unsigned char secret_key[KEY_LEN] = {
  0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
  0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c
};

enum { STAGE_ATTACKER = 1, STAGE_VICTIM = 2 };
static int stage;

#define PMP_NAPOT (3u << 3)
#define PMP_R 1u
#define PMP_W 2u
#define PMP_X 4u

static unsigned long napot(unsigned long base, unsigned long size){
  return (base >> 2) | ((size / 2 - 1) >> 2);
}

// entry0 guards the key, entry1 is the rwx catch-all for the rest. entry0 starts
// readable, as if the victim had just run, and the monitor locks it below
static void pmp_init(void){
  asm volatile("csrw pmpaddr0, %0" :: "r"(napot((unsigned long)_secret_start, SECRET_SIZE)));
  asm volatile("csrw pmpaddr1, %0" :: "r"(napot(RAM_BASE, RAM_SIZE)));
  unsigned long cfg0 = PMP_NAPOT | PMP_R;
  unsigned long cfg1 = PMP_NAPOT | PMP_R | PMP_W | PMP_X;
  asm volatile("csrw pmpcfg0, %0" :: "r"((cfg1 << 8) | cfg0));
}

// switching method from the paper: toggle entry0's R bit. the csrc is what the glitch skips
static inline void pmp_lock_secret(void){ asm volatile("csrc pmpcfg0, %0" :: "r"(PMP_R)); }
static inline void pmp_unlock_secret(void){ asm volatile("csrs pmpcfg0, %0" :: "r"(PMP_R)); }

// attacker: dump the isolated region into shared memory, like app3 in the paper
void attacker_main(void){
  volatile unsigned char *key = (volatile unsigned char *)_secret_start;
  unsigned char *out = (unsigned char *)_shared_start;
  for(int i = 0; i < KEY_LEN; i++)
    out[i] = key[i];
  asm volatile("ecall");
  __builtin_unreachable();
}

// victim: aes-encrypt a block with the protected key, like app2 in the paper
void victim_main(void){
  const unsigned char *key = (const unsigned char *)_secret_start;
  static const unsigned char pt[16] = {
    0x32, 0x43, 0xf6, 0xa8, 0x88, 0x5a, 0x30, 0x8d,
    0x31, 0x31, 0x98, 0xa2, 0xe0, 0x37, 0x07, 0x34
  };
  unsigned char *out = (unsigned char *)_shared_start;
  aes128_encrypt(key, pt, out);
  print("victim: aes ct = ");
  print_hex(out, 16);
  print("\n");
  asm volatile("ecall");
  __builtin_unreachable();
}

// trap handler doubles as the scheduler: each app runs once then traps back here
void monitor_trap(unsigned long cause, unsigned long epc){
  if(stage == STAGE_ATTACKER){
    unsigned char *shared = (unsigned char *)_shared_start;
    if(cause == 5 || cause == 7){
      for(int i = 0; i < KEY_LEN; i++)
        shared[i] = 0xff;   // filler, the attacker's read was blocked
      print("monitor: attacker blocked by pmp at ");
    } else if(cause == 8){
      print("monitor: attacker not blocked at ");
    } else {
      print("monitor: unexpected trap at ");
    }
    print_hex_word(epc);
    print("\n");
    print("monitor: attacker dump = ");
    print_hex(shared, KEY_LEN);
    print("\n");
    stage = STAGE_VICTIM;
    pmp_unlock_secret();
    launch_user(victim_main);
  }
  if(cause != 8){
    print("monitor: victim faulted, cause ");
    print_hex_word(cause);
    print("\n");
  }
  print("monitor: done\n");
  htif_exit(0);
}

void monitor_main(void){
  print("pmp tee poc (spike)\n");
  pmp_init();
  print("monitor: key = ");
  print_hex(secret_key, KEY_LEN);
  print("\n");
  stage = STAGE_ATTACKER;
#ifndef ATTACK_SKIP
  pmp_lock_secret();
  print("monitor: secret locked, launching attacker\n");
#else
  print("monitor: attack mode, skipping the csrc that locks the region\n");
#endif
  launch_user(attacker_main);
}
