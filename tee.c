#include <stdint.h>
#include "pmp_config.h"

#ifdef JAM_ENABLE
#include "jam.h"
extern const uint32_t jam_victim_entry, jam_attacker_entry;
#endif

void print(const char *s);
void print_hex(const unsigned char *b, int n);
void print_hex_word(unsigned long w);
void htif_exit(int code) __attribute__((noreturn));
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

// aes-128 of the fips-197 plaintext under the key above
static const unsigned char expected_ct[KEY_LEN] = {
  0x39, 0x25, 0x84, 0x1d, 0x02, 0xdc, 0x09, 0xfb,
  0xdc, 0x11, 0x85, 0x97, 0x19, 0x6a, 0x0b, 0x32
};

enum { STAGE_VICTIM = 1, STAGE_ATTACKER = 2 };
static int stage;
static int test_failed;

static void fail(const char *why){
  test_failed = 1;
  print("FAIL: ");
  print(why);
  print("\n");
}

static unsigned long napot(unsigned long base, unsigned long size){
  return (base >> 2) | ((size / 2 - 1) >> 2);
}

// entry0 guards the key, entry1 is the rwx catch-all for the rest. entry0 starts
// readable so the victim can use the key while it runs
static void pmp_init(void){
  asm volatile("csrw pmpaddr0, %0" :: "r"(napot((unsigned long)_secret_start, SECRET_SIZE)) : "memory");
  asm volatile("csrw pmpaddr1, %0" :: "r"(napot(RAM_BASE, RAM_SIZE)) : "memory");
  asm volatile("csrw pmpcfg0, %0" :: "r"(PMP_CFG_VICTIM) : "memory");
}

// switching method: toggle entry0's R bit. the csrc is what the glitch skips
static inline void pmp_lock_secret(void){ asm volatile("csrc pmpcfg0, %0" :: "r"(PMP_R) : "memory"); }

#ifdef JAM_ENABLE
static void launch_app(uint32_t masked_addr, uint32_t expected_pmpcfg0) __attribute__((noreturn));
static void launch_app(uint32_t masked_addr, uint32_t expected_pmpcfg0){
  uint32_t live_pmpcfg0;
  asm volatile("csrr %0, pmpcfg0" : "=r"(live_pmpcfg0) :: "memory");
  uint32_t next_pc = jam_unmask(masked_addr, live_pmpcfg0);
  // Keep the CSR-dependent address calculation when optimizing the check.
  asm volatile("" : "+r"(next_pc));
  if(live_pmpcfg0 != expected_pmpcfg0){
    print("JAM rejected app entry: pmpcfg0 mismatch!\n");
    htif_exit(0);
  }
  launch_user((void (*)(void))(uintptr_t)next_pc);
}
#endif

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
  asm volatile("ecall" ::: "memory");
  __builtin_unreachable();
}

// attacker: dump the isolated region into shared memory, like app3 in the paper
void attacker_main(void){
  volatile unsigned char *key = (volatile unsigned char *)_secret_start;
  unsigned char *out = (unsigned char *)_shared_start;
  for(int i = 0; i < KEY_LEN; i++)
    out[i] = key[i];
  asm volatile("ecall" ::: "memory");
  __builtin_unreachable();
}

static int ct_matches(void){
  const unsigned char *s = (const unsigned char *)_shared_start;
  for(int i = 0; i < KEY_LEN; i++)
    if(s[i] != expected_ct[i]) return 0;
  return 1;
}

#ifdef ATTACK_SKIP
static int dump_is_key(void){
  const unsigned char *s = (const unsigned char *)_shared_start;
  for(int i = 0; i < KEY_LEN; i++)
    if(s[i] != secret_key[i]) return 0;
  return 1;
}
#endif

// handle the attacker's trap and decide pass/fail for the build we're in
static void after_attacker(unsigned long cause, unsigned long epc, unsigned long tval, unsigned long mpp){
  unsigned char *shared = (unsigned char *)_shared_start;
#ifndef ATTACK_SKIP
  unsigned long slo = (unsigned long)_secret_start;
  int blocked = (cause == 5) && (mpp == 0) && (tval >= slo) && (tval < slo + KEY_LEN);
  if(!blocked)
    fail("attacker trap was not the expected u-mode load fault on the key region");
  for(int i = 0; i < KEY_LEN; i++)
    shared[i] = 0xff;
  print("monitor: attacker blocked by pmp (load fault) at ");
  print_hex_word(epc);
  print(", mtval ");
  print_hex_word(tval);
  print("\n");
  print("monitor: attacker dump = ");
  print_hex(shared, KEY_LEN);
  print("\n");
#else
  (void)epc; (void)tval; (void)mpp;
  if(cause != 8)
    fail("attacker trapped instead of returning after the read");
  else if(!dump_is_key())
    fail("attacker did not recover the key");
  print("monitor: attacker not blocked, dump = ");
  print_hex(shared, KEY_LEN);
  print("\n");
#endif
}

// one-shot dispatcher: victim runs, returns through here, then the attacker runs
void monitor_trap(unsigned long cause, unsigned long epc, unsigned long tval, unsigned long status){
  unsigned long mpp = (status >> 11) & 3;
  if(stage == STAGE_VICTIM){
    if(cause != 8)
      fail("victim trapped instead of returning");
    else if(!ct_matches())
      fail("victim ciphertext does not match the known-answer vector");
    stage = STAGE_ATTACKER;
#ifndef ATTACK_SKIP
    pmp_lock_secret();
    print("monitor: re-locked the region, launching attacker\n");
#else
    print("monitor: attack mode, re-lock csrc skipped\n");
#endif
#ifdef JAM_ENABLE
    launch_app(jam_attacker_entry, PMP_CFG_ATTACKER);
#else
    launch_user(attacker_main);
#endif
  }
  after_attacker(cause, epc, tval, mpp);
  print("monitor: done\n");
  htif_exit(test_failed ? 1 : 0);
}

void monitor_main(void){
  print("pmp tee poc (spike)\n");
  pmp_init();
  print("monitor: key = ");
  print_hex(secret_key, KEY_LEN);
  print("\n");
  stage = STAGE_VICTIM;
  print("monitor: secret readable, launching victim\n");
#ifdef JAM_ENABLE
  launch_app(jam_victim_entry, PMP_CFG_VICTIM);
#else
  launch_user(victim_main);
#endif
}
