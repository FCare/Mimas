/*  Cœur vidéo Vulkan.

    Étape 1 du portage (docs/modernisation/VULKAN.md) : l'émulation tourne, le
    rendu ne trace encore rien de la Saturn ; chaque image présentée au frontal
    est une mire calculée par un shader compute. Sert à valider la chaîne :
    négociation libretro, volk, compilation GLSL vers SPIR-V, présentation.
*/
#include "vidvk.h"

#include <stdlib.h>
#include <string.h>

#include "vk_core.h"
#include "ygl.h"
#include "yui.h"

/* État partagé avec l'émulation (sys/vdp1, sys/vdp2 lisent _Ygl). PROVISOIRE : le
   Vulkan réutilise la structure du rendu OpenGL sans ses objets OpenGL. */
extern Ygl* _Ygl;

static KvkImage g_out;
static VkCommandBuffer g_cmd;
static VkPipeline g_pipe;
static VkPipelineLayout g_pipe_layout;
static VkDescriptorSetLayout g_set_layout;
static VkDescriptorPool g_desc_pool;
static VkDescriptorSet g_set;
static u32 g_frame;
static u32 g_vdp1_fb[2][512 * 256];

static const char* kTestPattern =
    "#version 450\n"
    "layout(local_size_x = 8, local_size_y = 8) in;\n"
    "layout(rgba8, binding = 0) uniform writeonly image2D outImage;\n"
    "layout(push_constant) uniform Push { uint frame; } pc;\n"
    "void main() {\n"
    "  ivec2 p = ivec2(gl_GlobalInvocationID.xy);\n"
    "  ivec2 size = imageSize(outImage);\n"
    "  if (p.x >= size.x || p.y >= size.y) return;\n"
    "  vec2 uv = vec2(p) / vec2(size);\n"
    "  float t = float(pc.frame) / 60.0;\n"
    "  bool grid = ((p.x / 16) + (p.y / 16)) % 2 == 0;\n"
    "  vec3 c = vec3(uv.x, uv.y, 0.5 + 0.5 * sin(t));\n"
    "  if (grid) c *= 0.8;\n"
    "  if (abs(p.x - int(mod(t * 60.0, float(size.x)))) < 2) c = vec3(1.0);\n"
    "  imageStore(outImage, p, vec4(c, 1.0));\n"
    "}\n";

/* L'image présentée a exactement la taille de l'image Saturn : les frontaux
   (RetroArch compris) l'échantillonnent en entier. */
static void update_descriptor(void) {
  VkDescriptorImageInfo ii = {VK_NULL_HANDLE, g_out.view, VK_IMAGE_LAYOUT_GENERAL};
  VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  w.dstSet = g_set;
  w.descriptorCount = 1;
  w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
  w.pImageInfo = &ii;
  vkUpdateDescriptorSets(g_vk.device, 1, &w, 0, NULL);
}

static int ensure_output(u32 w, u32 h) {
  if (g_out.image && g_out.width == w && g_out.height == h) return 1;
  if (g_out.image) {
    vkDeviceWaitIdle(g_vk.device);
    kvk_image_destroy(&g_out);
  }
  if (!kvk_image_create(&g_out, w, h, VK_FORMAT_R8G8B8A8_UNORM,
                        VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT))
    return 0;
  if (g_set) update_descriptor();
  return 1;
}

static int create_pipeline(void) {
  VkShaderModule cs = kvk_compile_glsl(kTestPattern, VK_SHADER_STAGE_COMPUTE_BIT, "mire");
  if (!cs) return 0;
  VkDescriptorSetLayoutBinding b = {0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL};
  VkDescriptorSetLayoutCreateInfo dli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  dli.bindingCount = 1;
  dli.pBindings = &b;
  vkCreateDescriptorSetLayout(g_vk.device, &dli, NULL, &g_set_layout);
  VkPushConstantRange pr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(u32)};
  VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pli.setLayoutCount = 1;
  pli.pSetLayouts = &g_set_layout;
  pli.pushConstantRangeCount = 1;
  pli.pPushConstantRanges = &pr;
  vkCreatePipelineLayout(g_vk.device, &pli, NULL, &g_pipe_layout);
  VkComputePipelineCreateInfo cpi = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
  cpi.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  cpi.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  cpi.stage.module = cs;
  cpi.stage.pName = "main";
  cpi.layout = g_pipe_layout;
  VkResult r = vkCreateComputePipelines(g_vk.device, VK_NULL_HANDLE, 1, &cpi, NULL, &g_pipe);
  vkDestroyShaderModule(g_vk.device, cs, NULL);
  if (r != VK_SUCCESS) return 0;
  VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1};
  VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpi.maxSets = 1;
  dpi.poolSizeCount = 1;
  dpi.pPoolSizes = &ps;
  vkCreateDescriptorPool(g_vk.device, &dpi, NULL, &g_desc_pool);
  VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  dai.descriptorPool = g_desc_pool;
  dai.descriptorSetCount = 1;
  dai.pSetLayouts = &g_set_layout;
  vkAllocateDescriptorSets(g_vk.device, &dai, &g_set);
  if (g_out.image) update_descriptor();
  return 1;
}

static int VIDVKInit(void) {
  if (_Ygl == NULL) _Ygl = (Ygl*)calloc(1, sizeof(Ygl));
  _Ygl->width = _Ygl->rwidth = 320;
  _Ygl->height = _Ygl->rheight = 224;
  _Ygl->drawframe = 0;
  _Ygl->readframe = 1;
  if (!g_vk.device) return -1;
  VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  cai.commandPool = g_vk.pool;
  cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cai.commandBufferCount = 1;
  vkAllocateCommandBuffers(g_vk.device, &cai, &g_cmd);
  if (!ensure_output(320, 224) || !create_pipeline()) return -1;
  YuiMsg("[vulkan] cœur vidéo Vulkan prêt (mire)\n");
  return 0;
}

static void VIDVKDeInit(void) {
  if (!g_vk.device) return;
  vkDeviceWaitIdle(g_vk.device);
  if (g_pipe) vkDestroyPipeline(g_vk.device, g_pipe, NULL);
  if (g_pipe_layout) vkDestroyPipelineLayout(g_vk.device, g_pipe_layout, NULL);
  if (g_desc_pool) vkDestroyDescriptorPool(g_vk.device, g_desc_pool, NULL);
  if (g_set_layout) vkDestroyDescriptorSetLayout(g_vk.device, g_set_layout, NULL);
  if (g_cmd) vkFreeCommandBuffers(g_vk.device, g_vk.pool, 1, &g_cmd);
  kvk_image_destroy(&g_out);
  g_pipe = VK_NULL_HANDLE;
  g_pipe_layout = VK_NULL_HANDLE;
  g_desc_pool = VK_NULL_HANDLE;
  g_set_layout = VK_NULL_HANDLE;
  g_cmd = VK_NULL_HANDLE;
}

/* Fin de trame : calcule la mire et la présente au frontal. */
static void VIDVKVdp2Draw(void) {
  if (!g_vk.device || !g_pipe) return;
  const u32 w = (u32)_Ygl->width, h = (u32)_Ygl->height;
  g_vk.iface->wait_sync_index(g_vk.iface->handle);
  if (!ensure_output(w, h)) return;
  vkResetCommandBuffer(g_cmd, 0);
  VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(g_cmd, &bi);
  kvk_image_barrier(g_cmd, g_out.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_SHADER_WRITE_BIT,
                    VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
  vkCmdBindPipeline(g_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_pipe);
  vkCmdBindDescriptorSets(g_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_pipe_layout, 0, 1, &g_set, 0, NULL);
  vkCmdPushConstants(g_cmd, g_pipe_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(u32), &g_frame);
  vkCmdDispatch(g_cmd, (w + 7) / 8, (h + 7) / 8, 1);
  kvk_image_barrier(g_cmd, g_out.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  vkEndCommandBuffer(g_cmd);
  ++g_frame;

  struct retro_vulkan_image img;
  img.image_view = g_out.view;
  img.image_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  img.create_info = g_out.view_info;
  g_vk.iface->set_image(g_vk.iface->handle, &img, 0, NULL, VK_QUEUE_FAMILY_IGNORED);
  g_vk.iface->set_command_buffers(g_vk.iface->handle, 1, &g_cmd);
  YuiSwapBuffers();
}

/* --- Points d'entrée sans effet à cette étape --- */
static void VIDVKResize(int x, int y, unsigned int w, unsigned int h, int on) { (void)x; (void)y; (void)w; (void)h; (void)on; }
static void VIDVKGetScale(float* xr, float* yr, int* xu, int* yu) { *xr = *yr = 1.0f; *xu = *yu = 1; }
static int VIDVKIsFullscreen(void) { return 0; }
static int VIDVKVdp1Reset(void) { return 0; }
static void VIDVKVdp1Draw(void) {}
static void VIDVKVdp1Cmd(vdp1cmd_struct* cmd, u8* ram, Vdp1* regs) { (void)cmd; (void)ram; (void)regs; }
static int VIDVKVdp1EraseWrite(int id) { (void)id; return 0; }
static void VIDVKVdp1FrameChange(void) {}
static int VIDVKVdp2Reset(void) { return 0; }
static void VIDVKGetGlSize(int* w, int* h) { *w = _Ygl ? _Ygl->width : 320; *h = _Ygl ? _Ygl->height : 224; }
static void VIDVKSetSettingValue(int type, int value) { (void)type; (void)value; }
static void VIDVKSync(void) {}
static void VIDVKVdp2DispOff(void) {}
static void VIDVKComposeFB(Vdp2* regs) { (void)regs; }
static void VIDVKComposeVDP1(void) {}
static int VIDVKSetupFrame(void) { return 0; }
static void VIDVKFinishDraw(void) {}
static void VIDVKVdp1FBDraw(void) {}
static pixel_t* VIDVKGetVdp2ScreenExtract(u32 screen, int* w, int* h) { (void)screen; *w = *h = 0; return NULL; }
static void VIDVKSetupVdp1Scale(int scale) { (void)scale; }
static void VIDVKStartVdp1Render(void) {}
static void VIDVKEndVdp1Render(void) {}

VideoInterface_struct VIDVK = {
    VIDCORE_VK, "Vulkan Video Interface", VIDVKInit, VIDVKDeInit, VIDVKResize, VIDVKGetScale, VIDVKIsFullscreen,
    VIDVKVdp1Reset, VIDVKVdp1Draw, VIDVKVdp1Cmd, VIDVKVdp1Cmd, VIDVKVdp1Cmd, VIDVKVdp1Cmd, VIDVKVdp1Cmd, VIDVKVdp1Cmd,
    VIDVKVdp1Cmd, VIDVKVdp1Cmd, VIDVKVdp1Cmd, VIDVKVdp1EraseWrite, VIDVKVdp1FrameChange, NULL, VIDVKVdp2Reset,
    VIDVKVdp2Draw, VIDVKGetGlSize, VIDVKSetSettingValue, VIDVKSync, VIDVKVdp2DispOff, VIDVKComposeFB, VIDVKComposeVDP1,
    VIDVKSetupFrame, VIDVKFinishDraw, VIDVKVdp1FBDraw, VIDVKGetVdp2ScreenExtract, VIDVKSetupVdp1Scale,
    VIDVKStartVdp1Render, VIDVKEndVdp1Render};

/* --- Tampon VDP1 vu par l'émulation (mémoire processeur pour l'instant) --- */
void vk_clearVDP1Framebuffer(int frame) { memset(g_vdp1_fb[frame & 1], 0, sizeof(g_vdp1_fb[0])); }
u32* vk_getVDP1ReadFramebuffer(void) { return g_vdp1_fb[_Ygl->drawframe & 1]; }
u32* vk_getVDP1WriteFramebuffer(int frame) { return g_vdp1_fb[frame & 1]; }
void vk_syncVDP2ColorLine(int line) { _Ygl->colorRamIndex = line; }
void vk_syncVdp1FBBuffer(u32 addr) { (void)addr; }
void vk_updateVdp1DrawingFBMem(int frame) { (void)frame; }
void vk_waitVdp2DrawScreensEnd(int sync) { (void)sync; }
void vk_YglGenerate(void) {}
