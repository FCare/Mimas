// Réglages de l'interface autonome, dans un fichier texte « clé=valeur »
// ($XDG_CONFIG_HOME/kronos/kronos.ini, ou ~/.config/kronos/kronos.ini).
#pragma once

#include <string>
#include <vector>

#include "input.h"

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
  // Sans synchro (mesure) : l'émulation n'est plus bornée à 60/50 images par seconde et
  // l'affichage ne suit plus la synchronisation verticale (clé no_vsync).
  bool no_vsync = false;
  // Mode de présentation avec synchro (clé presentation) : auto (FIFO sur un écran au moins
  // 1,5 fois plus rapide que l'émulation, sinon MAILBOX), fifo, mailbox, immediate.
  std::string presentation = "auto";
  // Options du cœur : agrandissement (kronos_upscale_filter : none, hq4x, 4xbrz, 6xbrz) et
  // filtre de sortie (kronos_video_filter_type : 0 aucun, 1 bilinéaire, 2 bicubique, 3 adaptatif, 5 bob,
  // 6 lignes de balayage).
  std::string upscale_filter = "none";
  std::string output_filter = "0";
  // Carte Video CD (MPEG) branchée (option du cœur kronos_mpeg_card, prise en compte au lancement
  // d'un disque) et ROM de la carte (lecteur Video CD intégré, facultative ; clés mpeg_card, mpeg_rom).
  // 0 absente, 1 carte NTSC (version 1), 2 carte PAL MK-80310 (version 2, rejette le balayage NTSC).
  int mpeg_card = 0;
  std::string mpeg_rom_path;
  // Cartouche du port d'extension (option du cœur kronos_addon_cartridge, prise en compte au
  // lancement d'un disque ; clé cartridge) : none, 1M_extended_ram, 4M_extended_ram,
  // 16M_extended_ram, 512K_backup_ram, 1M_backup_ram, 2M_backup_ram, 4M_backup_ram. Le cœur
  // branche de lui-même la RAM ou la ROM qu'exigent les jeux de sa base (utils/src/db.c).
  std::string cartridge = "none";
  // Cartouche de sauvegarde commune à tous les jeux, comme une vraie (kronos_addon_cartridge_shared ;
  // clé shared_cartridge). Sinon, un fichier par jeu.
  bool shared_cartridge = true;
  // Volume de la sortie son en pour cent (0 à 100) et coupure (clés volume, mute). Appliqué au
  // flux SDL seulement : le cœur, son SCSP et l'enregistrement KRONOS_WAV n'en voient rien.
  int volume = 100;
  bool mute = false;
  InputConfig input;  // manettes et clavier (clés « input.* »)

  static std::string config_dir();
  void load();
  void save() const;
  void add_recent(const std::string& path);
  // Noms affichés pour les n premiers récents : le titre (nom sans extension), avec l'extension
  // quand deux entrées ont le même titre (Lunar.cue / Lunar.7z), puis le dossier parent si le nom
  // complet est encore partagé.
  std::vector<std::string> recent_labels(size_t n) const;
};

}  // namespace kronos
