// Réglages de l'interface autonome, dans un fichier texte « clé=valeur »
// ($XDG_CONFIG_HOME/kronos/kronos.ini, ou ~/.config/kronos/kronos.ini).
#pragma once

#include <string>
#include <vector>

namespace kronos {

struct Settings {
  std::string core_path;   // vide : à côté de l'exécutable, puis dossier du cœur dans le dépôt
  std::string bios_path;
  std::string last_dir;
  std::vector<std::string> recent;  // disques ouverts récemment, le plus récent d'abord
  int window_w = 1280, window_h = 960;
  bool integer_scale = false;
  bool smooth = false;
  bool show_fps = false;
  std::string renderer = "vulkan";  // "vulkan" ou "opengl" (pris en compte au démarrage)

  static std::string config_dir();
  void load();
  void save() const;
  void add_recent(const std::string& path);
};

}  // namespace kronos
