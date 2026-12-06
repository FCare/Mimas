/*  Partie commune aux rendus OpenGL et Vulkan : allocation dans l'atlas de
    textures du VDP2 et construction des listes de quadrilatères par plan.

    Extrait de core/video/opengl/common/src/commongl.c (modernisation, étape Vulkan).
    Les seules opérations propres au rendu passent par g_ygl_backend : agrandir
    l'atlas sur le GPU et préparer un programme de tracé.
*/
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "ygl.h"
#include "yui.h"
#include "vidshared.h"
#include "debug.h"
#include "threads.h"
#include "ygl_backend.h"

#ifdef YGLDEBUG
#undef YGLDEBUG
#endif
#define YGLDEBUG(...)

YglBackend g_ygl_backend;

#define ATLAS_BIAS (0.025f)

typedef struct
{
   float s, t, r, q;
} texturecoordinate_struct;

static int progNew = 0;

static void YglTMAllocate_in(YglTextureManager * tm, YglTexture * output, unsigned int w, unsigned int h, unsigned int * x, unsigned int * y) {
  if( tm->width < w ){
    YGLDEBUG("can't allocate texture: %dx%d\n", w, h);
    g_ygl_backend.tm_realloc( tm, w, tm->height);
    YglTMAllocate_in(tm, output, w, h, x, y);
    return;
  }
  if ((tm->height - tm->currentY) < h) {
    YGLDEBUG("can't allocate texture: %dx%d\n", w, h);
    g_ygl_backend.tm_realloc( tm, tm->width, tm->height+512);
    YglTMAllocate_in(tm, output, w, h, x, y);
    return;
  }

  if ((tm->width - tm->currentX) >= w) {
    *x = tm->currentX;
    *y = tm->currentY;
    output->w = tm->width - w;
    output->textdata = tm->texture + tm->currentY * tm->width + tm->currentX;
    tm->currentX += w;

    if ((tm->currentY + h) > tm->yMax){
      tm->yMax = tm->currentY + h;
    }
   } else {
     tm->currentX = 0;
     tm->currentY = tm->yMax;
     YglTMAllocate_in(tm, output, w, h, x, y);
   }
}


void YglTMAllocate(YglTextureManager * tm, YglTexture * output, unsigned int w, unsigned int h, unsigned int * x, unsigned int * y) {
  YabThreadLock(tm->mtx);
  YglTMAllocate_in(tm, output, w, h, x, y);
  YabThreadUnLock(tm->mtx);
}

u32 write_fb[2][512*256] = {0};


short g_ygl_band[2] = {0, YGL_BAND_ALL};
unsigned g_ygl_rbg_updates = 0;

YglProgram * YglGetProgram( YglSprite * input, int prg, YglTextureManager *tm, int prio)
{
   YglLevel   *level;
   YglProgram *program;

   level = &_Ygl->vdp2levels[input->idScreen];

    if (progNew == 0){
      level->prgcurrent++;
      g_ygl_backend.program_change(level, prg);
      level->prg[level->prgcurrent].band_y0 = g_ygl_band[0];
      level->prg[level->prgcurrent].band_y1 = g_ygl_band[1];
      progNew = 1;
    }

   if( level->prg[level->prgcurrent].prgid != prg ) {
      level->prgcurrent++;
      g_ygl_backend.program_change(level,prg);
      level->prg[level->prgcurrent].prgid = prg;
   }
   else if (input->idScreen != level->prg[level->prgcurrent].id ){
     level->prgcurrent++;
     g_ygl_backend.program_change(level, prg);
     level->prg[level->prgcurrent].id = input->idScreen;
   }
   else if (level->prg[level->prgcurrent].band_y0 != g_ygl_band[0] || level->prg[level->prgcurrent].band_y1 != g_ygl_band[1]) {
     /* nouvelle bande : nouveau programme, pour que le tracé la limite à ses lignes */
     level->prgcurrent++;
     g_ygl_backend.program_change(level, prg);
     level->prg[level->prgcurrent].id = input->idScreen;
   }
   program = &level->prg[level->prgcurrent];
   program->band_y0 = g_ygl_band[0];
   program->band_y1 = g_ygl_band[1];

   if ((program->currentQuad + YGL_MAX_NEED_BUFFER) >= program->maxQuad) {
     program->maxQuad += YGL_MAX_NEED_BUFFER*32;
     program->quads = (float *)realloc(program->quads, program->maxQuad * sizeof(float));
      program->textcoords = (float *) realloc(program->textcoords, program->maxQuad * sizeof(float) * 2);
      program->vertexAttribute = (float *) realloc(program->vertexAttribute, program->maxQuad * sizeof(float)*2);
      YglCacheReset(tm);
   }
   return program;
}


















int YglQuadRbg0(RBGDrawInfo * rbg, YglTexture * output, YglCache * c, int rbg_type, YglTextureManager *tm, Vdp2 *varVdp2Regs) {
  unsigned int x, y;
  YglProgram *program;
  texturecoordinate_struct *tmp;
  vdp2draw_struct * input = &rbg->ctrl.info;
  int prg;
  float * pos;

  if(input->colornumber >= 3 ) {
    prg = PG_VDP2_NORMAL;
    if (input->mosaicxmask != 1 || input->mosaicymask != 1) {
      prg = PG_VDP2_MOSAIC;
    }
  }
  else {

    if (input->mosaicxmask != 1 || input->mosaicymask != 1) {
      prg = PG_VDP2_MOSAIC_CRAM;
    }
    else {
        prg = PG_VDP2_NORMAL_CRAM;
    }
  }

  program = YglGetProgram((YglSprite*)input, prg,tm,input->priority);
  if (program == NULL) return -1;

  program->colornumber = input->colornumber;

  program->mosaic[0] = input->mosaicxmask;
  program->mosaic[1] = input->mosaicymask;

  pos = program->quads + program->currentQuad;
  pos[0] = input->vertices[0];
  pos[1] = input->vertices[1];
  pos[2] = input->vertices[2];
  pos[3] = input->vertices[3];
  pos[4] = input->vertices[4];
  pos[5] = input->vertices[5];
  pos[6] = input->vertices[0];
  pos[7] = input->vertices[1];
  pos[8] = input->vertices[4];
  pos[9] = input->vertices[5];
  pos[10] = input->vertices[6];
  pos[11] = input->vertices[7];

  // vtxa = (program->vertexAttribute + (program->currentQuad * 2));
  // memset(vtxa,0,sizeof(float)*24);

// printf("(%f %f) (%f %f) (%f %f) (%f %f)\n", input->vertices[0],input->vertices[1],input->vertices[2],input->vertices[3],input->vertices[4],input->vertices[5],input->vertices[6],input->vertices[7]);
    if (varVdp2Regs == NULL) {
      printf("varVdp2Regs is NULL %d\n", __LINE__);
      abort();
    }

    if(rbg_type == 0 )
    program->interuput_texture = 1;
    else
    program->interuput_texture = 2;

    tmp = (texturecoordinate_struct *)(program->textcoords + (program->currentQuad * 2));
    program->currentQuad += 12;

    tmp[0].s = 0 + ATLAS_BIAS;
    tmp[0].t = (rbg->vres * rbg->ctrl.info.startLine)/yabsys.VBlankLineCount + ATLAS_BIAS;
    tmp[1].s = rbg->hres - ATLAS_BIAS;
    tmp[1].t = (rbg->vres * rbg->ctrl.info.startLine)/yabsys.VBlankLineCount + ATLAS_BIAS;
    tmp[2].s = rbg->hres - ATLAS_BIAS;
    tmp[2].t = (rbg->vres * rbg->ctrl.info.endLine)/yabsys.VBlankLineCount - ATLAS_BIAS;
    tmp[3].s = 0 + ATLAS_BIAS;
    tmp[3].t = (rbg->vres * rbg->ctrl.info.startLine)/yabsys.VBlankLineCount + ATLAS_BIAS;
    tmp[4].s = rbg->hres - ATLAS_BIAS;
    tmp[4].t = (rbg->vres * rbg->ctrl.info.endLine)/yabsys.VBlankLineCount - ATLAS_BIAS;
    tmp[5].s = 0 + ATLAS_BIAS;
    tmp[5].t = (rbg->vres * rbg->ctrl.info.endLine)/yabsys.VBlankLineCount - ATLAS_BIAS;

    // glActiveTexture(GL_TEXTURE0);
    // glBindTexture(GL_TEXTURE_2D, RBGGenerator_getTexture(program->interuput_texture));

    g_ygl_rbg_updates++;  /* rendu Vulkan par bandes : la VRAM est partie avec ce calcul */
    g_ygl_backend.rbg_update(rbg, varVdp2Regs);

    tmp[0].r = tmp[1].r = tmp[2].r = tmp[3].r = tmp[4].r = tmp[5].r = 0;
    tmp[0].q = tmp[1].q = tmp[2].q = tmp[3].q = tmp[4].q = tmp[5].q = 0;
  return 0;
}

//////////////////////////////////////////////////////////////////////////////

