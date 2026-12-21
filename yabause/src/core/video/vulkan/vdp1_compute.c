#include "vk_snap_names.h"
#include "vk_live_names.h"  /* le tracé VDP1 lit l'état VDP2 vivant */
#include "vdp1.h"
#include "vk_vdp1_fil.h"  /* état du fil VDP1 (registres, VRAM) */
#include "vdp1_compute.h"
#include "vdp1_prog_transfert.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

//#define VDP1CDEBUG
#ifdef VDP1CDEBUG
#define VDP1CPRINT printf
#else
#define VDP1CPRINT
#endif

typedef struct {
	u32 CMDPMOD;
	u32 CMDSRCA;
	u32 CMDSIZE;
	s32 CMDXA;
	s32 CMDYA;
	s32 CMDXB;
	s32 CMDYB;
	u32 CMDCOLR;
	float G[6];
	u32 misc;
	u32 idx;
} cmd_poly;


extern vdp2rotationparameter_struct  Vdp1ParaA;

static int local_size_x = 8;
static int local_size_y = 8;


static int tex_ratio;


static int oldProg = -1;


/* Programmes compute du tampon d'image VDP1 (écriture et relecture par le processeur,
   effacement). Le tracé lui-même passe par le tracé exact (vk_vdp1x.inc) : l'ancien tracé
   (programmes DRAW_*, maillage, aplats, rendu agrandi) a été retiré le 21 décembre 2026. */
static const GLchar * a_prg_vdp1[NB_PRG][6] = {
	[WRITE] = { vdp1_write_f, NULL },
	[READ] = { vdp1_read_f, NULL },
	[CLEAR] = { vdp1_clear_f, NULL },
};

/* Rendu Vulkan : vulkan/vk_vdp1.c (noms renommés vk_* par vk_snap_names.h). */
extern int vdp1_backend_init(int w, int h);
extern void vdp1_write(void);

/* Pour le rendu Vulkan : sources GLSL d'un programme (terminées par NULL),
   programme courant, rapport d'agrandissement. */
const char** vdp1_program_source(int progId) { return (const char**)a_prg_vdp1[progId]; }
int vdp1_current_program(void) { return oldProg; }
int vdp1_tex_ratio(void) { return tex_ratio; }

/* Commande de découpage, dans le fil VDP1 : les écritures du processeur en attente dans le
   tampon d'image sont posées à ce point de la liste, après le lot du tracé exact déjà
   rangé (fin puis reprise du tracé : vk_vdp1_fil.c, V1_END). Ce que faisait vdp1_add pour
   ces commandes du temps de l'ancien tracé, gardé tel quel (images identiques). */
void vdp1_clip_cmd(void) {
	if (_Ygl->vdp1IsNotEmpty[_Ygl->drawframe] != -1) {
		if (VIDCore->endVdp1Render) VIDCore->endVdp1Render();
		vdp1_write();
		if (VIDCore->startVdp1Render) VIDCore->startVdp1Render();
		_Ygl->vdp1IsNotEmpty[_Ygl->drawframe] = -1;
	}
	if (VIDCore->startVdp1Render) VIDCore->startVdp1Render();
}

void vdp1_compute_init(int width, int height, float ratio)
{
	int length = sizeof(vdp1_write_f_base) + 64;
	snprintf(vdp1_write_f,length,vdp1_write_f_base,local_size_x,local_size_y);

	length = sizeof(vdp1_read_f_base) + 64;
	snprintf(vdp1_read_f,length,vdp1_read_f_base,local_size_x,local_size_y);

	length = sizeof(vdp1_clear_f_base) + 64;
	snprintf(vdp1_clear_f,length,vdp1_clear_f_base,local_size_x,local_size_y);


	tex_ratio = (int)ratio;
  vdp1_backend_init(_Ygl->vdp1width, _Ygl->vdp1height);
	return;
}

extern void vdp1_backend_reset(void);

void vdp1_compute_reset(void) {
	vdp1_backend_reset();
	oldProg = -1;
}

/* Rendu Vulkan : endVdp1Render oublie le programme courant, comme en OpenGL. */
void vdp1_reset_current_program(void) { oldProg = -1; }

