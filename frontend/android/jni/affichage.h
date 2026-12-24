// Affichage Vulkan de l'application Android : instance et périphérique partagés avec le cœur, image du jeu
// copiée à l'échelle (vkCmdBlitImage, sans programme ni pipeline) dans la surface.
#pragma once
#include <android/native_window.h>
#include <vulkan/vulkan.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "host/libretro_host.h"

namespace mimas {
class Affichage {
 public:
  // prudent : aucune capacité facultative du GPU, sauf robustBufferAccess.
  bool init(bool prudent, std::string* erreur);
  void fini();
  LibretroHost::VulkanSetup setup() const;
  // Fil de l'interface : nouvelle fenêtre, ou NULL quand Android la reprend (rien ne l'utilise plus au retour).
  void fenetre(ANativeWindow* w);
  void taille_changee();
  enum class Cadre { kQuatreTiers, kEntier, kEtire };
  void cadrer(Cadre c, bool lisse) { cadre_ = c; lisse_ = lisse; }
  // Fil d'émulation.
  void presenter(const retro_vulkan_image* image, unsigned w, unsigned h);

 private:
  bool creer_chaine();
  void detruire_chaine();
  void detruire_surface();
  static constexpr uint32_t kVol = 2;
  std::mutex m_;
  ANativeWindow* fenetre_ = nullptr;
  VkInstance instance_ = VK_NULL_HANDLE;
  VkPhysicalDevice gpu_ = VK_NULL_HANDLE;
  VkDevice device_ = VK_NULL_HANDLE;
  VkQueue file_ = VK_NULL_HANDLE;
  uint32_t famille_ = 0;
  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkSwapchainKHR chaine_ = VK_NULL_HANDLE;
  VkExtent2D taille_{};
  std::vector<VkImage> images_;
  std::vector<VkSemaphore> finies_;            // une par image de la chaîne
  VkCommandPool pool_ = VK_NULL_HANDLE;
  VkCommandBuffer cmd_[kVol] = {};
  VkFence barriere_[kVol] = {};
  VkSemaphore acquise_[kVol] = {};
  uint32_t i_ = 0;
  bool refaire_ = false;
  std::atomic<Cadre> cadre_{Cadre::kQuatreTiers};
  std::atomic<bool> lisse_{true};
};
}  // namespace mimas
