/* tee.c: PMP TEE PoC (Nashimoto et al.), ported from tee-poc (Spike) to the X300.
 *
 * Source: github.com/aavilezb/tee-poc @ a1e5bbf. Logic unchanged; every
 * change for the board is marked "X300:".
 */
#include <stdint.h>
#include "board.h"   /* X300: replaces the htif.c prototypes */
#include "pmp_config.h"   /* JAM: PMP bits + expected pmpcfg0 values */

#ifdef JAM_ENABLE
#include "jam.h"
extern const uint32_t jam_victim_entry, jam_attacker_entry;
#endif

void launch_user(void (*entry)(void)) __attribute__((noreturn));
void aes128_encrypt(const unsigned char *key, const unsigned char *in, unsigned char *out);

extern char _secret_start[];
extern char _shared_start[];

#define SECRET_SIZE 64
#define RAM_BASE   0x80000000UL
#define RAM_SIZE   0x00010000UL   /* X300: 64 KB DTIM (Spike: 256 MB) */
#define FLASH_BASE 0x20400000UL   /* X300: firmware in SPI flash (XIP), 4 MB NAPOT */
#define FLASH_SIZE 0x00400000UL
#define UART_BASE  0x10013000UL   /* X300: UART0, one 4 KB page */
#define UART_SIZE  0x00001000UL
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

static unsigned long read_pmpcfg0(void){
  unsigned long v;
  asm volatile("csrr %0, pmpcfg0" : "=r"(v));
  return v;
}

// entry0 guards the key, entry1 is the rwx catch-all for RAM. entry0 starts
// readable so the victim can use the key while it runs.
// X300: U-mode code runs from flash and the apps print through the UART, so
// U-mode also needs entry2 (flash, R+X) and entry3 (UART, R+W). On Spike the
// console sat inside the RAM catch-all. Entry0 stays lowest so it wins for the key.
static void pmp_init(void){
  asm volatile("csrw pmpaddr0, %0" :: "r"(napot((unsigned long)_secret_start, SECRET_SIZE)) : "memory");
  asm volatile("csrw pmpaddr1, %0" :: "r"(napot(RAM_BASE, RAM_SIZE)) : "memory");
  asm volatile("csrw pmpaddr2, %0" :: "r"(napot(FLASH_BASE, FLASH_SIZE)) : "memory");
  asm volatile("csrw pmpaddr3, %0" :: "r"(napot(UART_BASE, UART_SIZE)) : "memory");
  // JAM: value now from pmp_config.h (same 0x1b1d1f19 as testF_tee)
  asm volatile("csrw pmpcfg0, %0" :: "r"(PMP_CFG_VICTIM) : "memory");
}

// switching method: toggle entry0's R bit. the csrc is what the glitch skips
static inline void pmp_lock_secret(void){ asm volatile("csrc pmpcfg0, %0" :: "r"(PMP_R) : "memory"); }

#ifdef JAM_ENABLE
// JAM (tee-poc jam branch): the app address only comes out right if the live
// pmpcfg0 equals the expected one; plus an explicit check.
// X300: htif_exit -> board_exit, and an OUTCOME line for the sweep script.
static void launch_app(uint32_t masked_addr, uint32_t expected_pmpcfg0) __attribute__((noreturn));
static void launch_app(uint32_t masked_addr, uint32_t expected_pmpcfg0){
  uint32_t live_pmpcfg0;
  asm volatile("csrr %0, pmpcfg0" : "=r"(live_pmpcfg0) :: "memory");
  uint32_t next_pc = jam_unmask(masked_addr, live_pmpcfg0);
  // Keep the CSR-dependent address calculation when optimizing the check.
  asm volatile("" : "+r"(next_pc));
  if(live_pmpcfg0 != expected_pmpcfg0){
    print("JAM rejected app entry: pmpcfg0 mismatch!\n");
    print("OUTCOME: DETECTED\n");   // X300
    board_exit(0);
  }
  launch_user((void (*)(void))(uintptr_t)next_pc);
}
#endif

// X300: fixed delay between raising the trigger and the target. The GPIO write
// reaches the pin a few cycles after the sw; without this the csrc could run
// before the Husky sees the edge (ext_offset can't be negative).
#define TRIGGER_DELAY() asm volatile(".rept 32\n\tnop\n\t.endr" ::: "memory")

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

// X300: used by both builds now (glitch success = the dump equals the key)
static int dump_is_key(void){
  const unsigned char *s = (const unsigned char *)_shared_start;
  for(int i = 0; i < KEY_LEN; i++)
    if(s[i] != secret_key[i]) return 0;
  return 1;
}

// handle the attacker's trap and decide pass/fail for the build we're in
static void after_attacker(unsigned long cause, unsigned long epc, unsigned long tval, unsigned long mpp){
  unsigned char *shared = (unsigned char *)_shared_start;
#ifndef ATTACK_SKIP
  unsigned long slo = (unsigned long)_secret_start;
  int blocked = (cause == 5) && (mpp == 0) && (tval >= slo) && (tval < slo + KEY_LEN);
  if(blocked){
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
    print("OUTCOME: BLOCKED\n");
  } else {
    // X300: not the expected fault (e.g. the csrc was glitched). Keep the real
    // dump instead of overwriting it with 0xff, and report what happened.
    fail("attacker trap was not the expected u-mode load fault on the key region");
    print("monitor: attacker trap cause ");
    print_hex_word(cause);
    print(", epc ");
    print_hex_word(epc);
    print(", mtval ");
    print_hex_word(tval);
    print("\n");
    print("monitor: attacker dump = ");
    print_hex(shared, KEY_LEN);
    print("\n");
    print((cause == 8 && dump_is_key()) ? "OUTCOME: LEAKED\n" : "OUTCOME: OTHER\n");
  }
#else
  (void)epc; (void)tval; (void)mpp;
  if(cause != 8)
    fail("attacker trapped instead of returning after the read");
  else if(!dump_is_key())
    fail("attacker did not recover the key");
  print("monitor: attacker not blocked, dump = ");
  print_hex(shared, KEY_LEN);
  print("\n");
  print((cause == 8 && dump_is_key()) ? "OUTCOME: LEAKED\n" : "OUTCOME: OTHER\n");   // X300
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
    trigger_high();      // X300: GPIO 8 high -> Husky trigger (TIO4)
    TRIGGER_DELAY();     //       32 nops: target safely after the edge
    pmp_lock_secret();   //       <- glitch target: csrc pmpcfg0
    trigger_low();
    print("monitor: re-locked the region, launching attacker\n");
#else
    trigger_high();      // X300: same trigger pulse and delay, without the csrc
    TRIGGER_DELAY();
    trigger_low();
    print("monitor: attack mode, re-lock csrc skipped\n");
#endif
    // X300: read PMP back (expect key byte 0x18 after the lock, 0x19 if skipped)
    print("monitor: pmpcfg0 = ");
    print_hex_word(read_pmpcfg0());
    print("\n");
#ifdef JAM_ENABLE
    launch_app(jam_attacker_entry, PMP_CFG_ATTACKER);
#else
    launch_user(attacker_main);
#endif
  }
  after_attacker(cause, epc, tval, mpp);
  print("monitor: done\n");
  board_exit(test_failed ? 1 : 0);   // X300: was htif_exit()
}

void monitor_main(void){
  board_init();                      // X300: UART + trigger pin
  print("\n\npmp tee poc (x300)\n");
  pmp_init();
  print("monitor: pmpcfg0 = ");      // X300: read PMP back (expect 0x1b1d1f19)
  print_hex_word(read_pmpcfg0());
  print("\n");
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
