/*  Socle de rendu Vulkan pour la seconde compilation de vidcs.c (vidcs_vk.c).

    Implémente, avec les mêmes noms que commongl.c / yglcs.c / vdp1_compute.c
    (renommés en vk_* par vk_snap_names.h), ce dont le tracé des plans a besoin :
    atlas de textures en mémoire processeur, tampons par ligne, niveaux de
    quadrilatères, puis le rendu final d'une image.

    Le rendu suit pas à pas celui d'OpenGL (yglcs.c VIDCSRender, ogl_shader.c
    YglBlitTexture) :
    - plans NBG tracés avec les mêmes quadrilatères et les mêmes shaders
      (PG_VDP2_NORMAL, PG_VDP2_NORMAL_CRAM) ;
    - composition par le même programme GLSL, assemblé à partir des mêmes
      morceaux (common_glshader.c, getVDP2DrawCode) ; seul l'en-tête change
      (uniformes en bloc std140, liaisons explicites) ;
    - mêmes données par ligne (registres VDP2, fenêtres, CRAM et sa table de
      lignes, décalage de couleur, écran de fond, couleur de ligne).

    Pas encore porté : VDP1 (tampon vide), RBG, agrandissement interne, filtres
    de sortie. Voir docs/modernisation/VULKAN.md.
*/
#include "vk_snap_names.h"
#include "vk_live_names.h"  /* état VDP2 vivant (composition, VDP1) */

#include <math.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>

#include "vk_core.h"
#include "ygl.h"
#include "ygl_backend.h"
#include "yui.h"
#include "vdp1.h"
#include "vdp2.h"
#include "threads.h"
#include "vidcs.h"
#include "vdp1_compute.h"
#include "vk_vdp1.h"
#include "vk_rbg.h"
#include "vk_nbg.h"
extern void vk_vdp1_sync(void);
/* Filtres d'agrandissement et lignes de balayage d'OpenGL (déclarations Vulkan par
   upscale_shader_decl.h, sous KRONOS_VK_BUILD). */
#include "hq4x_shader.h"
#include "hq4x_lut.h"
#include "4xbrz_shader.h"
#include "6xbrz_shader.h"
#include "scanline_shader.h"

extern Ygl* _Ygl;
extern int GlWidth, GlHeight;  /* vidcs.c (renommés vk_*) : taille de la fenêtre */
extern int WaitVdp2Async(int sync);
extern vdp2rotationparameter_struct Vdp1ParaA;
/* Fonctions processeur de commongl.c / yglcache.c / common_glshader.c,
   communes aux deux rendus. */
extern void initLevels(YglLevel** levels, int size);
extern void YglTMReset(YglTextureManager* tm);
extern void YglCacheReset(YglTextureManager* tm);
extern void YglLoadIdentity(YglMatrix* result);
extern void YglOrtho(YglMatrix* result, float left, float right, float bottom, float top, float nearZ, float farZ);
extern int YglFillVdp2Reg(void);
extern SpriteMode setupBlend(Vdp2* varVdp2Regs, int layer);
extern int setupColorMode(Vdp2* varVdp2Regs, int layer);
extern int setupBlur(Vdp2* varVdp2Regs, int layer);
extern int setupShadow(Vdp2* varVdp2Regs, int layer);
extern int getVDP2ProgIndex(Vdp2* varVdp2Regs, int nb_screen);
extern void getVDP2DrawCode(int index, const char* out[18], const char* start[7], const char* draw, const char* end,
                            const char* final);
extern const char Yglprg_vdp2_drawfb_gl_cram_f[];
/* ogl_shader.c : filtres de sortie (YglBlitFramebuffer) */
extern const char fblit_img[], fblit_img_end[], fboadaptative_img[], fboadaptative_debug_img[], fbobob_img[];
extern const char fblitnear_img[], fblitnear_interlace_img[], fblitbilinear_img[], fblitbicubic_img[];
extern int WinS[enBGMAX + 1];       /* vidcs.c (renommés vk_*) */
extern int WinS_mode[enBGMAX + 1];

YglTextureManager* YglTM_vdp2 = NULL;

void clearVDP1Framebuffer(int frame);
u32* getVDP1WriteFramebuffer(int frame);
void updateVdp1DrawingFBMem(int frame);
void YglGenerate(void);
static void vdp1_ensure(void);
static u32* vdp1_framebuffer(int frame);

#define KVK_MAX_FRAMES 4
#define KVK_STRIPS 48      /* bandes de composition par image, au plus */
#define KVK_UBO_SLOT 512u   /* uniformes d'une bande dans le tampon d'uniformes */
#define KVK_MAX_COMPOSE 128
#define KVK_VERTEX_BYTES (32u << 20)

/* ------------------------------------------------------------------------- */
/* Objets Vulkan                                                              */
/* ------------------------------------------------------------------------- */

typedef struct {
  VkBuffer buffer;
  VkDeviceMemory memory;
  void* mapped;
  VkDeviceSize size;
} KvkBuffer;

/* Zone de transfert d'une image : tout est recopié à chaque image (PROVISOIRE :
   ne recopier que ce qui a changé). */
enum {
  UP_CRAM = 0,                         /* 2048 x 512 x 4 */
  UP_CMAP = UP_CRAM + 2048 * 512 * 4,  /* 512 x 4 */
  UP_REG = UP_CMAP + 512 * 4,          /* NB_VDP2_REG x 512 */
  UP_WIN0 = UP_REG + NB_VDP2_REG * 512,
  UP_WIN1 = UP_WIN0 + 512 * 4,
  UP_PERLINE = UP_WIN1 + 512 * 4,      /* 512 x 8 x 4 */
  UP_LNCL = UP_PERLINE + 512 * 8 * 4,  /* 512 x 4 */
  UP_BACK = UP_LNCL + 512 * 4,         /* 1 x 1024 x 4 */
  UP_ATLAS = UP_BACK + 1024 * 4        /* atlas, à la suite */
};

typedef struct {
  VkCommandBuffer cmd;
  VkDescriptorSet comp_set;  /* composition : plans et uniformes de cette image */
  VkDescriptorSet blit_set;  /* filtre de sortie : lit la composition */
  VkDescriptorSet up_set;    /* agrandissement : composition et table hq4x */
  VkDescriptorSet rbg_set[2]; /* tracé des plans RBG : leur image calculée */
  KvkBuffer upload;    /* données par ligne puis atlas */
  KvkBuffer vertices;  /* positions puis coordonnées de texture des plans */
  KvkBuffer ubo;       /* uniformes de la composition */
} KvkFrame;

/* Uniformes de la composition, disposition std140 (voir kComposeHeader). */
typedef struct {
  float rotVdp1[16];
  float u_emu_vdp1_ratio[2];
  float vdp1Ratio[2];
  float vdp1Shift[2];
  int tvSize[2];
  float u_emu_height, u_vdp2_h_density, u_emu_vdp2_width, u_vheight;
  int ram_mode, extended_cc, u_lncl, isRGB;
  int isBlur, isShadow, use_sp_win, use_trans_shadow;
  int win_s, win_s_mode, win0, win0_mode;
  int win1, win1_mode, win_op, nbFrame;
  int is_perline[8][4];
  int mode[7][4];
  int is_lncl_off[6][4];
} KvkBlitUniforms;

typedef struct {
  int index;
  VkPipeline pipeline;
} KvkComposeEntry;

static struct {
  int ready;
  KvkFrame frame[KVK_MAX_FRAMES];
  unsigned nframes;
  VkSampler sampler;
  /* images de données */
  KvkImage atlas, cram, cmap, reg, win[2], perline, lncl, back, dummy;
  unsigned atlas_rows;   /* lignes de l'atlas à transférer à la prochaine image */
  int atlas_full;        /* tout l'atlas à transférer */
  /* plans */
  KvkImage layer[SPRITE];
  VkRenderPass layer_pass;
  VkFramebuffer layer_fb[SPRITE];
  unsigned layer_w, layer_h, layer_gen;
  VkDescriptorSetLayout layer_set_layout;
  VkPipelineLayout layer_layout;
  VkPipeline pipe_normal, pipe_cram;
  VkDescriptorSet layer_set;
  /* composition */
  KvkImage out;
  int out_fresh;
  /* sortie filtrée (désentrelacement), même taille que la composition */
  KvkImage final;
  VkFramebuffer final_fb;
  VkRenderPass final_pass;
  VkDescriptorSetLayout blit_set_layout;
  VkPipelineLayout blit_layout;
  VkPipeline blit_pipe[AA_SCANLINE + 2];  /* + lignes de balayage en entrelacé */
  /* agrandissement hq4x / xBRZ (YglUpscaleFramebuffer) */
  KvkImage up, lut;
  VkFramebuffer up_fb;
  VkDescriptorSetLayout up_set_layout;
  VkPipelineLayout up_layout;
  VkPipeline up_pipe[UP_6XBRZ + 1];
  KvkBuffer up_vbo;
  unsigned shown_w, shown_h;
  VkRenderPass out_pass;
  VkFramebuffer out_fb;
  unsigned out_w, out_h;
  VkDescriptorSetLayout comp_set_layout;
  VkPipelineLayout comp_layout;
  VkShaderModule comp_vs;
  KvkComposeEntry compose[KVK_MAX_COMPOSE];
  int ncompose;
  VkDescriptorPool pool;
} R;

static int buffer_create(KvkBuffer* b, VkDeviceSize size, VkBufferUsageFlags usage) {
  memset(b, 0, sizeof(*b));
  VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bci.size = size;
  bci.usage = usage;
  if (vkCreateBuffer(g_vk.device, &bci, NULL, &b->buffer) != VK_SUCCESS) return 0;
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(g_vk.device, b->buffer, &req);
  VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  mai.allocationSize = req.size;
  mai.memoryTypeIndex = kvk_memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  if (vkAllocateMemory(g_vk.device, &mai, NULL, &b->memory) != VK_SUCCESS) return 0;
  vkBindBufferMemory(g_vk.device, b->buffer, b->memory, 0);
  vkMapMemory(g_vk.device, b->memory, 0, size, 0, &b->mapped);
  b->size = size;
  return 1;
}

static void buffer_destroy(KvkBuffer* b) {
  if (!g_vk.device || !b->buffer) return;
  vkDestroyBuffer(g_vk.device, b->buffer, NULL);
  vkFreeMemory(g_vk.device, b->memory, NULL);
  memset(b, 0, sizeof(*b));
}

static void write_image_desc_layout(VkDescriptorSet set, uint32_t binding, VkImageView view, VkImageLayout layout) {
  VkDescriptorImageInfo ii = {R.sampler, view, layout};
  VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  w.dstSet = set;
  w.dstBinding = binding;
  w.descriptorCount = 1;
  w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  w.pImageInfo = &ii;
  vkUpdateDescriptorSets(g_vk.device, 1, &w, 0, NULL);
}

static void write_image_desc(VkDescriptorSet set, uint32_t binding, VkImageView view) {
  write_image_desc_layout(set, binding, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

/* ------------------------------------------------------------------------- */
/* Shaders                                                                    */
/* ------------------------------------------------------------------------- */

/* Tracé d'un plan : même transformation et même lecture de l'atlas qu'en OpenGL. */
static const char* kLayerVert =
    "#version 450\n"
    "layout(location = 0) in vec2 a_position;\n"
    "layout(location = 1) in vec4 a_texcoord;\n"
    "layout(location = 0) out vec4 v_texcoord;\n"
    "layout(push_constant) uniform Push { mat4 u_mvpMatrix; float u_hratio; float u_emu_height; } pc;\n"
    "void main() {\n"
    "  gl_Position = vec4(a_position, 0.0, 1.0) * pc.u_mvpMatrix;\n"
    "  gl_Position.y = -gl_Position.y;  /* Vulkan trace la ligne 0 en haut */\n"
    "  v_texcoord = a_texcoord;\n"
    "}\n";

/* Yglprg_normal_f */
static const char* kLayerNormalFrag =
    "#version 450\n"
    "layout(location = 0) in vec4 v_texcoord;\n"
    "layout(location = 0) out vec4 fragColor;\n"
    "layout(set = 0, binding = 0) uniform sampler2D s_texture;\n"
    "void main() { fragColor = texelFetch(s_texture, ivec2(v_texcoord.xy), 0); }\n";

/* Yglprg_normal_cram_f ; la ligne d'écran se lit directement (origine en haut). */
static const char* kLayerCramFrag =
    "#version 450\n"
    "layout(location = 0) in vec4 v_texcoord;\n"
    "layout(location = 0) out vec4 fragColor;\n"
    "layout(set = 0, binding = 0) uniform sampler2D s_texture;\n"
    "layout(set = 0, binding = 1) uniform sampler2D s_color;\n"
    "layout(set = 0, binding = 2) uniform sampler2D s_color_map;\n"
    "layout(push_constant) uniform Push { mat4 u_mvpMatrix; float u_hratio; float u_emu_height; } pc;\n"
    "int getColorLine(int line){\n"
    "  vec4 val = texelFetch(s_color_map, ivec2(line, 0), 0);\n"
    "  return (int(val.g*255.0)<<8)|int(val.r*255.0);\n"
    "}\n"
    "void main() {\n"
    "  int linepos = int(gl_FragCoord.y * pc.u_emu_height);\n"
    "  vec4 txindex = texelFetch(s_texture, ivec2(v_texcoord.xy), 0);\n"
    "  if (txindex.a == 0.0) { discard; }\n"
    "  int msb = int(txindex.b * 255.0) & 0x1;\n"
    /* adresse de couleur repliée sur les 2048 entrées de la table (CRAOFA/CRAOFB compris) */
    "  int tx = (int(txindex.g*255.0)<<8 | int(txindex.r*255.0)) & 0x7FF;\n"
    "  int ty = getColorLine(int(float(linepos)/pc.u_hratio));\n"
    "  fragColor = texelFetch(s_color, ivec2(tx, ty), 0);\n"
    "  int blue = int(fragColor.b * 255.0) & 0xFE;\n"
    "  fragColor.b = float(blue|msb)/255.0;\n"
    "  fragColor.a = txindex.a;\n"
    "}\n";

/* Composition : rectangle plein écran, mêmes sommets que YglBlitTexture. En
   Vulkan y = -1 est en haut : t = 0 tombe sur la ligne 0 des plans, tracés eux
   aussi de haut en bas. */
static const char* kComposeVert =
    "#version 450\n"
    "layout(location = 0) out vec2 v_texcoord;\n"
    "const vec2 pos[4] = vec2[](vec2(1.0, -1.0), vec2(-1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0));\n"
    "const vec2 tex[4] = vec2[](vec2(1.0, 0.0), vec2(0.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0));\n"
    "void main() {\n"
    "  gl_Position = vec4(pos[gl_VertexIndex], 0.0, 1.0);\n"
    "  v_texcoord = tex[gl_VertexIndex];\n"
    "}\n";

/* En-tête de la composition : équivalent Vulkan de COMMON_START (ogl_shader.c).
   Mêmes noms ; uniformes dans un bloc std140 (tableaux d'entiers au pas de 16
   octets, voir KvkBlitUniforms) ; gl_FragCoord a déjà l'origine en haut. */
static const char kComposeHeader[] =
    "#version 450\n"
    "layout(location = 0) in vec2 v_texcoord;\n"
    "layout(location = 0) out vec4 finalColor;\n"
    "layout(std140, set = 0, binding = 0) uniform Blit {\n"
    "  mat4 rotVdp1;\n"
    "  vec2 u_emu_vdp1_ratio;\n"
    "  vec2 vdp1Ratio;\n"
    "  vec2 vdp1Shift;\n"
    "  ivec2 tvSize;\n"
    "  float u_emu_height, u_vdp2_h_density, u_emu_vdp2_width, u_vheight;\n"
    "  int ram_mode, extended_cc, u_lncl, isRGB;\n"
    "  int isBlur, isShadow, use_sp_win, use_trans_shadow;\n"
    "  int win_s, win_s_mode, win0, win0_mode;\n"
    "  int win1, win1_mode, win_op, nbFrame;\n"
    "  int is_perline[8];\n"
    "  int mode[7];\n"
    "  int is_lncl_off[6];\n"
    "};\n"
    "layout(set = 0, binding = 1) uniform sampler2D s_texture0;\n"
    "layout(set = 0, binding = 2) uniform sampler2D s_texture1;\n"
    "layout(set = 0, binding = 3) uniform sampler2D s_texture2;\n"
    "layout(set = 0, binding = 4) uniform sampler2D s_texture3;\n"
    "layout(set = 0, binding = 5) uniform sampler2D s_texture4;\n"
    "layout(set = 0, binding = 6) uniform sampler2D s_texture5;\n"
    "layout(set = 0, binding = 7) uniform sampler2D s_back;\n"
    "layout(set = 0, binding = 8) uniform sampler2D s_lncl;\n"
    "layout(set = 0, binding = 9) uniform sampler2D s_lncl_off_rgb0;\n"
    "layout(set = 0, binding = 10) uniform sampler2D s_lncl_off_rgb1;\n"
    "layout(set = 0, binding = 11) uniform sampler2D s_vdp1FrameBuffer;\n"
    "layout(set = 0, binding = 12) uniform sampler2D s_vdp1Mesh;\n"
    "layout(set = 0, binding = 13) uniform sampler2D s_win0;\n"
    "layout(set = 0, binding = 14) uniform sampler2D s_win1;\n"
    "layout(set = 0, binding = 15) uniform sampler2D s_color;\n"
    "layout(set = 0, binding = 16) uniform sampler2D s_color_map;\n"
    "layout(set = 0, binding = 17) uniform sampler2D s_vdp2reg;\n"
    "layout(set = 0, binding = 18) uniform sampler2D s_perline;\n"
    "#define PosY int(gl_FragCoord.y)\n"
    "#define PosX int(gl_FragCoord.x)\n"
    "ivec2 getFBCoord() {\n"
    " vec4 scaledPos = gl_FragCoord;\n"
    " scaledPos.xy *= u_emu_vdp1_ratio;\n"
    " return ivec2((rotVdp1*scaledPos).xy+vdp1Shift*vdp1Ratio) ;\n"
    "}\n";
#define KVK_COMPOSE_SAMPLERS 18

/* Filtre de sortie : même texte qu'OpenGL (ogl_shader.c). OpenGL range l'image de
   bas en haut ; les deux macros font lire au filtre la même ligne qu'en OpenGL
   (la coordonnée de texture reçue est celle d'OpenGL, voir kBlitVert). */
static const char kBlitHeader[] =
    "#version 450\n"
    "layout(location = 0) in vec2 vTexCoord;\n"
    "layout(location = 0) out vec4 fragColor;\n"
    "layout(set = 0, binding = 0) uniform sampler2D u_Src;\n"
    "layout(push_constant) uniform BlitPush { float fWidth; float fHeight; vec2 lineNumber; float decim; int field; int scale; };\n"
    "#define texelFetch(s, c, l) texelFetch(s, ivec2((c).x, textureSize(s, 0).y - 1 - (c).y), l)\n"
    "#define texture(s, t) texture(s, vec2((t).x, 1.0 - (t).y))\n";

static const char* kBlitVert =
    "#version 450\n"
    "layout(location = 0) out vec2 vTexCoord;\n"
    "const vec2 pos[4] = vec2[](vec2(1.0, -1.0), vec2(-1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0));\n"
    "const vec2 tex[4] = vec2[](vec2(1.0, 0.0), vec2(0.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0));\n"
    "void main() {\n"
    "  gl_Position = vec4(pos[gl_VertexIndex], 0.0, 1.0);\n"
    "  vTexCoord = vec2(tex[gl_VertexIndex].x, 1.0 - tex[gl_VertexIndex].y);  /* coordonnée d'OpenGL */\n"
    "}\n";

typedef struct {
  float fWidth, fHeight;
  float lineNumber[2];
  float decim;
  int field;
  int scale;
} KvkBlitPush;

static VkShaderModule compile_compose(int index) {
  const char* start[7] = {kComposeHeader, kComposeHeader, kComposeHeader, kComposeHeader,
                          kComposeHeader, kComposeHeader, kComposeHeader};
  const char* parts[18];
  getVDP2DrawCode(index, parts, start, Yglprg_vdp2_drawfb_gl_cram_f, "", "} \n");
  size_t len = 1;
  for (int i = 0; parts[i]; ++i) len += strlen(parts[i]);
  char* src = (char*)malloc(len);
  src[0] = 0;
  for (int i = 0; parts[i]; ++i) strcat(src, parts[i]);
  char name[64];
  snprintf(name, sizeof(name), "composition %d", index);
  VkShaderModule m = kvk_compile_glsl(src, VK_SHADER_STAGE_FRAGMENT_BIT, name);
  free(src);
  return m;
}

typedef struct {
  VkShaderModule vs, fs;
  const VkPipelineVertexInputStateCreateInfo* vi;
  VkPrimitiveTopology topology;
  VkPipelineLayout layout;
  VkRenderPass pass;
} KvkGraphicsDesc;

static VkPipeline make_graphics(const KvkGraphicsDesc* d) {
  VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                           {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
  st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  st[0].module = d->vs;
  st[0].pName = "main";
  st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  st[1].module = d->fs;
  st[1].pName = "main";
  VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ia.topology = d->topology;
  VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  vp.viewportCount = 1;
  vp.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rs.polygonMode = VK_POLYGON_MODE_FILL;
  rs.cullMode = VK_CULL_MODE_NONE;
  rs.lineWidth = 1.0f;
  VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineColorBlendAttachmentState cba = {0};
  cba.colorWriteMask = 0xF;
  VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  cb.attachmentCount = 1;
  cb.pAttachments = &cba;
  VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  ds.dynamicStateCount = 2;
  ds.pDynamicStates = dyn;
  VkPipelineVertexInputStateCreateInfo empty_vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkGraphicsPipelineCreateInfo gpi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  gpi.stageCount = 2;
  gpi.pStages = st;
  gpi.pVertexInputState = d->vi ? d->vi : &empty_vi;
  gpi.pInputAssemblyState = &ia;
  gpi.pViewportState = &vp;
  gpi.pRasterizationState = &rs;
  gpi.pMultisampleState = &ms;
  gpi.pColorBlendState = &cb;
  gpi.pDynamicState = &ds;
  gpi.layout = d->layout;
  gpi.renderPass = d->pass;
  VkPipeline p = VK_NULL_HANDLE;
  vkCreateGraphicsPipelines(g_vk.device, VK_NULL_HANDLE, 1, &gpi, NULL, &p);
  return p;
}

extern int vk_compo_exacte(void);
extern VkBuffer vknbg_regs_buffer(unsigned frame);
#include "vk_compose_exacte.inc"

static VkPipeline make_layer_pipeline(const char* frag_src, const char* name) {
  VkShaderModule vs = kvk_compile_glsl(kLayerVert, VK_SHADER_STAGE_VERTEX_BIT, "plan (sommets)");
  VkShaderModule fs = kvk_compile_glsl(frag_src, VK_SHADER_STAGE_FRAGMENT_BIT, name);
  VkPipeline p = VK_NULL_HANDLE;
  if (vs && fs) {
    VkVertexInputBindingDescription bind[2] = {{0, 2 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX},
                                               {1, 4 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX}};
    VkVertexInputAttributeDescription attr[2] = {{0, 0, VK_FORMAT_R32G32_SFLOAT, 0},
                                                 {1, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0}};
    VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.vertexBindingDescriptionCount = 2;
    vi.pVertexBindingDescriptions = bind;
    vi.vertexAttributeDescriptionCount = 2;
    vi.pVertexAttributeDescriptions = attr;
    KvkGraphicsDesc d = {vs, fs, &vi, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, R.layer_layout, R.layer_pass};
    p = make_graphics(&d);
  }
  if (vs) vkDestroyShaderModule(g_vk.device, vs, NULL);
  if (fs) vkDestroyShaderModule(g_vk.device, fs, NULL);
  return p;
}

static VkPipeline compose_pipeline(int index) {
  for (int i = 0; i < R.ncompose; ++i)
    if (R.compose[i].index == index) return R.compose[i].pipeline;
  if (R.ncompose == KVK_MAX_COMPOSE) {  /* cache plein : on repart de zéro */
    vkDeviceWaitIdle(g_vk.device);
    for (int i = 0; i < R.ncompose; ++i)
      if (R.compose[i].pipeline) vkDestroyPipeline(g_vk.device, R.compose[i].pipeline, NULL);
    R.ncompose = 0;
  }
  VkShaderModule fs = compile_compose(index);
  if (!fs) {
    /* compilation ratée : on la note pour ne pas réessayer à chaque image */
    if (R.ncompose < KVK_MAX_COMPOSE) {
      R.compose[R.ncompose].index = index;
      R.compose[R.ncompose].pipeline = VK_NULL_HANDLE;
      R.ncompose++;
    }
    return VK_NULL_HANDLE;
  }
  KvkGraphicsDesc d = {R.comp_vs, fs, NULL, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, R.comp_layout, R.out_pass};
  VkPipeline p = make_graphics(&d);
  vkDestroyShaderModule(g_vk.device, fs, NULL);
  if (p) {
    R.compose[R.ncompose].index = index;
    R.compose[R.ncompose].pipeline = p;
    R.ncompose++;
  }
  return p;
}

static VkPipeline blit_pipeline(int aamode) {
  /* lignes de balayage : variante entrelacée dans la case suivante */
  const int interlaced = (_Ygl->interlace != NORMAL_INTERLACE);
  const int slot = (aamode == AA_SCANLINE && interlaced) ? AA_SCANLINE + 1 : aamode;
  if (R.blit_pipe[slot]) return R.blit_pipe[slot];
  const char* filter = NULL;
  const char* extra = "";
  switch (aamode) {
    case AA_ADAPTATIVE_FILTER: filter = fboadaptative_img; break;
    case AA_ADAPTATIVE_DEBUG_FILTER: filter = fboadaptative_debug_img; break;
    case AA_BOB_FILTER: filter = fbobob_img; break;
    case AA_BILINEAR_FILTER: filter = fblitbilinear_img; break;
    case AA_BICUBIC_FILTER: filter = fblitbicubic_img; break;
    case AA_SCANLINE:
      filter = interlaced ? fblitnear_interlace_img : fblitnear_img;
      extra = interlaced ? Yglprg_blit_scanline_interlace_is_f : Yglprg_blit_scanline_is_f;
      break;
    default: return VK_NULL_HANDLE;
  }
  size_t len = strlen(kBlitHeader) + strlen(filter) + strlen(fblit_img) + strlen(extra) + strlen(fblit_img_end) + 1;
  char* src = (char*)malloc(len);
  snprintf(src, len, "%s%s%s%s%s", kBlitHeader, filter, fblit_img, extra, fblit_img_end);
  VkShaderModule vs = kvk_compile_glsl(kBlitVert, VK_SHADER_STAGE_VERTEX_BIT, "sortie (sommets)");
  VkShaderModule fs = kvk_compile_glsl(src, VK_SHADER_STAGE_FRAGMENT_BIT, "sortie");
  free(src);
  if (vs && fs) {
    KvkGraphicsDesc d = {vs, fs, NULL, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, R.blit_layout, R.final_pass};
    R.blit_pipe[slot] = make_graphics(&d);
  }
  if (vs) vkDestroyShaderModule(g_vk.device, vs, NULL);
  if (fs) vkDestroyShaderModule(g_vk.device, fs, NULL);
  return R.blit_pipe[slot];
}

static VkFramebuffer make_fb(VkRenderPass pass, KvkImage* img);

/* YglUpscaleFramebuffer : mêmes shaders, mêmes sommets (VertexCoord, TexCoord). */
static VkPipeline up_pipeline(int upmode) {
  if (upmode <= UP_NONE || upmode > UP_6XBRZ) return VK_NULL_HANDLE;
  if (R.up_pipe[upmode]) return R.up_pipe[upmode];
  const char* vsrc = upmode == UP_HQ4X ? Yglprg_blit_hq4x_v : upmode == UP_4XBRZ ? Yglprg_blit_4xbrz_v : Yglprg_blit_6xbrz_v;
  const char* fsrc = upmode == UP_HQ4X ? Yglprg_blit_hq4x_f : upmode == UP_4XBRZ ? Yglprg_blit_4xbrz_f : Yglprg_blit_6xbrz_f;
  VkShaderModule vs = kvk_compile_glsl(vsrc, VK_SHADER_STAGE_VERTEX_BIT, "agrandissement (sommets)");
  VkShaderModule fs = kvk_compile_glsl(fsrc, VK_SHADER_STAGE_FRAGMENT_BIT, "agrandissement");
  if (vs && fs) {
    VkVertexInputBindingDescription bind[2] = {{0, 2 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX},
                                               {1, 2 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX}};
    VkVertexInputAttributeDescription attr[2] = {{0, 0, VK_FORMAT_R32G32_SFLOAT, 0}, {1, 1, VK_FORMAT_R32G32_SFLOAT, 0}};
    VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.vertexBindingDescriptionCount = 2;
    vi.pVertexBindingDescriptions = bind;
    vi.vertexAttributeDescriptionCount = 2;
    vi.pVertexAttributeDescriptions = attr;
    KvkGraphicsDesc d = {vs, fs, &vi, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, R.up_layout, R.final_pass};
    R.up_pipe[upmode] = make_graphics(&d);
  }
  if (vs) vkDestroyShaderModule(g_vk.device, vs, NULL);
  if (fs) vkDestroyShaderModule(g_vk.device, fs, NULL);
  return R.up_pipe[upmode];
}

static int up_scale_of(int upmode) {
  switch (upmode) {
    case UP_6XBRZ: return 6;
    case UP_HQ4X:
    case UP_4XBRZ: return 4;
    default: return 1;
  }
}

/* Image cible d'une passe plein écran, recréée si la taille change. */
static int ensure_pass_target(KvkImage* img, VkFramebuffer* fb, unsigned w, unsigned h) {
  if (img->image && img->width == w && img->height == h) return 1;
  vkDeviceWaitIdle(g_vk.device);
  if (*fb) vkDestroyFramebuffer(g_vk.device, *fb, NULL);
  *fb = VK_NULL_HANDLE;
  kvk_image_destroy(img);
  if (!kvk_image_create(img, w, h, VK_FORMAT_R8G8B8A8_UNORM,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT))
    return 0;
  *fb = make_fb(R.final_pass, img);
  return 1;
}

static void full_pass(VkCommandBuffer cmd, VkFramebuffer fb, unsigned w, unsigned h) {
  VkRenderPassBeginInfo rbi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  rbi.renderPass = R.final_pass;
  rbi.framebuffer = fb;
  rbi.renderArea.extent.width = w;
  rbi.renderArea.extent.height = h;
  vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
  VkViewport vp = {0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f};
  VkRect2D sc = {{0, 0}, {w, h}};
  vkCmdSetViewport(cmd, 0, 1, &vp);
  vkCmdSetScissor(cmd, 0, 1, &sc);
}

/* Taille de l'image présentée (agrandie par hq4x / xBRZ), pour libretro.c. */
void vk_output_size(int* w, int* h) {
  if (R.shown_w && R.shown_h) {
    *w = (int)R.shown_w;
    *h = (int)R.shown_h;
  } else {
    *w = _Ygl->width;
    *h = _Ygl->height;
  }
}

/* ------------------------------------------------------------------------- */
/* Création                                                                   */
/* ------------------------------------------------------------------------- */

static VkRenderPass make_pass(VkAttachmentLoadOp load) {
  VkAttachmentDescription att = {0};
  att.format = VK_FORMAT_R8G8B8A8_UNORM;
  att.samples = VK_SAMPLE_COUNT_1_BIT;
  att.loadOp = load;
  att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  att.initialLayout = load == VK_ATTACHMENT_LOAD_OP_LOAD ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
  att.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription sub = {0};
  sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  sub.colorAttachmentCount = 1;
  sub.pColorAttachments = &ref;
  /* Les passes s'enchaînent (plans, composition, agrandissement, sortie) : ce que
     la précédente a écrit est lu par la suivante. */
  VkSubpassDependency dep[2] = {{0}};
  dep[0].srcSubpass = VK_SUBPASS_EXTERNAL;
  dep[0].dstSubpass = 0;
  dep[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
  dep[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT |
                         VK_ACCESS_SHADER_READ_BIT;
  dep[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
  dep[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
  dep[1].srcSubpass = 0;
  dep[1].dstSubpass = VK_SUBPASS_EXTERNAL;
  dep[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dep[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  dep[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
  dep[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT;
  VkRenderPassCreateInfo rpi = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  rpi.attachmentCount = 1;
  rpi.pAttachments = &att;
  rpi.subpassCount = 1;
  rpi.pSubpasses = &sub;
  rpi.dependencyCount = 2;
  rpi.pDependencies = dep;
  VkRenderPass rp = VK_NULL_HANDLE;
  vkCreateRenderPass(g_vk.device, &rpi, NULL, &rp);
  return rp;
}

static VkFramebuffer make_fb(VkRenderPass pass, KvkImage* img) {
  VkFramebufferCreateInfo fci = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
  fci.renderPass = pass;
  fci.attachmentCount = 1;
  fci.pAttachments = &img->view;
  fci.width = img->width;
  fci.height = img->height;
  fci.layers = 1;
  VkFramebuffer fb = VK_NULL_HANDLE;
  vkCreateFramebuffer(g_vk.device, &fci, NULL, &fb);
  return fb;
}

static int data_image(KvkImage* img, uint32_t w, uint32_t h, VkFormat format) {
  return kvk_image_create(img, w, h, format, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
}

/* Plans à la taille de l'image Saturn, sortie à la taille de rendu. */
static int ensure_targets(unsigned lw, unsigned lh, unsigned ow, unsigned oh) {
  if (R.layer[0].image && R.layer_w == lw && R.layer_h == lh && R.out_w == ow && R.out_h == oh) return 1;
  if (getenv("KRONOS_VK_TRACE")) YuiMsg("[vulkan] cibles %ux%u, sortie %ux%u\n", lw, lh, ow, oh);
  vkDeviceWaitIdle(g_vk.device);
  vknbg_targets_lost();
  R.layer_gen++;
  for (int i = 0; i < SPRITE; ++i) {
    if (R.layer_fb[i]) vkDestroyFramebuffer(g_vk.device, R.layer_fb[i], NULL);
    R.layer_fb[i] = VK_NULL_HANDLE;
    kvk_image_destroy(&R.layer[i]);
    /* comme OpenGL : plans NBG à la taille de l'image Saturn, RBG à la taille de rendu */
    const int rbg = (i == RBG0 || i == RBG1);
    if (!kvk_image_create(&R.layer[i], rbg ? ow : lw, rbg ? oh : lh, VK_FORMAT_R8G8B8A8_UNORM,
                          VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT))
      return 0;
    R.layer_fb[i] = make_fb(R.layer_pass, &R.layer[i]);
  }
  if (R.out_fb) vkDestroyFramebuffer(g_vk.device, R.out_fb, NULL);
  R.out_fb = VK_NULL_HANDLE;
  kvk_image_destroy(&R.out);
  if (!kvk_image_create(&R.out, ow, oh, VK_FORMAT_R8G8B8A8_UNORM,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                        VK_IMAGE_USAGE_TRANSFER_DST_BIT))
    return 0;
  R.out_fb = make_fb(R.out_pass, &R.out);
  R.out_fresh = 1;

  /* Écran de fond : une colonne d'une ligne par ligne de sortie (voir upload_frame). */
  kvk_image_destroy(&R.back);
  if (!data_image(&R.back, 1, oh, VK_FORMAT_R8G8B8A8_UNORM)) return 0;
  for (unsigned f = 0; f < R.nframes; ++f) write_image_desc(R.frame[f].comp_set, 7, R.back.view);
  R.layer_w = lw;
  R.layer_h = lh;
  R.out_w = ow;
  R.out_h = oh;
  return 1;
}

static int ensure_atlas(YglTextureManager* tm) {
  if (R.atlas.image && R.atlas.width == tm->width && R.atlas.height == tm->height) return 1;
  vkDeviceWaitIdle(g_vk.device);
  kvk_image_destroy(&R.atlas);
  if (!data_image(&R.atlas, tm->width, tm->height, VK_FORMAT_R8G8B8A8_UNORM)) return 0;
  VkDeviceSize need = UP_ATLAS + (VkDeviceSize)tm->width * tm->height * 4;
  for (unsigned f = 0; f < R.nframes; ++f) {
    if (R.frame[f].upload.size >= need) continue;
    buffer_destroy(&R.frame[f].upload);
    if (!buffer_create(&R.frame[f].upload, need, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
      /* mémoire refusée : l'image suivante réessaiera (sans atlas, ensure_atlas recommence) */
      memset(&R.frame[f].upload, 0, sizeof(R.frame[f].upload));
      kvk_image_destroy(&R.atlas);
      return 0;
    }
  }
  write_image_desc(R.layer_set, 0, R.atlas.view);
  R.atlas_full = 1;
  return 1;
}

static int vk_render_init(void) {
  if (R.ready) return 1;
  if (!g_vk.device || !g_vk.iface) return 0;
  /* Une jeu de ressources par image en vol (index de synchronisation du frontal). */
  uint32_t mask = g_vk.iface->get_sync_index_mask(g_vk.iface->handle);
  R.nframes = 0;
  while (mask && R.nframes < KVK_MAX_FRAMES) {
    R.nframes++;
    mask >>= 1;
  }
  if (R.nframes == 0) R.nframes = 1;
  VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  cai.commandPool = g_vk.pool;
  cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cai.commandBufferCount = 1;
  for (unsigned f = 0; f < R.nframes; ++f) {
    vkAllocateCommandBuffers(g_vk.device, &cai, &R.frame[f].cmd);
    if (!buffer_create(&R.frame[f].upload, UP_ATLAS + 2048 * 1024 * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT) ||
        !buffer_create(&R.frame[f].vertices, KVK_VERTEX_BYTES, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) ||
        !buffer_create(&R.frame[f].ubo, KVK_STRIPS * KVK_UBO_SLOT, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT))
      return 0;
  }
  VkSamplerCreateInfo sci = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sci.magFilter = sci.minFilter = VK_FILTER_NEAREST;
  sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  vkCreateSampler(g_vk.device, &sci, NULL, &R.sampler);

  if (!data_image(&R.lut, hq4x_LUT.width, hq4x_LUT.height, VK_FORMAT_R8G8B8A8_UNORM)) return 0;
  if (!data_image(&R.cram, 2048, 512, VK_FORMAT_R8G8B8A8_UNORM) || !data_image(&R.cmap, 512, 1, VK_FORMAT_R8G8B8A8_UNORM) ||
      !data_image(&R.reg, NB_VDP2_REG, 512, VK_FORMAT_R8_UNORM) || !data_image(&R.win[0], 512, 1, VK_FORMAT_R8G8B8A8_UNORM) ||
      !data_image(&R.win[1], 512, 1, VK_FORMAT_R8G8B8A8_UNORM) ||
      !data_image(&R.perline, 512, 8, VK_FORMAT_R8G8B8A8_UNORM) || !data_image(&R.lncl, 512, 1, VK_FORMAT_R8G8B8A8_UNORM) ||
      !data_image(&R.dummy, 1, 1, VK_FORMAT_R8G8B8A8_UNORM))
    return 0;

  R.layer_pass = make_pass(VK_ATTACHMENT_LOAD_OP_CLEAR);
  R.final_pass = make_pass(VK_ATTACHMENT_LOAD_OP_DONT_CARE);
  R.out_pass = make_pass(VK_ATTACHMENT_LOAD_OP_LOAD);

  /* Plans */
  VkDescriptorSetLayoutBinding lb[3];
  for (int i = 0; i < 3; ++i) {
    VkDescriptorSetLayoutBinding b = {(uint32_t)i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    lb[i] = b;
  }
  VkDescriptorSetLayoutCreateInfo dli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  dli.bindingCount = 3;
  dli.pBindings = lb;
  vkCreateDescriptorSetLayout(g_vk.device, &dli, NULL, &R.layer_set_layout);
  VkPushConstantRange pr = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 18 * sizeof(float)};
  VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pli.setLayoutCount = 1;
  pli.pSetLayouts = &R.layer_set_layout;
  pli.pushConstantRangeCount = 1;
  pli.pPushConstantRanges = &pr;
  vkCreatePipelineLayout(g_vk.device, &pli, NULL, &R.layer_layout);

  /* Filtre de sortie : une image lue, constantes poussées */
  {
    VkDescriptorSetLayoutBinding bb = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    VkDescriptorSetLayoutCreateInfo bli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    bli.bindingCount = 1;
    bli.pBindings = &bb;
    vkCreateDescriptorSetLayout(g_vk.device, &bli, NULL, &R.blit_set_layout);
    VkPushConstantRange bpr = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(KvkBlitPush)};
    VkPipelineLayoutCreateInfo bpl = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    bpl.setLayoutCount = 1;
    bpl.pSetLayouts = &R.blit_set_layout;
    bpl.pushConstantRangeCount = 1;
    bpl.pPushConstantRanges = &bpr;
    vkCreatePipelineLayout(g_vk.device, &bpl, NULL, &R.blit_layout);
  }

  /* Agrandissement : composition (0) et table hq4x (1), tailles poussées */
  {
    VkDescriptorSetLayoutBinding ub[2] = {{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
                                          {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL}};
    VkDescriptorSetLayoutCreateInfo uli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    uli.bindingCount = 2;
    uli.pBindings = ub;
    vkCreateDescriptorSetLayout(g_vk.device, &uli, NULL, &R.up_set_layout);
    VkPushConstantRange upr = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4 * sizeof(float)};
    VkPipelineLayoutCreateInfo upl = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    upl.setLayoutCount = 1;
    upl.pSetLayouts = &R.up_set_layout;
    upl.pushConstantRangeCount = 1;
    upl.pPushConstantRanges = &upr;
    vkCreatePipelineLayout(g_vk.device, &upl, NULL, &R.up_layout);
    /* sommets d'YglUpscaleFramebuffer : positions puis coordonnées de texture */
    static const float up_vertices[16] = {1.0f, -1.0f, -1.0f, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f,
                                          1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f};
    if (!buffer_create(&R.up_vbo, sizeof(up_vertices), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) return 0;
    memcpy(R.up_vbo.mapped, up_vertices, sizeof(up_vertices));
  }

  /* Composition */
  VkDescriptorSetLayoutBinding cb[1 + KVK_COMPOSE_SAMPLERS];
  VkDescriptorSetLayoutBinding ub = {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
  cb[0] = ub;
  for (int i = 1; i <= KVK_COMPOSE_SAMPLERS; ++i) {
    VkDescriptorSetLayoutBinding b = {(uint32_t)i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    cb[i] = b;
  }
  dli.bindingCount = 1 + KVK_COMPOSE_SAMPLERS;
  dli.pBindings = cb;
  vkCreateDescriptorSetLayout(g_vk.device, &dli, NULL, &R.comp_set_layout);
  pli.pSetLayouts = &R.comp_set_layout;
  pli.pushConstantRangeCount = 0;
  vkCreatePipelineLayout(g_vk.device, &pli, NULL, &R.comp_layout);

  /* Composition : un jeu de descripteurs par image en vol, car les plans liés
     (s_texture0..5) et le tampon d'uniformes changent à chaque image. */
  VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                 3 * (1 + 2 * KVK_MAX_FRAMES) + (KVK_COMPOSE_SAMPLERS + 3) * KVK_MAX_FRAMES},
                                {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, KVK_MAX_FRAMES}};
  VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpi.maxSets = 1 + 5 * KVK_MAX_FRAMES;
  dpi.poolSizeCount = 2;
  dpi.pPoolSizes = ps;
  vkCreateDescriptorPool(g_vk.device, &dpi, NULL, &R.pool);
  VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  dai.descriptorPool = R.pool;
  dai.descriptorSetCount = 1;
  dai.pSetLayouts = &R.layer_set_layout;
  vkAllocateDescriptorSets(g_vk.device, &dai, &R.layer_set);
  write_image_desc(R.layer_set, 1, R.cram.view);
  write_image_desc(R.layer_set, 2, R.cmap.view);
  for (unsigned f = 0; f < R.nframes; ++f)
    for (int k = 0; k < 2; ++k) {
      vkAllocateDescriptorSets(g_vk.device, &dai, &R.frame[f].rbg_set[k]);
      write_image_desc(R.frame[f].rbg_set[k], 1, R.cram.view);
      write_image_desc(R.frame[f].rbg_set[k], 2, R.cmap.view);
    }
  dai.pSetLayouts = &R.blit_set_layout;
  for (unsigned f = 0; f < R.nframes; ++f) vkAllocateDescriptorSets(g_vk.device, &dai, &R.frame[f].blit_set);
  dai.pSetLayouts = &R.up_set_layout;
  for (unsigned f = 0; f < R.nframes; ++f) vkAllocateDescriptorSets(g_vk.device, &dai, &R.frame[f].up_set);
  dai.pSetLayouts = &R.comp_set_layout;
  for (unsigned f = 0; f < R.nframes; ++f) {
    VkDescriptorSet set;
    vkAllocateDescriptorSets(g_vk.device, &dai, &set);
    R.frame[f].comp_set = set;
    VkDescriptorBufferInfo bi = {R.frame[f].ubo.buffer, 0, sizeof(KvkBlitUniforms)};
    VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = set;
    w.dstBinding = 0;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    w.pBufferInfo = &bi;
    vkUpdateDescriptorSets(g_vk.device, 1, &w, 0, NULL);
    for (int i = 1; i <= KVK_COMPOSE_SAMPLERS; ++i) write_image_desc(set, (uint32_t)i, R.dummy.view);
    write_image_desc(set, 8, R.lncl.view);
    write_image_desc(set, 13, R.win[0].view);
    write_image_desc(set, 14, R.win[1].view);
    write_image_desc(set, 15, R.cram.view);
    write_image_desc(set, 16, R.cmap.view);
    write_image_desc(set, 17, R.reg.view);
    write_image_desc(set, 18, R.perline.view);
  }

  R.pipe_normal = make_layer_pipeline(kLayerNormalFrag, "plan direct");
  R.pipe_cram = make_layer_pipeline(kLayerCramFrag, "plan CRAM");
  R.comp_vs = kvk_compile_glsl(kComposeVert, VK_SHADER_STAGE_VERTEX_BIT, "composition (sommets)");
  if (!R.pipe_normal || !R.pipe_cram || !R.comp_vs) return 0;

  /* Images de données : contenu initial nul, dans leur disposition de lecture. */
  VkCommandBuffer cmd = R.frame[0].cmd;
  VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cmd, &bi);
  KvkImage* imgs[] = {&R.cram, &R.cmap, &R.reg, &R.win[0], &R.win[1], &R.perline, &R.lncl, &R.dummy};
  VkClearColorValue zero = {{0.0f, 0.0f, 0.0f, 0.0f}};
  VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  for (unsigned i = 0; i < sizeof(imgs) / sizeof(imgs[0]); ++i) {
    kvk_image_barrier(cmd, imgs[i]->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                      VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    vkCmdClearColorImage(cmd, imgs[i]->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
    kvk_image_barrier(cmd, imgs[i]->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                      VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  }
  /* table de hq4x, envoyée une fois */
  KvkBuffer lut_stage;
  const size_t lut_bytes = (size_t)hq4x_LUT.width * hq4x_LUT.height * 4;
  if (!buffer_create(&lut_stage, lut_bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) return 0;
  memcpy(lut_stage.mapped, hq4x_LUT.pixel_data, lut_bytes);
  kvk_image_barrier(cmd, R.lut.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  {
    VkBufferImageCopy region = {0};
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = hq4x_LUT.width;
    region.imageExtent.height = hq4x_LUT.height;
    region.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(cmd, lut_stage.buffer, R.lut.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
  }
  kvk_image_barrier(cmd, R.lut.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  vkEndCommandBuffer(cmd);
  VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cmd;
  if (g_vk.iface->lock_queue) g_vk.iface->lock_queue(g_vk.iface->handle);
  vkQueueSubmit(g_vk.queue, 1, &si, VK_NULL_HANDLE);
  vkQueueWaitIdle(g_vk.queue);
  if (g_vk.iface->unlock_queue) g_vk.iface->unlock_queue(g_vk.iface->handle);
  buffer_destroy(&lut_stage);
  R.ready = 1;
  return 1;
}

/* ------------------------------------------------------------------------- */
/* Sauvegarde d'état : image affichée (section AFFI, docs/SAVESTATE.md)        */
/* ------------------------------------------------------------------------- */
/* En entrelacé double densité, chaque image ne compose qu'une trame : l'autre moitié de la
   sortie reste celle de l'image précédente (comme l'écran garde la trame précédente). Sans
   elle, la première image après un chargement aurait une ligne sur deux noire. Ce n'est
   pas un état de la machine : la section est hors de l'empreinte de l'état. */
static KvkBuffer disp_stage;      /* pixels à remettre dans la sortie à sa prochaine image */
static unsigned disp_w, disp_h;
static int disp_pending;

static VkCommandBuffer disp_cmd_begin(void) {
  VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  cai.commandPool = g_vk.pool;
  cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cai.commandBufferCount = 1;
  if (vkAllocateCommandBuffers(g_vk.device, &cai, &cmd) != VK_SUCCESS) return VK_NULL_HANDLE;
  VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cmd, &bi);
  return cmd;
}

static void disp_cmd_end(VkCommandBuffer cmd) {
  vkEndCommandBuffer(cmd);
  VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cmd;
  if (g_vk.iface->lock_queue) g_vk.iface->lock_queue(g_vk.iface->handle);
  vkQueueSubmit(g_vk.queue, 1, &si, VK_NULL_HANDLE);
  vkQueueWaitIdle(g_vk.queue);
  if (g_vk.iface->unlock_queue) g_vk.iface->unlock_queue(g_vk.iface->handle);
  vkFreeCommandBuffers(g_vk.device, g_vk.pool, 1, &cmd);
}

/* Copie de la sortie (RGBA, w x h) dans un tampon alloué par malloc ; 0 si rien à garder
   (pas en entrelacé double densité, ou pas encore d'image). */
int VIDCSStateDisplayRead(u8** pix, unsigned* w, unsigned* h) {
  *pix = NULL;
  *w = *h = 0;
  if (disp_pending) {
    /* chargé, pas encore affiché : ce qui a été chargé */
    const size_t n = (size_t)disp_w * disp_h * 4;
    *pix = (u8*)malloc(n);
    if (*pix == NULL) return 0;
    memcpy(*pix, disp_stage.mapped, n);
    *w = disp_w;
    *h = disp_h;
    return 1;
  }
  if (!g_vk.device || !R.ready || !R.out.image || R.out_fresh || _Ygl->interlace != DOUBLE_INTERLACE) return 0;
  const size_t bytes = (size_t)R.out.width * R.out.height * 4;
  KvkBuffer b;
  if (!buffer_create(&b, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT)) return 0;
  vkDeviceWaitIdle(g_vk.device);  /* image de la dernière fin d'image terminée */
  VkCommandBuffer cmd = disp_cmd_begin();
  if (cmd == VK_NULL_HANDLE) { buffer_destroy(&b); return 0; }
  kvk_image_barrier(cmd, R.out.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                    VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  VkBufferImageCopy region = {0};
  region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  region.imageSubresource.layerCount = 1;
  region.imageExtent.width = R.out.width;
  region.imageExtent.height = R.out.height;
  region.imageExtent.depth = 1;
  vkCmdCopyImageToBuffer(cmd, R.out.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b.buffer, 1, &region);
  kvk_image_barrier(cmd, R.out.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  disp_cmd_end(cmd);
  *pix = (u8*)malloc(bytes);
  if (*pix) {
    memcpy(*pix, b.mapped, bytes);
    *w = R.out.width;
    *h = R.out.height;
  }
  buffer_destroy(&b);
  return *pix != NULL;
}

/* Rendu oracle (vk_oracle.c) : copie de la sortie de la composition (RGBA, w x h), quel que
   soit le mode d'affichage ; 0 si elle n'existe pas. */
static int vk_out_lire(u8** pix, unsigned* w, unsigned* h) {
  *pix = NULL;
  *w = *h = 0;
  if (!g_vk.device || !R.ready || !R.out.image || R.out_fresh) return 0;
  const size_t bytes = (size_t)R.out.width * R.out.height * 4;
  KvkBuffer b;
  if (!buffer_create(&b, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT)) return 0;
  vkDeviceWaitIdle(g_vk.device);
  VkCommandBuffer cmd = disp_cmd_begin();
  if (cmd == VK_NULL_HANDLE) { buffer_destroy(&b); return 0; }
  kvk_image_barrier(cmd, R.out.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                    VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  VkBufferImageCopy region = {0};
  region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  region.imageSubresource.layerCount = 1;
  region.imageExtent.width = R.out.width;
  region.imageExtent.height = R.out.height;
  region.imageExtent.depth = 1;
  vkCmdCopyImageToBuffer(cmd, R.out.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b.buffer, 1, &region);
  kvk_image_barrier(cmd, R.out.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  disp_cmd_end(cmd);
  *pix = (u8*)malloc(bytes);
  if (*pix) {
    memcpy(*pix, b.mapped, bytes);
    *w = R.out.width;
    *h = R.out.height;
  }
  buffer_destroy(&b);
  return *pix != NULL;
}

/* Chargement : la sortie reprendra ces pixels à sa prochaine image (si sa taille est la
   même ; sinon elle part du noir). w = h = 0 : rien à reprendre. */
void VIDCSStateDisplayRestore(const u8* pix, unsigned w, unsigned h) {
  if (disp_stage.buffer) {
    if (g_vk.device) vkDeviceWaitIdle(g_vk.device);
    buffer_destroy(&disp_stage);
  }
  disp_pending = 0;
  disp_w = disp_h = 0;
  R.out_fresh = 1;  /* la prochaine image repart du noir ou de ces pixels */
  if (!pix || !w || !h || !g_vk.device) return;
  const size_t bytes = (size_t)w * h * 4;
  if (!buffer_create(&disp_stage, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) return;
  memcpy(disp_stage.mapped, pix, bytes);
  disp_w = w;
  disp_h = h;
  disp_pending = 1;
}

/* Dans l'image en cours, à la place de l'effacement de la sortie neuve. */
static int disp_restore(VkCommandBuffer cmd) {
  if (!disp_pending) return 0;
  disp_pending = 0;
  if (disp_w != R.out.width || disp_h != R.out.height) return 0;
  kvk_image_barrier(cmd, R.out.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  VkBufferImageCopy region = {0};
  region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  region.imageSubresource.layerCount = 1;
  region.imageExtent.width = disp_w;
  region.imageExtent.height = disp_h;
  region.imageExtent.depth = 1;
  vkCmdCopyBufferToImage(cmd, disp_stage.buffer, R.out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
  kvk_image_barrier(cmd, R.out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
  return 1;  /* disp_stage est libéré au prochain chargement ou à la fin du rendu */
}

static void vk_render_deinit(void) {
  cx_deinit();
  buffer_destroy(&disp_stage);
  disp_pending = 0;
  if (!g_vk.device || !R.ready) return;
  vkrbg_deinit();
  vk1_deinit();
  vkDeviceWaitIdle(g_vk.device);
  vknbg_deinit();
  VkDevice d = g_vk.device;
  for (int i = 0; i < SPRITE; ++i) {
    if (R.layer_fb[i]) vkDestroyFramebuffer(d, R.layer_fb[i], NULL);
    kvk_image_destroy(&R.layer[i]);
  }
  if (R.out_fb) vkDestroyFramebuffer(d, R.out_fb, NULL);
  if (R.final_fb) vkDestroyFramebuffer(d, R.final_fb, NULL);
  kvk_image_destroy(&R.final);
  for (int i = 0; i <= AA_SCANLINE + 1; ++i)
    if (R.blit_pipe[i]) vkDestroyPipeline(d, R.blit_pipe[i], NULL);
  for (int i = 0; i <= UP_6XBRZ; ++i)
    if (R.up_pipe[i]) vkDestroyPipeline(d, R.up_pipe[i], NULL);
  if (R.up_fb) vkDestroyFramebuffer(d, R.up_fb, NULL);
  kvk_image_destroy(&R.up);
  kvk_image_destroy(&R.lut);
  buffer_destroy(&R.up_vbo);
  vkDestroyPipelineLayout(d, R.up_layout, NULL);
  vkDestroyDescriptorSetLayout(d, R.up_set_layout, NULL);
  vkDestroyPipelineLayout(d, R.blit_layout, NULL);
  vkDestroyDescriptorSetLayout(d, R.blit_set_layout, NULL);
  vkDestroyRenderPass(d, R.final_pass, NULL);
  KvkImage* imgs[] = {&R.out, &R.atlas, &R.cram, &R.cmap, &R.reg, &R.win[0], &R.win[1], &R.perline, &R.lncl, &R.back, &R.dummy};
  for (unsigned i = 0; i < sizeof(imgs) / sizeof(imgs[0]); ++i) kvk_image_destroy(imgs[i]);
  for (unsigned f = 0; f < R.nframes; ++f) {
    buffer_destroy(&R.frame[f].upload);
    buffer_destroy(&R.frame[f].vertices);
    buffer_destroy(&R.frame[f].ubo);
    vkFreeCommandBuffers(d, g_vk.pool, 1, &R.frame[f].cmd);
  }
  for (int i = 0; i < R.ncompose; ++i)
    if (R.compose[i].pipeline) vkDestroyPipeline(d, R.compose[i].pipeline, NULL);
  vkDestroyShaderModule(d, R.comp_vs, NULL);
  vkDestroyPipeline(d, R.pipe_normal, NULL);
  vkDestroyPipeline(d, R.pipe_cram, NULL);
  vkDestroyPipelineLayout(d, R.layer_layout, NULL);
  vkDestroyPipelineLayout(d, R.comp_layout, NULL);
  vkDestroyDescriptorSetLayout(d, R.layer_set_layout, NULL);
  vkDestroyDescriptorSetLayout(d, R.comp_set_layout, NULL);
  vkDestroyDescriptorPool(d, R.pool, NULL);
  vkDestroyRenderPass(d, R.layer_pass, NULL);
  vkDestroyRenderPass(d, R.out_pass, NULL);
  vkDestroySampler(d, R.sampler, NULL);
  memset(&R, 0, sizeof(R));
}
/* ------------------------------------------------------------------------- */
/* Crochets de la partie commune                                             */
/* ------------------------------------------------------------------------- */

/* Agrandir l'atlas : en Vulkan il vit en mémoire processeur ; l'image GPU suit
   à la prochaine image (ensure_atlas). */
static void vk_tm_realloc(YglTextureManager* tm, unsigned int width, unsigned int height) {
  unsigned int* t = (unsigned int*)calloc((size_t)width * height, 4);
  unsigned int rows = tm->height < height ? tm->height : height;
  unsigned int cols = tm->width < width ? tm->width : width;
  if (tm->texture)
    for (unsigned int y = 0; y < rows; ++y) memcpy(t + (size_t)y * width, tm->texture + (size_t)y * tm->width, cols * 4);
  free(tm->texture);
  tm->texture = t;
  tm->width = width;
  tm->height = height;
}

/* Changer de programme : même gestion des listes que YglProgramChange, sans les
   objets OpenGL ; prgid choisit le pipeline au moment du tracé. */
static int vk_program_change(YglLevel* level, int prgid) {
  if (level->prgcurrent >= level->prgcount) {
    level->prgcount++;
    YglProgram* tmp = (YglProgram*)calloc(level->prgcount, sizeof(YglProgram));
    if (tmp == NULL) return -1;
    memcpy(tmp, level->prg, sizeof(YglProgram) * (level->prgcount - 1));
    free(level->prg);
    level->prg = tmp;
    YglProgram* p = &level->prg[level->prgcurrent];
    p->currentQuad = 0;
    p->maxQuad = 12 * 64;
    p->quads = (float*)malloc(p->maxQuad * sizeof(float));
    p->textcoords = (float*)malloc(p->maxQuad * sizeof(float) * 2);
    p->vertexAttribute = (float*)malloc(p->maxQuad * sizeof(float) * 2);
    if (!p->quads || !p->textcoords || !p->vertexAttribute) return -1;
  }
  YglProgram* current = &level->prg[level->prgcurrent];
  current->systemClipX2 = Vdp1Regs->systemclipX2;
  current->systemClipY2 = Vdp1Regs->systemclipY2;
  current->prgid = prgid;
  current->prg = 0;
  current->vaid = 0;
  current->setupUniform = NULL;
  current->cleanupUniform = NULL;
  return 0;
}

/* ------------------------------------------------------------------------- */
/* Socle : mêmes noms que commongl.c (renommés vk_* par vk_snap_names.h)          */
/* ------------------------------------------------------------------------- */

int YglInit(int width, int height, unsigned int depth) {
  (void)width;
  (void)height;
  (void)depth;
  g_ygl_backend.tm_realloc = vk_tm_realloc;
  g_ygl_backend.program_change = vk_program_change;
  g_ygl_backend.rbg_update = RBGGenerator_update;
  if (_Ygl == NULL) _Ygl = (Ygl*)calloc(1, sizeof(Ygl));
  else memset(_Ygl, 0, sizeof(Ygl));
  _Ygl->rwidth = 320;
  _Ygl->rheight = 240;
  _Ygl->vdp1width = 512;
  _Ygl->vdp1height = 256;
  _Ygl->widthRatio = 1.0f;
  _Ygl->heightRatio = 1.0f;
  _Ygl->resolution_mode = RES_ORIGINAL;
  _Ygl->vdp1IsNotEmpty[0] = -1;
  _Ygl->vdp1IsNotEmpty[1] = -1;
  initLevels(&_Ygl->vdp2levels, SPRITE);
  _Ygl->mutex = YabThreadCreateMutex();
  _Ygl->crammutex = YabThreadCreateMutex();
  _Ygl->drawframe = 0;
  _Ygl->readframe = 1;
  _Ygl->vdp2buf = (u8*)malloc(512 * sizeof(int) * NB_VDP2_REG);
  _Ygl->cram_tex_buf = (u32*)calloc(2048 * 512, 4);
  _Ygl->backcolor_buf = (u32*)calloc(512, 4);
  _Ygl->linecolorscreen_buf = (u32*)calloc(512, 4);
  _Ygl->coloroffset_buf = (u32*)calloc(512 * 8, 4);
  _Ygl->aamode = AA_NONE;
  _Ygl->interlace = NORMAL_INTERLACE;
  _Ygl->stretch = ORIGINAL_RATIO;
  /* Identifiants des tables de coefficient de ligne des RBG : en OpenGL des noms
     de textures, ici seulement 1 et 2 (vidcs.c les recopie dans useLineColorOffset). */
  _Ygl->linecolorcoef_tex[0] = 1;
  _Ygl->linecolorcoef_tex[1] = 2;
  YglTM_vdp2 = YglTMInit(2048, 1024);
  if (!vk_render_init()) {
    YuiMsg("[vulkan] initialisation du rendu impossible\n");
    return -1;
  }
  vdp1_ensure();
  YuiMsg("[vulkan] rendu Vulkan prêt\n");
  return 0;
}

void YglDeInit(void) {
  vk_render_deinit();
  if (YglTM_vdp2) YglTMDeInit(&YglTM_vdp2);
}

static int g_rebuild = 1;  /* rebuild_frame_buffer de commongl.c */

void YglGenReset(void) { g_rebuild = 1; }
void VIDCSSync(void) {}

/* VIDCSGenFrameBuffer (commongl.c) : après un changement de résolution, les
   tampons VDP1 sont recréés en gardant leur contenu. */
void VIDCSStateVdp1FB(int frame, u16 *pix, int loading);
int VIDCSGenFrameBuffer(void) {
  if (g_rebuild == 0) return 0;
  if (getenv("KRONOS_VK_TRACE")) YuiMsg("[vulkan] tampons VDP1 recréés (%dx%d)\n", _Ygl->vdp1width, _Ygl->vdp1height);
  /* Contenu gardé à travers la recréation, sans toucher à l'état vu par l'émulation
     (drapeaux d'effacement, d'accès direct) : mêmes fonctions que la sauvegarde d'état.
     Avant, les pixels étaient renvoyés dans la texture d'accès sans la passe de copie :
     le contenu était perdu. */
  static u16 saved[2][0x20000];
  const int dirty[2] = {_Ygl->FBDirty[0], _Ygl->FBDirty[1]};
  for (int j = 0; j < 2; j++) VIDCSStateVdp1FB(j, saved[j], 0);
  YglGenerate();
  for (int j = 0; j < 2; j++) {
    VIDCSStateVdp1FB(j, saved[j], 1);
    _Ygl->FBDirty[j] = dirty[j];
  }
  g_rebuild = 0;
  _Ygl->needWinUpdate = 1;
  return 0;
}

void YglReset(YglLevel level) {
  level.prgcurrent = 0;
  level.uclipcurrent = 0;
  level.ux1 = level.uy1 = level.ux2 = level.uy2 = 0;
  for (int j = 0; j < level.prgcount; j++) level.prg[j].currentQuad = 0;
}

void YglSetBackColor(float r, float g, float b) {
  _Ygl->last_back_color[0] = r;
  _Ygl->last_back_color[1] = g;
  _Ygl->last_back_color[2] = b;
  _Ygl->last_back_color[3] = (float)(0xF8 | NONE) / 255.0f;
}

/* Même calcul que commongl.c : échelle interne selon resolution_mode (RES_2X,
   RES_4X, RES_NATIVE d'après la taille de la fenêtre), tampons VDP1 agrandis
   d'autant et recréés à la prochaine image (VIDCSGenFrameBuffer). */
void YglChangeResolution(int w, int h) {
  YglLoadIdentity(&_Ygl->rbgModelView);
  if (_Ygl->interlace == DOUBLE_INTERLACE) h *= 2;
  int scale = 1;
  int scaleLimit = 1;
  int uh = h;
  int uw = w;
  int maxRes = GlHeight;
  if ((GlHeight * uw) > (GlWidth * uh)) maxRes = GlWidth * uh / uw;
  scaleLimit = (int)(floor(maxRes / (float)uh)) & ~0x1;
  if (_Ygl->interlace == NORMAL_INTERLACE) scaleLimit >>= 1;
  if (scaleLimit == 0) scaleLimit = 1;
  switch (_Ygl->resolution_mode) {
    case RES_2X: scale = 2; break;
    case RES_4X: scale = 4; break;
    case RES_NATIVE: scale = scaleLimit; break;
    case RES_ORIGINAL:
    case RES_SD:
    case RES_1X:
    default: scale = 1;
  }
  if (scale == 0) scale = 1;
  /* double entrelacement du VDP1 : tampon de double hauteur au seul tracé agrandi (vidcs.c,
     Vdp1SetTextureRatio) */
  _Ygl->vdp1hdensity = (_Ygl->vdp1die && scale > 1) ? 2 : 1;
  _Ygl->rwidth = w;
  _Ygl->rheight = h;
  _Ygl->height = uh * scale;
  _Ygl->width = uw * scale;
  _Ygl->vdp1width = 512 * scale * _Ygl->vdp1wdensity;
  _Ygl->vdp1height = 256 * scale * _Ygl->vdp1hdensity;
  if ((float)scale != _Ygl->vdp1ratio) {
    _Ygl->vdp1ratio = (float)scale;
    if (VIDCore && VIDCore->SetupVdp1Scale) VIDCore->SetupVdp1Scale(scale);
  }
  g_rebuild = 1;
  _Ygl->widthRatio = (float)_Ygl->width / (float)_Ygl->rwidth;
  _Ygl->heightRatio = (float)_Ygl->height / (float)_Ygl->rheight;
  if (_Ygl->rwidth >= 640) _Ygl->widthRatio *= 2.0f;
  YglOrtho(&_Ygl->rbgModelView, 0.0f, (float)_Ygl->rwidth, (float)_Ygl->rheight, 0.0f, 10.0f, 0.0f);
}

void YglCheckFBSwitch(int sync) { (void)sync; }

YglTextureManager* YglTMInit(unsigned int w, unsigned int h) {
  YglTextureManager* tm = (YglTextureManager*)calloc(1, sizeof(YglTextureManager));
  tm->width = w;
  tm->height = h;
  tm->mtx = YabThreadCreateMutex();
  tm->texture = (unsigned int*)calloc((size_t)w * h, 4);
  return tm;
}

void YglTMDeInit(YglTextureManager** tm) {
  free((*tm)->texture);
  free(*tm);
  *tm = NULL;
}

/* Fin du tracé processeur d'une image : on note les lignes de l'atlas à
   transférer ; le rendu (composeFB) suit immédiatement et les recopie. */
void YglTmPush(YglTextureManager* tm) {
  WaitVdp2Async(1);
  YabThreadLock(tm->mtx);
  if (tm->yMax > R.atlas_rows) R.atlas_rows = tm->yMax;
  YabThreadUnLock(tm->mtx);
  YglTMReset(tm);
  YglCacheReset(tm);
}

void YglTmPull(YglTextureManager* tm, u32 flg) { (void)tm; (void)flg; }

/* Tampons par ligne : mémoire processeur (lus au rendu quand ils seront portés). */
u32* YglGetBackColorPointer(void) { return _Ygl->backcolor_buf; }
void YglSetBackTextureColor(int size) { (void)size; }
u32* YglGetLineColorScreenPointer(void) { return _Ygl->linecolorscreen_buf; }
void YglSetLineColorScreen(u32* pbuf, int size) { (void)pbuf; (void)size; }
u32* YglGetPerlineBuf(void) { return _Ygl->coloroffset_buf; }
void YglSetPerlineBuf(u32* pbuf) { (void)pbuf; }

/* ------------------------------------------------------------------------- */
/* Rendu d'une image (yglcs.c VIDCSRender + ogl_shader.c YglBlitTexture)      */
/* ------------------------------------------------------------------------- */

/* Transfert d'une zone du tampon de l'image vers une image de données, qui
   repasse ensuite en lecture. Le contenu précédent est jeté (tout est réécrit). */
static void upload_image(VkCommandBuffer cmd, VkBuffer buf, VkDeviceSize offset, KvkImage* img, uint32_t rows) {
  kvk_image_barrier(cmd, img->image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT);
  if (rows > img->height) rows = img->height;
  if (rows > 0) {
    VkBufferImageCopy region = {0};
    region.bufferOffset = offset;
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = img->width;
    region.imageExtent.height = rows;
    region.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(cmd, buf, img->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
  }
  kvk_image_barrier(cmd, img->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
}

static u32 pack_color(const float* c) {
  u32 r = (u32)lroundf(c[0] * 255.0f) & 0xFF, g = (u32)lroundf(c[1] * 255.0f) & 0xFF;
  u32 b = (u32)lroundf(c[2] * 255.0f) & 0xFF, a = (u32)lroundf(c[3] * 255.0f) & 0xFF;
  return r | (g << 8) | (b << 16) | (a << 24);
}

/* Données par ligne de l'image (mêmes contenus que les textures OpenGL). */
static void upload_frame(VkCommandBuffer cmd, KvkFrame* fr, Vdp2* varVdp2Regs, int new_atlas) {
  u8* up = (u8*)fr->upload.mapped;
  VkBuffer buf = fr->upload.buffer;
  /* registres VDP2 par ligne (YglUpdateVdp2Reg) */
  YglFillVdp2Reg();
  memcpy(up + UP_REG, _Ygl->vdp2buf, (size_t)NB_VDP2_REG * 512);
  /* fenêtres (YglSetWindow) */
  for (int i = 0; i < 2; ++i) {
    if (_Ygl->win[i]) memcpy(up + (i ? UP_WIN1 : UP_WIN0), _Ygl->win[i], 512 * 4);
    else memset(up + (i ? UP_WIN1 : UP_WIN0), 0, 512 * 4);
  }
  _Ygl->needWinUpdate = 0;
  /* CRAM par ligne et table des lignes */
  YabThreadLock(_Ygl->crammutex);
  /* seules les rangées de CRAM désignées par la table des lignes servent : une seule
     quand la CRAM ne change pas pendant l'affichage (8 Ko au lieu de 4 Mo par image) */
  uint32_t cram_rows = (uint32_t)_Ygl->colorRamIndex;
  for (int i = 0; i < 512; ++i)
    if ((uint32_t)_Ygl->colorRamIndexFull[i] > cram_rows) cram_rows = (uint32_t)_Ygl->colorRamIndexFull[i];
  cram_rows = cram_rows >= 511 ? 512 : cram_rows + 1;
  memcpy(up + UP_CRAM, _Ygl->cram_tex_buf, (size_t)2048 * cram_rows * 4);
  /* rangée r : CRAM en place au début de la ligne r + 1 de l'émulation (voir vk_nbg.c) */
  memcpy(up + UP_CMAP, _Ygl->colorRamIndexFull + 1, 511 * 4);
  memcpy(up + UP_CMAP + 511 * 4, _Ygl->colorRamIndexFull + 511, 4);
  _Ygl->ColorRamNeedSync = 0;
  YabThreadUnLock(_Ygl->crammutex);
  /* décalage de couleur par ligne, couleur de ligne */
  memcpy(up + UP_PERLINE, _Ygl->coloroffset_buf, 512 * 8 * 4);
  memcpy(up + UP_LNCL, _Ygl->linecolorscreen_buf, 512 * 4);
  /* écran de fond (YglDrawBackScreen, ou effacement à la dernière couleur) */
  u32* back = (u32*)(up + UP_BACK);
  const u32 last = pack_color(_Ygl->last_back_color);
  extern int vk_back_captured;  /* vidcs.c : fond relevé à chaque ligne, une valeur par rangée de l'image Saturn */
  if (vk_back_captured > 0 && _Ygl->rheight > 0) {
    for (unsigned y = 0; y < R.out_h && y < 1024; ++y) {
      unsigned row = y * (unsigned)_Ygl->rheight / R.out_h;
      if (row >= (unsigned)vk_back_captured) row = (unsigned)vk_back_captured - 1;
      back[y] = _Ygl->backcolor_buf[row];
    }
  } else
  for (unsigned y = 0; y < R.out_h && y < 1024; ++y)
    back[y] = (varVdp2Regs->BKTAU & 0x8000) ? _Ygl->backcolor_buf[y < 512 ? y : 511] : last;
  /* atlas : lignes utilisées depuis la dernière image */
  unsigned rows = (new_atlas || R.atlas_full) ? YglTM_vdp2->height : R.atlas_rows;
  if (rows > YglTM_vdp2->height) rows = YglTM_vdp2->height;
  memcpy(up + UP_ATLAS, YglTM_vdp2->texture, (size_t)YglTM_vdp2->width * rows * 4);

  if (new_atlas) {
    kvk_image_barrier(cmd, R.atlas.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0,
                      VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  }
  if (rows > 0) upload_image(cmd, buf, UP_ATLAS, &R.atlas, rows);
  R.atlas_rows = 0;
  R.atlas_full = 0;
  upload_image(cmd, buf, UP_REG, &R.reg, 512);
  upload_image(cmd, buf, UP_WIN0, &R.win[0], 1);
  upload_image(cmd, buf, UP_WIN1, &R.win[1], 1);
  upload_image(cmd, buf, UP_CRAM, &R.cram, cram_rows);
  upload_image(cmd, buf, UP_CMAP, &R.cmap, 1);
  upload_image(cmd, buf, UP_PERLINE, &R.perline, 8);
  upload_image(cmd, buf, UP_LNCL, &R.lncl, 1);
  /* l'image de fond est neuve après un changement de taille : pas d'état connu */
  kvk_image_barrier(cmd, R.back.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  VkBufferImageCopy region = {0};
  region.bufferOffset = UP_BACK;
  region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  region.imageSubresource.layerCount = 1;
  region.imageExtent.width = 1;
  region.imageExtent.height = R.back.height;
  region.imageExtent.depth = 1;
  vkCmdCopyBufferToImage(cmd, buf, R.back.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
  kvk_image_barrier(cmd, R.back.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
}

/* DrawVDP2Screen : trace les quadrilatères d'un plan dans sa cible. Renvoie 1 si
   quelque chose a été tracé (sinon la cible n'est même pas effacée, comme en
   OpenGL, et le plan n'entre pas dans la composition). */
static int draw_screen(VkCommandBuffer cmd, KvkFrame* fr, int id, size_t* voff) {
  /* RBG : les quadrilatères lisent l'image calculée par rbg_compute (interuput_texture). */
  YglLevel* level = &_Ygl->vdp2levels[id];
  int ret = 0;
  if (level->prgcurrent == 0) return 0;
  int any = 0;
  for (int j = 0; j < level->prgcurrent + 1 && j < level->prgcount; ++j)
    if (level->prg[j].currentQuad != 0) any = 1;
  if (any) {
    VkClearValue clear = {{{0.0f, 0.0f, 0.0f, 0.0f}}};
    VkRenderPassBeginInfo rbi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rbi.renderPass = R.layer_pass;
    rbi.framebuffer = R.layer_fb[id];
    const unsigned tw = R.layer[id].width, th = R.layer[id].height;
    rbi.renderArea.extent.width = tw;
    rbi.renderArea.extent.height = th;
    rbi.clearValueCount = 1;
    rbi.pClearValues = &clear;
    vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    VkViewport vp = {0.0f, 0.0f, (float)tw, (float)th, 0.0f, 1.0f};
    VkRect2D sc = {{0, 0}, {tw, th}};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);
    float push[18];
    memcpy(push, &_Ygl->rbgModelView.m[0][0], 16 * sizeof(float));
    push[16] = _Ygl->vdp2hdensity;
    /* Ygl_uniformNormalCram : u_emu_height = rheight / height pour les RBG, 1 sinon */
    push[17] = (id == RBG0 || id == RBG1) ? (float)_Ygl->rheight / (float)_Ygl->height : 1.0f;
    for (int j = 0; j < level->prgcurrent + 1 && j < level->prgcount; ++j) {
      YglProgram* p = &level->prg[j];
      if (p->currentQuad == 0) continue;
      if (p->band_y1 <= p->band_y0) continue;  /* bande vide (rendu par bandes) */
      const size_t pos_bytes = (size_t)p->currentQuad * sizeof(float);
      const size_t tc_bytes = pos_bytes * 2;
      if (*voff + pos_bytes + tc_bytes > fr->vertices.size) break;  /* PROVISOIRE : tampon plein, le reste est perdu */
      memcpy((char*)fr->vertices.mapped + *voff, p->quads, pos_bytes);
      memcpy((char*)fr->vertices.mapped + *voff + pos_bytes, p->textcoords, tc_bytes);
      const int cram = (p->prgid == PG_VDP2_NORMAL_CRAM || p->prgid == PG_VDP2_MOSAIC_CRAM);
      vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, cram ? R.pipe_cram : R.pipe_normal);
      {
        /* rendu par bandes : le programme ne trace que ses lignes */
        VkRect2D bsc = sc;
        if (p->band_y0 != 0 || p->band_y1 != YGL_BAND_ALL) {
          const int lines = yabsys.VBlankLineCount < 270 ? yabsys.VBlankLineCount : 270;
          int y0 = (int)((long)th * p->band_y0 / lines), y1 = (int)((long)th * p->band_y1 / lines);
          if (y0 < 0) y0 = 0;
          if (y1 > (int)th) y1 = (int)th;
          if (y1 < y0) y1 = y0;
          bsc.offset.y = y0;
          bsc.extent.height = (uint32_t)(y1 - y0);
        }
        vkCmdSetScissor(cmd, 0, 1, &bsc);
      }
      VkDescriptorSet set = p->interuput_texture ? fr->rbg_set[(p->interuput_texture - 1) & 1] : R.layer_set;
      vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, R.layer_layout, 0, 1, &set, 0, NULL);
      vkCmdPushConstants(cmd, R.layer_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), push);
      VkBuffer bufs[2] = {fr->vertices.buffer, fr->vertices.buffer};
      VkDeviceSize offs[2] = {*voff, *voff + pos_bytes};
      vkCmdBindVertexBuffers(cmd, 0, 2, bufs, offs);
      vkCmdDraw(cmd, (uint32_t)(p->currentQuad / 2), 1, 0, 0);
      *voff += (pos_bytes + tc_bytes + 255) & ~(size_t)255;
      ret = 1;
    }
    vkCmdEndRenderPass(cmd);
  }
  for (int j = 0; j < level->prgcount; ++j) level->prg[j].currentQuad = 0;
  level->prgcurrent = 0;
  return ret;
}

static void clear_levels(void) {
  for (int i = 0; i < SPRITE; ++i) {
    YglLevel* level = &_Ygl->vdp2levels[i];
    for (int j = 0; j < level->prgcount; ++j) level->prg[j].currentQuad = 0;
    level->prgcurrent = 0;
  }
}

/* Uniformes de YglBlitTexture. */
static void fill_uniforms(KvkBlitUniforms* u, int nb_modes, const int* modescreens, const int* isRGB, const int* isBlur,
                          const int* isPerline, const int* isShadow, const int* lncl, int Win_s, int Win_s_mode, int Win0,
                          int Win0_mode, int Win1, int Win1_mode, int Win_op, const int* use_lncl_off, Vdp2* varVdp2Regs) {
  memset(u, 0, sizeof(*u));
  (void)nb_modes;
  int lncl_val = 0, isRGB_val = 0, isBlur_val = 0, isShadow_val = 0;
  for (int i = 0; i < 7; i++) {
    if (lncl[i] != 0) lncl_val |= 1 << i;
    if (isBlur[i] != 0) isBlur_val |= 1 << i;
    if (isRGB[i] != 0) isRGB_val |= 1 << i;
    if (isShadow[i] != 0) isShadow_val |= 1 << i;
  }
  u->u_emu_height = (float)_Ygl->rheight / (float)_Ygl->height;
  u->u_vdp2_h_density = _Ygl->vdp2hdensity;
  u->u_emu_vdp1_ratio[0] = _Ygl->vdp1ratio * _Ygl->vdp1wdensity / _Ygl->vdp2wdensity * (float)_Ygl->rwidth / (float)_Ygl->width;
  u->u_emu_vdp1_ratio[1] = _Ygl->vdp1ratio * _Ygl->vdp1hdensity / _Ygl->vdp2hdensity * (float)_Ygl->rheight / (float)_Ygl->height;
  u->u_emu_vdp2_width = (float)_Ygl->width / (float)_Ygl->rwidth;
  u->u_vheight = (float)_Ygl->height;
  u->vdp1Ratio[0] = u->vdp1Ratio[1] = _Ygl->vdp1ratio;
  u->ram_mode = Vdp2Internal.ColorMode;
  u->extended_cc = ((varVdp2Regs->CCCTL & 0x8400) == 0x400);
  u->u_lncl = lncl_val;
  u->isRGB = isRGB_val;
  u->isBlur = isBlur_val;
  u->isShadow = isShadow_val;
  for (int i = 0; i < 8; ++i) u->is_perline[i][0] = isPerline[i];
  for (int i = 0; i < 7; ++i) u->mode[i][0] = modescreens[i];
  for (int i = 0; i < 6; ++i) u->is_lncl_off[i][0] = use_lncl_off[i];
  u->use_sp_win = (varVdp2Regs->SPCTL >> 4) & 0x1;
  u->use_trans_shadow = (varVdp2Regs->SDCTL >> 8) & 0x1;
  u->tvSize[0] = (int)(_Ygl->rwidth * _Ygl->vdp1wdensity / _Ygl->vdp2wdensity);
  u->tvSize[1] = (int)(_Ygl->rheight * _Ygl->vdp1hdensity / _Ygl->vdp2hdensity);
  u->win_s = Win_s;
  u->win_s_mode = Win_s_mode;
  u->win0 = Win0;
  u->win0_mode = Win0_mode;
  u->win1 = Win1;
  u->win1_mode = Win1_mode;
  u->win_op = Win_op;
  if (_Ygl->interlace == NORMAL_INTERLACE) u->nbFrame = 2;
  /* entrelacé : la composition ne trace que les rangées de la trame qui vient d'être affichée
     (bit ODD de TVSTAT, mis à VBlankOUT) et rejette celles de parité nbFrame. ODD = 1 : rangées
     paires (MiSTer VDP2.sv, WSCRNY = {SCRNY, ~ODD} ; Mednafen vdp2.cpp, InterlaceField = !Odd).
     Les rangées étaient inversées ; sans conséquence tant que le VDP1 traçait toutes les lignes
     en double densité, visible depuis qu'il ne trace que celles de DIL (VF2 : rangées 2k et
     2k + 1 échangées). */
  else u->nbFrame = (((varVdp2Regs->TVSTAT >> 1) & 0x1) == 0) ? 0 : 1;
  YglMatrix m;
  float mX = 0.0f, mY = 0.0f;
  YglLoadIdentity(&m);
  if (Vdp1Regs->TVMR & 0x02) {
    m.m[0][0] = Vdp1ParaA.deltaX;
    m.m[0][1] = Vdp1ParaA.deltaY;
    m.m[1][0] = Vdp1ParaA.deltaXst;
    m.m[1][1] = Vdp1ParaA.deltaYst;
    mX = Vdp1ParaA.Xst;
    mY = Vdp1ParaA.Yst;
  }
  u->vdp1Shift[0] = mX;
  u->vdp1Shift[1] = mY;
  memcpy(u->rotVdp1, &m.m[0][0], sizeof(u->rotVdp1));
}

/* Fenêtres utilisées par chaque écran, d'après les registres d'une ligne (mêmes règles que
   Vdp2GenerateWindowInfo, vidcs.c). Indices : enBG, SPRITE + 1 pour la fenêtre de calcul. */
static void win_flags(const Vdp2* r, int* w0, int* w0m, int* w1, int* w1m, int* ws, int* wsm, int* wop) {
  const u16 ctl[4] = {r->WCTLA, r->WCTLB, r->WCTLC, r->WCTLD};
  const int ids[8] = {NBG0, NBG1, NBG2, NBG3, RBG0, SPRITE, -1, SPRITE + 1};
  for (int k = 0; k < 8; ++k) {
    const int id = ids[k];
    if (id < 0) continue;
    const u16 c = (u16)(ctl[k >> 1] >> ((k & 1) * 8));
    w0m[id] = c & 1;
    w0[id] = (c >> 1) & 1;
    w1m[id] = (c >> 2) & 1;
    w1[id] = (c >> 3) & 1;
    wsm[id] = (c >> 4) & 1;
    ws[id] = (c >> 5) & 1;
    wop[id] = (c >> 7) & 1;
  }
  w0[RBG1] = w0[NBG0]; w0m[RBG1] = w0m[NBG0]; w1[RBG1] = w1[NBG0]; w1m[RBG1] = w1m[NBG0];
  ws[RBG1] = ws[NBG0]; wsm[RBG1] = wsm[NBG0]; wop[RBG1] = wop[NBG0];
}

/* État de la composition pour les registres d'une ligne : uniformes et programme. */
typedef struct { KvkBlitUniforms u; int prog; } ComposeState;
unsigned long long g_compose_strips, g_compose_frames;
static void compose_state(ComposeState* st, Vdp2* regs, const int* drawScreen, int* prio_layer) {
    int w0[enBGMAX + 1] = {0}, w0m[enBGMAX + 1] = {0}, w1[enBGMAX + 1] = {0}, w1m[enBGMAX + 1] = {0};
    int ws[enBGMAX + 1] = {0}, wsm[enBGMAX + 1] = {0}, wop[enBGMAX + 1] = {0};
    win_flags(regs, w0, w0m, w1, w1m, ws, wsm, wop);
    for (int i = 0; i < 6; ++i) prio_layer[i] = 0;
    const int vdp2screens[] = {RBG0, RBG1, NBG0, NBG1, NBG2, NBG3};
    int lncl[7], lncl_draw[7] = {0};
    int modescreens[7] = {0}, useLineColorOffset[6] = {0}, isRGB[7] = {0}, isBlur[7] = {0}, isPerline[8] = {0},
        isShadow[7] = {0};
    int winS_draw = 0, winS_mode_draw = 0, win0_draw = 0, win0_mode_draw = 0, win1_draw = 0, win1_mode_draw = 0,
        win_op_draw = 0;
    int id = 0;
    lncl[0] = (regs->LNCLEN >> 0) & 0x1;
    lncl[1] = (regs->LNCLEN >> 1) & 0x1;
    lncl[2] = (regs->LNCLEN >> 2) & 0x1;
    lncl[3] = (regs->LNCLEN >> 3) & 0x1;
    lncl[4] = (regs->LNCLEN >> 4) & 0x1;
    lncl[5] = (regs->LNCLEN >> 0) & 0x1;
    lncl[6] = (regs->LNCLEN >> 5) & 0x1;
    for (int j = 0; j < 6; j++) {
      const int s = vdp2screens[j];
      if (drawScreen[s] == 0) continue;
      prio_layer[id] = s + 1;
      if (s == RBG0) useLineColorOffset[id] = _Ygl->useLineColorOffset[0];
      if (s == RBG1) useLineColorOffset[id] = _Ygl->useLineColorOffset[1];
      modescreens[id] = setupBlend(regs, s);
      isRGB[id] = setupColorMode(regs, s);
      isBlur[id] = setupBlur(regs, s);
      isPerline[id] = s;
      isShadow[id] = setupShadow(regs, s);
      lncl_draw[id] = lncl[s];
      winS_draw |= (ws[s] << id);
      winS_mode_draw |= (wsm[s] << id);
      win0_draw |= (w0[s] << id);
      win0_mode_draw |= (w0m[s] << id);
      win1_draw |= (w1[s] << id);
      win1_mode_draw |= (w1m[s] << id);
      win_op_draw |= (wop[s] << id);
      id++;
    }
    isBlur[6] = setupBlur(regs, SPRITE);
    lncl_draw[6] = lncl[6];
    isPerline[6] = 6;
    isPerline[7] = 7;
    for (int i = 6; i < 8; i++) {
      winS_draw |= ws[i] << i;
      winS_mode_draw |= wsm[i] << i;
      win0_draw |= w0[i] << i;
      win0_mode_draw |= w0m[i] << i;
      win1_draw |= w1[i] << i;
      win1_mode_draw |= w1m[i] << i;
      win_op_draw |= wop[i] << i;
    }
    isShadow[6] = setupShadow(regs, SPRITE);
    modescreens[6] = setupBlend(regs, 6);

    fill_uniforms(&st->u, id, modescreens, isRGB, isBlur, isPerline, isShadow, lncl_draw,
                  winS_draw, winS_mode_draw, win0_draw, win0_mode_draw, win1_draw, win1_mode_draw, win_op_draw,
                  useLineColorOffset, regs);
    st->prog = getVDP2ProgIndex(regs, id);
}

/* Mesure (KRONOS_TIMING) : 0 tracé VDP1 en attente, 1 attente de l'image GPU, 2 envoi des
   données par ligne, 3 enregistrement des plans et de la composition. */
unsigned long long g_tm_render_ns[4];
static unsigned long long rnd_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned long long)t.tv_sec * 1000000000ull + t.tv_nsec; }
extern int vk_oracle_actif(void);
extern void vk_oracle_rendre(long numero);
extern void vk_oracle_comparer(const u8* vk, unsigned vw, unsigned vh, long numero);
extern void vk_oracle_bilan(void);
static long g_compose_numero = 0;   /* images composées (rendu oracle) */
void VIDCSRender(Vdp2* varVdp2Regs) {
  unsigned long long rt0 = rnd_now(), rt1 = rt0, rt2 = rt0, rt3 = rt0;
  if (vk_oracle_actif() && g_compose_numero > 0) {
    /* rendu oracle : sortie de l'image précédente, maintenant exécutée par le GPU */
    u8* pix;
    unsigned w, h;
    if (vk_out_lire(&pix, &w, &h)) {
      vk_oracle_comparer(pix, w, h, g_compose_numero);
      free(pix);
    }
  }
  if (!R.ready || !g_vk.iface || YglTM_vdp2 == NULL) {
    clear_levels();
    return;
  }
  VIDCSGenFrameBuffer();
  const unsigned lw = (unsigned)_Ygl->rwidth, lh = (unsigned)_Ygl->rheight;
  const unsigned ow = (unsigned)_Ygl->width, oh = (unsigned)_Ygl->height;
  if (!lw || !lh || !ow || !oh || !ensure_targets(lw, lh, ow, oh)) {
    clear_levels();
    return;
  }
  const int new_atlas = !R.atlas.image || R.atlas.width != YglTM_vdp2->width || R.atlas.height != YglTM_vdp2->height;
  if (!ensure_atlas(YglTM_vdp2)) {
    clear_levels();
    return;
  }

  /* Le tracé VDP1 en attente part avant la composition, qui le lit. */
  vk_vdp1_sync();
  vk1_flush(0);
  if (vk_oracle_actif()) vk_oracle_rendre(g_compose_numero + 1);
  rt1 = rnd_now();
  g_vk.iface->wait_sync_index(g_vk.iface->handle);
  rt2 = rnd_now();
  KvkFrame* fr = &R.frame[g_vk.iface->get_sync_index(g_vk.iface->handle) % R.nframes];
  VkCommandBuffer cmd = fr->cmd;
  vkResetCommandBuffer(cmd, 0);
  VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cmd, &bi);
  static KvkGpuTimer frame_timer[KVK_MAX_FRAMES];
  kvk_timer_begin(&frame_timer[fr - R.frame], cmd, 0);
  {
    /* écritures du VDP1 (calcul, transferts) visibles de la composition */
    VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
  }

  if (R.out_fresh && disp_restore(cmd)) {
    R.out_fresh = 0;
  } else if (R.out_fresh) {
    /* première image après création : partir du noir */
    kvk_image_barrier(cmd, R.out.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                      VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkClearColorValue black = {{0.0f, 0.0f, 0.0f, 1.0f}};
    VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(cmd, R.out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
    kvk_image_barrier(cmd, R.out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                      VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                      VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    R.out_fresh = 0;
  } else {
    /* La sortie garde son contenu d'une image à l'autre (les points écartés par
       nbFrame en mode entrelacé restent ceux de l'image précédente). */
    kvk_image_barrier(cmd, R.out.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                      VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                      VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
  }

  int composed = 0;
  /* composition exacte : aussi affichage coupé (le fond si BDCLMD, MiSTer et Mednafen ; l'ancienne rendait du noir) */
  if ((varVdp2Regs->TVMD & 0x8000) != 0 || vk_compo_exacte()) {
    upload_frame(cmd, fr, varVdp2Regs, new_atlas);
    rt3 = rnd_now();

    for (int k = 0; k < 2; ++k)
      write_image_desc_layout(fr->rbg_set[k], 0, vkrbg_view(k) ? vkrbg_view(k) : R.dummy.view,
                              vkrbg_view(k) ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    int drawScreen[enBGMAX] = {0};
    size_t voff = 0;
    /* Plans NBG calculés par le GPU, ligne par ligne (vk_nbg.c) ; sinon -1 : quadrilatères
       préparés par le processeur. */
    int nbg_mask = -1;
    if (vknbg_active()) {
      VkNbgTargets nt = {{R.layer[NBG0].view, R.layer[NBG1].view, R.layer[NBG2].view, R.layer[NBG3].view},
                         R.layer[NBG0].width, R.layer[NBG0].height, R.layer_gen, R.cram.view, R.cmap.view, R.sampler,
                         {R.layer[RBG0].view, R.layer[RBG1].view}, R.layer[RBG0].width, R.layer[RBG0].height};
      nbg_mask = vknbg_render(cmd, (unsigned)(fr - R.frame), R.nframes, &nt);
      if (nbg_mask >= 0 && vknbg_rbg_active()) {
        /* couleur de ligne tirée des coefficients (KTCTL, KLCE) : 1 = RBG0, 2 = RBG1 */
        const Vdp2* r1 = &Vdp2Lines[1];
        _Ygl->useLineColorOffset[0] = (r1->KTCTL & 0x1010) ? (int)_Ygl->linecolorcoef_tex[0] : 0;
        _Ygl->useLineColorOffset[1] = (r1->KTCTL & 0x1010) ? (int)_Ygl->linecolorcoef_tex[1] : 0;
      }
    }
    for (int i = 0; i < SPRITE; i++) {
      if (nbg_mask >= 0 && (i <= NBG3 || vknbg_rbg_active())) {
        drawScreen[i] = (nbg_mask >> i) & 1;
        YglLevel* lv = &_Ygl->vdp2levels[i];
        for (int j = 0; j < lv->prgcount; ++j) lv->prg[j].currentQuad = 0;
        lv->prgcurrent = 0;
      } else
        drawScreen[i] = draw_screen(cmd, fr, i, &voff);
      if ((Vdp2External.disptoggle & (1 << i)) == 0) drawScreen[i] = 0;
    }

    /* Composition par bandes de lignes : l'état de la composition (calcul de couleur,
       fenêtres, formats, priorités des sprites...) est calculé avec les registres de chaque
       ligne ; les lignes voisines au même état forment une bande, tracée d'un coup. */
    int prio_layer[6] = {0};
    static ComposeState cst[KVK_STRIPS];
    int cstart[KVK_STRIPS + 1];
    int ncs = 0;
    {
      int nl = yabsys.VBlankLineCount < 270 ? yabsys.VBlankLineCount : 270;
      static int strips_on = -1;
      if (strips_on < 0) { const char* e = getenv("KRONOS_VDP2_COMPOSE"); strips_on = !(e && !strcmp(e, "image")); }
      /* rangée r de l'image : registres de la ligne r + 1 de l'émulation (voir vk_nbg.c) */
      nl = nl > 1 ? nl - 1 : 1;
      if (!strips_on) nl = 1;
      ComposeState tmp;
      for (int line = 0; line < nl; ++line) {
        Vdp2* lr = strips_on ? &Vdp2Lines[line + 1 < yabsys.VBlankLineCount ? line + 1 : line] : varVdp2Regs;
        if (line > 0 && vk_regs_same(lr, lr - 1)) continue;
        compose_state(&tmp, lr, drawScreen, prio_layer);
        if (ncs > 0 && tmp.prog == cst[ncs - 1].prog && !memcmp(&tmp.u, &cst[ncs - 1].u, sizeof(tmp.u))) continue;
        if (ncs == KVK_STRIPS) break;  /* garde-fou : la dernière bande va jusqu'en bas */
        cst[ncs] = tmp;
        cstart[ncs++] = line;
      }
      cstart[ncs] = nl;
      g_compose_strips += (unsigned)ncs;
      g_compose_frames++;
    }
    for (int i = 0; i < 6; ++i)
      write_image_desc(fr->comp_set, (uint32_t)(1 + i), prio_layer[i] ? R.layer[prio_layer[i] - 1].view : R.dummy.view);
    {
      /* coefficients de couleur de ligne des RBG (YglBlitTexture : 1 = RBG0, 2 = RBG1) */
      int use0 = 0, use1 = 0;
      for (int k = 0; k < 2; ++k) {
        const int lo = drawScreen[k ? RBG1 : RBG0] ? (int)_Ygl->useLineColorOffset[k] : 0;
        if (lo && lo == (int)_Ygl->linecolorcoef_tex[0]) use0 = 1;
        if (lo && lo == (int)_Ygl->linecolorcoef_tex[1]) use1 = 1;
      }
      if (nbg_mask >= 0 && vknbg_rbg_active()) {
        /* RBG calculés par vk_nbg.c : leurs couleurs de ligne sont ses cibles */
        for (int k = 0; k < 2; ++k) {
          const int used = drawScreen[k ? RBG1 : RBG0] && _Ygl->useLineColorOffset[k] && vknbg_lncl_view(k);
          write_image_desc(fr->comp_set, (uint32_t)(9 + k), used ? vknbg_lncl_view(k) : R.dummy.view);
        }
      } else {
      write_image_desc_layout(fr->comp_set, 9, use0 && vkrbg_lncl_view(0) ? vkrbg_lncl_view(0) : R.dummy.view,
                              use0 && vkrbg_lncl_view(0) ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
      write_image_desc_layout(fr->comp_set, 10, use1 && vkrbg_lncl_view(1) ? vkrbg_lncl_view(1) : R.dummy.view,
                              use1 && vkrbg_lncl_view(1) ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
      }
    }
    if (vk1_ready()) {
      write_image_desc_layout(fr->comp_set, 11, vk1_fb_view(_Ygl->readframe), VK_IMAGE_LAYOUT_GENERAL);
      write_image_desc_layout(fr->comp_set, 12, vk1_mesh_view(_Ygl->readframe), VK_IMAGE_LAYOUT_GENERAL);
    }

    if (vk_compo_exacte() && nbg_mask >= 0 && vknbg_rbg_active() && ncs > 0) {
      /* composition exacte (vk_compose_exacte.inc) : une passe, registres de chaque rangée */
      int on = 0;
      for (int i = 0; i < 6; ++i) if (drawScreen[i]) on |= 1 << i;
      if (Vdp2External.disptoggle & (1 << SPRITE)) on |= 0x40;
      const VkImageView l6[6] = {R.layer[NBG0].view, R.layer[NBG1].view, R.layer[NBG2].view, R.layer[NBG3].view,
                                 R.layer[RBG0].view, R.layer[RBG1].view};
      composed = cx_render(cmd, (unsigned)(fr - R.frame), ow, oh, on, l6, vknbg_lncl_view(0),
                           vk1_ready() ? vk1_fb_view(_Ygl->readframe) : VK_NULL_HANDLE, &cst[0].u);
    } else {
      const int nl = cstart[ncs];
      int began = 0;
      for (int k = 0; k < ncs; ++k) {
        VkPipeline pipe = compose_pipeline(cst[k].prog);
        if (!pipe) continue;
        memcpy((char*)fr->ubo.mapped + (size_t)k * KVK_UBO_SLOT, &cst[k].u, sizeof(KvkBlitUniforms));
        if (!began) {
          VkRenderPassBeginInfo rbi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
          rbi.renderPass = R.out_pass;
          rbi.framebuffer = R.out_fb;
          rbi.renderArea.extent.width = ow;
          rbi.renderArea.extent.height = oh;
          vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
          VkViewport vp = {0.0f, 0.0f, (float)ow, (float)oh, 0.0f, 1.0f};
          vkCmdSetViewport(cmd, 0, 1, &vp);
          began = 1;
        }
        /* lignes de la bande dans l'image de sortie (toute l'image s'il n'y en a qu'une) */
        int y0 = (int)((long)oh * cstart[k] / nl), y1 = (k + 1 == ncs) ? (int)oh : (int)((long)oh * cstart[k + 1] / nl);
        if (k == 0) y0 = 0;
        if (y1 <= y0) continue;
        VkRect2D sc = {{0, y0}, {ow, (uint32_t)(y1 - y0)}};
        vkCmdSetScissor(cmd, 0, 1, &sc);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        const uint32_t dyn = (uint32_t)k * KVK_UBO_SLOT;
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, R.comp_layout, 0, 1, &fr->comp_set, 1, &dyn);
        vkCmdDraw(cmd, 4, 1, 0, 0);
        composed = 1;
      }
      if (began) vkCmdEndRenderPass(cmd);
    }
  } else {
    clear_levels();
  }
  if (!composed) {
    /* Écran éteint (ou composition impossible) : image noire, comme le tampon
       OpenGL effacé. */
    kvk_image_barrier(cmd, R.out.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                      VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkClearColorValue black = {{0.0f, 0.0f, 0.0f, 1.0f}};
    VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(cmd, R.out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
    kvk_image_barrier(cmd, R.out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                      VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  }
  /* Sortie (YglBlitFramebuffer) : agrandissement hq4x / xBRZ éventuel, puis filtre. */
  {
    static int last_aa = -1, last_up = -1;
    if (getenv("KRONOS_VK_TRACE") && (last_aa != (int)_Ygl->aamode || last_up != (int)_Ygl->upmode))
      YuiMsg("[vulkan] sortie : filtre %d, agrandissement %d\n", (int)_Ygl->aamode, (int)_Ygl->upmode);
    last_aa = (int)_Ygl->aamode;
    last_up = (int)_Ygl->upmode;
  }
  KvkImage* shown = &R.out;
  const int upmode = _Ygl->upmode;
  VkPipeline up = upmode != UP_NONE ? up_pipeline(upmode) : VK_NULL_HANDLE;
  if (up) {
    const int k = up_scale_of(upmode);
    const unsigned uw = (unsigned)(k * _Ygl->rwidth), uh = (unsigned)(k * _Ygl->rheight);
    if (ensure_pass_target(&R.up, &R.up_fb, uw, uh)) {
      write_image_desc(fr->up_set, 0, R.out.view);
      write_image_desc(fr->up_set, 1, R.lut.view);
      /* TextureSize : la composition ; DrawingSize : l'image Saturn (comme OpenGL) */
      const float upc[4] = {(float)ow, (float)oh, (float)_Ygl->rwidth, (float)_Ygl->rheight};
      full_pass(cmd, R.up_fb, uw, uh);
      vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, up);
      vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, R.up_layout, 0, 1, &fr->up_set, 0, NULL);
      vkCmdPushConstants(cmd, R.up_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(upc), upc);
      VkBuffer vb[2] = {R.up_vbo.buffer, R.up_vbo.buffer};
      VkDeviceSize vo[2] = {0, 8 * sizeof(float)};
      vkCmdBindVertexBuffers(cmd, 0, 2, vb, vo);
      vkCmdDraw(cmd, 4, 1, 0, 0);
      vkCmdEndRenderPass(cmd);
      shown = &R.up;
    }
  }
  /* Filtres de désentrelacement seulement en entrelacé, comme OpenGL ; lignes de
     balayage toujours. */
  int aamode = _Ygl->aamode;
  if (_Ygl->interlace == NORMAL_INTERLACE && aamode >= AA_ADAPTATIVE_FILTER && aamode < AA_SCANLINE) aamode = AA_NONE;
  VkPipeline blit = aamode != AA_NONE ? blit_pipeline(aamode) : VK_NULL_HANDLE;
  /* Les lignes de balayage assombrissent une ligne de sortie sur deux : hors
     entrelacé, il faut une sortie deux fois plus grande que l'image (l'ancienne
     interface l'obtenait par la taille de sa fenêtre). */
  unsigned out_k = (aamode == AA_SCANLINE && _Ygl->interlace == NORMAL_INTERLACE) ? 2u : 1u;
  /* Bilinéaire et bicubique lissent l'agrandissement : sans agrandisseur, sortie de
     quatre fois l'image (deux fois si elle a déjà plus de 300 lignes), pour que le
     lissage se voie quelle que soit la mise à l'échelle du frontal. */
  if ((aamode == AA_BILINEAR_FILTER || aamode == AA_BICUBIC_FILTER) && shown != &R.up)
    out_k = shown->height > 300 ? 2u : 4u;
  if (blit && ensure_pass_target(&R.final, &R.final_fb, out_k * shown->width, out_k * shown->height)) {
    const unsigned fw = out_k * shown->width, fh = out_k * shown->height;
    write_image_desc(fr->blit_set, 0, shown->view);
    KvkBlitPush bp;
    bp.fWidth = (float)shown->width;
    bp.fHeight = (float)shown->height;
    bp.lineNumber[0] = (float)shown->height;
    bp.lineNumber[1] = (float)fh;
    bp.decim = 2.0f;
    bp.field = (Vdp2Regs->TVSTAT >> 1) & 0x1;
    bp.scale = (int)_Ygl->vdp1ratio;
    full_pass(cmd, R.final_fb, fw, fh);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, blit);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, R.blit_layout, 0, 1, &fr->blit_set, 0, NULL);
    vkCmdPushConstants(cmd, R.blit_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(bp), &bp);
    vkCmdDraw(cmd, 4, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
    shown = &R.final;
  }
  R.shown_w = shown->width;
  R.shown_h = shown->height;
  g_compose_numero++;
  kvk_timer_end(&frame_timer[fr - R.frame], cmd);
  vkEndCommandBuffer(cmd);

  struct retro_vulkan_image img;
  img.image_view = shown->view;
  img.image_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  img.create_info = shown->view_info;
  g_vk.iface->set_image(g_vk.iface->handle, &img, 0, NULL, VK_QUEUE_FAMILY_IGNORED);
  g_vk.iface->set_command_buffers(g_vk.iface->handle, 1, &cmd);
  YuiSwapBuffers();
  {
    const unsigned long long rt4 = rnd_now();
    if (rt3 < rt2) rt3 = rt2;
    g_tm_render_ns[0] += rt1 - rt0;
    g_tm_render_ns[1] += rt2 - rt1;
    g_tm_render_ns[2] += rt3 - rt2;
    g_tm_render_ns[3] += rt4 - rt3;
  }
}

/* ------------------------------------------------------------------------- */
/* VDP1 : tampons d'image (yglcs.c, commongl.c) ; le tracé est dans vk_vdp1.c */
/* ------------------------------------------------------------------------- */

static u32 g_vdp1_write[2][512 * 256];   /* tampon écrit par le processeur (vdp1AccessTex) */
static unsigned g_vdp1_w, g_vdp1_h;

/* vdp1_compute_init quand la taille du tampon VDP1 change. */
static void vdp1_ensure(void) {
  vk_vdp1_sync();  /* tracé VDP1 du fil VDP1 terminé */
  if (!R.ready) return;
  if (vk1_ready() && g_vdp1_w == (unsigned)_Ygl->vdp1width && g_vdp1_h == (unsigned)_Ygl->vdp1height) return;
  vdp1_compute_init(_Ygl->vdp1width, _Ygl->vdp1height, _Ygl->vdp1ratio > 0.0f ? _Ygl->vdp1ratio : 1.0f);
  g_vdp1_w = (unsigned)_Ygl->vdp1width;
  g_vdp1_h = (unsigned)_Ygl->vdp1height;
  _Ygl->vdp1fb_read_buf[0] = _Ygl->vdp1fb_read_buf[1] = NULL;
}

GLuint GetCSVDP1fb(int id) { return (GLuint)(id == 0 ? get_vdp1_tex(_Ygl->readframe) : get_vdp1_mesh(_Ygl->readframe)); }

/* Même logique que yglcs.c. */
extern void vk_oracle_v1_effacer(int id);
int VIDCSEraseWriteVdp1(int id) {
  vk_vdp1_sync();  /* tracé VDP1 du fil VDP1 terminé */
  vk_oracle_v1_effacer(id);  /* rendu oracle, mode B (sans effet sinon) */
  float col[4] = {0.0f};
  if (!vk1_ready()) return 0;
  _Ygl->vdp1_stencil_mode = 0;
  u16 color = Vdp1Regs->EWDR;
  int limits[4] = {0};
  Vdp1EraseLimits(limits);  /* manuel VDP1 corrigé 4.4 : zone, ou un point si X1 >= X3 ou Y1 > Y3 */
  col[0] = (color & 0xFF) / 255.0f;
  col[1] = ((color >> 8) & 0xFF) / 255.0f;
  vdp1_clear(id, col, limits);
  return ((limits[2] - limits[0]) * (limits[3] - limits[1])) >> (Vdp1Regs->TVMR & 0x1);
}

void VIDCSFinsihDraw(void) {}
void VIDCSRenderVDP1(void) {}

void VIDCSFrameChangeVdp1(void) {
  vk_vdp1_sync();  /* tracé VDP1 du fil VDP1 terminé */
  u32 current_drawframe = 0;
  if (_Ygl->shallVdp1Erase[_Ygl->readframe] != 0) {
    _Ygl->shallVdp1Erase[_Ygl->readframe] = 0;
    VIDCSEraseWriteVdp1(_Ygl->readframe);
    clearVDP1Framebuffer(_Ygl->readframe);
  }
  VIDCSRenderVDP1();
  current_drawframe = _Ygl->drawframe;
  _Ygl->drawframe = _Ygl->readframe;
  _Ygl->readframe = current_drawframe;
  _Ygl->vdp1fb_read_buf[_Ygl->drawframe] = NULL;
}


/* --- Tampon VDP1 vu par l'émulation (renderer.c), logique de commongl.c --- */

static u32* vdp1_framebuffer(int frame) {
  vk_vdp1_sync();  /* tracé VDP1 du fil VDP1 terminé */
  if (_Ygl->shallVdp1Erase[frame] != 0) {
    _Ygl->shallVdp1Erase[frame] = 0;
    VIDCSEraseWriteVdp1(frame);
    clearVDP1Framebuffer(frame);
  }
  if (_Ygl->vdp1fb_read_buf[frame] == NULL) {
    vdp1_ensure();
    _Ygl->vdp1fb_read_buf[frame] = vdp1_read(frame);
  }
  return _Ygl->vdp1fb_read_buf[frame];
}

u32* getVDP1ReadFramebuffer(void) { return vdp1_framebuffer(_Ygl->drawframe); }

u32* getVDP1WriteFramebuffer(int frame) {
  vk_vdp1_sync();  /* tracé VDP1 du fil VDP1 terminé */
  if (_Ygl->vdp1fb_write_buf[frame] == NULL) {
    vdp1_ensure();
    _Ygl->vdp1fb_write_buf[frame] = g_vdp1_write[frame & 1];
  }
  return _Ygl->vdp1fb_write_buf[frame];
}

void syncVdp1FBBuffer(u32 addr) {
  vk_vdp1_sync();  /* tracé VDP1 du fil VDP1 terminé */
  if (_Ygl->vdp1fb_read_buf[_Ygl->drawframe] != NULL && _Ygl->vdp1fb_write_buf[_Ygl->drawframe] != NULL)
    _Ygl->vdp1fb_read_buf[_Ygl->drawframe][addr] = _Ygl->vdp1fb_write_buf[_Ygl->drawframe][addr];
}

void updateVdp1DrawingFBMem(int frame) {
  vk_vdp1_sync();  /* tracé VDP1 du fil VDP1 terminé */
  if (_Ygl->vdp1fb_write_buf[frame] != NULL) {
    vk1_upload_access(frame, g_vdp1_write[frame & 1]);
    _Ygl->vdp1fb_write_buf[frame] = NULL;
  }
}

void clearVDP1Framebuffer(int frame) {
  vk_vdp1_sync();  /* tracé VDP1 du fil VDP1 terminé */
  _Ygl->vdp1fb_read_buf[frame] = NULL;
  if (_Ygl->FBDirty[frame] != 0) {
    u32* buf = getVDP1WriteFramebuffer(frame);
    memset(buf, 0, 512 * 256 * 4);
    updateVdp1DrawingFBMem(frame);
    _Ygl->FBDirty[frame] = 0;
  }
}

/* Sauvegarde d'état (vdp1.c, Vdp1StateSync) : contenu d'un tampon d'image VDP1 tel que le
   voit la machine, en pixels de 16 bits. Lecture sans effet : ni effacement en attente
   exécuté, ni copie de relecture retenue ; les écritures du processeur pas encore envoyées
   au rendu sont fusionnées. Écriture : les pixels passent par le chemin des écritures du
   processeur (texture d'accès puis passe de copie), sur le tampon voulu.
   Limite : la couche de maillage amélioré n'est pas relue. */
void VIDCSStateVdp1FB(int frame, u16 *pix, int loading) {
  int i;
  frame &= 1;
  vk_vdp1_sync();
  vdp1_ensure();
  if (!loading) {
    const u32 *src = _Ygl->vdp1fb_read_buf[frame];   /* copie tenue à jour des écritures */
    const u32 *wr = _Ygl->vdp1fb_write_buf[frame];
    if (src != NULL) wr = NULL;
    else src = vdp1_read(frame);
    for (i = 0; i < 0x20000; i++) {
      u32 v = T1ReadLong((u8 *)src, i * 4);
      if (wr != NULL && (wr[i] & 0xFF000000u) != 0) v = wr[i];
      pix[i] = (u16)v;
    }
    return;
  }
  {
    const int draw = _Ygl->drawframe;
    u32 *buf;
    _Ygl->drawframe = frame;
    _Ygl->vdp1fb_read_buf[frame] = NULL;
    buf = getVDP1WriteFramebuffer(frame);
    for (i = 0; i < 0x20000; i++) buf[i] = (u32)pix[i] | 0xFF000000u;
    updateVdp1DrawingFBMem(frame);
    if (VIDCore->Vdp1FBDraw) VIDCore->Vdp1FBDraw();
    _Ygl->FBDirty[frame] = 1;
    clearVDP1Framebuffer(frame);   /* texture d'accès remise à vide */
    _Ygl->vdp1fb_read_buf[frame] = NULL;
    _Ygl->drawframe = draw;
  }
}

/* Textures brutes du VDP1 (vk_vdp1.c) : lecture, et écriture différée après la mise en
   place de la résolution au chargement (VIDCSStateVdp2Loaded). */
extern u8* vk1_state_read(int frame, int kind, unsigned* w, unsigned* h);
extern int vk1_state_write(int frame, int kind, const u8* data, unsigned w, unsigned h);
static struct { u8* data; unsigned w, h; } vdp1_raw_pending[2][2];

u8* VIDCSStateVdp1RawRead(int frame, int kind, unsigned* w, unsigned* h) {
  vk_vdp1_sync();
  vdp1_ensure();
  return vk1_state_read(frame, kind, w, h);
}

void VIDCSStateVdp1RawPending(int frame, int kind, u8* data, unsigned w, unsigned h) {
  free(vdp1_raw_pending[frame & 1][kind & 1].data);
  vdp1_raw_pending[frame & 1][kind & 1].data = data;
  vdp1_raw_pending[frame & 1][kind & 1].w = w;
  vdp1_raw_pending[frame & 1][kind & 1].h = h;
}

void VIDCSStateVdp1RawApply(void) {
  int j, k, any = 0;
  for (j = 0; j < 2; j++)
    for (k = 0; k < 2; k++) any |= vdp1_raw_pending[j][k].data != NULL;
  if (!any) return;
  VIDCSGenFrameBuffer();  /* recréation due au changement de résolution : avant, pas après */
  vdp1_ensure();
  for (j = 0; j < 2; j++)
    for (k = 0; k < 2; k++) {
      if (vdp1_raw_pending[j][k].data == NULL) continue;
      if (!vk1_state_write(j, k, vdp1_raw_pending[j][k].data, vdp1_raw_pending[j][k].w, vdp1_raw_pending[j][k].h))
        YuiMsg("Sauvegarde d'état : textures du VDP1 en %ux%u, ici %dx%d : tampon de 16 bits seul\n",
               vdp1_raw_pending[j][k].w, vdp1_raw_pending[j][k].h, _Ygl->vdp1width, _Ygl->vdp1height);
      free(vdp1_raw_pending[j][k].data);
      vdp1_raw_pending[j][k].data = NULL;
    }
  _Ygl->vdp1fb_read_buf[0] = _Ygl->vdp1fb_read_buf[1] = NULL;
}

void YglGenerate(void) {
  g_vdp1_w = g_vdp1_h = 0;
  _Ygl->vdp1fb_write_buf[0] = _Ygl->vdp1fb_write_buf[1] = NULL;
  vdp1_ensure();
}
