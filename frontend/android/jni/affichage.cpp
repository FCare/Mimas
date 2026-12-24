#include "affichage.h"

#include <algorithm>
#include <cstdio>

namespace mimas {

#define ETAPE(...) (std::fprintf(stderr, "[app] " __VA_ARGS__), std::fputc('\n', stderr))

bool Affichage::init(bool prudent, std::string* erreur) {
  auto rate = [erreur](const char* quoi, VkResult r) {
    *erreur = std::string(quoi) + " (code Vulkan " + std::to_string(r) + ")";
    ETAPE("%s", erreur->c_str());
    return false;
  };
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "Mimas";
  app.apiVersion = VK_API_VERSION_1_1;
  const char* ext[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
  VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ici.pApplicationInfo = &app;
  ici.enabledExtensionCount = 2;
  ici.ppEnabledExtensionNames = ext;
  ETAPE("instance Vulkan");
  VkResult r = vkCreateInstance(&ici, nullptr, &instance_);
  if (r != VK_SUCCESS) return rate("Vulkan indisponible", r);
  uint32_t n = 1;
  r = vkEnumeratePhysicalDevices(instance_, &n, &gpu_);
  if ((r != VK_SUCCESS && r != VK_INCOMPLETE) || !n) return rate("aucun processeur graphique Vulkan", r);
  VkPhysicalDeviceProperties p;
  vkGetPhysicalDeviceProperties(gpu_, &p);
  ETAPE("GPU %s, Vulkan %u.%u.%u, pilote 0x%x, fabricant 0x%x", p.deviceName, VK_API_VERSION_MAJOR(p.apiVersion),
        VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion), p.driverVersion, p.vendorID);

  vkGetPhysicalDeviceQueueFamilyProperties(gpu_, &n, nullptr);
  std::vector<VkQueueFamilyProperties> fam(n);
  vkGetPhysicalDeviceQueueFamilyProperties(gpu_, &n, fam.data());
  const VkQueueFlags voulu = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
  for (famille_ = 0; famille_ < n && (fam[famille_].queueFlags & voulu) != voulu; ++famille_) {}
  if (famille_ == n) return rate("aucune file graphique et calcul", VK_SUCCESS);
  // Sur Android, toute file peut présenter dans toute fenêtre : pas besoin de la surface ici.
  VkPhysicalDeviceFeatures toutes, features{};
  vkGetPhysicalDeviceFeatures(gpu_, &toutes);
  if (prudent) features.robustBufferAccess = VK_TRUE; else features = toutes;
  const float prio = 1.0f;
  VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  qci.queueFamilyIndex = famille_;
  qci.queueCount = 1;
  qci.pQueuePriorities = &prio;
  const char* dext[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
  VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  dci.queueCreateInfoCount = 1;
  dci.pQueueCreateInfos = &qci;
  dci.enabledExtensionCount = 1;
  dci.ppEnabledExtensionNames = dext;
  dci.pEnabledFeatures = &features;
  ETAPE("périphérique Vulkan%s", prudent ? " (prudent)" : "");
  r = vkCreateDevice(gpu_, &dci, nullptr, &device_);
  if (r != VK_SUCCESS) return rate("périphérique Vulkan refusé", r);
  vkGetDeviceQueue(device_, famille_, 0, &file_);

  VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pci.queueFamilyIndex = famille_;
  r = vkCreateCommandPool(device_, &pci, nullptr, &pool_);
  if (r != VK_SUCCESS) return rate("réserve de commandes Vulkan", r);
  VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  cai.commandPool = pool_;
  cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cai.commandBufferCount = kVol;
  r = vkAllocateCommandBuffers(device_, &cai, cmd_);
  if (r != VK_SUCCESS) return rate("commandes Vulkan", r);
  VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
  VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  for (uint32_t i = 0; i < kVol; ++i) {
    vkCreateFence(device_, &fci, nullptr, &barriere_[i]);
    vkCreateSemaphore(device_, &sci, nullptr, &acquise_[i]);
  }
  return true;
}

LibretroHost::VulkanSetup Affichage::setup() const {
  LibretroHost::VulkanSetup s;
  s.instance = instance_;
  s.gpu = gpu_;
  s.get_instance_proc_addr = vkGetInstanceProcAddr;
  s.device = device_;
  s.queue = file_;
  s.queue_family = famille_;
  return s;
}

void Affichage::fenetre(ANativeWindow* w) {
  std::lock_guard l(m_);
  if (w == fenetre_) {
    if (w) ANativeWindow_release(w);
    return;
  }
  detruire_surface();
  if (fenetre_) ANativeWindow_release(fenetre_);
  fenetre_ = w;
}

void Affichage::taille_changee() {
  std::lock_guard l(m_);
  refaire_ = true;
}

void Affichage::detruire_chaine() {
  if (!device_ || !chaine_) return;
  {
    std::lock_guard l(LibretroHost::vulkan_queue_mutex());
    vkDeviceWaitIdle(device_);
  }
  for (VkSemaphore s : finies_) vkDestroySemaphore(device_, s, nullptr);
  finies_.clear();
  images_.clear();
  vkDestroySwapchainKHR(device_, chaine_, nullptr);
  chaine_ = VK_NULL_HANDLE;
}

void Affichage::detruire_surface() {
  detruire_chaine();
  if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
  surface_ = VK_NULL_HANDLE;
}

bool Affichage::creer_chaine() {
  VkResult r;
  refaire_ = false;
  if (!surface_) {
    VkAndroidSurfaceCreateInfoKHR sci{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    sci.window = fenetre_;
    r = vkCreateAndroidSurfaceKHR(instance_, &sci, nullptr, &surface_);
    if (r != VK_SUCCESS) { ETAPE("surface : code Vulkan %d", r); return false; }
  }
  VkSurfaceCapabilitiesKHR c;
  if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu_, surface_, &c) != VK_SUCCESS) return false;
  taille_ = c.currentExtent;
  if (taille_.width == UINT32_MAX) taille_ = {uint32_t(ANativeWindow_getWidth(fenetre_)), uint32_t(ANativeWindow_getHeight(fenetre_))};
  if (!taille_.width || !taille_.height) return false;
  uint32_t n = 0;
  vkGetPhysicalDeviceSurfaceFormatsKHR(gpu_, surface_, &n, nullptr);
  std::vector<VkSurfaceFormatKHR> f(n);
  vkGetPhysicalDeviceSurfaceFormatsKHR(gpu_, surface_, &n, f.data());
  if (f.empty()) return false;
  VkSurfaceFormatKHR format = f[0];
  for (const auto& x : f)
    if (x.format == VK_FORMAT_R8G8B8A8_UNORM && x.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) { format = x; break; }
  vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_, surface_, &n, nullptr);
  std::vector<VkPresentModeKHR> modes(n);
  vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_, surface_, &n, modes.data());
  // La boucle d'émulation donne le rythme : MAILBOX ne la retient pas ; FIFO, toujours présent, en repli.
  const bool mailbox = std::find(modes.begin(), modes.end(), VK_PRESENT_MODE_MAILBOX_KHR) != modes.end();
  VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
  ci.surface = surface_;
  ci.minImageCount = std::max(c.minImageCount + 1, 3u);
  if (c.maxImageCount) ci.minImageCount = std::min(ci.minImageCount, c.maxImageCount);
  ci.imageFormat = format.format;
  ci.imageColorSpace = format.colorSpace;
  ci.imageExtent = taille_;
  ci.imageArrayLayers = 1;
  ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  // Image dans le sens de la fenêtre ; Android la tourne lui-même vers le sens de l'écran.
  ci.preTransform = (c.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : c.currentTransform;
  ci.compositeAlpha = (c.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
  ci.presentMode = mailbox ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_FIFO_KHR;
  ci.clipped = VK_TRUE;
  if (!(c.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) { ETAPE("la fenêtre refuse les copies d'image"); return false; }
  r = vkCreateSwapchainKHR(device_, &ci, nullptr, &chaine_);
  if (r != VK_SUCCESS) { chaine_ = VK_NULL_HANDLE; ETAPE("chaîne d'images : code Vulkan %d", r); return false; }
  vkGetSwapchainImagesKHR(device_, chaine_, &n, nullptr);
  images_.resize(n);
  vkGetSwapchainImagesKHR(device_, chaine_, &n, images_.data());
  finies_.resize(n);
  VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  for (auto& s : finies_) vkCreateSemaphore(device_, &si, nullptr, &s);
  ETAPE("fenêtre %ux%u, %u images, %s, format %d", taille_.width, taille_.height, n, mailbox ? "MAILBOX" : "FIFO", format.format);
  return true;
}

void Affichage::presenter(const retro_vulkan_image* image, unsigned w, unsigned h) {
  std::lock_guard l(m_);
  if (!fenetre_ || !image || !w || !h) return;
  if (refaire_) detruire_chaine();
  if (!chaine_ && !creer_chaine()) return;
  const uint32_t i = i_;
  if (vkWaitForFences(device_, 1, &barriere_[i], VK_TRUE, 500000000ull) != VK_SUCCESS) return;
  uint32_t k = 0;
  VkResult r = vkAcquireNextImageKHR(device_, chaine_, 100000000ull, acquise_[i], VK_NULL_HANDLE, &k);
  if (r == VK_ERROR_OUT_OF_DATE_KHR) { refaire_ = true; return; }
  if (r == VK_ERROR_SURFACE_LOST_KHR) { detruire_surface(); return; }
  if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return;
  vkResetFences(device_, 1, &barriere_[i]);

  VkCommandBuffer cmd = cmd_[i];
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cmd, &bi);
  const VkImage source = image->create_info.image;
  VkImageMemoryBarrier b[2] = {{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER}, {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER}};
  for (auto& x : b) {
    x.srcQueueFamilyIndex = x.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    x.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  }
  b[0].image = source;
  b[0].oldLayout = image->image_layout;
  b[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  b[0].srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
  b[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  b[1].image = images_[k];
  b[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  b[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  b[1].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 2, b);
  const VkClearColorValue noir{{0, 0, 0, 1}};
  vkCmdClearColorImage(cmd, images_[k], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &noir, 1, &b[1].subresourceRange);
  VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
  mb.srcAccessMask = mb.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
  // Écran 4:3 de la Saturn, centré, aussi grand que possible.
  int32_t lw = int32_t(taille_.width), lh = lw * 3 / 4;
  if (lh > int32_t(taille_.height)) lh = int32_t(taille_.height), lw = lh * 4 / 3;
  const Cadre cadre = cadre_;
  if (cadre == Cadre::kEtire) lw = int32_t(taille_.width), lh = int32_t(taille_.height);
  if (cadre == Cadre::kEntier && lh >= int32_t(h)) lh = lh / int32_t(h) * int32_t(h), lw = lh * 4 / 3;
  const int32_t x = (int32_t(taille_.width) - lw) / 2, y = (int32_t(taille_.height) - lh) / 2;
  VkImageBlit z{};
  z.srcSubresource = z.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  z.srcOffsets[1] = {int32_t(w), int32_t(h), 1};
  z.dstOffsets[0] = {x, y, 0};
  z.dstOffsets[1] = {x + lw, y + lh, 1};
  vkCmdBlitImage(cmd, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, images_[k], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &z, lisse_ ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
  b[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  b[0].newLayout = image->image_layout;
  b[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  b[0].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
  b[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  b[1].newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  b[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  b[1].dstAccessMask = 0;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 2, b);
  vkEndCommandBuffer(cmd);

  const VkPipelineStageFlags etage = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.waitSemaphoreCount = 1;
  si.pWaitSemaphores = &acquise_[i];
  si.pWaitDstStageMask = &etage;
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cmd;
  si.signalSemaphoreCount = 1;
  si.pSignalSemaphores = &finies_[k];
  VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
  pi.waitSemaphoreCount = 1;
  pi.pWaitSemaphores = &finies_[k];
  pi.swapchainCount = 1;
  pi.pSwapchains = &chaine_;
  pi.pImageIndices = &k;
  {
    std::lock_guard q(LibretroHost::vulkan_queue_mutex());
    r = vkQueueSubmit(file_, 1, &si, barriere_[i]);
    if (r == VK_SUCCESS) r = vkQueuePresentKHR(file_, &pi);
  }
  i_ = (i + 1) % kVol;
  // VK_SUBOPTIMAL_KHR est permanent en paysage avec une image non tournée : ignoré.
  if (r == VK_ERROR_OUT_OF_DATE_KHR) refaire_ = true;
  else if (r < 0) ETAPE("présentation : code Vulkan %d", r);
}

void Affichage::fini() {
  std::lock_guard l(m_);
  detruire_surface();
  if (fenetre_) ANativeWindow_release(fenetre_);
  fenetre_ = nullptr;
  if (device_) {
    vkDeviceWaitIdle(device_);
    for (uint32_t i = 0; i < kVol; ++i) {
      if (barriere_[i]) vkDestroyFence(device_, barriere_[i], nullptr);
      if (acquise_[i]) vkDestroySemaphore(device_, acquise_[i], nullptr);
    }
    if (pool_) vkDestroyCommandPool(device_, pool_, nullptr);
    vkDestroyDevice(device_, nullptr);
    device_ = VK_NULL_HANDLE;
  }
  if (instance_) vkDestroyInstance(instance_, nullptr);
  instance_ = VK_NULL_HANDLE;
}

}  // namespace mimas
