.section .text.init
.global _start
_start:
.option push
.option norelax
  la gp, __global_pointer$
.option pop
  la sp, _m_stack_top
  la t0, __bss_start
  la t1, __bss_end
1:
  bgeu t0, t1, 2f
  sw zero, 0(t0)
  addi t0, t0, 4
  j 1b
2:
  la t0, trap_vector
  csrw mtvec, t0
  call monitor_main
3:
  j 3b

.align 4
.global trap_vector
trap_vector:
  la sp, _m_stack_top
  csrr a0, mcause
  csrr a1, mepc
  csrr a2, mtval
  csrr a3, mstatus
  call monitor_trap
4:
  j 4b

.global launch_user
launch_user:
  csrr t0, mstatus
  li t1, ~(3 << 11)       # clear MPP so mret drops to u-mode
  and t0, t0, t1
  csrw mstatus, t0
  csrw mepc, a0
  la sp, _u_stack_top
  mret
