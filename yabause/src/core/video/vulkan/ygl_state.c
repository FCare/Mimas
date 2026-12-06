/*  État du rendu partagé avec l'émulation (_Ygl) et travail processeur du rendu :
    matrices, niveaux de quadrilatères, registres VDP2 par ligne, modes de calcul de
    couleur par plan, recopie de la CRAM par ligne. Repris de l'ancien commongl.c
    (rendu OpenGL, retiré) sans changement de logique.
*/
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "ygl.h"
#include "yui.h"
#include "vidshared.h"
#include "debug.h"
#include "error.h"
#include "yabause.h"
#include "vdp1_compute.h"
#include "ygl_backend.h"

#define YGLDEBUG

Ygl * _Ygl;

extern int vdp1cor;
extern int vdp1cog;
extern int vdp1cob;

void YglLoadIdentity(YglMatrix *result)
{
    memset(result, 0x0, sizeof(YglMatrix));
    result->m[0][0] = 1.0f;
    result->m[1][1] = 1.0f;
    result->m[2][2] = 1.0f;
    result->m[3][3] = 1.0f;
}

void YglMatrixMultiply(YglMatrix *result, YglMatrix *srcA, YglMatrix *srcB)
{
    YglMatrix    tmp;
    int         i;

    for (i=0; i<4; i++)
    {
        tmp.m[i][0] =   (srcA->m[i][0] * srcB->m[0][0]) +
                        (srcA->m[i][1] * srcB->m[1][0]) +
                        (srcA->m[i][2] * srcB->m[2][0]) +
                        (srcA->m[i][3] * srcB->m[3][0]) ;

        tmp.m[i][1] =   (srcA->m[i][0] * srcB->m[0][1]) +
                        (srcA->m[i][1] * srcB->m[1][1]) +
                        (srcA->m[i][2] * srcB->m[2][1]) +
                        (srcA->m[i][3] * srcB->m[3][1]) ;

        tmp.m[i][2] =   (srcA->m[i][0] * srcB->m[0][2]) +
                        (srcA->m[i][1] * srcB->m[1][2]) +
                        (srcA->m[i][2] * srcB->m[2][2]) +
                        (srcA->m[i][3] * srcB->m[3][2]) ;

        tmp.m[i][3] =   (srcA->m[i][0] * srcB->m[0][3]) +
                        (srcA->m[i][1] * srcB->m[1][3]) +
                        (srcA->m[i][2] * srcB->m[2][3]) +
                        (srcA->m[i][3] * srcB->m[3][3]) ;
    }
    memcpy(result, &tmp, sizeof(YglMatrix));
}

void YglOrtho(YglMatrix *result, float left, float right, float bottom, float top, float nearZ, float farZ)
{
    float       deltaX = right - left;
    float       deltaY = top - bottom;
    float       deltaZ = farZ - nearZ;
    YglMatrix    ortho;

    if ( (deltaX == 0.0f) || (deltaY == 0.0f) || (deltaZ == 0.0f) )
        return;

    YglLoadIdentity(&ortho);
    ortho.m[0][0] = 2.0f / deltaX;
    ortho.m[0][3] = -(right + left) / deltaX;
    ortho.m[1][1] = 2.0f / deltaY;
    ortho.m[1][3] = -(top + bottom) / deltaY;
    ortho.m[2][2] = -2.0f / deltaZ;
    ortho.m[2][3] = -(nearZ + farZ) / deltaZ;

    YglMatrixMultiply(result, &ortho, result);
}

void YglTMReset(YglTextureManager * tm  ) {
  YabThreadLock(tm->mtx);
  tm->currentX = 0;
  tm->currentY = 0;
  tm->yMax = 0;
  YabThreadUnLock(tm->mtx);
}

void deinitLevels(YglLevel * levels, int size) {
  int i, j;
  for (i = 0; i < (size); i++)
  {
    for (j = 0; j < levels[i].prgcount; j++)
    {
      if (levels[i].prg[j].quads)
        free(levels[i].prg[j].quads);
      if (levels[i].prg[j].textcoords)
        free(levels[i].prg[j].textcoords);
      if (levels[i].prg[j].vertexAttribute)
        free(levels[i].prg[j].vertexAttribute);
    }
    free(levels[i].prg);
  }
  free(levels);
}

void initLevels(YglLevel** levels, int size) {
  int i, j;

  if ((*levels = (YglLevel *)malloc(sizeof(YglLevel) * (size))) == NULL){
    return;
  }

  memset(*levels,0,sizeof(YglLevel) * size );
  YglLevel* level = *levels;
  for(i = 0;i < size ;i++) {
    level[i].prgcurrent = 0;
    level[i].uclipcurrent = 0;
    level[i].prgcount = 1;
    level[i].prg = (YglProgram*)malloc(sizeof(YglProgram)*level[i].prgcount);
    memset(  level[i].prg,0,sizeof(YglProgram)*level[i].prgcount);
    if (level[i].prg == NULL){
      return;
    }
    for(j = 0;j < level[i].prgcount; j++) {
      level[i].prg[j].prg=0;
      level[i].prg[j].currentQuad = 0;
      level[i].prg[j].maxQuad = 12 * 2000;
      if ((level[i].prg[j].quads = (float *)malloc(level[i].prg[j].maxQuad * sizeof(float))) == NULL){ return; }
      if ((level[i].prg[j].textcoords = (float *)malloc(level[i].prg[j].maxQuad * sizeof(float) * 2)) == NULL){ return; }
      if ((level[i].prg[j].vertexAttribute = (float *)malloc(level[i].prg[j].maxQuad * sizeof(float) * 2)) == NULL){ return; }
    }
  }
}

static void updateColorOffset(Vdp2 *varVdp2Regs) {
  if (varVdp2Regs->CLOFEN & 0x40)
  {
    // color offset enable
    if (varVdp2Regs->CLOFSL & 0x40)
    {
      // color offset B
      vdp1cor = varVdp2Regs->COBR & 0xFF;
      if (varVdp2Regs->COBR & 0x100)
        vdp1cor |= 0xFFFFFF00;
      vdp1cog = varVdp2Regs->COBG & 0xFF;
      if (varVdp2Regs->COBG & 0x100)
        vdp1cog |= 0xFFFFFF00;

      vdp1cob = varVdp2Regs->COBB & 0xFF;
      if (varVdp2Regs->COBB & 0x100)
        vdp1cob |= 0xFFFFFF00;
    }
    else
    {
      // color offset A
      vdp1cor = varVdp2Regs->COAR & 0xFF;
      if (varVdp2Regs->COAR & 0x100)
        vdp1cor |= 0xFFFFFF00;

      vdp1cog = varVdp2Regs->COAG & 0xFF;
      if (varVdp2Regs->COAG & 0x100)
        vdp1cog |= 0xFFFFFF00;

      vdp1cob = varVdp2Regs->COAB & 0xFF;
      if (varVdp2Regs->COAB & 0x100)
        vdp1cob |= 0xFFFFFF00;
    }
  }
  else // color offset disable
    vdp1cor = vdp1cog = vdp1cob = 0;
}

int YglFillVdp2Reg(void) {
  int needupdate = 0;
  int size = sizeof(char);
  int step = (_Ygl->interlace == DOUBLE_INTERLACE)?2:1;
  for (int i = 0; i<_Ygl->rheight; i++) {
    /* rangée i/step de l'image : registres de la ligne i/step + 1 (voir vk_nbg.c) */
    const int nl_ = yabsys.VBlankLineCount < 270 ? yabsys.VBlankLineCount : 270;
    Vdp2 *varVdp2Regs = &Vdp2Lines[(i/step + 1 < nl_) ? i/step + 1 : (nl_ > 0 ? nl_ - 1 : 0)];
    u8 bufline[NB_VDP2_REG*4] = {0};
    updateColorOffset(varVdp2Regs);

    bufline[S0CCRT*size] = (0x1F - ((varVdp2Regs->CCRSA >> 0) & 0x1F));
    bufline[S1CCRT*size] = (0x1F - ((varVdp2Regs->CCRSA >> 8) & 0x1F));
    bufline[S2CCRT*size] = (0x1F - ((varVdp2Regs->CCRSB >> 0) & 0x1F));
    bufline[S3CCRT*size] = (0x1F - ((varVdp2Regs->CCRSB >> 8) & 0x1F));
    bufline[S4CCRT*size] = (0x1F - ((varVdp2Regs->CCRSC >> 0) & 0x1F));
    bufline[S5CCRT*size] = (0x1F - ((varVdp2Regs->CCRSC >> 8) & 0x1F));
    bufline[S6CCRT*size] = (0x1F - ((varVdp2Regs->CCRSD >> 0) & 0x1F));
    bufline[S7CCRT*size] = (0x1F - ((varVdp2Regs->CCRSD >> 8) & 0x1F));
    bufline[S0PRI*size] = ((varVdp2Regs->PRISA >> 0) & 0x7);
    bufline[S1PRI*size] = ((varVdp2Regs->PRISA >> 8) & 0x7);
    bufline[S2PRI*size] = ((varVdp2Regs->PRISB >> 0) & 0x7);
    bufline[S3PRI*size] = ((varVdp2Regs->PRISB >> 8) & 0x7);
    bufline[S4PRI*size] = ((varVdp2Regs->PRISC >> 0) & 0x7);
    bufline[S5PRI*size] = ((varVdp2Regs->PRISC >> 8) & 0x7);
    bufline[S6PRI*size] = ((varVdp2Regs->PRISD >> 0) & 0x7);
    bufline[S7PRI*size] = ((varVdp2Regs->PRISD >> 8) & 0x7);
    bufline[SPCC*size] = ((varVdp2Regs->SPCTL >> 8) & 0x07);
    bufline[VDP1COR*size] = vdp1cor & 0xFF;
    bufline[VDP1COG*size] = vdp1cog & 0xFF;
    bufline[VDP1COB*size] = vdp1cob & 0xFF;
    bufline[VDP1CORS*size] = (vdp1cor >> 8) & 0xFF;
    bufline[VDP1COGS*size] = (vdp1cog >> 8) & 0xFF;
    bufline[VDP1COBS*size] = (vdp1cob >> 8) & 0xFF;
    bufline[CRAOFB*size] = ((varVdp2Regs->CRAOFB>>4) & 0x7);

    if (memcmp(bufline, &_Ygl->vdp2buf[i*NB_VDP2_REG*size], NB_VDP2_REG*size) != 0){
      needupdate = 1;
      memcpy(&_Ygl->vdp2buf[i*NB_VDP2_REG*size], bufline, NB_VDP2_REG*size);
    }
  }
  return needupdate;
}

SpriteMode getSpriteRenderMode(Vdp2* varVdp2Regs) {
  SpriteMode ret = NONE;
  // if ((Vdp1Regs->TVMR & 0x1) == 1) return NONE;
  if (varVdp2Regs->CCCTL & (1<<6)) {
    if (((varVdp2Regs->CCCTL>>8)&0x1) == 0x1) {
      ret = AS_IS;
    } else {
      if (((varVdp2Regs->CCCTL >> 9) & 0x01) == 0x01 ) {
        ret = DST_ALPHA;
      } else {
        ret = SRC_ALPHA;
      }
    }
  }

  return ret;
}

int setupBlur(Vdp2 *varVdp2Regs, int layer) {
  int val = (varVdp2Regs->CCCTL & 0xF000) >> 12;
  if (Vdp2Internal.ColorMode != 0) return 0;
  if ((val & 0x8) == 0) return 0;
  switch (layer) {
    case RBG0:
      return ((val & 0x7) == 1);
    break;
    case RBG1:
      return ((val & 0x7) == 2);
    break;
    case NBG0:
      return ((val & 0x7) == 2);
    break;
    case NBG1:
      return ((val & 0x7) == 4);
    break;
    case NBG2:
      return ((val & 0x7) == 5);
    break;
    case NBG3:
      return ((val & 0x7) == 6);
    break;
    case SPRITE:
      return ((val & 0x7) == 0);
    break;
    default:
      return 0;
  }
  return 0;
}

int setupColorMode(Vdp2 *varVdp2Regs, int layer) {
  //Return 1 if color format is RGB / 0 otherwise
  switch (layer) {
    case NBG0:
    case RBG1:
       return ((varVdp2Regs->CHCTLA >> 4)&0x7) > 2;
    break;
    case NBG1:
       return ((varVdp2Regs->CHCTLA >> 12)&0x4) > 2;
    break;
    case NBG2:
    case NBG3:
       //Always in palette mode
       return 0;
    break;
    case RBG0:
       return ((varVdp2Regs->CHCTLB >> 12)&0x7) > 2;
    default:
       return 0;
  }
  return 0;
}

int setupShadow(Vdp2 *varVdp2Regs, int layer) {
  //Return 1 if color format is RGB / 0 otherwise
  switch (layer) {
    case NBG0:
    case RBG1:
       return ((varVdp2Regs->SDCTL)&0x1);
    break;
    case NBG1:
       return ((varVdp2Regs->SDCTL >> 1)&0x1);
    break;
    case NBG2:
        return ((varVdp2Regs->SDCTL >> 2)&0x1);
    break;
    case NBG3:
        return ((varVdp2Regs->SDCTL >> 3)&0x1);
    break;
    case RBG0:
        return ((varVdp2Regs->SDCTL >> 4)&0x1);
    break;
    case SPRITE:
        return ((varVdp2Regs->SDCTL >> 5)&0x1);
    break;
    default:
       return 0;
  }
  return 0;
}

SpriteMode setupBlend(Vdp2 *varVdp2Regs, int layer) {
  SpriteMode ret = NONE;

  const int enableBit[7] = {0, 1, 2, 3, 4, 0, 6};
  if ((layer == 6) && ((Vdp1Regs->TVMR & 0x1) == 1)) return NONE;
  if (varVdp2Regs->CCCTL & (1<<enableBit[layer])) {
    if (((varVdp2Regs->CCCTL>>8)&0x1) == 0x1) {
      ret = AS_IS;
      YGLDEBUG("Layer %d as_is\n", layer);
    } else {
      //Add as calculation rate
      if (((varVdp2Regs->CCCTL >> 9) & 0x01) == 0x01 ) {
        YGLDEBUG("Layer %d src_alpha\n", layer);
        ret = DST_ALPHA;
      } else {
        YGLDEBUG("Layer %d dst_alpha\n", layer);
        ret = SRC_ALPHA;
      }
    }
  }
  return ret;
}

extern int vk_compo_exacte(void);
u32 * YglGetColorRamPointer(int line) {
  return &_Ygl->cram_tex_buf[2048*line];
}

void syncVDP2ColorLine(int line) {
  //Force a dedicate dline to sync with the current VDP2ColorRam and set it as reference for the other lines
  _Ygl->colorRamIndex = line;
  _Ygl->ColorRamNeedSync = 1;
  u32 *buf;

  buf = YglGetColorRamPointer(line);
  if (buf == NULL) {
    return;
  }
  for (int addr = 0x0; addr < 0x1000; addr+=2) {
    switch (Vdp2Internal.ColorMode)
    {
      case 0:
      case 1:
      {
        u16 tmp;
        u32 alpha = 0;
        tmp = T2ReadWord(Vdp2ColorRam, addr);
        if (tmp & 0x8000) alpha = 0xF8;
        buf[(addr >> 1) & 0x7FF] = SAT2YAB1(alpha, tmp);
        break;
      }
      case 2:
      {
        u32 tmp1 = T2ReadWord(Vdp2ColorRam, (addr&0xFFC));
        u32 tmp2 = T2ReadWord(Vdp2ColorRam, (addr&0xFFC)+2);
        u32 alpha = 0;
        if (tmp1 & 0x8000) alpha = 0xF8;
        // 1024 couleurs : l'indice est replié sur 10 bits, les deux moitiés de la table portent
        // les mêmes couleurs (MiSTer et Mednafen, ColorCache en mode RGB888)
        /* composition exacte : bleu sur 8 bits (SAT2YAB2 perd son bit bas, dont l'ancienne
           composition se servait ; écart relevé par l'oracle en CRAM mode 2) */
        u32 c = SAT2YAB2(alpha, tmp1, tmp2);
        if (vk_compo_exacte()) c = (c & ~0x00FF0000u) | ((tmp1 & 0xFF) << 16);
        buf[(addr >> 2) & 0x3FF] = buf[((addr >> 2) & 0x3FF) | 0x400] = c;
        break;
      }
      default:
      break;
    }
  }
}
