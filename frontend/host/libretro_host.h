// Hôte libretro commun aux frontaux de Kronos (test sans fenêtre, interface autonome).
//
// Charge un cœur libretro, lui fournit ses services (dossiers, journal, contexte
// OpenGL, manettes, son) et lui donne un tampon d'image hors écran. Le contexte
// OpenGL appartient au frontal : il le rend courant avant d'appeler l'hôte et
// fournit `get_proc` pour charger les fonctions.
//
// L'API libretro est en C, avec des fonctions de rappel sans contexte : un seul
// hôte peut exister à la fois dans un processus.
#pragma once

#include <libretro.h>
#include <libretro_vulkan.h>

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace kronos {

class LibretroHost {
 public:
  using GetProc = void* (*)(const char*);

  enum class Renderer { OpenGL, Vulkan };
  // Instance Vulkan fournie par le frontal (avec une surface si l'image doit être affichée).
  struct VulkanSetup {
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice gpu = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    PFN_vkGetInstanceProcAddr get_instance_proc_addr = nullptr;
    // Périphérique déjà créé par le frontal (partagé avec son affichage) ; sinon l'hôte en crée un.
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queue_family = 0;
  };
  using AudioSink = std::function<void(const int16_t* stereo, size_t frames)>;

  LibretroHost();
  ~LibretroHost();
  LibretroHost(const LibretroHost&) = delete;
  LibretroHost& operator=(const LibretroHost&) = delete;

  // Charge le cœur. Renvoie false et remplit `error` en cas d'échec.
  bool load_core(const std::string& path, std::string* error);
  void set_directories(const std::string& system_dir, const std::string& save_dir);
  // Rendu proposé au cœur (RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER). En Vulkan, le
  // frontal fournit l'instance avant load_game ; l'hôte crée le périphérique (par
  // l'interface de négociation du cœur si elle existe).
  void set_renderer(Renderer r) { renderer_ = r; }
  void set_vulkan(const VulkanSetup& v) { vk_setup_ = v; }
  Renderer renderer_in_use() const { return using_vulkan_ ? Renderer::Vulkan : Renderer::OpenGL; }
  // En OpenGL, le frontal doit avoir rendu son contexte courant (get_proc peut être nul en Vulkan).
  bool load_game(const std::string& path, GetProc get_proc, std::string* error);
  void unload_game();
  bool game_loaded() const { return game_loaded_; }

  void run_frame();
  void reset();
  // Sauvegardes d'état du cœur (format .yss de Kronos). Le cœur les refuse tant qu'il n'a pas rendu d'image.
  bool load_state(const std::vector<uint8_t>& state);
  std::vector<uint8_t> save_state();

  // Image produite par la dernière image (si `frame_valid`) : tampon OpenGL et taille utile.
  // L'origine est en bas à gauche, comme toujours en OpenGL.
  bool frame_valid() const { return frame_valid_; }
  unsigned frame_width() const { return frame_w_; }
  unsigned frame_height() const { return frame_h_; }
  unsigned framebuffer() const { return fbo_; }
  unsigned color_texture() const { return color_tex_; }
  unsigned texture_width() const { return fb_w_; }
  unsigned texture_height() const { return fb_h_; }
  // Lit l'image courante en RVB, de haut en bas.
  std::vector<uint8_t> read_rgb() const;
  // Copie d'un morceau de la mémoire de travail haute de la Saturn (0x06000000 + offset),
  // octets dans l'ordre de la machine émulée. Vide si le cœur ne l'expose pas.
  std::vector<uint8_t> read_work_ram(uint32_t offset, size_t size, bool low = false) const;   // low : mémoire basse (0x00200000)

  // Vulkan : périphérique créé pour le cœur et dernière image présentée par lui.
  VkDevice vk_device() const { return vk_device_; }
  VkQueue vk_queue() const { return vk_queue_; }
  uint32_t vk_queue_family() const { return vk_family_; }
  VkPhysicalDevice vk_gpu() const { return vk_setup_.gpu; }
  const retro_vulkan_image* vk_image() const { return vk_has_image_ ? &vk_image_ : nullptr; }

  const retro_system_av_info& av_info() const { return av_; }
  const std::string& core_name() const { return core_name_; }

  // Manette numérique du port `port` : masque des RETRO_DEVICE_ID_JOYPAD_*.
  void set_buttons(unsigned port, uint16_t mask) { buttons_[port & 1] = mask; }
  // Manette analogique (manette 3D) : stick -32768..32767, gâchettes 0..32767.
  void set_analog(unsigned port, int16_t x, int16_t y, int16_t l, int16_t r) {
    analog_[port & 1][0] = x, analog_[port & 1][1] = y, analog_[port & 1][2] = l, analog_[port & 1][3] = r;
  }
  // Périphérique libretro branché sur le port (RETRO_DEVICE_JOYPAD d'office, RETRO_DEVICE_ANALOG
  // pour la manette 3D, RETRO_DEVICE_NONE). Peut changer en cours de jeu.
  void set_port_device(unsigned port, unsigned device);
  void set_audio_sink(AudioSink sink) { audio_ = std::move(sink); }
  // Options du cœur (clé -> valeur), lues par le cœur au chargement et sur changement.
  void set_option(const std::string& key, const std::string& value);
  bool quiet = false;

 private:
  static bool environ_cb(unsigned cmd, void* data);
  static void video_cb(const void* data, unsigned w, unsigned h, size_t pitch);
  static void audio_sample_cb(int16_t l, int16_t r);
  static size_t audio_batch_cb(const int16_t* data, size_t frames);
  static void input_poll_cb();
  static int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id);
  static void log_cb(enum retro_log_level level, const char* fmt, ...);
  static uintptr_t get_framebuffer_cb();
  static retro_proc_address_t get_proc_cb(const char* sym);
  void create_framebuffer();
  void destroy_framebuffer();
  bool create_vulkan_device(std::string* error);
  void destroy_vulkan_device();
  void submit_vulkan_frame();
  std::vector<uint8_t> read_rgb_vulkan() const;
  static void vk_set_image(void* handle, const retro_vulkan_image* image, uint32_t num_semaphores,
                           const VkSemaphore* semaphores, uint32_t src_queue_family);
  static uint32_t vk_get_sync_index(void* handle);
  static uint32_t vk_get_sync_index_mask(void* handle);
  static void vk_set_command_buffers(void* handle, uint32_t num_cmd, const VkCommandBuffer* cmd);
  static void vk_wait_sync_index(void* handle);
  static void vk_lock_queue(void* handle);
  static void vk_unlock_queue(void* handle);
  static void vk_set_signal_semaphore(void* handle, VkSemaphore semaphore);

  void* lib_ = nullptr;
  std::string core_name_, system_dir_, save_dir_;
  GetProc get_proc_ = nullptr;
  retro_hw_render_callback hw_{};
  retro_system_av_info av_{};
  bool game_loaded_ = false, frame_valid_ = false, options_changed_ = false;
  unsigned fbo_ = 0, color_tex_ = 0, depth_rb_ = 0, fb_w_ = 0, fb_h_ = 0, frame_w_ = 0, frame_h_ = 0;
  uint16_t buttons_[2] = {0, 0};
  int16_t analog_[2][4] = {};
  unsigned port_device_[2] = {RETRO_DEVICE_JOYPAD, RETRO_DEVICE_JOYPAD};
  AudioSink audio_;
  std::map<std::string, std::string> options_;

  Renderer renderer_ = Renderer::OpenGL;
  bool using_vulkan_ = false;
  VulkanSetup vk_setup_;
  VkDevice vk_device_ = VK_NULL_HANDLE;
  VkQueue vk_queue_ = VK_NULL_HANDLE;
  uint32_t vk_family_ = 0;
  bool vk_device_from_core_ = false, vk_device_shared_ = false;
  const void* vk_negotiation_ = nullptr;  // retro_hw_render_context_negotiation_interface_vulkan
  retro_vulkan_image vk_image_{};
  bool vk_has_image_ = false;
  std::vector<VkSemaphore> vk_wait_semaphores_;
  std::vector<VkCommandBuffer> vk_pending_cmds_;
  VkSemaphore vk_signal_semaphore_ = VK_NULL_HANDLE;
  VkCommandPool vk_pool_ = VK_NULL_HANDLE;  // pour les relectures
  // Images en vol : le CPU émule l'image suivante pendant que le GPU finit celle-ci. Une
  // barrière par index de synchronisation (retro_hw_render_interface_vulkan).
  static constexpr uint32_t kVkFrames = 3;
  VkFence vk_fences_[kVkFrames] = {};
  bool vk_fence_pending_[kVkFrames] = {};
  uint32_t vk_sync_index_ = 0;
  void* vk_interface_ = nullptr;           // retro_hw_render_interface_vulkan

  struct Api;
  Api* api_;
};

}  // namespace kronos
