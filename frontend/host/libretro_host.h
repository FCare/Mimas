// Hôte libretro commun aux frontaux de Mimas (test sans fenêtre, interface autonome).
//
// Charge un cœur libretro et lui fournit ses services (dossiers, journal, contexte
// Vulkan, manettes, son). L'instance Vulkan appartient au frontal (set_vulkan) ;
// l'hôte crée le périphérique s'il n'est pas fourni.
//
// L'API libretro est en C, avec des fonctions de rappel sans contexte : un seul
// hôte peut exister à la fois dans un processus.
#pragma once

#include <libretro.h>
#include <libretro_vulkan.h>

#include "host/wav_writer.h"

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace mimas {

class LibretroHost {
 public:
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
  // Le frontal fournit l'instance Vulkan avant load_game ; l'hôte crée le périphérique
  // (par l'interface de négociation du cœur si elle existe).
  void set_vulkan(const VulkanSetup& v) { vk_setup_ = v; }
  bool load_game(const std::string& path, std::string* error);
  void unload_game();
  bool game_loaded() const { return game_loaded_; }

  void run_frame();
  void reset();

  // Lecteur de CD (interface de contrôle des disques du cœur) : ouvrir le couvercle (le BIOS
  // reprend la main : menu, gestionnaire de mémoire), le refermer, ou changer de disque (jeux sur
  // plusieurs disques : la sauvegarde reste celle du jeu lancé). Faux si le cœur ne l'offre pas.
  bool disc_control() const { return disk_.set_eject_state != nullptr; }
  bool tray_open() const { return disk_.get_eject_state && disk_.get_eject_state(); }
  bool set_tray_open(bool open);
  // Ouvre le couvercle, met `path` à la place du disque courant et referme.
  bool change_disc(const std::string& path);

  // Taille utile de l'image produite par la dernière image (si `frame_valid`) ; l'image
  // elle-même est vk_image().
  bool frame_valid() const { return frame_valid_; }
  bool shutdown_requested() const { return shutdown_; }   // RETRO_ENVIRONMENT_SHUTDOWN reçu
  unsigned frame_width() const { return frame_w_; }
  unsigned frame_height() const { return frame_h_; }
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

  // Sauvegarde d'état (retro_serialize / retro_unserialize). `save_state` rend un tampon
  // vide si le cœur refuse. `state_fingerprint` : empreinte de l'état complet par section,
  // sans écrire de fichier (symbole mimas_state_fingerprint du cœur ; vide s'il est absent).
  std::vector<uint8_t> save_state();
  bool load_state(const std::vector<uint8_t>& data);
  std::string state_fingerprint();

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
  // Fichiers ouverts par le frontal (chemins à schéma « saf:// », interface Android). À donner avant load_core.
  void set_vfs(retro_vfs_interface* vfs) { vfs_ = vfs; }
  // Dernier message du cœur pour l'utilisateur (raison d'un refus), vide sinon.
  const std::string& last_message() const { return message_; }
  void set_audio_sink(AudioSink sink) { audio_ = std::move(sink); }
  // Sondage des manettes demandé par le cœur (début de retro_run, INTBACK du SMPC, lecture
  // directe des ports) : le frontal peut y relire ses manettes et rappeler set_buttons, pour que
  // le jeu voie l'état du moment et non celui du début de l'image. Sans rappel, l'état reste
  // celui donné avant retro_run (mimas-run).
  void set_input_poll(std::function<void()> poll) { input_poll_ = std::move(poll); }
  // Options du cœur (clé -> valeur), lues par le cœur au chargement et sur changement.
  void set_option(const std::string& key, const std::string& value);
  // Options posées et périphériques branchés (enregistrement d'une partie, host/partie.h).
  const std::map<std::string, std::string>& options() const { return options_; }
  unsigned port_device(unsigned port) const { return port < 12 ? port_device_[port] : ~0u; }
  bool quiet = false;
  // Mesure de latence (interface autonome, MIMAS_LATENCE) : appelés pendant retro_run quand le
  // cœur lit l'état d'un port et quand il rend son image. Nuls d'ordinaire.
  static inline void (*hook_input_read)(uint16_t buttons) = nullptr;  // boutons des deux ports
  static inline void (*hook_video)() = nullptr;

 private:
  static bool environ_cb(unsigned cmd, void* data);
  static void video_cb(const void* data, unsigned w, unsigned h, size_t pitch);
  static void audio_sample_cb(int16_t l, int16_t r);
  static size_t audio_batch_cb(const int16_t* data, size_t frames);
  static void input_poll_cb();
  static int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id);
  static void log_cb(enum retro_log_level level, const char* fmt, ...);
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
 public:
  // File Vulkan partagée entre le cœur (fil VDP1 compris), l'hôte et l'affichage du frontal :
  // toute soumission, présentation ou attente de file doit la tenir (VkQueue n'est pas
  // protégée par Vulkan).
  static std::mutex& vulkan_queue_mutex();
 private:
  static void vk_unlock_queue(void* handle);
  static void vk_set_signal_semaphore(void* handle, VkSemaphore semaphore);

  void* lib_ = nullptr;
  std::string core_name_, system_dir_, save_dir_, message_;
  retro_vfs_interface* vfs_ = nullptr;
  retro_hw_render_callback hw_{};
  retro_system_av_info av_{};
  bool game_loaded_ = false, frame_valid_ = false, options_changed_ = false, shutdown_ = false;
  unsigned frame_w_ = 0, frame_h_ = 0;
  uint16_t buttons_[2] = {0, 0};
  int16_t analog_[2][4] = {};
  // ports 0 et 1 : manette numérique ; 2 à 11 (adaptateurs 6 joueurs) : laissés au cœur tant qu'on ne les
  // pose pas (~0u)
  unsigned port_device_[12] = {RETRO_DEVICE_JOYPAD, RETRO_DEVICE_JOYPAD, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u};
  AudioSink audio_;
  std::function<void()> input_poll_;
  WavWriter wav_;   // MIMAS_WAV=fichier.wav : copie de toute la sortie son
  std::map<std::string, std::string> options_;
  retro_disk_control_ext_callback disk_{};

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
  // Relecture de l'image (read_rgb) : tampon, mémoire mise en cache par le processeur (lue
  // sans pénalité, contrairement à la mémoire combinée en écriture), tampon de commandes et
  // barrière, gardés d'une relecture à l'autre.
  struct Readback {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
    void* mapped = nullptr;
    bool coherent = true;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
  };
  mutable Readback vk_readback_;
  void destroy_readback() const;

  struct Api;
  Api* api_;
};

}  // namespace mimas
