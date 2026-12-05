/* État du DSP du SCSP échangé entre le banc et les mises en œuvre. */
#ifndef ETAT_H
#define ETAT_H
#include <stdint.h>
typedef struct {
  uint64_t mpro[128];
  uint32_t temp[128], mems[32], mixs[16];
  uint16_t coef[64], madrs[32], efreg[16], exts[2];
  uint32_t mdec_ct; uint8_t rbp, rbl;
} EtatDsp;
#endif
