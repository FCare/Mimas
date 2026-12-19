#include "settings.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace kronos {

namespace {

// Chemin canonique pour comparer deux entrées (liens, « .. », « ./ ») ; le disque peut être absent
// (support démonté), d'où weakly_canonical, et en dernier recours le chemin tel quel.
std::string canonical_key(const std::string& path) {
  std::error_code ec;
  const auto c = std::filesystem::weakly_canonical(path, ec);
  return ec ? path : c.string();
}

void remove_same(std::vector<std::string>& list, const std::string& path) {
  const std::string key = canonical_key(path);
  list.erase(std::remove_if(list.begin(), list.end(), [&](const std::string& r) { return canonical_key(r) == key; }),
             list.end());
}

}  // namespace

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
    else if (key == "recent") {
      // Un fichier déjà listé (même chemin canonique) n'apparaît qu'une fois, à sa place la plus récente.
      const std::string k = canonical_key(value);
      if (std::none_of(recent.begin(), recent.end(), [&](const std::string& r) { return canonical_key(r) == k; }))
        recent.push_back(value);
    }
    else if (key == "window_w") window_w = std::max(320, std::atoi(value.c_str()));
    else if (key == "window_h") window_h = std::max(240, std::atoi(value.c_str()));
    else if (key == "integer_scale") integer_scale = value == "1";
    else if (key == "smooth") smooth = value == "1";
    else if (key == "show_fps") show_fps = value == "1";
    else if (key == "no_vsync") no_vsync = value == "1";
    else if (key == "presentation") presentation = value;
    else if (key == "upscale_filter") upscale_filter = value;
    else if (key == "output_filter") output_filter = value;
    else if (key == "mpeg_card") mpeg_card = value == "2" ? 2 : value == "1" ? 1 : 0;
    else if (key == "mpeg_rom") mpeg_rom_path = value;
    else if (key == "cartridge") cartridge = value;
    else if (key == "shared_cartridge") shared_cartridge = value == "1";
    else if (key == "volume") volume = std::clamp(std::atoi(value.c_str()), 0, 100);
    else if (key == "mute") mute = value == "1";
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
      << "\nmpeg_card=" << mpeg_card << "\nmpeg_rom=" << mpeg_rom_path
      << "\ncartridge=" << cartridge << "\nshared_cartridge=" << (shared_cartridge ? 1 : 0)
      << "\nvolume=" << volume << "\nmute=" << (mute ? 1 : 0) << "\n";
  for (const auto& r : recent) out << "recent=" << r << "\n";
  input.write(out);
}

void Settings::add_recent(const std::string& path) {
  remove_same(recent, path);
  recent.insert(recent.begin(), path);
  if (recent.size() > 10) recent.resize(10);
}

std::vector<std::string> Settings::recent_labels(size_t n) const {
  namespace fs = std::filesystem;
  n = std::min(n, recent.size());
  std::vector<std::string> labels(n);
  for (size_t i = 0; i < n; ++i) labels[i] = fs::path(recent[i]).stem().string();
  auto shared = [&](size_t i) {
    for (size_t j = 0; j < n; ++j)
      if (j != i && labels[j] == labels[i]) return true;
    return false;
  };
  std::vector<bool> again(n);
  for (size_t i = 0; i < n; ++i) again[i] = shared(i);
  for (size_t i = 0; i < n; ++i)
    if (again[i]) labels[i] = fs::path(recent[i]).filename().string();
  for (size_t i = 0; i < n; ++i) again[i] = shared(i);
  for (size_t i = 0; i < n; ++i)
    if (again[i]) labels[i] += "  (" + fs::path(recent[i]).parent_path().filename().string() + ")";
  return labels;
}

}  // namespace kronos
