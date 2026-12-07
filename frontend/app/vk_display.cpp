#include "app/vk_display.h"

#include <SDL3/SDL_vulkan.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "app/latence.h"

namespace kronos {

struct VkDisplay::Impl {
  SDL_Window* window = nullptr;
  VkInstance instance = VK_NULL_HANDLE;
  VkSurfaceKHR surface = VK_NULL_HANDLE;
  VkPhysicalDevice gpu = VK_NULL_HANDLE;
  VkDevice device = VK_NULL_HANDLE;
  uint32_t family = 0;
  VkQueue queue = VK_NULL_HANDLE;
  VkDescriptorPool pool = VK_NULL_HANDLE;
  VkSampler sampler = VK_NULL_HANDLE;
  ImGui_ImplVulkanH_Window wd;
  bool rebuild = false;
  int built_w = 0, built_h = 0;  // taille de fenêtre (en pixels) pour laquelle la chaîne d'images a été faite
  uint32_t min_images = 2;
  VkImageView cached_view = VK_NULL_HANDLE;
  unsigned cached_w = 0, cached_h = 0;
  VkDescriptorSet cached_set = VK_NULL_HANDLE;
  uint32_t last_index = 0;
  bool no_vsync = false;

  // Mesure de latence (KRONOS_LATENCE) : identifiant de présentation et attente de son
  // affichage par VK_KHR_present_wait, dans un fil à part pour ne pas changer le rythme.
  bool present_wait = false;
  PFN_vkWaitForPresentKHR wait_for_present = nullptr;
  uint64_t present_id = 0;
  std::thread waiter;
  std::mutex wait_mutex;
  std::condition_variable wait_cv;
  std::deque<std::pair<VkSwapchainKHR, uint64_t>> wait_queue;
  bool wait_stop = false;
  void wait_loop() {
    for (;;) {
      std::pair<VkSwapchainKHR, uint64_t> w;
      {
        std::unique_lock l(wait_mutex);
        wait_cv.wait(l, [this] { return wait_stop || !wait_queue.empty(); });
        if (wait_stop) return;
        w = wait_queue.front();
        wait_queue.pop_front();
      }
      if (wait_for_present(device, w.first, w.second, 200000000ull) == VK_SUCCESS)
        latence::present_affiche(w.second, latence::maintenant());
    }
  }

  // Réglage « presentation » (auto, fifo, mailbox, immediate) et ce qu'en déduit auto.
  std::string pref = "auto";
  bool fifo_ok = false;  // écran assez rapide pour que FIFO ne fasse jamais attendre la boucle

  // Mode de présentation retenu pour le réglage courant. Avec synchro, c'est la boucle de
  // main.cpp qui cadence l'émulation à 60/50 Hz, sans attendre l'écran.
  // - auto : FIFO quand l'écran rafraîchit au moins 1,5 fois plus vite que l'émulation (100 Hz,
  //   120 Hz, 144 Hz...) : une présentation par image émulée n'y fait jamais la queue, et sous
  //   Mutter avec le pilote NVIDIA l'image s'affiche ~8 ms plus tôt qu'en MAILBOX
  //   (docs/modernisation/LATENCE.md). Sur un écran à 60 Hz, FIFO ferait la queue : MAILBOX,
  //   sinon IMMEDIATE, repli FIFO, comme avant.
  // - fifo, mailbox, immediate : imposé (repli FIFO si le pilote ne l'a pas).
  // Sans synchro : MAILBOX (pas de déchirure), sinon IMMEDIATE, repli FIFO.
  VkPresentModeKHR pick_present_mode() const {
    static const VkPresentModeKHR normal[] = {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_FIFO_KHR};
    static const VkPresentModeKHR fast[] = {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_FIFO_KHR};
    const int impose = latence::mode_impose();
    if (impose >= 0) {
      const VkPresentModeKHR m = static_cast<VkPresentModeKHR>(impose);
      return ImGui_ImplVulkanH_SelectPresentMode(gpu, surface, &m, 1);
    }
    if (no_vsync) return ImGui_ImplVulkanH_SelectPresentMode(gpu, surface, fast, 3);
    VkPresentModeKHR m = VK_PRESENT_MODE_MAX_ENUM_KHR;
    if (pref == "fifo" || (pref == "auto" && fifo_ok)) m = VK_PRESENT_MODE_FIFO_KHR;
    else if (pref == "mailbox") m = VK_PRESENT_MODE_MAILBOX_KHR;
    else if (pref == "immediate") m = VK_PRESENT_MODE_IMMEDIATE_KHR;
    if (m != VK_PRESENT_MODE_MAX_ENUM_KHR) return ImGui_ImplVulkanH_SelectPresentMode(gpu, surface, &m, 1);
    return ImGui_ImplVulkanH_SelectPresentMode(gpu, surface, normal, 3);
  }

  void resize() {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    if (w <= 0 || h <= 0) return;
    // vkDeviceWaitIdle est fait par ImGui_ImplVulkanH_CreateOrResizeWindow (ancienne chaîne libérée).
    std::lock_guard lock(LibretroHost::vulkan_queue_mutex());  // la recréation attend le GPU et soumet
    ImGui_ImplVulkan_SetMinImageCount(min_images);
    ImGui_ImplVulkanH_CreateOrResizeWindow(instance, gpu, device, &wd, family, nullptr, w, h, min_images,
                                           VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    wd.FrameIndex = 0;
    built_w = w;
    built_h = h;
    rebuild = false;
  }
};

bool VkDisplay::init(SDL_Window* window, std::string* error) {
  impl_ = new Impl();
  Impl& d = *impl_;
  d.window = window;
  auto fail = [error](const char* msg) {
    if (error) *error = msg;
    return false;
  };
  Uint32 n_ext = 0;
  const char* const* sdl_ext = SDL_Vulkan_GetInstanceExtensions(&n_ext);
  std::vector<const char*> exts(sdl_ext, sdl_ext + n_ext);
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "Kronos";
  app.apiVersion = VK_API_VERSION_1_2;
  VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ici.pApplicationInfo = &app;
  ici.enabledExtensionCount = static_cast<uint32_t>(exts.size());
  ici.ppEnabledExtensionNames = exts.data();
  if (vkCreateInstance(&ici, nullptr, &d.instance) != VK_SUCCESS) return fail("vkCreateInstance a échoué");
  if (!SDL_Vulkan_CreateSurface(window, d.instance, nullptr, &d.surface)) return fail("surface Vulkan impossible");
  d.gpu = ImGui_ImplVulkanH_SelectPhysicalDevice(d.instance);
  if (!d.gpu) return fail("aucun GPU Vulkan");
  d.family = ImGui_ImplVulkanH_SelectQueueFamilyIndex(d.gpu);
  VkBool32 present = VK_FALSE;
  vkGetPhysicalDeviceSurfaceSupportKHR(d.gpu, d.family, d.surface, &present);
  if (!present) return fail("la file graphique ne peut pas présenter dans la fenêtre");

  // Périphérique partagé avec le cœur : toutes les capacités de base disponibles.
  VkPhysicalDeviceFeatures features{};
  vkGetPhysicalDeviceFeatures(d.gpu, &features);
  const float prio = 1.0f;
  VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  qci.queueFamilyIndex = d.family;
  qci.queueCount = 1;
  qci.pQueuePriorities = &prio;
  const char* dev_ext[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_KHR_PRESENT_ID_EXTENSION_NAME, VK_KHR_PRESENT_WAIT_EXTENSION_NAME};
  uint32_t n_dev_ext = 1;
  VkPhysicalDevicePresentIdFeaturesKHR present_id_f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
  VkPhysicalDevicePresentWaitFeaturesKHR present_wait_f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR};
  if (latence::actif()) {
    // Seulement pour la mesure : le périphérique reste celui de toujours sinon.
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(d.gpu, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> props(n);
    vkEnumerateDeviceExtensionProperties(d.gpu, nullptr, &n, props.data());
    bool has_id = false, has_wait = false;
    for (const VkExtensionProperties& p : props) {
      has_id |= !std::strcmp(p.extensionName, VK_KHR_PRESENT_ID_EXTENSION_NAME);
      has_wait |= !std::strcmp(p.extensionName, VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
    }
    if (has_id && has_wait) {
      n_dev_ext = 3;
      present_id_f.presentId = VK_TRUE;
      present_wait_f.presentWait = VK_TRUE;
      present_id_f.pNext = &present_wait_f;
      d.present_wait = true;
    }
  }
  VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  if (d.present_wait) dci.pNext = &present_id_f;
  dci.queueCreateInfoCount = 1;
  dci.pQueueCreateInfos = &qci;
  dci.enabledExtensionCount = n_dev_ext;
  dci.ppEnabledExtensionNames = dev_ext;
  dci.pEnabledFeatures = &features;
  if (vkCreateDevice(d.gpu, &dci, nullptr, &d.device) != VK_SUCCESS) return fail("vkCreateDevice a échoué");
  vkGetDeviceQueue(d.device, d.family, 0, &d.queue);
  if (d.present_wait) {
    d.wait_for_present = reinterpret_cast<PFN_vkWaitForPresentKHR>(vkGetDeviceProcAddr(d.device, "vkWaitForPresentKHR"));
    if (d.wait_for_present) d.waiter = std::thread([&d] { d.wait_loop(); });
    else d.present_wait = false;
  }

  VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 64};
  VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpi.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
  dpi.maxSets = 64;
  dpi.poolSizeCount = 1;
  dpi.pPoolSizes = &ps;
  vkCreateDescriptorPool(d.device, &dpi, nullptr, &d.pool);
  VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sci.magFilter = sci.minFilter = VK_FILTER_NEAREST;
  sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  vkCreateSampler(d.device, &sci, nullptr, &d.sampler);

  // Chaîne d'images : pas de synchronisation verticale bloquante (voir main.cpp).
  d.wd.Surface = d.surface;
  const VkFormat formats[] = {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM};
  d.wd.SurfaceFormat = ImGui_ImplVulkanH_SelectSurfaceFormat(d.gpu, d.surface, formats, 2, VK_COLORSPACE_SRGB_NONLINEAR_KHR);
  d.wd.PresentMode = d.pick_present_mode();
  d.min_images = ImGui_ImplVulkanH_GetMinImageCountFromPresentMode(d.wd.PresentMode);
  d.wd.ClearEnable = true;
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(window, &w, &h);
  ImGui_ImplVulkanH_CreateOrResizeWindow(d.instance, d.gpu, d.device, &d.wd, d.family, nullptr, w, h, d.min_images,
                                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
  d.built_w = w;
  d.built_h = h;

  ImGui_ImplSDL3_InitForVulkan(window);
  ImGui_ImplVulkan_InitInfo ii{};
  ii.ApiVersion = VK_API_VERSION_1_2;
  ii.Instance = d.instance;
  ii.PhysicalDevice = d.gpu;
  ii.Device = d.device;
  ii.QueueFamily = d.family;
  ii.Queue = d.queue;
  ii.DescriptorPool = d.pool;
  ii.MinImageCount = d.min_images;
  ii.ImageCount = d.wd.ImageCount;
  ii.PipelineInfoMain.RenderPass = d.wd.RenderPass;
  ii.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
  if (!ImGui_ImplVulkan_Init(&ii)) return fail("ImGui Vulkan");
  return true;
}

LibretroHost::VulkanSetup VkDisplay::setup() const {
  LibretroHost::VulkanSetup s;
  s.instance = impl_->instance;
  s.gpu = impl_->gpu;
  s.surface = impl_->surface;
  s.get_instance_proc_addr = vkGetInstanceProcAddr;
  s.device = impl_->device;
  s.queue = impl_->queue;
  s.queue_family = impl_->family;
  return s;
}

/* Le cœur recrée son image quand la résolution change ; la nouvelle vue peut
   reprendre la valeur de l'ancienne, d'où la taille dans la clé du cache. */
ImTextureID VkDisplay::texture_for(const retro_vulkan_image* image, unsigned width, unsigned height) {
  Impl& d = *impl_;
  if (!image) return ImTextureID{};
  if (image->image_view != d.cached_view || width != d.cached_w || height != d.cached_h) {
    if (d.cached_set) {
      std::lock_guard lock(LibretroHost::vulkan_queue_mutex());
      vkDeviceWaitIdle(d.device);  // l'ancien jeu de descripteurs peut encore servir à une image en vol
      ImGui_ImplVulkan_RemoveTexture(d.cached_set);
    }
    d.cached_set = ImGui_ImplVulkan_AddTexture(d.sampler, image->image_view, image->image_layout);
    d.cached_view = image->image_view;
    d.cached_w = width;
    d.cached_h = height;
  }
  return reinterpret_cast<ImTextureID>(d.cached_set);
}

void VkDisplay::set_no_vsync(bool on) {
  Impl& d = *impl_;
  if (d.no_vsync == on) return;
  d.no_vsync = on;
  update_present_mode();
}

void VkDisplay::set_presentation(const std::string& pref, double display_hz, double emu_fps) {
  Impl& d = *impl_;
  const bool fifo_ok = display_hz > 0 && emu_fps > 0 && display_hz >= 1.5 * emu_fps;
  if (d.pref == pref && d.fifo_ok == fifo_ok) return;
  d.pref = pref;
  d.fifo_ok = fifo_ok;
  update_present_mode();
}

void VkDisplay::update_present_mode() {
  Impl& d = *impl_;
  const VkPresentModeKHR mode = d.pick_present_mode();
  if (mode == d.wd.PresentMode) return;
  // Nouvelle chaîne d'images à la prochaine image (resize attend que le GPU ait fini).
  d.wd.PresentMode = mode;
  d.min_images = ImGui_ImplVulkanH_GetMinImageCountFromPresentMode(mode);
  d.rebuild = true;
}

const char* VkDisplay::present_mode_name() const {
  switch (impl_->wd.PresentMode) {
    case VK_PRESENT_MODE_MAILBOX_KHR: return "MAILBOX";
    case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE";
    case VK_PRESENT_MODE_FIFO_KHR: return "FIFO";
    case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO_RELAXED";
    default: return "?";
  }
}

void VkDisplay::new_frame() {
  // La chaîne d'images suit la taille de la fenêtre. Sous Wayland, le présentateur ne rend ni
  // VK_ERROR_OUT_OF_DATE_KHR ni VK_SUBOPTIMAL_KHR quand la fenêtre change de taille : la chaîne
  // gardait l'ancienne taille alors qu'ImGui (et le cadrage du jeu dans draw_game) prenait la
  // nouvelle, et l'image du jeu sortait de la fenêtre en l'agrandissant.
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(impl_->window, &w, &h);
  if (w > 0 && h > 0 && (w != impl_->built_w || h != impl_->built_h)) impl_->rebuild = true;
  if (impl_->rebuild) impl_->resize();
  ImGui_ImplVulkan_NewFrame();
}

void VkDisplay::render(ImDrawData* draw_data) {
  Impl& d = *impl_;
  if (draw_data->DisplaySize.x <= 0 || draw_data->DisplaySize.y <= 0) return;
  ImGui_ImplVulkanH_Window* wd = &d.wd;
  VkSemaphore acquired = wd->FrameSemaphores[wd->SemaphoreIndex].ImageAcquiredSemaphore;
  VkSemaphore done = wd->FrameSemaphores[wd->SemaphoreIndex].RenderCompleteSemaphore;
  VkResult err = vkAcquireNextImageKHR(d.device, wd->Swapchain, UINT64_MAX, acquired, VK_NULL_HANDLE, &wd->FrameIndex);
  if (err == VK_ERROR_OUT_OF_DATE_KHR || err == VK_SUBOPTIMAL_KHR) {
    d.rebuild = true;
    if (err == VK_ERROR_OUT_OF_DATE_KHR) return;
  }
  ImGui_ImplVulkanH_Frame* fd = &wd->Frames[wd->FrameIndex];
  vkWaitForFences(d.device, 1, &fd->Fence, VK_TRUE, UINT64_MAX);
  vkResetFences(d.device, 1, &fd->Fence);
  vkResetCommandPool(d.device, fd->CommandPool, 0);
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(fd->CommandBuffer, &bi);
  VkClearValue clear{};
  clear.color.float32[3] = 1.0f;
  VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  rbi.renderPass = wd->RenderPass;
  rbi.framebuffer = fd->Framebuffer;
  rbi.renderArea.extent.width = static_cast<uint32_t>(wd->Width);
  rbi.renderArea.extent.height = static_cast<uint32_t>(wd->Height);
  rbi.clearValueCount = 1;
  rbi.pClearValues = &clear;
  vkCmdBeginRenderPass(fd->CommandBuffer, &rbi, VK_SUBPASS_CONTENTS_INLINE);
  ImGui_ImplVulkan_RenderDrawData(draw_data, fd->CommandBuffer);
  vkCmdEndRenderPass(fd->CommandBuffer);
  vkEndCommandBuffer(fd->CommandBuffer);
  VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.waitSemaphoreCount = 1;
  si.pWaitSemaphores = &acquired;
  si.pWaitDstStageMask = &stage;
  si.commandBufferCount = 1;
  si.pCommandBuffers = &fd->CommandBuffer;
  si.signalSemaphoreCount = 1;
  si.pSignalSemaphores = &done;
  // File partagée avec le cœur, dont le fil VDP1 soumet de son côté.
  std::unique_lock lock(LibretroHost::vulkan_queue_mutex());
  vkQueueSubmit(d.queue, 1, &si, fd->Fence);
  d.last_index = wd->FrameIndex;
  VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
  pi.waitSemaphoreCount = 1;
  pi.pWaitSemaphores = &done;
  pi.swapchainCount = 1;
  pi.pSwapchains = &wd->Swapchain;
  pi.pImageIndices = &wd->FrameIndex;
  VkPresentIdKHR pid{VK_STRUCTURE_TYPE_PRESENT_ID_KHR};
  const uint64_t id = ++d.present_id;
  if (d.present_wait) {
    pid.swapchainCount = 1;
    pid.pPresentIds = &id;
    pi.pNext = &pid;
  }
  const uint64_t t_avant = latence::actif() ? latence::maintenant() : 0;
  err = vkQueuePresentKHR(d.queue, &pi);
  lock.unlock();
  if (latence::actif()) {
    latence::present_soumis(id, t_avant, latence::maintenant(), present_mode_name());
    if (d.present_wait && err == VK_SUCCESS) {
      std::lock_guard l(d.wait_mutex);
      d.wait_queue.emplace_back(wd->Swapchain, id);
      d.wait_cv.notify_one();
    }
  }
  if (err == VK_ERROR_OUT_OF_DATE_KHR || err == VK_SUBOPTIMAL_KHR) d.rebuild = true;
  wd->SemaphoreIndex = (wd->SemaphoreIndex + 1) % wd->SemaphoreCount;
}

bool VkDisplay::capture(std::vector<uint8_t>* rgb, int* out_w, int* out_h) {
  Impl& d = *impl_;
  std::lock_guard lock(LibretroHost::vulkan_queue_mutex());
  vkDeviceWaitIdle(d.device);
  const uint32_t w = static_cast<uint32_t>(d.wd.Width), h = static_cast<uint32_t>(d.wd.Height);
  VkImage image = d.wd.Frames[d.last_index].Backbuffer;
  VkBuffer buf;
  VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bci.size = static_cast<VkDeviceSize>(w) * h * 4;
  bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  vkCreateBuffer(d.device, &bci, nullptr, &buf);
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(d.device, buf, &req);
  VkPhysicalDeviceMemoryProperties mp;
  vkGetPhysicalDeviceMemoryProperties(d.gpu, &mp);
  // Mémoire en cache de préférence : lire une mémoire combinée en écriture coûte ~17 ms par
  // image de 352x224 (voir read_rgb_vulkan dans l'hôte).
  uint32_t type = UINT32_MAX;
  for (VkMemoryPropertyFlags f : {VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT,
                                  VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT})
    for (uint32_t i = 0; i < mp.memoryTypeCount && type == UINT32_MAX; ++i)
      if ((req.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & f) == f) type = i;
  if (type == UINT32_MAX) type = 0;
  VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  mai.allocationSize = req.size;
  mai.memoryTypeIndex = type;
  VkDeviceMemory mem;
  vkAllocateMemory(d.device, &mai, nullptr, &mem);
  vkBindBufferMemory(d.device, buf, mem, 0);
  ImGui_ImplVulkanH_Frame* fd = &d.wd.Frames[d.last_index];
  vkResetCommandPool(d.device, fd->CommandPool, 0);
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  vkBeginCommandBuffer(fd->CommandBuffer, &bi);
  VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  b.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  b.srcAccessMask = VK_ACCESS_MEMORY_READ_BIT;
  b.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image;
  b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdPipelineBarrier(fd->CommandBuffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
  VkBufferImageCopy region{};
  region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  region.imageExtent = {w, h, 1};
  vkCmdCopyImageToBuffer(fd->CommandBuffer, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &region);
  b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  vkCmdPipelineBarrier(fd->CommandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
  vkEndCommandBuffer(fd->CommandBuffer);
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &fd->CommandBuffer;
  vkQueueSubmit(d.queue, 1, &si, VK_NULL_HANDLE);
  vkQueueWaitIdle(d.queue);
  void* p = nullptr;
  vkMapMemory(d.device, mem, 0, bci.size, 0, &p);
  const uint8_t* src = static_cast<const uint8_t*>(p);
  const bool bgra = d.wd.SurfaceFormat.format == VK_FORMAT_B8G8R8A8_UNORM;
  rgb->resize(static_cast<size_t>(w) * h * 3);
  for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
    (*rgb)[i * 3 + 0] = src[i * 4 + (bgra ? 2 : 0)];
    (*rgb)[i * 3 + 1] = src[i * 4 + 1];
    (*rgb)[i * 3 + 2] = src[i * 4 + (bgra ? 0 : 2)];
  }
  vkUnmapMemory(d.device, mem);
  vkDestroyBuffer(d.device, buf, nullptr);
  vkFreeMemory(d.device, mem, nullptr);
  *out_w = static_cast<int>(w);
  *out_h = static_cast<int>(h);
  return true;
}

void VkDisplay::shutdown() {
  if (!impl_) return;
  Impl& d = *impl_;
  if (d.waiter.joinable()) {
    {
      std::lock_guard l(d.wait_mutex);
      d.wait_stop = true;
    }
    d.wait_cv.notify_one();
    d.waiter.join();
  }
  if (d.device) {
    std::lock_guard lock(LibretroHost::vulkan_queue_mutex());
    vkDeviceWaitIdle(d.device);
  }
  ImGui_ImplVulkan_Shutdown();
  ImGui_ImplVulkanH_DestroyWindow(d.instance, d.device, &d.wd, nullptr);
  if (d.sampler) vkDestroySampler(d.device, d.sampler, nullptr);
  if (d.pool) vkDestroyDescriptorPool(d.device, d.pool, nullptr);
  if (d.device) vkDestroyDevice(d.device, nullptr);
  // La surface est détruite par ImGui_ImplVulkanH_DestroyWindow (wd.Surface).
  if (d.instance) vkDestroyInstance(d.instance, nullptr);
  delete impl_;
  impl_ = nullptr;
}

}  // namespace kronos
