/*  Socle de rendu Vulkan pour la seconde compilation de vidcs.c (vidcs_vk.c).

    Implémente, avec les mêmes noms que commongl.c / yglcs.c / vdp1_compute.c
    (renommés en vk_* par vk_rename.h), ce dont le tracé des plans a besoin :
    atlas de textures en mémoire processeur, tampons par ligne, niveaux de
    quadrilatères, puis le rendu final d'une image.

    État du portage (voir docs/modernisation/VULKAN.md) :
    - plans NBG tracés en Vulkan avec les mêmes quadrilatères et la même logique
      de couleur (directe ou par la CRAM et sa table de lignes) que les shaders
      OpenGL PG_VDP2_NORMAL et PG_VDP2_NORMAL_CRAM ;
    - composition PROVISOIRE : plus haute priorité visible, sans calcul de
      couleur, fenêtres, couleur de ligne ni sprites (le shader de composition
      d'ogl_shader.c reste à porter) ;
    - VDP1 et RBG : pas encore tracés.
*/
#include "vk_rename.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "vk_core.h"
#include "ygl.h"
#include "ygl_backend.h"
#include "yui.h"
#include "vdp2.h"
#include "threads.h"
#include "vidcs.h"

extern Ygl* _Ygl;
extern int GlWidth, GlHeight;
extern int WaitVdp2Async(int sync);
/* Fonctions processeur de commongl.c / yglcache.c, communes aux deux rendus. */
extern void initLevels(YglLevel** levels, int size);
extern void YglTMReset(YglTextureManager* tm);
extern void YglCacheReset(YglTextureManager* tm);
extern void YglLoadIdentity(YglMatrix* result);
extern void YglOrtho(YglMatrix* result, float left, float right, float bottom, float top, float nearZ, float farZ);

YglTextureManager* YglTM_vdp2 = NULL;

/* ------------------------------------------------------------------------- */
/* Objets Vulkan du rendu                                                     */
/* ------------------------------------------------------------------------- */

typedef struct {
  VkBuffer buffer;
  VkDeviceMemory memory;
  void* mapped;
  VkDeviceSize size;
} KvkBuffer;

static struct {
  int ready;
  VkCommandBuffer cmd;
  /* atlas */
  KvkImage atlas;
  KvkBuffer atlas_staging;
  unsigned atlas_rows;      /* lignes de l'atlas à transférer à la prochaine image */
  /* données par image */
  KvkBuffer vertices;       /* positions puis coordonnées de texture */
  KvkBuffer cram;           /* CRAM par ligne : 2048 x 512 entrées */
  KvkBuffer colormap;       /* ligne de CRAM à utiliser pour chaque ligne d'écran */
  /* plans */
  KvkImage layer[4];        /* NBG0..NBG3 */
  int layer_drawn[4];
  VkRenderPass render_pass;
  VkFramebuffer fb[4];
  unsigned layer_w, layer_h;
  /* tracé des plans */
  VkDescriptorSetLayout draw_set_layout;
  VkPipelineLayout draw_layout;
  VkPipeline pipe_normal, pipe_cram;
  VkDescriptorPool pool;
  VkDescriptorSet draw_set;
  VkSampler sampler;
  /* composition */
  VkDescriptorSetLayout comp_set_layout;
  VkPipelineLayout comp_layout;
  VkPipeline pipe_comp;
  VkDescriptorSet comp_set;
  KvkImage out;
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

/* Tracé d'un plan : même transformation et même lecture de l'atlas qu'en OpenGL. */
static const char* kLayerVert =
    "#version 450\n"
    "layout(location = 0) in vec2 a_position;\n"
    "layout(location = 1) in vec4 a_texcoord;\n"
    "layout(location = 0) out vec4 v_texcoord;\n"
    "layout(push_constant) uniform Push { mat4 mvp; float hratio; } pc;\n"
    "void main() {\n"
    "  gl_Position = vec4(a_position, 0.0, 1.0) * pc.mvp;\n"
    "  gl_Position.y = -gl_Position.y;  /* repère Vulkan : ligne 0 en haut */\n"
    "  v_texcoord = a_texcoord;\n"
    "}\n";

static const char* kLayerNormalFrag =
    "#version 450\n"
    "layout(location = 0) in vec4 v_texcoord;\n"
    "layout(location = 0) out vec4 fragColor;\n"
    "layout(set = 0, binding = 0) uniform sampler2D s_texture;\n"
    "void main() { fragColor = texelFetch(s_texture, ivec2(v_texcoord.xy), 0); }\n";

static const char* kLayerCramFrag =
    "#version 450\n"
    "layout(location = 0) in vec4 v_texcoord;\n"
    "layout(location = 0) out vec4 fragColor;\n"
    "layout(set = 0, binding = 0) uniform sampler2D s_texture;\n"
    "layout(set = 0, binding = 1, std430) readonly buffer Cram { uint cram[]; };\n"
    "layout(set = 0, binding = 2, std430) readonly buffer ColorMap { int colormap[]; };\n"
    "layout(push_constant) uniform Push { mat4 mvp; float hratio; } pc;\n"
    "void main() {\n"
    "  vec4 txindex = texelFetch(s_texture, ivec2(v_texcoord.xy), 0);\n"
    "  if (txindex.a == 0.0) discard;\n"
    "  int msb = int(txindex.b * 255.0) & 0x1;\n"
    "  int tx = int(txindex.g * 255.0) << 8 | int(txindex.r * 255.0);\n"
    "  int line = int(gl_FragCoord.y / pc.hratio);\n"
    "  int ty = colormap[clamp(line, 0, 511)] & 0xFFFF;\n"
    "  uint c = cram[clamp(ty, 0, 511) * 2048 + clamp(tx, 0, 2047)];\n"
    "  vec4 col = unpackUnorm4x8(c);\n"
    "  int blue = int(col.b * 255.0) & 0xFE;\n"
    "  col.b = float(blue | msb) / 255.0;  /* bit de poids faible du bleu : calcul spécial */\n"
    "  col.a = txindex.a;\n"
    "  fragColor = col;\n"
    "}\n";

/* Composition PROVISOIRE : pour chaque point, le plan visible de plus haute
   priorité (alpha & 7, codé par VDP2COLOR) ; à priorité égale NBG0 > NBG1 > ...
   Sinon la couleur de fond. */
static const char* kComposite =
    "#version 450\n"
    "layout(local_size_x = 8, local_size_y = 8) in;\n"
    "layout(set = 0, binding = 0) uniform sampler2D layers[4];\n"
    "layout(set = 0, binding = 1, rgba8) uniform writeonly image2D outImage;\n"
    "layout(push_constant) uniform Push { vec4 back; ivec4 drawn; } pc;\n"
    "void main() {\n"
    "  ivec2 p = ivec2(gl_GlobalInvocationID.xy);\n"
    "  ivec2 size = imageSize(outImage);\n"
    "  if (p.x >= size.x || p.y >= size.y) return;\n"
    "  vec4 best = vec4(pc.back.rgb, 1.0);\n"
    "  int bestPrio = 0;\n"
    "  for (int i = 0; i < 4; ++i) {\n"
    "    if (pc.drawn[i] == 0) continue;\n"
    "    vec4 c = texelFetch(layers[i], p, 0);\n"
    "    if (c.a == 0.0) continue;\n"
    "    int prio = int(c.a * 255.0) & 0x7;\n"
    "    if (prio > bestPrio) { bestPrio = prio; best = vec4(c.rgb, 1.0); }\n"
    "  }\n"
    "  imageStore(outImage, p, best);\n"
    "}\n";

static VkPipeline make_graphics(const char* frag_src, const char* name) {
  VkShaderModule vs = kvk_compile_glsl(kLayerVert, VK_SHADER_STAGE_VERTEX_BIT, "plan (sommets)");
  VkShaderModule fs = kvk_compile_glsl(frag_src, VK_SHADER_STAGE_FRAGMENT_BIT, name);
  if (!vs || !fs) return VK_NULL_HANDLE;
  VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                           {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
  st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  st[0].module = vs;
  st[0].pName = "main";
  st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  st[1].module = fs;
  st[1].pName = "main";
  VkVertexInputBindingDescription bind[2] = {{0, 2 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX},
                                             {1, 4 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX}};
  VkVertexInputAttributeDescription attr[2] = {{0, 0, VK_FORMAT_R32G32_SFLOAT, 0}, {1, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0}};
  VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  vi.vertexBindingDescriptionCount = 2;
  vi.pVertexBindingDescriptions = bind;
  vi.vertexAttributeDescriptionCount = 2;
  vi.pVertexAttributeDescriptions = attr;
  VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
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
  VkGraphicsPipelineCreateInfo gpi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  gpi.stageCount = 2;
  gpi.pStages = st;
  gpi.pVertexInputState = &vi;
  gpi.pInputAssemblyState = &ia;
  gpi.pViewportState = &vp;
  gpi.pRasterizationState = &rs;
  gpi.pMultisampleState = &ms;
  gpi.pColorBlendState = &cb;
  gpi.pDynamicState = &ds;
  gpi.layout = R.draw_layout;
  gpi.renderPass = R.render_pass;
  VkPipeline p = VK_NULL_HANDLE;
  vkCreateGraphicsPipelines(g_vk.device, VK_NULL_HANDLE, 1, &gpi, NULL, &p);
  vkDestroyShaderModule(g_vk.device, vs, NULL);
  vkDestroyShaderModule(g_vk.device, fs, NULL);
  return p;
}

static void write_image_desc(VkDescriptorSet set, uint32_t binding, uint32_t index, VkDescriptorType type, VkImageView view,
                             VkImageLayout layout) {
  VkDescriptorImageInfo ii = {R.sampler, view, layout};
  VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  w.dstSet = set;
  w.dstBinding = binding;
  w.dstArrayElement = index;
  w.descriptorCount = 1;
  w.descriptorType = type;
  w.pImageInfo = &ii;
  vkUpdateDescriptorSets(g_vk.device, 1, &w, 0, NULL);
}

static void write_buffer_desc(VkDescriptorSet set, uint32_t binding, KvkBuffer* b) {
  VkDescriptorBufferInfo bi = {b->buffer, 0, b->size};
  VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  w.dstSet = set;
  w.dstBinding = binding;
  w.descriptorCount = 1;
  w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  w.pBufferInfo = &bi;
  vkUpdateDescriptorSets(g_vk.device, 1, &w, 0, NULL);
}

/* Cibles des plans et image de sortie, à la taille de l'image Saturn. */
static int ensure_targets(unsigned w, unsigned h) {
  if (R.layer[0].image && R.layer_w == w && R.layer_h == h) return 1;
  vkDeviceWaitIdle(g_vk.device);
  for (int i = 0; i < 4; ++i) {
    if (R.fb[i]) vkDestroyFramebuffer(g_vk.device, R.fb[i], NULL);
    R.fb[i] = VK_NULL_HANDLE;
    kvk_image_destroy(&R.layer[i]);
    if (!kvk_image_create(&R.layer[i], w, h, VK_FORMAT_R8G8B8A8_UNORM,
                          VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT))
      return 0;
    VkFramebufferCreateInfo fci = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fci.renderPass = R.render_pass;
    fci.attachmentCount = 1;
    fci.pAttachments = &R.layer[i].view;
    fci.width = w;
    fci.height = h;
    fci.layers = 1;
    vkCreateFramebuffer(g_vk.device, &fci, NULL, &R.fb[i]);
    write_image_desc(R.comp_set, 0, (uint32_t)i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, R.layer[i].view,
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  }
  kvk_image_destroy(&R.out);
  if (!kvk_image_create(&R.out, w, h, VK_FORMAT_R8G8B8A8_UNORM,
                        VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT))
    return 0;
  write_image_desc(R.comp_set, 1, 0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, R.out.view, VK_IMAGE_LAYOUT_GENERAL);
  R.layer_w = w;
  R.layer_h = h;
  return 1;
}

static int ensure_atlas(YglTextureManager* tm) {
  if (R.atlas.image && R.atlas.width == tm->width && R.atlas.height == tm->height) return 1;
  vkDeviceWaitIdle(g_vk.device);
  kvk_image_destroy(&R.atlas);
  buffer_destroy(&R.atlas_staging);
  if (!kvk_image_create(&R.atlas, tm->width, tm->height, VK_FORMAT_R8G8B8A8_UNORM,
                        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT))
    return 0;
  if (!buffer_create(&R.atlas_staging, (VkDeviceSize)tm->width * tm->height * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) return 0;
  write_image_desc(R.draw_set, 0, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, R.atlas.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  /* L'image vient d'être créée : on la met dans sa disposition de lecture. */
  return 1;
}

static int vk_render_init(void) {
  if (R.ready) return 1;
  if (!g_vk.device) return 0;
  VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  cai.commandPool = g_vk.pool;
  cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cai.commandBufferCount = 1;
  vkAllocateCommandBuffers(g_vk.device, &cai, &R.cmd);
  VkSamplerCreateInfo sci = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sci.magFilter = sci.minFilter = VK_FILTER_NEAREST;
  sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  vkCreateSampler(g_vk.device, &sci, NULL, &R.sampler);
  buffer_create(&R.vertices, 32u << 20, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
  buffer_create(&R.cram, 2048 * 512 * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
  buffer_create(&R.colormap, 512 * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);

  /* Passe de rendu d'un plan : une cible couleur effacée à zéro (transparent). */
  VkAttachmentDescription att = {0};
  att.format = VK_FORMAT_R8G8B8A8_UNORM;
  att.samples = VK_SAMPLE_COUNT_1_BIT;
  att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  att.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription sub = {0};
  sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  sub.colorAttachmentCount = 1;
  sub.pColorAttachments = &ref;
  VkRenderPassCreateInfo rpi = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  rpi.attachmentCount = 1;
  rpi.pAttachments = &att;
  rpi.subpassCount = 1;
  rpi.pSubpasses = &sub;
  vkCreateRenderPass(g_vk.device, &rpi, NULL, &R.render_pass);

  VkDescriptorSetLayoutBinding db[3] = {
      {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
      {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
      {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL}};
  VkDescriptorSetLayoutCreateInfo dli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  dli.bindingCount = 3;
  dli.pBindings = db;
  vkCreateDescriptorSetLayout(g_vk.device, &dli, NULL, &R.draw_set_layout);
  VkPushConstantRange pr = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16 * sizeof(float) + sizeof(float)};
  VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pli.setLayoutCount = 1;
  pli.pSetLayouts = &R.draw_set_layout;
  pli.pushConstantRangeCount = 1;
  pli.pPushConstantRanges = &pr;
  vkCreatePipelineLayout(g_vk.device, &pli, NULL, &R.draw_layout);

  VkDescriptorSetLayoutBinding cbnd[2] = {
      {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4, VK_SHADER_STAGE_COMPUTE_BIT, NULL},
      {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL}};
  dli.bindingCount = 2;
  dli.pBindings = cbnd;
  vkCreateDescriptorSetLayout(g_vk.device, &dli, NULL, &R.comp_set_layout);
  VkPushConstantRange cpr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, 8 * sizeof(float)};
  pli.pSetLayouts = &R.comp_set_layout;
  pli.pPushConstantRanges = &cpr;
  vkCreatePipelineLayout(g_vk.device, &pli, NULL, &R.comp_layout);

  VkDescriptorPoolSize ps[3] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8},
                                {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4},
                                {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 2}};
  VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpi.maxSets = 2;
  dpi.poolSizeCount = 3;
  dpi.pPoolSizes = ps;
  vkCreateDescriptorPool(g_vk.device, &dpi, NULL, &R.pool);
  VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  dai.descriptorPool = R.pool;
  dai.descriptorSetCount = 1;
  dai.pSetLayouts = &R.draw_set_layout;
  vkAllocateDescriptorSets(g_vk.device, &dai, &R.draw_set);
  dai.pSetLayouts = &R.comp_set_layout;
  vkAllocateDescriptorSets(g_vk.device, &dai, &R.comp_set);
  write_buffer_desc(R.draw_set, 1, &R.cram);
  write_buffer_desc(R.draw_set, 2, &R.colormap);

  R.pipe_normal = make_graphics(kLayerNormalFrag, "plan direct");
  R.pipe_cram = make_graphics(kLayerCramFrag, "plan CRAM");
  VkShaderModule cs = kvk_compile_glsl(kComposite, VK_SHADER_STAGE_COMPUTE_BIT, "composition");
  if (!R.pipe_normal || !R.pipe_cram || !cs) return 0;
  VkComputePipelineCreateInfo cpi = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
  cpi.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  cpi.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  cpi.stage.module = cs;
  cpi.stage.pName = "main";
  cpi.layout = R.comp_layout;
  vkCreateComputePipelines(g_vk.device, VK_NULL_HANDLE, 1, &cpi, NULL, &R.pipe_comp);
  vkDestroyShaderModule(g_vk.device, cs, NULL);
  R.ready = 1;
  return 1;
}

static void vk_render_deinit(void) {
  if (!g_vk.device || !R.ready) return;
  vkDeviceWaitIdle(g_vk.device);
  VkDevice d = g_vk.device;
  for (int i = 0; i < 4; ++i) {
    if (R.fb[i]) vkDestroyFramebuffer(d, R.fb[i], NULL);
    kvk_image_destroy(&R.layer[i]);
  }
  kvk_image_destroy(&R.out);
  kvk_image_destroy(&R.atlas);
  buffer_destroy(&R.atlas_staging);
  buffer_destroy(&R.vertices);
  buffer_destroy(&R.cram);
  buffer_destroy(&R.colormap);
  vkDestroyPipeline(d, R.pipe_normal, NULL);
  vkDestroyPipeline(d, R.pipe_cram, NULL);
  vkDestroyPipeline(d, R.pipe_comp, NULL);
  vkDestroyPipelineLayout(d, R.draw_layout, NULL);
  vkDestroyPipelineLayout(d, R.comp_layout, NULL);
  vkDestroyDescriptorSetLayout(d, R.draw_set_layout, NULL);
  vkDestroyDescriptorSetLayout(d, R.comp_set_layout, NULL);
  vkDestroyDescriptorPool(d, R.pool, NULL);
  vkDestroyRenderPass(d, R.render_pass, NULL);
  vkDestroySampler(d, R.sampler, NULL);
  vkFreeCommandBuffers(d, g_vk.pool, 1, &R.cmd);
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
/* Socle : mêmes noms que commongl.c (renommés vk_* par vk_rename.h)          */
/* ------------------------------------------------------------------------- */

int YglInit(int width, int height, unsigned int depth) {
  (void)width;
  (void)height;
  (void)depth;
  g_ygl_backend.tm_realloc = vk_tm_realloc;
  g_ygl_backend.program_change = vk_program_change;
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
  YglTM_vdp2 = YglTMInit(2048, 1024);
  if (!vk_render_init()) {
    YuiMsg("[vulkan] initialisation du rendu impossible\n");
    return -1;
  }
  YuiMsg("[vulkan] rendu VDP2 Vulkan prêt (composition provisoire)\n");
  return 0;
}

void YglDeInit(void) {
  vk_render_deinit();
  if (YglTM_vdp2) YglTMDeInit(&YglTM_vdp2);
}

void YglGenReset(void) {}
void VIDCSSync(void) {}
int VIDCSGenFrameBuffer(void) { return 0; }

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

void YglChangeResolution(int w, int h) {
  /* Même calcul que la version OpenGL, à l'échelle 1 (PROVISOIRE : pas
     d'agrandissement interne en Vulkan pour l'instant). */
  YglLoadIdentity(&_Ygl->rbgModelView);
  if (_Ygl->interlace == DOUBLE_INTERLACE) h *= 2;
  _Ygl->rwidth = w;
  _Ygl->rheight = h;
  _Ygl->width = w;
  _Ygl->height = h;
  _Ygl->vdp1width = (int)(512 * _Ygl->vdp1wdensity);
  _Ygl->vdp1height = (int)(256 * _Ygl->vdp1hdensity);
  if (_Ygl->vdp1ratio != 1.0f) {
    _Ygl->vdp1ratio = 1.0f;
    if (VIDCore && VIDCore->SetupVdp1Scale) VIDCore->SetupVdp1Scale(1);
  }
  _Ygl->widthRatio = 1.0f;
  _Ygl->heightRatio = 1.0f;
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

/* Fin du tracé processeur d'une image : on note ce qu'il faudra transférer. */
void YglTmPush(YglTextureManager* tm) {
  WaitVdp2Async(1);
  YabThreadLock(tm->mtx);
  R.atlas_rows = tm->yMax;
  if (R.atlas_staging.mapped && tm->width == R.atlas.width && tm->height == R.atlas.height)
    memcpy(R.atlas_staging.mapped, tm->texture, (size_t)tm->width * tm->yMax * 4);
  else
    R.atlas_rows = (unsigned)-1;  /* atlas à recréer : tout transférer au rendu */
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
/* Rendu d'une image                                                          */
/* ------------------------------------------------------------------------- */

static void draw_level(VkCommandBuffer cmd, int id, size_t* voff) {
  YglLevel* level = &_Ygl->vdp2levels[id];
  float push[17];
  memcpy(push, &_Ygl->rbgModelView.m[0][0], 16 * sizeof(float));
  push[16] = (float)_Ygl->rheight > 0 ? (float)R.layer_h / (float)_Ygl->rheight : 1.0f;
  for (int j = 0; j < level->prgcurrent + 1 && j < level->prgcount; ++j) {
    YglProgram* p = &level->prg[j];
    if (p->currentQuad == 0) continue;
    const size_t pos_bytes = (size_t)p->currentQuad * sizeof(float);
    const size_t tc_bytes = pos_bytes * 2;
    if (*voff + pos_bytes + tc_bytes > R.vertices.size) break;  /* PROVISOIRE : tampon plein, le reste est perdu */
    memcpy((char*)R.vertices.mapped + *voff, p->quads, pos_bytes);
    memcpy((char*)R.vertices.mapped + *voff + pos_bytes, p->textcoords, tc_bytes);
    const int cram = (p->prgid == PG_VDP2_NORMAL_CRAM || p->prgid == PG_VDP2_MOSAIC_CRAM);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, cram ? R.pipe_cram : R.pipe_normal);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, R.draw_layout, 0, 1, &R.draw_set, 0, NULL);
    vkCmdPushConstants(cmd, R.draw_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), push);
    VkBuffer bufs[2] = {R.vertices.buffer, R.vertices.buffer};
    VkDeviceSize offs[2] = {*voff, *voff + pos_bytes};
    vkCmdBindVertexBuffers(cmd, 0, 2, bufs, offs);
    vkCmdDraw(cmd, (uint32_t)(p->currentQuad / 2), 1, 0, 0);
    *voff += (pos_bytes + tc_bytes + 255) & ~(size_t)255;
  }
}

static void clear_levels(void) {
  for (int i = 0; i < SPRITE; ++i) {
    YglLevel* level = &_Ygl->vdp2levels[i];
    for (int j = 0; j < level->prgcount; ++j) level->prg[j].currentQuad = 0;
    level->prgcurrent = 0;
  }
}

void VIDCSRender(Vdp2* varVdp2Regs) {
  if (!R.ready || !g_vk.iface) {
    clear_levels();
    return;
  }
  const unsigned w = (unsigned)_Ygl->rwidth, h = (unsigned)_Ygl->rheight;
  if (!w || !h || !ensure_targets(w, h)) {
    clear_levels();
    return;
  }
  const int display_on = (varVdp2Regs->TVMD & 0x8000) != 0;
  const int new_atlas = !R.atlas.image || R.atlas.width != YglTM_vdp2->width || R.atlas.height != YglTM_vdp2->height;
  if (!ensure_atlas(YglTM_vdp2)) return;
  if (new_atlas || R.atlas_rows == (unsigned)-1) {
    memcpy(R.atlas_staging.mapped, YglTM_vdp2->texture, (size_t)YglTM_vdp2->width * YglTM_vdp2->height * 4);
    R.atlas_rows = YglTM_vdp2->height;
  }
  /* CRAM par ligne et table de lignes, recopiées à chaque image. */
  YabThreadLock(_Ygl->crammutex);
  memcpy(R.cram.mapped, _Ygl->cram_tex_buf, 2048 * 512 * 4);
  memcpy(R.colormap.mapped, _Ygl->colorRamIndexFull, 512 * 4);
  YabThreadUnLock(_Ygl->crammutex);

  g_vk.iface->wait_sync_index(g_vk.iface->handle);
  VkCommandBuffer cmd = R.cmd;
  vkResetCommandBuffer(cmd, 0);
  VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cmd, &bi);

  /* Atlas : transfert des lignes utilisées. */
  kvk_image_barrier(cmd, R.atlas.image, new_atlas ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  if (R.atlas_rows > 0) {
    VkBufferImageCopy region = {0};
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = R.atlas.width;
    region.imageExtent.height = R.atlas_rows < R.atlas.height ? R.atlas_rows : R.atlas.height;
    region.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(cmd, R.atlas_staging.buffer, R.atlas.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
  }
  kvk_image_barrier(cmd, R.atlas.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);

  /* Plans NBG0..NBG3. */
  size_t voff = 0;
  for (int i = 0; i < 4; ++i) {
    VkClearValue clear = {{{0.0f, 0.0f, 0.0f, 0.0f}}};
    VkRenderPassBeginInfo rbi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rbi.renderPass = R.render_pass;
    rbi.framebuffer = R.fb[i];
    rbi.renderArea.extent.width = w;
    rbi.renderArea.extent.height = h;
    rbi.clearValueCount = 1;
    rbi.pClearValues = &clear;
    vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    VkViewport vp = {0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f};
    VkRect2D sc = {{0, 0}, {w, h}};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);
    R.layer_drawn[i] = display_on && (Vdp2External.disptoggle & (1 << i)) && _Ygl->vdp2levels[i].prgcurrent > 0;
    if (R.layer_drawn[i]) draw_level(cmd, i, &voff);
    vkCmdEndRenderPass(cmd);
  }
  clear_levels();

  /* Composition provisoire. */
  kvk_image_barrier(cmd, R.out.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_SHADER_WRITE_BIT,
                    VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
  struct { float back[4]; int drawn[4]; } cp;
  for (int i = 0; i < 3; ++i) cp.back[i] = display_on ? _Ygl->last_back_color[i] : 0.0f;
  cp.back[3] = 1.0f;
  for (int i = 0; i < 4; ++i) cp.drawn[i] = R.layer_drawn[i];
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.pipe_comp);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.comp_layout, 0, 1, &R.comp_set, 0, NULL);
  vkCmdPushConstants(cmd, R.comp_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(cp), &cp);
  vkCmdDispatch(cmd, (w + 7) / 8, (h + 7) / 8, 1);
  kvk_image_barrier(cmd, R.out.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  vkEndCommandBuffer(cmd);
  R.atlas_rows = 0;

  struct retro_vulkan_image img;
  img.image_view = R.out.view;
  img.image_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  img.create_info = R.out.view_info;
  g_vk.iface->set_image(g_vk.iface->handle, &img, 0, NULL, VK_QUEUE_FAMILY_IGNORED);
  g_vk.iface->set_command_buffers(g_vk.iface->handle, 1, &cmd);
  YuiSwapBuffers();
}

/* ------------------------------------------------------------------------- */
/* VDP1 et RBG : pas encore portés                                           */
/* ------------------------------------------------------------------------- */

static u32 g_vdp1_fb[2][512 * 256];
GLuint GetCSVDP1fb(int id) { (void)id; return 0; }
int VIDCSEraseWriteVdp1(int id) { (void)id; return 0; }
void VIDCSFinsihDraw(void) {}
void VIDCSFrameChangeVdp1(void) {
  _Ygl->drawframe = 1 - _Ygl->drawframe;
  _Ygl->readframe = 1 - _Ygl->readframe;
}
void VIDCSRenderVDP1(void) {}
void startVdp1Render(void) {}
void endVdp1Render(void) {}
void startVdp1RenderUpscale(void) {}
void endVdp1RenderUpscale(void) {}
int vdp1_add(vdp1cmd_struct* cmd, int clipcmd) { (void)cmd; (void)clipcmd; return 0; }
int vdp1_add_upscale(vdp1cmd_struct* cmd, int clipcmd) { (void)cmd; (void)clipcmd; return 0; }
void vdp1_update_banding(void) {}
void vdp1_update_mesh(void) {}
void vdp1_write(void) {}
void RBGGenerator_init(int width, int height) { (void)width; (void)height; }
void RBGGenerator_onFinish(void) {}

/* Tampon VDP1 vu par l'émulation (renderer.c). */
void vk_clearVDP1Framebuffer(int frame) { memset(g_vdp1_fb[frame & 1], 0, sizeof(g_vdp1_fb[0])); }
u32* vk_getVDP1ReadFramebuffer(void) { return g_vdp1_fb[_Ygl->drawframe & 1]; }
u32* vk_getVDP1WriteFramebuffer(int frame) { return g_vdp1_fb[frame & 1]; }
void vk_syncVdp1FBBuffer(u32 addr) { (void)addr; }
void vk_updateVdp1DrawingFBMem(int frame) { (void)frame; }
void vk_YglGenerate(void) {}
