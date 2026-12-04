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

#include <cstring>
#include <mutex>

#include "libretro_host.h"

namespace kronos {

namespace {
LibretroHost* g_vk_host = nullptr;
std::mutex g_queue_mutex;
retro_hw_render_interface_vulkan g_iface{};
}  // namespace

bool LibretroHost::create_vulkan_device(std::string* error) {
  g_vk_host = this;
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
    vkGetPhysicalDeviceFeatures(vk_setup_.gpu, &features);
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
  vkQueueSubmit(vk_queue_, 1, &si, fence);
  vk_fence_pending_[vk_sync_index_] = true;
  vk_sync_index_ = (vk_sync_index_ + 1) % kVkFrames;
  vk_pending_cmds_.clear();
  vk_wait_semaphores_.clear();
  vk_signal_semaphore_ = VK_NULL_HANDLE;
}

std::vector<uint8_t> LibretroHost::read_rgb_vulkan() const {
  const unsigned w = frame_w_, h = frame_h_;
  std::vector<uint8_t> rgb(static_cast<size_t>(w) * h * 3);
  if (!vk_has_image_ || !w || !h) return rgb;
  const VkImage image = vk_image_.create_info.image;
  const VkDeviceSize size = static_cast<VkDeviceSize>(w) * h * 4;
  VkBuffer buf;
  VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bci.size = size;
  bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  vkCreateBuffer(vk_device_, &bci, nullptr, &buf);
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(vk_device_, buf, &req);
  VkPhysicalDeviceMemoryProperties mp;
  vkGetPhysicalDeviceMemoryProperties(vk_setup_.gpu, &mp);
  uint32_t type = 0;
  for (uint32_t i = 0; i < mp.memoryTypeCount; ++i)
    if ((req.memoryTypeBits & (1u << i)) &&
        (mp.memoryTypes[i].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) ==
            (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
      type = i;
      break;
    }
  VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  mai.allocationSize = req.size;
  mai.memoryTypeIndex = type;
  VkDeviceMemory mem;
  vkAllocateMemory(vk_device_, &mai, nullptr, &mem);
  vkBindBufferMemory(vk_device_, buf, mem, 0);

  VkCommandBuffer cmd;
  VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  cai.commandPool = vk_pool_;
  cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cai.commandBufferCount = 1;
  vkAllocateCommandBuffers(vk_device_, &cai, &cmd);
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
  vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &region);
  b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  b.newLayout = vk_image_.image_layout;
  b.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
  vkEndCommandBuffer(cmd);
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cmd;
  {
    std::lock_guard lock(g_queue_mutex);
    vkQueueSubmit(vk_queue_, 1, &si, VK_NULL_HANDLE);
    vkQueueWaitIdle(vk_queue_);
  }
  void* p = nullptr;
  vkMapMemory(vk_device_, mem, 0, size, 0, &p);
  const uint8_t* src = static_cast<const uint8_t*>(p);
  const bool bgra = vk_image_.create_info.format == VK_FORMAT_B8G8R8A8_UNORM || vk_image_.create_info.format == VK_FORMAT_B8G8R8A8_SRGB;
  for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
    rgb[i * 3 + 0] = src[i * 4 + (bgra ? 2 : 0)];
    rgb[i * 3 + 1] = src[i * 4 + 1];
    rgb[i * 3 + 2] = src[i * 4 + (bgra ? 0 : 2)];
  }
  vkUnmapMemory(vk_device_, mem);
  vkFreeCommandBuffers(vk_device_, vk_pool_, 1, &cmd);
  vkDestroyBuffer(vk_device_, buf, nullptr);
  vkFreeMemory(vk_device_, mem, nullptr);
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
    vkWaitForFences(h->vk_device_, 1, &h->vk_fences_[i], VK_TRUE, UINT64_MAX);
    h->vk_fence_pending_[i] = false;
  }
}
void LibretroHost::vk_lock_queue(void*) { g_queue_mutex.lock(); }
void LibretroHost::vk_unlock_queue(void*) { g_queue_mutex.unlock(); }
void LibretroHost::vk_set_signal_semaphore(void* handle, VkSemaphore semaphore) {
  static_cast<LibretroHost*>(handle)->vk_signal_semaphore_ = semaphore;
}

}  // namespace kronos
