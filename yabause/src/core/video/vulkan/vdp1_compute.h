#ifndef VDP1_COMPUTE_H
#define VDP1_COMPUTE_H

#include "ygl.h"
#include "vdp1.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NB_LINE_MAX_PER_DRAW 512

enum
{
  WRITE,
  READ,
  CLEAR,
  NB_PRG
};

typedef struct {
  int x, y;
} point;

extern void vdp1_compute_init(int width, int height, float ratio);
extern int get_vdp1_tex(int);
extern void vdp1_clear(int id, float *col, int* limits);
extern void vdp1_compute_reset(void);
extern void startVdp1Render(void);
extern void endVdp1Render(void);

#ifdef __cplusplus
}
#endif

#endif //VDP1_COMPUTE_H
