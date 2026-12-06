#include "vk_snap_names.h"
#include "vk_live_names.h"  /* le tracé VDP1 lit l'état VDP2 vivant */
#include "vdp1.h"
#include "vk_vdp1_fil.h"  /* état du fil VDP1 (registres, VRAM) */
#include "vdp1_compute.h"

#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include "vdp1.h"
#include "yui.h"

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
#define MIX(A, B, C) (((float)(1.0-C) * (float)(A)+(float)(C) * (float)(B)))

#define NB_COARSE_RAST (NB_COARSE_RAST_X * NB_COARSE_RAST_Y)

extern vdp2rotationparameter_struct  Vdp1ParaA;

static int local_size_x = 8;
static int local_size_y = 8;

#define WORKSIZE_L 8
#define WORKSIZE_P 8

static int tex_width;
static int tex_height;
static int tex_ratio;
static int struct_size;
static int struct_line_size;
static void drawPolygonLine(cmd_poly* cmd_pol, int nbMaxLines, int nbLines, u32 type, int overlap, point A, point B);
static int getProgramLine(cmd_poly* cmd_pol, int type);

static int work_groups_x;
static int work_groups_y;

static int oldProg = -1;

static int generateComputeBuffer(int w, int h);

static GLuint compute_tex[2] = {0};
static GLuint mesh_tex[2] = {0};
static GLuint ssbo_cmd_list_ = 0;
static GLuint ssbo_vdp1ram_ = 0;
static GLuint ssbo_vdp1access_ = 0;
static GLuint prg_vdp1[NB_PRG] = {0};

static GLuint ssbo_cmd_line_list_ = 0;

static u32 write_fb[2][512*256];

static const GLchar * a_prg_vdp1[NB_PRG][6] = {
  //VDP1_MESH_STANDARD - BANDING
	{
		vdp1_start_f,
		vdp1_standard_mesh_f,
		vdp1_banding_f,
		vdp1_continue_no_mesh_f,
		vdp1_end_f,
		NULL
	},
	//VDP1_MESH_IMPROVED - BANDING
	{
		vdp1_start_f,
		vdp1_banding_f,
		vdp1_improved_mesh_f,
		vdp1_continue_mesh_f,
		vdp1_end_mesh_f,
		NULL
	},
	//VDP1_MESH_STANDARD - NO BANDING
	{
		vdp1_start_f,
		vdp1_standard_mesh_f,
		vdp1_no_banding_f,
		vdp1_continue_no_mesh_f,
		vdp1_end_f,
		NULL
	},
	//VDP1_MESH_IMPROVED- NO BANDING
	{
		vdp1_start_f,
		vdp1_no_banding_f,
		vdp1_improved_mesh_f,
		vdp1_continue_mesh_f,
		vdp1_end_mesh_f,
		NULL
	},
	//WRITE
	{
		vdp1_write_f,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL
	},
	//READ
	{
		vdp1_read_f,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL
	},
	//CLEAR
	{
		vdp1_clear_f,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL
  },
	//CLEAR_MESH
	{
		vdp1_clear_mesh_f,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL
	},
	// DRAW_POLY_MSB_SHADOW_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_msb_shadow_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_POLY_REPLACE_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_replace_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_POLY_SHADOW_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_shadow_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_POLY_HALF_LUMINANCE_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_half_luminance_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_POLY_HALF_TRANSPARENT_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_half_transparent_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
	// DRAW_POLY_GOURAUD_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_gouraud_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
	// DRAW_POLY_UNSUPPORTED_NO_MESH
	{
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL
	},
  // DRAW_POLY_GOURAUD_HALF_LUMINANCE_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_gouraud_half_luminance_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_POLY_GOURAUD_HALF_TRANSPARENT_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_gouraud_half_transparent_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_QUAD_MSB_SHADOW_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_textured_f,
		vdp1_get_pixel_msb_shadow_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_QUAD_REPLACE_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f,
		vdp1_get_textured_f,
		vdp1_get_pixel_replace_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_QUAD_SHADOW_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_textured_f,
		vdp1_get_pixel_shadow_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_QUAD_HALF_LUMINANCE_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_textured_f,
		vdp1_get_pixel_half_luminance_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_QUAD_HALF_TRANSPARENT_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_textured_f,
		vdp1_get_pixel_half_transparent_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
	// DRAW_QUAD_GOURAUD_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f,
		vdp1_get_textured_f,
		vdp1_get_pixel_gouraud_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
	// DRAW_QUAD_UNSUPPORTED_NO_MESH
	{
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL
	},
  // DRAW_QUAD_GOURAUD_HALF_LUMINANCE_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_textured_f,
		vdp1_get_pixel_gouraud_half_luminance_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_QUAD_GOURAUD_HALF_TRANSPARENT_NO_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_textured_f,
		vdp1_get_pixel_gouraud_half_transparent_f,
		vdp1_draw_no_mesh_f,
		vdp1_draw_poly_test
	},
	// DRAW_POLY_MSB_SHADOW_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_msb_shadow_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_POLY_REPLACE_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_replace_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_POLY_SHADOW_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_shadow_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_POLY_HALF_LUMINANCE_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_half_luminance_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_POLY_HALF_TRANSPARENT_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_half_transparent_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
	// DRAW_POLY_GOURAUD_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_gouraud_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
	// DRAW_POLY_UNSUPPORTED_NO_MESH
	{
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL
	},
  // DRAW_POLY_GOURAUD_HALF_LUMINANCE_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_gouraud_half_luminance_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_POLY_GOURAUD_HALF_TRANSPARENT_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_non_textured_f,
		vdp1_get_pixel_gouraud_half_transparent_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_QUAD_MSB_SHADOW_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_textured_f,
		vdp1_get_pixel_msb_shadow_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_QUAD_REPLACE_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f,
		vdp1_get_textured_f,
		vdp1_get_pixel_replace_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_QUAD_SHADOW_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_textured_f,
		vdp1_get_pixel_shadow_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_QUAD_HALF_LUMINANCE_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_textured_f,
		vdp1_get_pixel_half_luminance_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_QUAD_HALF_TRANSPARENT_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_textured_f,
		vdp1_get_pixel_half_transparent_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
	// DRAW_QUAD_GOURAUD_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f,
		vdp1_get_textured_f,
		vdp1_get_pixel_gouraud_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
	// DRAW_QUAD_UNSUPPORTED_MESH
	{
		NULL,
		NULL,
		NULL,
		NULL,
		NULL,
		NULL
	},
  // DRAW_QUAD_GOURAUD_HALF_LUMINANCE_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_textured_f,
		vdp1_get_pixel_gouraud_half_luminance_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	},
  // DRAW_QUAD_GOURAUD_HALF_TRANSPARENT_MESH
	{
		vdp1_start_end,
		vdp1_draw_line_start_f_rw,
		vdp1_get_textured_f,
		vdp1_get_pixel_gouraud_half_transparent_f,
		vdp1_draw_mesh_f,
		vdp1_draw_poly_test
	}
};


static int getProgramId() {
	if (_Ygl->meshmode == ORIGINAL_MESH){
	  if (_Ygl->bandingmode == ORIGINAL_BANDING)
    	return VDP1_MESH_STANDARD_BANDING;
		else
			return VDP1_MESH_STANDARD_NO_BANDING;
	}else{
		if (_Ygl->bandingmode == ORIGINAL_BANDING)
	  	return VDP1_MESH_IMPROVED_BANDING;
		else
			return VDP1_MESH_IMPROVED_NO_BANDING;
	}
}


static int computeBresenhamLinePoints(int x1, int y1, int x2, int y2, point **data) {
	//Need to handle upscale smoothing
	int dx =  abs (x2 - x1), sx = x1 < x2 ? 1 : -1;
  int dy = -abs (y2 - y1), sy = y1 < y2 ? 1 : -1;
	int val = 0;
  int err = dx + dy, e2; /* error value e_xy */
	int nbMaxPoint = MAX(abs(dx), abs(dy))+ 1;
	*data = (point*)malloc(nbMaxPoint*sizeof(point));
	int i = 0;
  for (;;){  /* loop */
		(*data)[i++] = (point){.x=x1, .y=y1};
    if (x1 == x2 && y1 == y2) break;
    e2 = 2 * err;
    if (e2 >= dy) { err += dy; x1 += sx;} /* e_xy+e_x > 0 */
    if (e2 <= dx) { err += dx; y1 += sy;} /* e_xy+e_y < 0 */
  }
	if (i != nbMaxPoint) {
		// printf("Error %d,%d => %d %d,%d => %d %d => %d\n", x1, x2, dx,y1, y2, dy, i, nbMaxPoint);
		exit(-1);
	}
	return i;
}

static void drawQuad(vdp1cmd_struct* cmd) {
	point *dataL, *dataR;
	// printf("Quad\n");
	int li = computeBresenhamLinePoints(cmd->CMDXA, cmd->CMDYA, cmd->CMDXD, cmd->CMDYD, &dataL);
	int ri = computeBresenhamLinePoints(cmd->CMDXB, cmd->CMDYB, cmd->CMDXC, cmd->CMDYC, &dataR);
	int nbCmd = MAX(li,ri);
	cmd_poly *cmd_pol = (cmd_poly*)calloc(nbCmd, sizeof(cmd_poly));
	int idl = 0;
	int idr = 0;
	int a = 0;
	int i = 0;
	int add = 0;
	if(li>ri) {
		for (i = 0; i != li; i++) {
			a += ri;
			idl = i;
			if (((dataL[idl].y < (Vdp1Regs->systemclipY2+1))
			 || (dataL[idl].x < (Vdp1Regs->systemclipX2+1))
			 || (dataR[idr].y < (Vdp1Regs->systemclipY2+1))
			 || (dataR[idr].x < (Vdp1Regs->systemclipX2+1)))
			 &&
				 ((dataL[idl].y >= 0)
			 || (dataL[idl].x >= 0)
			 || (dataR[idr].y >= 0)
			 || (dataR[idr].x >= 0)))
			{
				float dl = (float)((idl)+0.5)/(float)(li);
				float dr = (float)((idr)+0.5)/(float)(ri);
				cmd_pol[add] = (cmd_poly){
					.CMDPMOD = cmd->CMDPMOD,
					.CMDSRCA = cmd->CMDSRCA,
					.CMDSIZE = cmd->CMDSIZE,
					.CMDXA = dataL[idl].x,
					.CMDYA = dataL[idl].y,
					.CMDXB = dataR[idr].x,
					.CMDYB = dataR[idr].y,
					.CMDCOLR = cmd->CMDCOLR,
					.misc = (cmd->flip & 0x3),
					.idx = i
				};
				// printf("(%d) %d,%d => %d,%d\n",i,
				// 	cmd_pol[i].CMDXA,cmd_pol[i].CMDYA,
				// 	cmd_pol[i].CMDXB,cmd_pol[i].CMDYB
				// );
				cmd_pol[add].G[0] = MIX(cmd->G[0], cmd->G[9], dl);
				cmd_pol[add].G[1] = MIX(cmd->G[1], cmd->G[10], dl);
				cmd_pol[add].G[2] = MIX(cmd->G[2], cmd->G[11], dl);
				cmd_pol[add].G[3] = MIX(cmd->G[3], cmd->G[6], dr);
				cmd_pol[add].G[4] = MIX(cmd->G[4], cmd->G[7], dr);
				cmd_pol[add].G[5] = MIX(cmd->G[5], cmd->G[8], dr);
				add++;
			}
			if (abs(a) >= abs(li)) {
				a -= li;
				idr++;
			}
		}
	} else {
		for (i = 0; i != ri; i++) {
			a += li;
			idr = i;
			if (((dataL[idl].y < (Vdp1Regs->systemclipY2+1))
			 || (dataR[idr].y < (Vdp1Regs->systemclipY2+1)))
			 &&((dataL[idl].x < (Vdp1Regs->systemclipX2+1))
			 || (dataR[idr].x < (Vdp1Regs->systemclipX2+1)))
			 &&
			   ((dataL[idl].x >= 0)
			 || (dataR[idr].x >= 0))
			 &&((dataL[idl].y >= 0)
			 || (dataR[idr].y >= 0)))
			{
				float dl = (float)((idl)+0.5)/(float)(li);
				float dr = (float)((idr)+0.5)/(float)(ri);
				cmd_pol[add] = (cmd_poly){
					.CMDPMOD = cmd->CMDPMOD,
					.CMDSRCA = cmd->CMDSRCA,
					.CMDSIZE = cmd->CMDSIZE,
					.CMDXA = dataL[idl].x,
					.CMDYA = dataL[idl].y,
					.CMDXB = dataR[idr].x,
					.CMDYB = dataR[idr].y,
					.CMDCOLR = cmd->CMDCOLR,
					.misc = (cmd->flip & 0x3),
					.idx = i
				};
				// printf("(%d) %d,%d => %d,%d\n",i,
				// 	cmd_pol[i].CMDXA,cmd_pol[i].CMDYA,
				// 	cmd_pol[i].CMDXB,cmd_pol[i].CMDYB
				// );
				cmd_pol[add].G[0] = MIX(cmd->G[0], cmd->G[9], dl);
				cmd_pol[add].G[1] = MIX(cmd->G[1], cmd->G[10], dl);
				cmd_pol[add].G[2] = MIX(cmd->G[2], cmd->G[11], dl);
				cmd_pol[add].G[3] = MIX(cmd->G[3], cmd->G[6], dr);
				cmd_pol[add].G[4] = MIX(cmd->G[4], cmd->G[7], dr);
				cmd_pol[add].G[5] = MIX(cmd->G[5], cmd->G[8], dr);
				add++;
			}
			if (abs(a) >= abs(ri)) {
				a -= ri;
				idl++;
			}
		}
	}
	point A = (point){
		.x= MIN(cmd->CMDXA, MIN(cmd->CMDXB, MIN(cmd->CMDXC, cmd->CMDXD))),
		.y= MIN(cmd->CMDYA, MIN(cmd->CMDYB, MIN(cmd->CMDYC, cmd->CMDYD)))
	};
	point B = (point){
		.x= MAX(cmd->CMDXA, MAX(cmd->CMDXB, MAX(cmd->CMDXC, cmd->CMDXD))),
		.y= MAX(cmd->CMDYA, MAX(cmd->CMDYB, MAX(cmd->CMDYC, cmd->CMDYD)))
	};
	drawPolygonLine(cmd_pol, i, add,cmd->type, li!=ri, A, B);
	free(cmd_pol);
	free(dataL);
	free(dataR);
}

void drawLine(vdp1cmd_struct* cmd, point A, point B) {
	int dx = abs(B.x - A.x);
	int dy = abs(B.y - A.y);
	cmd_poly *cmd_pol = (cmd_poly*)calloc(1, sizeof(cmd_poly));
	float dl = 0.5;
	float dr = 0.5;
	int rx = (dx < dy)?0:(((B.x<A.x)?1:-1) + 2)&0x3;
	int ry = (dx < dy)?0:(((B.y<A.y)?1:-1) + 2)&0x3;
	int s = (ry<<2)|rx;
	cmd_pol[0] = (cmd_poly){
		.CMDPMOD = cmd->CMDPMOD,
		.CMDSRCA = cmd->CMDSRCA,
		.CMDSIZE = cmd->CMDSIZE,
		.CMDXA = A.x,
		.CMDYA = A.y,
		.CMDXB = B.x,
		.CMDYB = B.y,
		.CMDCOLR = cmd->CMDCOLR,
		.misc = cmd->flip & 0x3,
		.misc = (cmd->flip & 0x3)|((s&0xF)<<6)|((s&0xF)<<2),
		.idx = 0
	};
	cmd_pol[0].G[0] = MIX(cmd->G[0], cmd->G[9], dl);
	cmd_pol[0].G[1] = MIX(cmd->G[1], cmd->G[10], dl);
	cmd_pol[0].G[2] = MIX(cmd->G[2], cmd->G[11], dl);
	cmd_pol[0].G[3] = MIX(cmd->G[3], cmd->G[6], dr);
	cmd_pol[0].G[4] = MIX(cmd->G[4], cmd->G[7], dr);
	cmd_pol[0].G[5] = MIX(cmd->G[5], cmd->G[8], dr);
	drawPolygonLine(cmd_pol, 1, 1,cmd->type,0,A,B);
	free(cmd_pol);
}

int vdp1_add_upscale(vdp1cmd_struct* cmd, int clipcmd) {
	int minx = 1024;
	int miny = 1024;
	int maxx = 0;
	int maxy = 0;
	point A,B;

	if ((Vdp1Regs->TVMR & 0x1)!=0) {
		// Color calculation is working only on framebuffer 16 bits
		cmd->CMDPMOD &= ~0x7; //Force a replace on framebuffer 8 bits
	}

	if (_Ygl->vdp1IsNotEmpty[_Ygl->drawframe] != -1) {
		if (VIDCore->endVdp1Render) VIDCore->endVdp1Render();
		vdp1_write();
		if (VIDCore->startVdp1Render) VIDCore->startVdp1Render();
		_Ygl->vdp1IsNotEmpty[_Ygl->drawframe] = -1;
	}
	if ((clipcmd != 0) && (VIDCore->startVdp1Render)) VIDCore->startVdp1Render();

	if (_Ygl->wireframe_mode != 0) {
		int pos = (cmd->CMDSRCA * 8) & 0x7FFFF;
		switch(cmd->type ) {
			case DISTORTED:
			//By default use the central pixel code
			switch ((cmd->CMDPMOD >> 3) & 0x7) {
				case 0:
				case 1:
				  pos += (cmd->h/2) * cmd->w/2 + cmd->w/4;
					break;
				case 2:
				case 3:
				case 4:
					pos += (cmd->h/2) * cmd->w + cmd->w/2;
					break;
				case 5:
					pos += (cmd->h/2) * cmd->w*2 + cmd->w;
					break;
			}
			cmd->type = POLYLINE;
			break;
			case POLYGON:
				cmd->type = POLYLINE;
			break;
			case QUAD:
			case QUAD_POLY:
				if ((abs(cmd->CMDXA - cmd->CMDXB) <= ((2*_Ygl->rwidth)/3)) && (abs(cmd->CMDYA - cmd->CMDYD) <= ((_Ygl->rheight)/2)))
					cmd->type = POLYLINE;
			break;
			default:
				break;
		}
	}
	if (clipcmd == 0) {
		if (_Ygl->meshmode != ORIGINAL_MESH) {
			//Hack for Improved MESH
			//Games like J.League Go Go Goal or Sailor Moon are using MSB shadow with VDP2 in RGB/Palette mode
			//In that case, the pixel is considered as RGB by the VDP2 displays it a black surface
			// To simualte a transparent shadow, on improved mesh, we force the shadow mode and the usage of mesh
			if ((cmd->CMDPMOD & 0x8000) && ((Vdp2Regs->SPCTL & 0x20)!=0)) {
				//MSB is set to be used but VDP2 do not use it. Consider as invalid and remove the MSB
				//Use shadow mode with Mesh to simulate the final effect
				cmd->CMDPMOD &= ~0x8007;
				cmd->CMDPMOD |= 0x101; //Use shadow mode and mesh then
			}
		}

		point A = (point){
			.x= MIN(cmd->CMDXA, MIN(cmd->CMDXB, MIN(cmd->CMDXC, cmd->CMDXD))),
			.y= MIN(cmd->CMDYA, MIN(cmd->CMDYB, MIN(cmd->CMDYC, cmd->CMDYD)))
		};
		point B = (point){
			.x= MAX(cmd->CMDXA, MAX(cmd->CMDXB, MAX(cmd->CMDXC, cmd->CMDXD))),
			.y= MAX(cmd->CMDYA, MAX(cmd->CMDYB, MAX(cmd->CMDYC, cmd->CMDYD)))
		};
		/* même règle que drawPolygonLine (manuel VDP1 corrigé, 7.1) */
		const int outside = (MIN(A.x, B.x) > Vdp1Regs->systemclipX2) || (MIN(A.y, B.y) > Vdp1Regs->systemclipY2)
		                 || (MAX(A.x, B.x) < 0) || (MAX(A.y, B.y) < 0);
		A.x = MIN(A.x, Vdp1Regs->systemclipX2);
		A.y = MIN(A.y, Vdp1Regs->systemclipY2);
		B.x = MIN(B.x, Vdp1Regs->systemclipX2);
		B.y = MIN(B.y, Vdp1Regs->systemclipY2);
		A.x = MAX(A.x, 0);
		A.y = MAX(A.y, 0);
		B.x = MAX(B.x, 0);
		B.y = MAX(B.y, 0);

		A.x *= tex_ratio;
		A.y *= tex_ratio;
		B.x *= tex_ratio;
		B.y *= tex_ratio;

		point tl = (point){
			.x = MIN(A.x, B.x),
			.y = MIN(A.y, B.y)
		};
		if (outside) return 0;

		point br = (point){
			.x = MAX(A.x, B.x),
			.y = MAX(A.y, B.y)
		};

		vdp1_compute(cmd, tl, br);
	}

  return 0;
}

void vdp1_update_performance() {
	vdp1_compute_reset();
}

void vdp1_update_banding(void) {
	//Change char * reference et incvalide les progIds
	a_prg_vdp1[DRAW_POLY_GOURAUD_NO_MESH][3] = (_Ygl->bandingmode==ORIGINAL_BANDING)?vdp1_get_pixel_gouraud_f:vdp1_get_pixel_gouraud_extended_f;
	a_prg_vdp1[DRAW_QUAD_GOURAUD_NO_MESH][3] = (_Ygl->bandingmode==ORIGINAL_BANDING)?vdp1_get_pixel_gouraud_f:vdp1_get_pixel_gouraud_extended_f;
	a_prg_vdp1[DRAW_POLY_GOURAUD_MESH][3] = (_Ygl->bandingmode==ORIGINAL_BANDING)?vdp1_get_pixel_gouraud_f:vdp1_get_pixel_gouraud_extended_f;
	a_prg_vdp1[DRAW_QUAD_GOURAUD_MESH][3] = (_Ygl->bandingmode==ORIGINAL_BANDING)?vdp1_get_pixel_gouraud_f:vdp1_get_pixel_gouraud_extended_f;
	a_prg_vdp1[DRAW_POLY_GOURAUD_HALF_LUMINANCE_NO_MESH][3] = (_Ygl->bandingmode==ORIGINAL_BANDING)?vdp1_get_pixel_gouraud_half_luminance_f:vdp1_get_pixel_gouraud_extended_half_luminance_f;
	a_prg_vdp1[DRAW_POLY_GOURAUD_HALF_TRANSPARENT_NO_MESH][3] = (_Ygl->bandingmode==ORIGINAL_BANDING)?vdp1_get_pixel_gouraud_half_luminance_f:vdp1_get_pixel_gouraud_extended_half_luminance_f;
	a_prg_vdp1[DRAW_QUAD_GOURAUD_HALF_LUMINANCE_NO_MESH][3] = (_Ygl->bandingmode==ORIGINAL_BANDING)?vdp1_get_pixel_gouraud_half_luminance_f:vdp1_get_pixel_gouraud_extended_half_luminance_f;
	a_prg_vdp1[DRAW_QUAD_GOURAUD_HALF_TRANSPARENT_NO_MESH][3] = (_Ygl->bandingmode==ORIGINAL_BANDING)?vdp1_get_pixel_gouraud_half_luminance_f:vdp1_get_pixel_gouraud_extended_half_luminance_f;
	a_prg_vdp1[DRAW_POLY_GOURAUD_HALF_LUMINANCE_MESH][3] = (_Ygl->bandingmode==ORIGINAL_BANDING)?vdp1_get_pixel_gouraud_half_luminance_f:vdp1_get_pixel_gouraud_extended_half_luminance_f;
	a_prg_vdp1[DRAW_POLY_GOURAUD_HALF_TRANSPARENT_MESH][3] = (_Ygl->bandingmode==ORIGINAL_BANDING)?vdp1_get_pixel_gouraud_half_luminance_f:vdp1_get_pixel_gouraud_extended_half_luminance_f;
	a_prg_vdp1[DRAW_QUAD_GOURAUD_HALF_LUMINANCE_MESH][3] = (_Ygl->bandingmode==ORIGINAL_BANDING)?vdp1_get_pixel_gouraud_half_luminance_f:vdp1_get_pixel_gouraud_extended_half_luminance_f;
	a_prg_vdp1[DRAW_QUAD_GOURAUD_HALF_TRANSPARENT_MESH][3] = (_Ygl->bandingmode==ORIGINAL_BANDING)?vdp1_get_pixel_gouraud_half_luminance_f:vdp1_get_pixel_gouraud_extended_half_luminance_f;

	vdp1_compute_reset();
}

void vdp1_update_mesh(void) {
	for (int i=DRAW_POLY_MSB_SHADOW_NO_MESH; i<=DRAW_QUAD_GOURAUD_HALF_TRANSPARENT_NO_MESH; i++) {
		a_prg_vdp1[i][4] = (_Ygl->meshmode == IMPROVED_MESH)?vdp1_draw_no_mesh_improved_f:vdp1_draw_no_mesh_f;
	}
	for (int i=DRAW_POLY_MSB_SHADOW_MESH; i<=DRAW_QUAD_GOURAUD_HALF_TRANSPARENT_MESH; i++) {
		a_prg_vdp1[i][4] = (_Ygl->meshmode == IMPROVED_MESH)?vdp1_draw_improved_mesh_f:vdp1_draw_mesh_f;
	}
	vdp1_compute_reset();
}

/* Rendu Vulkan : vulkan/vk_vdp1.c (noms renommés vk_* par vk_snap_names.h). */
extern int vdp1_backend_init(int w, int h);
extern void vdp1_prepare_program(int progId);
extern void vdp1_upload_ram(void);
extern void vdp1_dispatch_lines(cmd_poly* cmd_pol, int nbTotalLines, int nbLines, int antialiased, point Bound, int dx, int dy);
extern void vdp1_dispatch_cmd(vdp1cmd_struct* cmd, point tl, int wx, int wy);

/* Pour le rendu Vulkan : sources GLSL d'un programme (terminées par NULL),
   programme courant, rapport d'agrandissement. */
const char** vdp1_program_source(int progId) { return (const char**)a_prg_vdp1[progId]; }
int vdp1_current_program(void) { return oldProg; }
int vdp1_tex_ratio(void) { return tex_ratio; }

static void drawPolygonLine(cmd_poly* cmd_pol, int nbTotalLines, int nbLines, u32 type, int overlap, point A, point B) {
	if (nbLines == 0) return;
	// nbLines = nbTotalLines = 1;
	int progId = getProgramLine(&cmd_pol[0], type);
	// trace_prog(progId);
	if (progId == DRAW_POLY_UNSUPPORTED_MESH) return;
	if (progId == DRAW_POLY_UNSUPPORTED_NO_MESH) return;
	if (progId == DRAW_QUAD_UNSUPPORTED_MESH) return;
	if (progId == DRAW_QUAD_UNSUPPORTED_NO_MESH) return;


	vdp1_prepare_program(progId);
	if (oldProg != progId) {
		// 	Might be some stuff to clean
			oldProg = progId;
			if (VIDCore->startVdp1Render) VIDCore->startVdp1Render();
	}

	vdp1_upload_ram();
	/* Manuel VDP1 corrigé (7.1, System Clipping) : les points sur la limite de découpe sont
	   tracés, y compris pour une découpe en (0, 0) ; on n'écarte que ce qui est entièrement
	   au-delà de la limite (banc matériel, DECOUPE SYSTEME 0 0, DEBORDEMENT DU TAMPON). */
	const int outside = (MIN(A.x, B.x) > Vdp1Regs->systemclipX2) || (MIN(A.y, B.y) > Vdp1Regs->systemclipY2)
	                 || (MAX(A.x, B.x) < 0) || (MAX(A.y, B.y) < 0);
	A.x = MIN(A.x, Vdp1Regs->systemclipX2);
	A.y = MIN(A.y, Vdp1Regs->systemclipY2);
	B.x = MIN(B.x, Vdp1Regs->systemclipX2);
	B.y = MIN(B.y, Vdp1Regs->systemclipY2);
	A.x = MAX(A.x, 0);
	A.y = MAX(A.y, 0);
	B.x = MAX(B.x, 0);
	B.y = MAX(B.y, 0);

	int dx = abs(B.x-A.x)+1;
	int dy = abs(B.y-A.y)+1;
	point Bound = (point){
		.x = MIN(A.x, B.x),
		.y = MIN(A.y, B.y)
	};
	if (outside) return;
	vdp1_dispatch_lines(cmd_pol, nbTotalLines, nbLines, (type==DISTORTED)||(type==POLYGON), Bound, dx, dy);
}

#include <time.h>
unsigned long long g_tm_vdp1_add_ns, g_vdp1_add_count;
static int vdp1_add_in(vdp1cmd_struct* cmd, int clipcmd);
int vdp1_add(vdp1cmd_struct* cmd, int clipcmd) {  /* mesure KRONOS_TIMING */
  struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a);
  int r = vdp1_add_in(cmd, clipcmd);
  clock_gettime(CLOCK_MONOTONIC, &b);
  g_tm_vdp1_add_ns += (unsigned long long)(b.tv_sec - a.tv_sec) * 1000000000ull + (b.tv_nsec - a.tv_nsec);
  g_vdp1_add_count++;
  return r;
}
static int vdp1_add_in(vdp1cmd_struct* cmd, int clipcmd) {

	if (_Ygl->vdp1IsNotEmpty[_Ygl->drawframe] != -1) {
		if (VIDCore->endVdp1Render) VIDCore->endVdp1Render();
		vdp1_write();
		if (VIDCore->startVdp1Render) VIDCore->startVdp1Render();
		_Ygl->vdp1IsNotEmpty[_Ygl->drawframe] = -1;
	}

	if ((clipcmd != 0) && (VIDCore->startVdp1Render)) VIDCore->startVdp1Render();

	if (_Ygl->wireframe_mode != 0) {
		int pos = (cmd->CMDSRCA * 8) & 0x7FFFF;
		switch(cmd->type ) {
			case DISTORTED:
			//By default use the central pixel code
			switch ((cmd->CMDPMOD >> 3) & 0x7) {
				case 0:
				case 1:
				  pos += (cmd->h/2) * cmd->w/2 + cmd->w/4;
					break;
				case 2:
				case 3:
				case 4:
					pos += (cmd->h/2) * cmd->w + cmd->w/2;
					break;
				case 5:
					pos += (cmd->h/2) * cmd->w*2 + cmd->w;
					break;
			}
			// cmd->COLOR[0] = cmdBuffer[_Ygl->drawframe][pos];
			cmd->type = POLYLINE;
			break;
			case POLYGON:
				cmd->type = POLYLINE;
			break;
			case QUAD:
			case QUAD_POLY:
				  if ((abs(cmd->CMDXA - cmd->CMDXB) <= ((2*_Ygl->rwidth)/3)) && (abs(cmd->CMDYA - cmd->CMDYD) <= ((_Ygl->rheight)/2)))
					cmd->type = POLYLINE;
			break;
			default:
				break;
		}
	}
	//POLYLINE
	// if (clipcmd == 0) {
	// 	cmd->type = POLYLINE;
	// 	cmd->CMDXA = 10;
	// 	cmd->CMDXB = 90;
	// 	cmd->CMDXC = 90;
	// 	cmd->CMDXD = 10;
	// 	cmd->CMDYA = 29;
	// 	cmd->CMDYB = 29;
	// 	cmd->CMDYC = 9;
	// 	cmd->CMDYD = 9;
	// }
	//POLYLINE AS A POINT
	// if (clipcmd == 0) {
	// 	cmd->type = POLYLINE;
	// 	cmd->CMDXA = 90;
	// 	cmd->CMDXB = 90;
	// 	cmd->CMDXC = 90;
	// 	cmd->CMDXD = 90;
	// 	cmd->CMDYA = 29;
	// 	cmd->CMDYB = 29;
	// 	cmd->CMDYC = 29;
	// 	cmd->CMDYD = 29;
	// }
	//LINE
	// if (clipcmd == 0) {
	// 	cmd->type = LINE;
	// 	cmd->CMDXA = 10;
	// 	cmd->CMDXB = 14;
	// 	cmd->CMDYA = 9;
	// 	cmd->CMDYB = 10;
	// }
	//LINE
	// if (clipcmd == 0) {
	// 	cmd->type = LINE;
	// 	cmd->CMDXA = 10;
	// 	cmd->CMDXB = 14;
	// 	cmd->CMDYA = 9;
	// 	cmd->CMDYB = 10;
	// }
	// LINE - Test Bresenham
	// if (clipcmd == 0) {
	// 	cmd->type = LINE;
	// 	cmd->CMDXA = 10;
	// 	cmd->CMDXB = 40;
	// 	cmd->CMDYA = 10;
	// 	cmd->CMDYB = 20;
	// }
	// LINE AS A POINT
	// if (clipcmd == 0) {
	// 	cmd->type = LINE;
	// 	cmd->CMDXA = 90;
	// 	cmd->CMDXB = 90;
	// 	cmd->CMDYA = 29;
	// 	cmd->CMDYB = 29;
	// }

	if ((cmd->type == POLYGON)||(cmd->type == DISTORTED)||(cmd->type == QUAD)) {
		//POINT
		// cmd->CMDXA = 120;
		// cmd->CMDXB = 120;
		// cmd->CMDXC = 120;
		// cmd->CMDXD = 120;
		// cmd->CMDYA = 130;
		// cmd->CMDYB = 130;
		// cmd->CMDYC = 130;
		// cmd->CMDYD = 130;
		//QUAD
		// cmd->CMDCOLR = 0x7FFF;
		// cmd->CMDXA = 98;
		// cmd->CMDXB = 103;
		// cmd->CMDXC = 130;
		// cmd->CMDXD = 122;
		// cmd->CMDYA = 32;
		// cmd->CMDYB = 9;
		// cmd->CMDYC = 22;
		// cmd->CMDYD = 47;
		//QUAD
		// cmd->CMDCOLR = 0x7FFF;
		// //sx=1, sy=1 , a.x=1, a.y=1
		// cmd->CMDXA = 100;
		// cmd->CMDXB = 150;
		// cmd->CMDXC = 160;
		// cmd->CMDXD = 110;
		// cmd->CMDYA = 100;
		// cmd->CMDYB = 100;
		// cmd->CMDYC = 150;
		// cmd->CMDYD = 150;
		// //sx=1, sy=1 , a.x=-1, a.y=1
		// cmd->CMDXA = 150;
		// cmd->CMDXB = 100;
		// cmd->CMDXC = 110;
		// cmd->CMDXD = 160;
		// cmd->CMDYA = 100;
		// cmd->CMDYB = 100;
		// cmd->CMDYC = 150;
		// cmd->CMDYD = 150;
		// //sx=1, sy=1 , a.x=1, a.y=-1
		// cmd->CMDXA = 100;
		// cmd->CMDXB = 150;
		// cmd->CMDXC = 160;
		// cmd->CMDXD = 110;
		// cmd->CMDYA = 150;
		// cmd->CMDYB = 150;
		// cmd->CMDYC = 100;
		// cmd->CMDYD = 100;
		// //sx=1, sy=1 , a.x=-1, a.y = -1
		// cmd->CMDXA = 150;
		// cmd->CMDXB = 100;
		// cmd->CMDXC = 110;
		// cmd->CMDXD = 160;
		// cmd->CMDYA = 150;
		// cmd->CMDYB = 150;
		// cmd->CMDYC = 100;
		// cmd->CMDYD = 100;
		// //sx=-1, sy=1, a.x = 1, a.y=1
		// cmd->CMDXA = 110;
		// cmd->CMDXB = 160;
		// cmd->CMDXC = 150;
		// cmd->CMDXD = 100;
		// cmd->CMDYA = 100;
		// cmd->CMDYB = 100;
		// cmd->CMDYC = 150;
		// cmd->CMDYD = 150;
		// //sx=-1, sy=1, a.x = -1, a.y = 1
		// cmd->CMDXA = 160;
		// cmd->CMDXB = 110;
		// cmd->CMDXC = 100;
		// cmd->CMDXD = 150;
		// cmd->CMDYA = 100;
		// cmd->CMDYB = 100;
		// cmd->CMDYC = 150;
		// cmd->CMDYD = 150;
		// //sx=-1, sy=1, a.x = 1, a.y=-1
		// cmd->CMDXA = 110;
		// cmd->CMDXB = 160;
		// cmd->CMDXC = 150;
		// cmd->CMDXD = 100;
		// cmd->CMDYA = 150;
		// cmd->CMDYB = 150;
		// cmd->CMDYC = 100;
		// cmd->CMDYD = 100;
		// //sx=-1, sy=1, a.x = -1, a.y = -1
		// cmd->CMDXA = 160;
		// cmd->CMDXB = 110;
		// cmd->CMDXC = 100;
		// cmd->CMDXD = 150;
		// cmd->CMDYA = 150;
		// cmd->CMDYB = 140;
		// cmd->CMDYC = 90;
		// cmd->CMDYD = 100;
		// //sx=-1, sy=-1, a.x = 1, a.y=1
		// cmd->CMDXA = 110;
		// cmd->CMDXB = 160;
		// cmd->CMDXC = 150;
		// cmd->CMDXD = 100;
		// cmd->CMDYA = 150;
		// cmd->CMDYB = 150;
		// cmd->CMDYC = 100;
		// cmd->CMDYD = 100;
		// //sx=-1, sy=-1, a.x = -1, a.y=1
		// cmd->CMDXA = 160;
		// cmd->CMDXB = 110;
		// cmd->CMDXC = 100;
		// cmd->CMDXD = 150;
		// cmd->CMDYA = 150;
		// cmd->CMDYB = 150;
		// cmd->CMDYC = 100;
		// cmd->CMDYD = 100;
		// //sx=-1, sy=-1, a.x = 1, a.y=-1
		// cmd->CMDXA = 110;
		// cmd->CMDXB = 160;
		// cmd->CMDXC = 150;
		// cmd->CMDXD = 100;
		// cmd->CMDYA = 150;
		// cmd->CMDYB = 140;
		// cmd->CMDYC = 100;
		// cmd->CMDYD = 90;
		// //sx=-1, sy=-1, a.x = -1, a.y=-1
		// cmd->CMDXA = 160;
		// cmd->CMDXB = 110;
		// cmd->CMDXC = 100;
		// cmd->CMDXD = 150;
		// cmd->CMDYA = 150;
		// cmd->CMDYB = 150;
		// cmd->CMDYC = 100;
		// cmd->CMDYD = 100;
		// //sx=1, sy=-1
		// cmd->CMDXA = 100;
		// cmd->CMDXB = 150;
		// cmd->CMDXC = 160;
		// cmd->CMDXD = 110;
		// cmd->CMDYA = 150;
		// cmd->CMDYB = 150;
		// cmd->CMDYC = 100;
		// cmd->CMDYD = 100;

		//LINE
		// cmd->CMDXA = 120;
		// cmd->CMDXB = 130;
		// cmd->CMDXC = 140;
		// cmd->CMDXD = 150;
		// cmd->CMDYA = 130;
		// cmd->CMDYB = 140;
		// cmd->CMDYC = 150;
		// cmd->CMDYD = 160;
		//QUAD
		// cmd->CMDXA = 10;
		// cmd->CMDXB = 12;
		// cmd->CMDXC = 11;
		// cmd->CMDXD = 9;
		// cmd->CMDYA = 10;
		// cmd->CMDYB = 10;
		// cmd->CMDYC = 14;
		// cmd->CMDYD = 14;
		//QUAD TOMB RAIDER BOOK
		// cmd->CMDXA = 181;
		// cmd->CMDXB = 183;
		// cmd->CMDXC = 158;
		// cmd->CMDXD = 156;
		// cmd->CMDYA = 155;
		// cmd->CMDYB = 156;
		// cmd->CMDYC = 195;
		// cmd->CMDYD = 193;
		//QUAD AS A LINE - A revoir
		// cmd->CMDXA = 50;
		// cmd->CMDXB = 50;
		// cmd->CMDXC = 100;
		// cmd->CMDXD = 100;
		// cmd->CMDYA = 100;
		// cmd->CMDYB = 100;
		// cmd->CMDYC = 50;
		// cmd->CMDYD = 50;
		//QUAD AS A LINE
		// cmd->CMDXA = 181;
		// cmd->CMDXB = 182;
		// cmd->CMDXC = 182;
		// cmd->CMDXD = 181;
		// cmd->CMDYA = 156;
		// cmd->CMDYB = 159;
		// cmd->CMDYC = 159;
		// cmd->CMDYD = 156;
		//QUAD AS A LINE
		// greed = 1;
		// cmd->CMDXA = 9;
		// cmd->CMDXB = 10;
		// cmd->CMDXC = 10;
		// cmd->CMDXD = 9;
		// cmd->CMDYA = 10;
		// cmd->CMDYB = 14;
		// cmd->CMDYC = 14;
		// cmd->CMDYD = 10;
		//TRIANGLE
		// cmd->CMDXA = 120;
		// cmd->CMDXB = 120;
		// cmd->CMDXC = 90;
		// cmd->CMDXD = 150;
		// cmd->CMDYA = 130;
		// cmd->CMDYB = 130;
		// cmd->CMDYC = 160;
		// cmd->CMDYD = 160;
		// CONCAVE
		// cmd->CMDXA = 120;
		// cmd->CMDXB = 90;
		// cmd->CMDXC = 120;
		// cmd->CMDXD = 150;
		// cmd->CMDYA = 130;
		// cmd->CMDYB = 160;
		// cmd->CMDYC = 130;
		// cmd->CMDYD = 160;
		// SEGA RALLY
		// cmd->CMDXA = 12;
		// cmd->CMDXB = 17;
		// cmd->CMDXC = 19;
		// cmd->CMDXD = 14;
		// cmd->CMDYA = 45;
		// cmd->CMDYB = 45;
		// cmd->CMDYC = 44;
		// cmd->CMDYD = 45;
		// SEGA RALLY
		// cmd->CMDXA = 79 + 176;
		// cmd->CMDXB = -21 + 176;
		// cmd->CMDXC = 512 + 176;
		// cmd->CMDXD = 391 + 176;
		// cmd->CMDYA = 44 + 128;
		// cmd->CMDYB = 304 + 128;
		// cmd->CMDYC = 310 + 128;
		// cmd->CMDYD = 86 + 128;
		//AIGUILLE SEGA RALLY // Triangle
		// cmd->CMDXA = 176-125;
		// cmd->CMDXB = 176-112;
		// cmd->CMDXC = 176-127;
		// cmd->CMDXD = 176-127;
		// cmd->CMDYA = 116+75;
		// cmd->CMDYB = 116+46;
		// cmd->CMDYC = 116+74;
		// cmd->CMDYD = 116+74;
		//AIGUILLE SEGA RALLY // Triangle
		// cmd->CMDXA = 176-126;
		// cmd->CMDXB = 176-105;
		// cmd->CMDXC = 176-127;
		// cmd->CMDXD = 176-127;
		// cmd->CMDYA = 128+90;
		// cmd->CMDYB = 128+68;
		// cmd->CMDYC = 128+89;
		// cmd->CMDYD = 128+89;
		//DOOM Line
		// cmd->CMDXA = 120;
		// cmd->CMDXB = 176;
		// cmd->CMDXC = 176;
		// cmd->CMDXD = 120;
		// cmd->CMDYA = 129;
		// cmd->CMDYB = 129;
		// cmd->CMDYC = 129;
		// cmd->CMDYD = 129;
		//DOOM Line
		// cmd->CMDXA = 120;
		// cmd->CMDXB = 176;
		// cmd->CMDXC = 120;
		// cmd->CMDXD = 176;
		// cmd->CMDYA = 129;
		// cmd->CMDYB = 129;
		// cmd->CMDYC = 129;
		// cmd->CMDYD = 129;
		// DOOM patch
		// cmd->CMDXA = 69;
		// cmd->CMDXB = 69;
		// cmd->CMDXC = 69;
		// cmd->CMDXD = 69;
		// cmd->CMDYA = 63;
		// cmd->CMDYB = 121;
		// cmd->CMDYC = 121;
		// cmd->CMDYD = 63;
		// SONIC 3D RED polygon
		// cmd->CMDXA = 320;
		// cmd->CMDXB = 320;
		// cmd->CMDXC = 9;
		// cmd->CMDXD = 16;
		// cmd->CMDYA = 192;
		// cmd->CMDYB = 199;
		// cmd->CMDYC = 199;
		// cmd->CMDYD = 192;
		//ROBOTICA US
		// cmd->CMDXA = 368+160;
		// cmd->CMDXB = 215+160;
		// cmd->CMDXC = 268+160;
		// cmd->CMDXD = 396+160;
		// cmd->CMDYA = 86+96;
		// cmd->CMDYB = 86+96;
		// cmd->CMDYC = 316+96;
		// cmd->CMDYD = 316+96;
		//TOMB RAIDER LAMP
		// cmd->type = POLYGON;
		// cmd->CMDXA = 208;
		// cmd->CMDYA = 190;
		// cmd->CMDXB = 207;
		// cmd->CMDYB = 192;
		// cmd->CMDXC = 201;
		// cmd->CMDYC = 191;
		// cmd->CMDXD = 202;
		// cmd->CMDYD = 188;
		// cmd->type = POLYGON;
		// cmd->CMDXA = 201;
		// cmd->CMDYA = 190;
		// cmd->CMDXB = 200;
		// cmd->CMDYB = 192;
		// cmd->CMDXC = 193;
		// cmd->CMDYC = 188;
		// cmd->CMDXD = 194;
		// cmd->CMDYD = 187;

			drawQuad(cmd);
	}

	if (cmd->type == POLYLINE) {
		drawLine(cmd, (point){.x=cmd->CMDXA, .y=cmd->CMDYA}, (point){.x=cmd->CMDXB, .y=cmd->CMDYB});
		drawLine(cmd, (point){.x=cmd->CMDXB, .y=cmd->CMDYB}, (point){.x=cmd->CMDXC, .y=cmd->CMDYC});
		drawLine(cmd, (point){.x=cmd->CMDXC, .y=cmd->CMDYC}, (point){.x=cmd->CMDXD, .y=cmd->CMDYD});
		drawLine(cmd, (point){.x=cmd->CMDXD, .y=cmd->CMDYD}, (point){.x=cmd->CMDXA, .y=cmd->CMDYA});
	}

	if (cmd->type == LINE) {
	  drawLine(cmd, (point){.x=cmd->CMDXA, .y=cmd->CMDYA}, (point){.x=cmd->CMDXB, .y=cmd->CMDYB});
	}

  return 0;
}

static void trace_prog(int progId) {
	switch(progId) {
		case DRAW_POLY_MSB_SHADOW_NO_MESH:
			printf("DRAW_POLY_MSB_SHADOW_NO_MESH\n");
		break;
	  case DRAW_POLY_REPLACE_NO_MESH:
			printf("DRAW_POLY_REPLACE_NO_MESH\n");
		break;
	  case DRAW_POLY_SHADOW_NO_MESH:
			printf("DRAW_POLY_SHADOW_NO_MESH\n");
		break;
	  case DRAW_POLY_HALF_LUMINANCE_NO_MESH:
			printf("DRAW_POLY_HALF_LUMINANCE_NO_MESH\n");
		break;
	  case DRAW_POLY_HALF_TRANSPARENT_NO_MESH:
			printf("DRAW_POLY_HALF_TRANSPARENT_NO_MESH\n");
		break;
	  case DRAW_POLY_GOURAUD_NO_MESH:
			printf("DRAW_POLY_GOURAUD_NO_MESH\n");
		break;
	  case DRAW_POLY_UNSUPPORTED_NO_MESH:
			printf("DRAW_POLY_UNSUPPORTED_NO_MESH\n");
		break;
	  case DRAW_POLY_GOURAUD_HALF_LUMINANCE_NO_MESH:
			printf("DRAW_POLY_GOURAUD_HALF_LUMINANCE_NO_MESH\n");
		break;
	  case DRAW_POLY_GOURAUD_HALF_TRANSPARENT_NO_MESH:
			printf("DRAW_POLY_GOURAUD_HALF_TRANSPARENT_NO_MESH\n");
		break;
	  case DRAW_QUAD_MSB_SHADOW_NO_MESH:
			printf("DRAW_QUAD_MSB_SHADOW_NO_MESH\n");
		break;
	  case DRAW_QUAD_REPLACE_NO_MESH:
			printf("DRAW_QUAD_REPLACE_NO_MESH\n");
		break;
	  case DRAW_QUAD_SHADOW_NO_MESH:
			printf("DRAW_QUAD_SHADOW_NO_MESH\n");
		break;
	  case DRAW_QUAD_HALF_LUMINANCE_NO_MESH:
			printf("DRAW_QUAD_HALF_LUMINANCE_NO_MESH\n");
		break;
	  case DRAW_QUAD_HALF_TRANSPARENT_NO_MESH:
			printf("DRAW_QUAD_HALF_TRANSPARENT_NO_MESH\n");
		break;
	  case DRAW_QUAD_GOURAUD_NO_MESH:
			printf("DRAW_QUAD_GOURAUD_NO_MESH\n");
		break;
	  case DRAW_QUAD_UNSUPPORTED_NO_MESH:
			printf("DRAW_QUAD_UNSUPPORTED_NO_MESH\n");
		break;
		case DRAW_QUAD_GOURAUD_HALF_LUMINANCE_NO_MESH:
			printf("DRAW_QUAD_GOURAUD_HALF_LUMINANCE_NO_MESH\n");
		break;
	  case DRAW_QUAD_GOURAUD_HALF_TRANSPARENT_NO_MESH:
			printf("DRAW_QUAD_GOURAUD_HALF_TRANSPARENT_NO_MESH\n");
		break;
		case DRAW_POLY_MSB_SHADOW_MESH:
			printf("DRAW_POLY_MSB_SHADOW_MESH\n");
		break;
	  case DRAW_POLY_REPLACE_MESH:
			printf("DRAW_POLY_REPLACE_MESH\n");
		break;
	  case DRAW_POLY_SHADOW_MESH:
			printf("DRAW_POLY_SHADOW_MESH\n");
		break;
	  case DRAW_POLY_HALF_LUMINANCE_MESH:
			printf("DRAW_POLY_HALF_LUMINANCE_MESH\n");
		break;
	  case DRAW_POLY_HALF_TRANSPARENT_MESH:
			printf("DRAW_POLY_HALF_TRANSPARENT_MESH\n");
		break;
	  case DRAW_POLY_GOURAUD_MESH:
			printf("DRAW_POLY_GOURAUD_MESH\n");
		break;
	  case DRAW_POLY_UNSUPPORTED_MESH:
			printf("DRAW_POLY_UNSUPPORTED_MESH\n");
		break;
	  case DRAW_POLY_GOURAUD_HALF_LUMINANCE_MESH:
			printf("DRAW_POLY_GOURAUD_HALF_LUMINANCE_MESH\n");
		break;
	  case DRAW_POLY_GOURAUD_HALF_TRANSPARENT_MESH:
			printf("DRAW_POLY_GOURAUD_HALF_TRANSPARENT_MESH\n");
		break;
	  case DRAW_QUAD_MSB_SHADOW_MESH:
			printf("DRAW_QUAD_MSB_SHADOW_MESH\n");
		break;
	  case DRAW_QUAD_REPLACE_MESH:
			printf("DRAW_QUAD_REPLACE_MESH\n");
		break;
	  case DRAW_QUAD_SHADOW_MESH:
			printf("DRAW_QUAD_SHADOW_MESH\n");
		break;
	  case DRAW_QUAD_HALF_LUMINANCE_MESH:
			printf("DRAW_QUAD_HALF_LUMINANCE_MESH\n");
		break;
	  case DRAW_QUAD_HALF_TRANSPARENT_MESH:
			printf("DRAW_QUAD_HALF_TRANSPARENT_MESH\n");
		break;
	  case DRAW_QUAD_GOURAUD_MESH:
			printf("DRAW_QUAD_GOURAUD_MESH\n");
		break;
	  case DRAW_QUAD_UNSUPPORTED_MESH:
			printf("DRAW_QUAD_UNSUPPORTED_MESH\n");
		break;
		case DRAW_QUAD_GOURAUD_HALF_LUMINANCE_MESH:
			printf("DRAW_QUAD_GOURAUD_HALF_LUMINANCE_MESH\n");
		break;
	  case DRAW_QUAD_GOURAUD_HALF_TRANSPARENT_MESH:
			printf("DRAW_QUAD_GOURAUD_HALF_TRANSPARENT_MESH\n");
		break;
		default: printf("Not a vdp1 prog %d\n", progId);
	}
}

static int getProgramLine(cmd_poly* cmd_pol, int type){
	int progId = DRAW_POLY_MSB_SHADOW_NO_MESH;
	if((type == DISTORTED) || (type == QUAD)) {
		progId = DRAW_QUAD_MSB_SHADOW_NO_MESH;
	}
	int delta = 0;
	if ((cmd_pol->CMDPMOD & 0x8000) == 0) {
		delta += 1;
		if ((Vdp1Regs->TVMR & 0x1)==0) {
			// Color calculation is working only on framebuffer 16 bits
		  delta += (cmd_pol->CMDPMOD & 0x7);
		}
	}

	if (cmd_pol->CMDPMOD & 0x0100)
		delta += DRAW_POLY_MSB_SHADOW_MESH - DRAW_POLY_MSB_SHADOW_NO_MESH;

	return progId+delta;
}



void vdp1_compute_init(int width, int height, float ratio)
{
	int length = sizeof(vdp1_write_f_base) + 64;
	snprintf(vdp1_write_f,length,vdp1_write_f_base,local_size_x,local_size_y);

	length = sizeof(vdp1_read_f_base) + 64;
	snprintf(vdp1_read_f,length,vdp1_read_f_base,local_size_x,local_size_y);

	length = sizeof(vdp1_clear_f_base) + 64;
	snprintf(vdp1_clear_f,length,vdp1_clear_f_base,local_size_x,local_size_y);

	length = sizeof(vdp1_clear_mesh_f_base) + 64;
	snprintf(vdp1_clear_mesh_f,length,vdp1_clear_mesh_f_base,local_size_x,local_size_y);

	length = sizeof(vdp1_start_f_base) + 64;
	snprintf(vdp1_start_f,length,vdp1_start_f_base,local_size_x,local_size_y);

	length = sizeof(vdp1_start_end_base) + 64;
	snprintf(vdp1_start_end,length,vdp1_start_end_base,WORKSIZE_L,WORKSIZE_P);

  int am = sizeof(vdp1cmd_struct) % 16;
  tex_width = width;
  tex_height = height;
	tex_ratio = (int)ratio;
  struct_size = sizeof(vdp1cmd_struct);
  if (am != 0) {
    struct_size += 16 - am;
  }

	struct_line_size = sizeof(cmd_poly);
	if (am != 0) {
		struct_line_size += 16 - am;
	}

  work_groups_x = _Ygl->vdp1width / local_size_x;
  work_groups_y = _Ygl->vdp1height / local_size_y;
  vdp1_backend_init(_Ygl->vdp1width, _Ygl->vdp1height);
	return;
}

void vdp1_compute(vdp1cmd_struct* cmd, point tl, point br) {
  GLuint error;
	int progId = getProgramId();

	vdp1_prepare_program(progId);

	VDP1CPRINT("Draw VDP1 on %d\n", _Ygl->drawframe);
	if (oldProg != progId) {
		// 	Might be some stuff to clean
		oldProg = progId;
		if (VIDCore->startVdp1Render) VIDCore->startVdp1Render();
	}

	int wx = ((br.x-tl.x+1)+local_size_x-1)/local_size_x;
	int wy = ((br.y-tl.y+1)+local_size_y-1)/local_size_y;
	vdp1_dispatch_cmd(cmd, tl, wx, wy);

  return;
}

extern void vdp1_backend_reset(void);

void vdp1_compute_reset(void) {
	vdp1_backend_reset();
	oldProg = -1;
}

/* Rendu Vulkan : endVdp1Render oublie le programme courant, comme en OpenGL. */
void vdp1_reset_current_program(void) { oldProg = -1; }

