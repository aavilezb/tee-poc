/* start.S: tee-poc startup for the X300.
 *
 * Merges tee-poc's start.S (gp, M-mode stack, trap_vector, launch_user)
 * with the X300 startup from testA/B/E (interrupts off, .data copy).
 * New for the X300: copy .data and the key (.secret) from flash to RAM.
 * On Spike the ELF was loaded straight into RAM, so no copy was needed.
 */

  .section .text.init
  .globl _start
_start:
  /* Interrupts off (deterministic timing for glitching). */
  csrci mstatus, 0x8
  csrw  mie, zero

.option push
.option norelax
  la    gp, __global_pointer$
.option pop
  la    sp, _m_stack_top

  la    t0, trap_vector
  csrw  mtvec, t0

  /* Copy .data: flash (_data_load) -> RAM (_data_start.._data_end). */
  la    t0, _data_load
  la    t1, _data_start
  la    t2, _data_end
1:
  bgeu  t1, t2, 2f
  lw    t3, 0(t0)
  sw    t3, 0(t1)
  addi  t0, t0, 4
  addi  t1, t1, 4
  j     1b
2:

  /* Copy the key region: flash (_secret_load) -> RAM (_secret_start.._secret_end). */
  la    t0, _secret_load
  la    t1, _secret_start
  la    t2, _secret_end
3:
  bgeu  t1, t2, 4f
  lw    t3, 0(t0)
  sw    t3, 0(t1)
  addi  t0, t0, 4
  addi  t1, t1, 4
  j     3b
4:

  /* Zero .bss. */
  la    t0, _bss_start
  la    t1, _bss_end
5:
  bgeu  t0, t1, 6f
  sw    zero, 0(t0)
  addi  t0, t0, 4
  j     5b
6:

  call  monitor_main
7:
  wfi
  j     7b


/* Every trap (ecall from an app, PMP access fault, ...) lands here in M-mode.
 * From tee-poc, unchanged. */
  .align 4
  .globl trap_vector
trap_vector:
  la    sp, _m_stack_top
  csrr  a0, mcause
  csrr  a1, mepc
  csrr  a2, mtval
  csrr  a3, mstatus
  call  monitor_trap
8:
  j     8b

/* launch_user(entry): drop to U-mode at entry with the U-mode stack.
 * From tee-poc, unchanged. */
  .globl launch_user
launch_user:
  csrr  t0, mstatus
  li    t1, ~(3 << 11)       /* clear MPP so mret drops to U-mode */
  and   t0, t0, t1
  csrw  mstatus, t0
  csrw  mepc, a0
  la    sp, _u_stack_top
  mret

/* JAM (from tee-poc jam branch, unchanged): export the expected pmpcfg0 values
 * as link-time symbols; jam.ld XORs them into the app entry addresses. */
#ifdef JAM_ENABLE
#include "pmp_config.h"

.global jam_victim_mask, jam_attacker_mask
.equ jam_victim_mask, PMP_CFG_VICTIM
.equ jam_attacker_mask, PMP_CFG_ATTACKER

.section .jam,"a",@progbits
.balign 4
.global jam_victim_entry, jam_attacker_entry
jam_victim_entry:
  .word jam_victim_masked
jam_attacker_entry:
  .word jam_attacker_masked
#endif
