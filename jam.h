#ifndef JAM_H
#define JAM_H

#include <stdint.h>

static inline uint32_t jam_unmask(uint32_t masked_addr, uint32_t live_pmp_mask){
  return masked_addr ^ live_pmp_mask;
}

#endif
