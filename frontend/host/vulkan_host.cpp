// Partie Vulkan de l'hôte libretro : création du périphérique pour le cœur,
// interface retro_hw_render_interface_vulkan, soumission des commandes du cœur et
// relecture de l'image présentée.
//
// Synchronisation : deux images en vol. Après chaque image, l'hôte soumet les commandes
// du cœur avec la barrière de l'index de synchronisation courant, sans attendre ; le cœur
// attend cette barrière (wait_sync_index) quand il revient sur l'index, deux images plus
// tard. Le GPU traite donc l'image N pendant que le CPU émule l'image N+1. Les relectures
// (captures) attendent la file.
#include <libretro_vulkan.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "libretro_host.h"

namespace mimas {

namespace {
std::mutex g_queue_mutex;
retro_hw_render_interface_vulkan g_iface{};

// Android : appels au pilote d'avant ces protections, voir vk_core.c (PROTEGER).
#ifdef __ANDROID__
constexpr bool kProteger = false;
#else
constexpr bool kProteger = true;
#endif

// Un envoi refusé ne signale jamais sa barrière : le dire, et ne pas l'attendre.
bool envoyer(VkQueue file, const VkSubmitInfo& si, VkFence barriere, const char* quoi) {
  const VkResult r = vkQueueSubmit(file, 1, &si, barriere);
  if (r != VK_SUCCESS) std::fprintf(stderr, "[hôte] envoi refusé par le pilote (%s) : erreur %d\n", quoi, static_cast<int>(r));
  return !kProteger || r == VK_SUCCESS;
}

// Jamais sans fin ni sans un mot (une campagne est restée bloquée 27 minutes dans une relecture, 25 décembre
// 2026) : un GPU muet une minute arrête le programme, avec sa trace.
bool attendre(VkDevice gpu, VkFence barriere, const char* quoi) {
  for (int s = 10;; s += 10) {
    const VkResult r = vkWaitForFences(gpu, 1, &barriere, VK_TRUE, kProteger ? 10'000'000'000ull : UINT64_MAX);
    if (r == VK_SUCCESS) return true;
    std::fprintf(stderr, "[hôte] attente du GPU (%s), %d s : résultat %d\n", quoi, s, static_cast<int>(r));
    if (r != VK_TIMEOUT) return false;
    if (kProteger && s >= 60) std::abort();
  }
}
}  // namespace

std::mutex& LibretroHost::vulkan_queue_mutex() { return g_queue_mutex; }

bool LibretroHost::create_vulkan_device(std::string* error) {
  auto fail = [error](const char* msg) {
    if (error) *error = msg;
    return false;
  };
  if (!vk_setup_.instance || !vk_setup_.gpu) return fail("instance Vulkan absente (le frontal doit la fournir)");
  const auto* ni = static_cast<const retro_hw_render_context_negotiation_interface_vulkan*>(vk_negotiation_);
  if (vk_setup_.device) {
    // Périphérique du frontal, partagé avec son affichage.
    vk_device_ = vk_setup_.device;
    vk_queue_ = vk_setup_.queue;
    vk_family_ = vk_setup_.queue_family;
    vk_device_shared_ = true;
  } else if (ni && ni->create_device) {
    // Le cœur crée lui-même son périphérique avec les extensions et capacités qu'il veut.
    retro_vulkan_context ctx{};
    if (!ni->create_device(&ctx, vk_setup_.instance, vk_setup_.gpu, vk_setup_.surface, vk_setup_.get_instance_proc_addr,
                           nullptr, 0, nullptr, 0, nullptr))
      return fail("le cœur n'a pas pu créer son périphérique Vulkan");
    vk_device_ = ctx.device;
    vk_queue_ = ctx.queue;
    vk_family_ = ctx.queue_family_index;
    vk_device_from_core_ = true;
  } else {
    // Périphérique par défaut : une file graphique et calcul, toutes les capacités de base disponibles.
    uint32_t n = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(vk_setup_.gpu, &n, nullptr);
    std::vector<VkQueueFamilyProperties> fam(n);
    vkGetPhysicalDeviceQueueFamilyProperties(vk_setup_.gpu, &n, fam.data());
    bool found = false;
    for (uint32_t i = 0; i < n; ++i)
      if ((fam[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (fam[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) {
        vk_family_ = i;
        found = true;
        break;
      }
    if (!found) return fail("aucune file graphique et calcul");
    VkPhysicalDeviceFeatures features{};
    // Comme RetroArch (aucune capacité facultative activée) : MIMAS_VK_SANS_CAPACITES=1, avec les couches de validation.
    if (!getenv("MIMAS_VK_SANS_CAPACITES")) vkGetPhysicalDeviceFeatures(vk_setup_.gpu, &features);
    const float prio = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = vk_family_;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    const char* exts[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.pEnabledFeatures = &features;
    dci.enabledExtensionCount = vk_setup_.surface ? 1 : 0;
    dci.ppEnabledExtensionNames = exts;
    if (vkCreateDevice(vk_setup_.gpu, &dci, nullptr, &vk_device_) != VK_SUCCESS) return fail("vkCreateDevice a échoué");
    vkGetDeviceQueue(vk_device_, vk_family_, 0, &vk_queue_);
  }
  VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pci.queueFamilyIndex = vk_family_;
  vkCreateCommandPool(vk_device_, &pci, nullptr, &vk_pool_);
  VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  for (uint32_t i = 0; i < kVkFrames; ++i) {
    vkCreateFence(vk_device_, &fci, nullptr, &vk_fences_[i]);
    vk_fence_pending_[i] = false;
  }
  vk_sync_index_ = 0;

  g_iface = retro_hw_render_interface_vulkan{};
  g_iface.interface_type = RETRO_HW_RENDER_INTERFACE_VULKAN;
  g_iface.interface_version = RETRO_HW_RENDER_INTERFACE_VULKAN_VERSION;
  g_iface.handle = this;
  g_iface.instance = vk_setup_.instance;
  g_iface.gpu = vk_setup_.gpu;
  g_iface.device = vk_device_;
  g_iface.get_device_proc_addr = vkGetDeviceProcAddr;
  g_iface.get_instance_proc_addr = vk_setup_.get_instance_proc_addr ? vk_setup_.get_instance_proc_addr : vkGetInstanceProcAddr;
  g_iface.queue = vk_queue_;
  g_iface.queue_index = vk_family_;
  g_iface.set_image = vk_set_image;
  g_iface.get_sync_index = vk_get_sync_index;
  g_iface.get_sync_index_mask = vk_get_sync_index_mask;
  g_iface.set_command_buffers = vk_set_command_buffers;
  g_iface.wait_sync_index = vk_wait_sync_index;
  g_iface.lock_queue = vk_lock_queue;
  g_iface.unlock_queue = vk_unlock_queue;
  g_iface.set_signal_semaphore = vk_set_signal_semaphore;
  vk_interface_ = &g_iface;
  return true;
}

void LibretroHost::destroy_vulkan_device() {
  if (!vk_device_) return;
  vkDeviceWaitIdle(vk_device_);
  for (uint32_t i = 0; i < kVkFrames; ++i) {
    if (vk_fences_[i]) vkDestroyFence(vk_device_, vk_fences_[i], nullptr);
    vk_fences_[i] = VK_NULL_HANDLE;
    vk_fence_pending_[i] = false;
  }
  destroy_readback();
  if (vk_pool_) vkDestroyCommandPool(vk_device_, vk_pool_, nullptr);
  vk_pool_ = VK_NULL_HANDLE;
  const auto* ni = static_cast<const retro_hw_render_context_negotiation_interface_vulkan*>(vk_negotiation_);
  if (vk_device_from_core_ && ni && ni->destroy_device) ni->destroy_device();
  else if (!vk_device_shared_) vkDestroyDevice(vk_device_, nullptr);
  vk_device_ = VK_NULL_HANDLE;
  vk_has_image_ = false;
  vk_interface_ = nullptr;
}

void LibretroHost::submit_vulkan_frame() {
  std::lock_guard lock(g_queue_mutex);
  std::vector<VkPipelineStageFlags> stages(vk_wait_semaphores_.size(), VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = static_cast<uint32_t>(vk_pending_cmds_.size());
  si.pCommandBuffers = vk_pending_cmds_.data();
  si.waitSemaphoreCount = static_cast<uint32_t>(vk_wait_semaphores_.size());
  si.pWaitSemaphores = vk_wait_semaphores_.data();
  si.pWaitDstStageMask = stages.data();
  si.signalSemaphoreCount = vk_signal_semaphore_ ? 1 : 0;
  si.pSignalSemaphores = &vk_signal_semaphore_;
  // Pas d'attente : la barrière de cet index sera attendue quand le cœur reviendra dessus
  // (wait_sync_index), ou avant une relecture.
  VkFence fence = vk_fences_[vk_sync_index_];
  vkResetFences(vk_device_, 1, &fence);
  vk_fence_pending_[vk_sync_index_] = envoyer(vk_queue_, si, fence, "image");
  vk_sync_index_ = (vk_sync_index_ + 1) % kVkFrames;
  vk_pending_cmds_.clear();
  vk_wait_semaphores_.clear();
  vk_signal_semaphore_ = VK_NULL_HANDLE;
}

void LibretroHost::destroy_readback() const {
  Readback& r = vk_readback_;
  if (r.mapped) vkUnmapMemory(vk_device_, r.memory);
  if (r.buffer) vkDestroyBuffer(vk_device_, r.buffer, nullptr);
  if (r.memory) vkFreeMemory(vk_device_, r.memory, nullptr);
  if (r.cmd) vkFreeCommandBuffers(vk_device_, vk_pool_, 1, &r.cmd);
  if (r.fence) vkDestroyFence(vk_device_, r.fence, nullptr);
  r = Readback{};
}

// Relecture de l'image présentée. Coût mesuré sur l'intro de Sega Rally (RTX 2060, 352x224) :
// avant, ~20 ms par image, dont 17 ms à lire une mémoire HOST_COHERENT non mise en cache
// (combinée en écriture : chaque lecture du processeur traverse le bus) et 1 ms d'attente du
// GPU ; d'où les 32 im/s de mimas-run dès qu'il relit chaque image. On prend donc une mémoire
// HOST_CACHED (invalidée après la copie si elle n'est pas cohérente), gardée d'une fois sur
// l'autre avec son tampon de commandes, et on attend la barrière de la copie au lieu de
// vider toute la file.
std::vector<uint8_t> LibretroHost::read_rgb_vulkan() const {
  // Mesure (MIMAS_TIMING) : préparation, attente du GPU, copie vers la mémoire de l'hôte.
  static const bool timing = std::getenv("MIMAS_TIMING") != nullptr;
  static double t_prep = 0, t_wait = 0, t_copy = 0;
  static unsigned reads = 0;
  const auto r0 = std::chrono::steady_clock::now();
  const unsigned w = frame_w_, h = frame_h_;
  std::vector<uint8_t> rgb(static_cast<size_t>(w) * h * 3);
  if (!vk_has_image_ || !w || !h) return rgb;
  const VkImage image = vk_image_.create_info.image;
  const VkDeviceSize size = static_cast<VkDeviceSize>(w) * h * 4;
  Readback& r = vk_readback_;
  if (r.size < size) {
    // Tampon (re)créé à la taille de l'image ; le précédent n'est plus en vol (attente plus bas).
    destroy_readback();
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = size;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    vkCreateBuffer(vk_device_, &bci, nullptr, &r.buffer);
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(vk_device_, r.buffer, &req);
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(vk_setup_.gpu, &mp);
    // Préférence : visible + en cache + cohérente, puis visible + en cache, puis visible + cohérente.
    const VkMemoryPropertyFlags wanted[] = {
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT};
    uint32_t type = UINT32_MAX;
    for (VkMemoryPropertyFlags f : wanted) {
      for (uint32_t i = 0; i < mp.memoryTypeCount && type == UINT32_MAX; ++i)
        if ((req.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & f) == f) type = i;
      if (type != UINT32_MAX) break;
    }
    if (type == UINT32_MAX) type = 0;
    r.coherent = (mp.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = type;
    vkAllocateMemory(vk_device_, &mai, nullptr, &r.memory);
    vkBindBufferMemory(vk_device_, r.buffer, r.memory, 0);
    vkMapMemory(vk_device_, r.memory, 0, VK_WHOLE_SIZE, 0, &r.mapped);
    r.size = size;
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = vk_pool_;
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    vkAllocateCommandBuffers(vk_device_, &cai, &r.cmd);
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    vkCreateFence(vk_device_, &fci, nullptr, &r.fence);
  }
  VkCommandBuffer cmd = r.cmd;
  vkResetCommandBuffer(cmd, 0);
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cmd, &bi);
  VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  b.oldLayout = vk_image_.image_layout;
  b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
  b.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image;
  b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
  VkBufferImageCopy region{};
  region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  region.imageExtent = {w, h, 1};
  vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, r.buffer, 1, &region);
  b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  b.newLayout = vk_image_.image_layout;
  b.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
  // Écriture du transfert visible du processeur (la barrière la rend disponible côté hôte).
  VkMemoryBarrier hb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
  hb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  hb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, nullptr, 0, nullptr);
  vkEndCommandBuffer(cmd);
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cmd;
  const auto r1 = std::chrono::steady_clock::now();
  bool parti;
  {
    std::lock_guard lock(g_queue_mutex);
    vkResetFences(vk_device_, 1, &r.fence);
    parti = envoyer(vk_queue_, si, r.fence, "relecture");
  }
  // La barrière couvre la copie et, par l'ordre de soumission, tout le travail de l'image.
  if (!parti || !attendre(vk_device_, r.fence, "relecture")) return rgb;
  const auto r2 = std::chrono::steady_clock::now();
  if (!r.coherent) {
    VkMappedMemoryRange mr{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
    mr.memory = r.memory;
    mr.size = VK_WHOLE_SIZE;
    vkInvalidateMappedMemoryRanges(vk_device_, 1, &mr);
  }
  const uint8_t* src = static_cast<const uint8_t*>(r.mapped);
  const bool bgra = vk_image_.create_info.format == VK_FORMAT_B8G8R8A8_UNORM || vk_image_.create_info.format == VK_FORMAT_B8G8R8A8_SRGB;
  const int ir = bgra ? 2 : 0, ib = bgra ? 0 : 2;
  uint8_t* dst = rgb.data();
  for (size_t i = 0, n = static_cast<size_t>(w) * h; i < n; ++i) {
    dst[i * 3 + 0] = src[i * 4 + ir];
    dst[i * 3 + 1] = src[i * 4 + 1];
    dst[i * 3 + 2] = src[i * 4 + ib];
  }
  if (timing) {
    const auto r3 = std::chrono::steady_clock::now();
    t_prep += std::chrono::duration<double>(r1 - r0).count();
    t_wait += std::chrono::duration<double>(r2 - r1).count();
    t_copy += std::chrono::duration<double>(r3 - r2).count();
    if (++reads % 500 == 0)
      std::fprintf(stderr, "[hôte] %u relectures : préparation %.2f ms, attente %.2f ms, copie %.2f ms en moyenne\n", reads,
                   t_prep * 1e3 / reads, t_wait * 1e3 / reads, t_copy * 1e3 / reads);
  }
  return rgb;  // en Vulkan, l'origine est en haut à gauche
}

// --- interface donnée au cœur ---

void LibretroHost::vk_set_image(void* handle, const retro_vulkan_image* image, uint32_t num_semaphores,
                                const VkSemaphore* semaphores, uint32_t) {
  auto* h = static_cast<LibretroHost*>(handle);
  if (!image) {
    h->vk_has_image_ = false;
    return;
  }
  h->vk_image_ = *image;
  h->vk_has_image_ = true;
  h->vk_wait_semaphores_.assign(semaphores, semaphores + num_semaphores);
}
uint32_t LibretroHost::vk_get_sync_index(void* handle) { return static_cast<LibretroHost*>(handle)->vk_sync_index_; }
uint32_t LibretroHost::vk_get_sync_index_mask(void*) { return (1u << kVkFrames) - 1; }
void LibretroHost::vk_set_command_buffers(void* handle, uint32_t num_cmd, const VkCommandBuffer* cmd) {
  auto* h = static_cast<LibretroHost*>(handle);
  h->vk_pending_cmds_.insert(h->vk_pending_cmds_.end(), cmd, cmd + num_cmd);
}
void LibretroHost::vk_wait_sync_index(void* handle) {
  auto* h = static_cast<LibretroHost*>(handle);
  const uint32_t i = h->vk_sync_index_;
  if (h->vk_fence_pending_[i]) {
    attendre(h->vk_device_, h->vk_fences_[i], "image");
    h->vk_fence_pending_[i] = false;
  }
}
void LibretroHost::vk_lock_queue(void*) { g_queue_mutex.lock(); }
void LibretroHost::vk_unlock_queue(void*) { g_queue_mutex.unlock(); }
void LibretroHost::vk_set_signal_semaphore(void* handle, VkSemaphore semaphore) {
  static_cast<LibretroHost*>(handle)->vk_signal_semaphore_ = semaphore;
}

}  // namespace mimas
