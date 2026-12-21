#ifndef VDP1_PROG_TRANSFERT_H
#define VDP1_PROG_TRANSFERT_H

/* Shaders de transfert du framebuffer VDP1 (écriture CPU, relecture, effacement).
   Seuls restes de l ancien tracé par compute, retiré le 21 décembre 2026. */

#include "ygl.h"
#include "vdp1_shader_uniforms.h"

#ifdef __cplusplus
extern "C" {
#endif
static const char vdp1_write_f_base[] =
SHADER_VERSION_COMPUTE
"#ifdef GL_ES\n"
"precision highp float;\n"
"#endif\n"
"layout(local_size_x = %d, local_size_y = %d) in;\n"
"layout(rgba8, binding = 0) writeonly uniform image2D outSurface;\n"
"layout(rgba8, binding = 1) readonly uniform image2D fbSurface;\n"
VDP1_RW_UNIFORMS
"void main()\n"
"{\n"
"  ivec2 size = imageSize(outSurface);\n"
"  ivec2 texel = ivec2(gl_GlobalInvocationID.x, gl_GlobalInvocationID.y);\n"
"  ivec2 coord = ivec2(int(texel.x * upscale.x),int(texel.y * upscale.y));\n"
"  texel.y = texel.y;\n"
/* BUG CORRIGE : la limite etait figee a (512,256), la moitie de la
 * vraie capacite du framebuffer VDP1 Hi-Res (1024x256). Tout pixel
 * source au-dela de X=512 etait silencieusement rejete ici, avant
 * meme d'etre copie vers la texture affichee -- exactement le
 * rognage observe a l'ecran, independamment de la region (NTSC/PAL)
 * et independamment des tailles de buffer cote C (deja corrigees).
 * On utilise desormais imageSize(fbSurface), qui reflete la taille
 * reelle de la texture source liee, quel que soit le mode VDP1. */
"  if (any(greaterThanEqual(coord, imageSize(fbSurface)))) return;"
"  vec4 pix = imageLoad(fbSurface, coord);\n"
"  if (pix.a != 0.0) imageStore(outSurface,texel,vec4(pix.r, pix.g, 0.0, 0.0));\n"
"}\n";

static char vdp1_write_f[ sizeof(vdp1_write_f_base) + 64 ];

static const char vdp1_read_f_base[] =
SHADER_VERSION_COMPUTE
"#ifdef GL_ES\n"
"precision highp float;\n"
"#endif\n"
"layout(local_size_x = %d, local_size_y = %d) in;\n"
"layout(rgba8, binding = 0) readonly uniform image2D s_texture;  \n"
"layout(std430, binding = 1) writeonly buffer VDP1FB { uint Vdp1FB[]; };\n"
VDP1_RW_UNIFORMS
"void main()\n"
"{\n"
"  ivec2 size = imageSize(s_texture);\n"
"  ivec2 texel = ivec2(gl_GlobalInvocationID.x, gl_GlobalInvocationID.y);\n"
"  int x = int(texel.x * upscale.x);\n"
"  int y = int(texel.y * upscale.y);\n"
/* BUG CORRIGE : meme limite figee a 512x256 que vdp1_write_f
 * ci-dessus, avec en plus un stride (idx = x + y*512) egalement figé
 * -- doublement faux en Hi-Res (1024 de large). On utilise desormais
 * la taille reelle de s_texture pour la limite ET pour le stride,
 * afin que Vdp1FB[] garde une disposition ligne-major coherente avec
 * la texture source quelle que soit sa largeur. */
"  if (x >= size.x || y >= size.y ) return;\n"
"  int rw = upscale.x < 1.0 ? int(float(size.x) * upscale.x) : rangee;\n"
"  if (x >= rw) return;\n"
"  int idx = int(x) + int(y) * rw;\n"
"  if (idx >= 0x40000) return;\n"
"  vec4 pix = imageLoad(s_texture, ivec2(vec2(texel.x,texel.y)));\n"
"  uint val = (uint(pix.r*255.0)<<24) | (uint(pix.g*255.0)<<16);\n"
"  Vdp1FB[idx] = val;\n"
"}\n";

static char vdp1_read_f[ sizeof(vdp1_read_f_base) + 64 ];

static const char vdp1_clear_f_base[] =
SHADER_VERSION_COMPUTE
"#ifdef GL_ES\n"
"precision highp float;\n"
"#endif\n"
"layout(local_size_x = %d, local_size_y = %d) in;\n"
"layout(rgba8, binding = 0) writeonly uniform image2D outSurface;\n"
"layout(rgba8, binding = 1) writeonly uniform image2D outMesh;\n"
VDP1_CLEAR_UNIFORMS
"void main()\n"
"{\n"
"  ivec2 size = imageSize(outSurface);\n"
"  ivec2 texel = ivec2(gl_GlobalInvocationID.x, gl_GlobalInvocationID.y);\n"
"  if (texel.x >= size.x || texel.y >= size.y ) return;\n"
"  if (texel.x < limits.x) return;\n"
"  if (texel.y < limits.y) return;\n"
"  if (texel.x > limits.z) return;\n"
"  if (texel.y > limits.w) return;\n"
"  imageStore(outSurface,texel,col);\n"
"  imageStore(outMesh, texel, vec4(0.0));\n"
"}\n";

static char vdp1_clear_f[ sizeof(vdp1_clear_f_base) + 64 ];

#ifdef __cplusplus
}
#endif

#endif //VDP1_PROG_TRANSFERT_H
