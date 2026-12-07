#include "settings.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace kronos {

std::string Settings::config_dir() {
  const char* xdg = std::getenv("XDG_CONFIG_HOME");
  const char* home = std::getenv("HOME");
  std::filesystem::path base = xdg && *xdg ? xdg : std::filesystem::path(home ? home : ".") / ".config";
  return (base / "kronos").string();
}

void Settings::load() {
  std::ifstream in(config_dir() + "/kronos.ini");
  std::string line;
  while (std::getline(in, line)) {
    const auto eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
    if (key == "core") core_path = value;
    else if (key == "bios") bios_path = value;
    else if (key == "last_dir") last_dir = value;
    else if (key == "recent") recent.push_back(value);
    else if (key == "window_w") window_w = std::max(320, std::atoi(value.c_str()));
    else if (key == "window_h") window_h = std::max(240, std::atoi(value.c_str()));
    else if (key == "integer_scale") integer_scale = value == "1";
    else if (key == "smooth") smooth = value == "1";
    else if (key == "show_fps") show_fps = value == "1";
    else if (key == "no_vsync") no_vsync = value == "1";
    else if (key == "presentation") presentation = value;
    else if (key == "upscale_filter") upscale_filter = value;
    else if (key == "output_filter") output_filter = value;
    else if (key == "mpeg_card") mpeg_card = value == "1";
    else if (key == "mpeg_rom") mpeg_rom_path = value;
    else input.set(key, value);
  }
}

void Settings::save() const {
  std::filesystem::create_directories(config_dir());
  std::ofstream out(config_dir() + "/kronos.ini");
  out << "core=" << core_path << "\nbios=" << bios_path << "\nlast_dir=" << last_dir << "\nwindow_w=" << window_w
      << "\nwindow_h=" << window_h << "\ninteger_scale=" << (integer_scale ? 1 : 0) << "\nsmooth=" << (smooth ? 1 : 0)
      << "\nshow_fps=" << (show_fps ? 1 : 0) << "\nno_vsync=" << (no_vsync ? 1 : 0) << "\npresentation=" << presentation
      << "\nupscale_filter=" << upscale_filter << "\noutput_filter=" << output_filter
      << "\nmpeg_card=" << (mpeg_card ? 1 : 0) << "\nmpeg_rom=" << mpeg_rom_path << "\n";
  for (const auto& r : recent) out << "recent=" << r << "\n";
  input.write(out);
}

void Settings::add_recent(const std::string& path) {
  recent.erase(std::remove(recent.begin(), recent.end(), path), recent.end());
  recent.insert(recent.begin(), path);
  if (recent.size() > 10) recent.resize(10);
}

}  // namespace kronos
