/*  Texte GLSL partagé de la sortie d'image : lecture du tampon VDP1 par la composition
    et filtres de désentrelacement. Repris de l'ancien ogl_shader.c (rendu OpenGL,
    retiré) ; le rendu Vulkan (vk_backend.c) y ajoute ses en-têtes.
*/
#include "ygl.h"

const GLchar Yglprg_vdp2_drawfb_gl_cram_f[] =
"int getVDP2Reg(int id, int line) {\n"
"  return int(texelFetch(s_vdp2reg, ivec2(id, line), 0).r*255.0);\n"
"}\n"
"FBCol getFB(int x, ivec2 addr){ \n"
"  vec4 lineCoord = vec4(gl_FragCoord.x, gl_FragCoord.y, 0.0, 0.0);\n"
"  int line = int(lineCoord.y * u_emu_height);\n";

const char fblit_img[] =
  "void main()   \n"
  "{   \n"
"	fragColor = Filter( u_Src, vTexCoord ); \n";

const char fblit_img_end[] =
  "} \n";

const char fblitnear_img[] =
  "vec4 Filter( sampler2D textureSampler, vec2 TexCoord ) \n"
  "{ \n"
  "     return texture( textureSampler, TexCoord ) ; \n"
  "} \n";

const char fblitnear_interlace_img[] =
  "vec4 Filter( sampler2D textureSampler, vec2 TexCoord ) \n"
  "{ \n"
  "     ivec2 texSize = textureSize(textureSampler,0);\n"
  "     ivec2 coord = ivec2(texSize*TexCoord);\n"
  "     return texelFetch( textureSampler, coord, 0);\n"
  "} \n";

  const char fboadaptative_img[] =
    "vec4 Filter( sampler2D textureSampler, vec2 TexCoord ) \n"
    "{ \n"
    "    ivec2 coord = ivec2(vec2(textureSize(textureSampler,0))*TexCoord);\n"
    "    vec4 cur = texture( textureSampler, TexCoord ); \n"
    "    if ((int(coord.y/scale)&0x1)==0x1) {\n"
    "     vec4 val1 = texelFetch( textureSampler, ivec2(coord.x,coord.y-scale) , 0 ); \n"
    "     vec4 val2 = texelFetch( textureSampler, ivec2(coord.x,coord.y+scale) , 0 ); \n"
    "     vec4 interpol = mix( val1, val2,vec4(0.5)); \n"
    "     if (distance(val1, val2) > 0.5f) return interpol;\n"
    "     if (distance(cur, interpol) < 0.15f) return cur; else return interpol;\n"
    "    }\n"
    "    else"
    "     return cur; \n"
    "} \n";

    const char fboadaptative_debug_img[] =
      "vec4 Filter( sampler2D textureSampler, vec2 TexCoord ) \n"
      "{ \n"
      "    ivec2 coord = ivec2(vec2(textureSize(textureSampler,0))*TexCoord);\n"
      "    vec4 cur = texture( textureSampler, TexCoord ); \n"
      "    if ((int(coord.y/scale)&0x1)==0x1) {\n"
      "     vec4 val1 = texelFetch( textureSampler, ivec2(coord.x,coord.y-scale) , 0 ); \n"
      "     vec4 val2 = texelFetch( textureSampler, ivec2(coord.x,coord.y+scale) , 0 ); \n"
      "     vec4 interpol = mix( val1, val2,vec4(0.5)); \n"
      "     if (distance(val1, val2) > 0.5f) return vec4(0.0,1.0,0.0,1.0);\n"
      "     if (distance(cur, interpol) < 0.15f) return vec4(1.0,0.0,0.0,1.0); else return vec4(0.0,1.0,0.0,1.0);\n"
      "    }\n"
      "    else"
      "     return cur; \n"
      "} \n";

    const char fbobob_img[] =
      "vec4 Filter( sampler2D textureSampler, vec2 TexCoord ) \n"
      "{ \n"
      "    ivec2 coord = ivec2(vec2(textureSize(textureSampler,0))*TexCoord);\n"
      "    coord.y = (((coord.y/scale)&~0x1) + field)*scale;\n"
      "    return texelFetch( textureSampler, ivec2(coord.x,coord.y) , 0 ); \n"
      "} \n";


/* Filtres lissants de sortie (anciens AA_BILINEAR_FILTER et AA_BICUBIC_FILTER d'OpenGL).
   Le rendu Vulkan n'a qu'un échantillonneur au plus proche : l'interpolation est faite
   ici à partir des quatre (bilinéaire) ou seize (bicubique) points voisins, lus par
   texelFetch (même convention de lignes que les autres filtres, voir kBlitHeader). */
const char fblitbilinear_img[] =
  "vec4 Filter( sampler2D textureSampler, vec2 TexCoord ) \n"
  "{ \n"
  "  ivec2 sz = textureSize(textureSampler, 0);\n"
  "  vec2 p = TexCoord * vec2(sz) - 0.5;\n"
  "  vec2 i = floor(p);\n"
  "  vec2 f = p - i;\n"
  "  ivec2 a = clamp(ivec2(i), ivec2(0), sz - 1);\n"
  "  ivec2 b = clamp(ivec2(i) + 1, ivec2(0), sz - 1);\n"
  "  vec4 c00 = texelFetch(textureSampler, ivec2(a.x, a.y), 0);\n"
  "  vec4 c10 = texelFetch(textureSampler, ivec2(b.x, a.y), 0);\n"
  "  vec4 c01 = texelFetch(textureSampler, ivec2(a.x, b.y), 0);\n"
  "  vec4 c11 = texelFetch(textureSampler, ivec2(b.x, b.y), 0);\n"
  "  return mix(mix(c00, c10, f.x), mix(c01, c11, f.x), f.y);\n"
  "} \n";

/* Bicubique : noyau de Mitchell-Netravali B = 0, C = 0,75, celui de l'ancien filtre
   OpenGL (« Bicubic Sharper »), poids ramenés à une somme de 1. */
const char fblitbicubic_img[] =
  "float bcw(float x) {\n"
  "  const float B = 0.0, C = 0.75;\n"
  "  float ax = abs(x);\n"
  "  if (ax < 1.0) return (ax * ax * ((12.0 - 9.0 * B - 6.0 * C) * ax + (-18.0 + 12.0 * B + 6.0 * C)) + (6.0 - 2.0 * B)) / 6.0;\n"
  "  if (ax < 2.0) return (ax * ax * ((-B - 6.0 * C) * ax + (6.0 * B + 30.0 * C)) + (-12.0 * B - 48.0 * C) * ax + (8.0 * B + 24.0 * C)) / 6.0;\n"
  "  return 0.0;\n"
  "}\n"
  "vec4 Filter( sampler2D textureSampler, vec2 TexCoord ) \n"
  "{ \n"
  "  ivec2 sz = textureSize(textureSampler, 0);\n"
  "  vec2 p = TexCoord * vec2(sz) - 0.5;\n"
  "  vec2 i = floor(p);\n"
  "  vec2 f = p - i;\n"
  "  vec4 wx = vec4(bcw(1.0 + f.x), bcw(f.x), bcw(1.0 - f.x), bcw(2.0 - f.x));\n"
  "  vec4 wy = vec4(bcw(1.0 + f.y), bcw(f.y), bcw(1.0 - f.y), bcw(2.0 - f.y));\n"
  "  wx /= dot(wx, vec4(1.0));\n"
  "  wy /= dot(wy, vec4(1.0));\n"
  "  vec4 acc = vec4(0.0);\n"
  "  for (int y = 0; y < 4; ++y) {\n"
  "    int ty = clamp(int(i.y) + y - 1, 0, sz.y - 1);\n"
  "    vec4 row = vec4(0.0);\n"
  "    for (int x = 0; x < 4; ++x) {\n"
  "      int tx = clamp(int(i.x) + x - 1, 0, sz.x - 1);\n"
  "      row += texelFetch(textureSampler, ivec2(tx, ty), 0) * wx[x];\n"
  "    }\n"
  "    acc += row * wy[y];\n"
  "  }\n"
  "  return clamp(acc, 0.0, 1.0);\n"
  "} \n";
