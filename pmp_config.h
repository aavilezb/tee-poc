#ifndef PMP_CONFIG_H
#define PMP_CONFIG_H

/* Shared by the C monitor and the assembler that exports the link-time masks. */
#define PMP_NAPOT (3 << 3)
#define PMP_R 1
#define PMP_W 2
#define PMP_X 4
#define PMP_CFG_VICTIM (((PMP_NAPOT | PMP_R | PMP_W | PMP_X) << 8) | (PMP_NAPOT | PMP_R))
#define PMP_CFG_ATTACKER (PMP_CFG_VICTIM & ~PMP_R)

#endif
