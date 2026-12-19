#ifndef PMP_CONFIG_H
#define PMP_CONFIG_H

/* From tee-poc (jam branch). Shared by the C monitor and the assembler that
 * exports the link-time masks, so: plain numbers only (no 'u', no casts).
 *
 * X300: four entries instead of two (Spike had only key + RAM):
 *   entry0 key   R      0x19   (R cleared by the csrc -> 0x18)
 *   entry1 RAM   RWX    0x1f
 *   entry2 flash RX     0x1d
 *   entry3 UART  RW     0x1b
 */
#define PMP_NAPOT (3 << 3)
#define PMP_R 1
#define PMP_W 2
#define PMP_X 4
#define PMP_CFG_VICTIM ( ((PMP_NAPOT | PMP_R | PMP_W) << 24)         \
                       | ((PMP_NAPOT | PMP_R | PMP_X) << 16)         \
                       | ((PMP_NAPOT | PMP_R | PMP_W | PMP_X) << 8)  \
                       |  (PMP_NAPOT | PMP_R) )                  /* 0x1b1d1f19 */
#define PMP_CFG_ATTACKER (PMP_CFG_VICTIM & ~PMP_R)                /* 0x1b1d1f18 */

#endif
