// Affichage Vulkan de l'interface autonome : instance, surface SDL, périphérique
// partagé avec le cœur, chaîne d'images et rendu de Dear ImGui.
#pragma once

#include <SDL3/SDL.h>
#include <imgui.h>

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
  // Capture de la dernière image rendue dans la fenêtre (RVB, de haut en bas).
  bool capture(std::vector<uint8_t>* rgb, int* w, int* h);

 private:
  struct Impl;
  Impl* impl_ = nullptr;
};

}  // namespace kronos
