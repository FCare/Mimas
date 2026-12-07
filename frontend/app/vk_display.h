// Affichage Vulkan de l'interface autonome : instance, surface SDL, périphérique
// partagé avec le cœur, chaîne d'images et rendu de Dear ImGui.
#pragma once

#include <SDL3/SDL.h>
#include <imgui.h>

#include <string>
#include <vector>

#include "host/libretro_host.h"

namespace kronos {

class VkDisplay {
 public:
  bool init(SDL_Window* window, std::string* error);
  void shutdown();
  void new_frame();
  // Rend ImGui (et donc l'image du jeu, dessinée comme une texture ImGui) et présente.
  void render(ImDrawData* draw_data);
  // Texture ImGui pour l'image présentée par le cœur (vue Vulkan échantillonnable).
  ImTextureID texture_for(const retro_vulkan_image* image, unsigned width, unsigned height);
  // Instance et périphérique à donner à l'hôte libretro.
  LibretroHost::VulkanSetup setup() const;
  // Mode sans synchro : présentation qui n'attend jamais la synchronisation verticale
  // (MAILBOX, sinon IMMEDIATE, repli FIFO). La chaîne d'images est recréée à la
  // prochaine image si le mode de présentation retenu change.
  void set_no_vsync(bool on);
  // Réglage « presentation » (auto, fifo, mailbox, immediate), fréquence de l'écran de la
  // fenêtre et cadence de l'émulation (voir pick_present_mode dans vk_display.cpp).
  void set_presentation(const std::string& pref, double display_hz, double emu_fps);
  // Nom du mode de présentation en service (pour l'affichage des images par seconde).
  const char* present_mode_name() const;
  // Capture de la dernière image rendue dans la fenêtre (RVB, de haut en bas).
  bool capture(std::vector<uint8_t>* rgb, int* w, int* h);

 private:
  void update_present_mode();
  struct Impl;
  Impl* impl_ = nullptr;
};

}  // namespace kronos
