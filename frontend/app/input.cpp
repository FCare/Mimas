#include "input.h"

#include <libretro.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <ostream>

namespace kronos {

namespace {

// Bouton Saturn -> bouton libretro que le cœur lit pour lui (voir libretro.c du cœur).
const unsigned kRetroId[kSaturnButtons] = {
    RETRO_DEVICE_ID_JOYPAD_UP, RETRO_DEVICE_ID_JOYPAD_DOWN, RETRO_DEVICE_ID_JOYPAD_LEFT, RETRO_DEVICE_ID_JOYPAD_RIGHT,
    RETRO_DEVICE_ID_JOYPAD_B,  RETRO_DEVICE_ID_JOYPAD_A,    RETRO_DEVICE_ID_JOYPAD_R,
    RETRO_DEVICE_ID_JOYPAD_Y,  RETRO_DEVICE_ID_JOYPAD_X,    RETRO_DEVICE_ID_JOYPAD_L,
    RETRO_DEVICE_ID_JOYPAD_L2, RETRO_DEVICE_ID_JOYPAD_R2,   RETRO_DEVICE_ID_JOYPAD_START,
};
const char* const kLabel[kSaturnButtons] = {"Haut", "Bas", "Gauche", "Droite", "A", "B", "C", "X", "Y", "Z", "L", "R", "Start"};
const char* const kIniName[kSaturnButtons] = {"up", "down", "left", "right", "a", "b", "c", "x", "y", "z", "l", "r", "start"};

constexpr int kDigitalThreshold = 16000;  // demi-axe compté comme appuyé
constexpr int kCaptureThreshold = 20000;  // demi-axe retenu pendant une saisie

Binding button(SDL_GamepadButton b) { return {Binding::Button, b, 1}; }
Binding axis(SDL_GamepadAxis a, int dir) { return {Binding::Axis, a, dir}; }
Binding key(SDL_Scancode s) { return {Binding::Key, s, 1}; }

std::string guid_of(SDL_JoystickID id) {
  char buf[33] = "";
  SDL_GUIDToString(SDL_GetGamepadGUIDForID(id), buf, sizeof buf);
  return buf;
}

}  // namespace

const char* saturn_button_label(int b) { return b >= 0 && b < kSaturnButtons ? kLabel[b] : ""; }

std::string Binding::to_string() const {
  switch (kind) {
    case Button:
      if (const char* s = SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(code))) return std::string("button:") + s;
      break;
    case Axis:
      if (const char* s = SDL_GetGamepadStringForAxis(static_cast<SDL_GamepadAxis>(code)))
        return std::string("axis:") + (dir < 0 ? "-" : "+") + s;
      break;
    case Key: {
      const char* s = SDL_GetScancodeName(static_cast<SDL_Scancode>(code));
      if (s && *s) return std::string("key:") + s;
      break;
    }
    case None: break;
  }
  return "none";
}

Binding Binding::from_string(const std::string& text) {
  if (text.rfind("button:", 0) == 0) {
    const SDL_GamepadButton b = SDL_GetGamepadButtonFromString(text.c_str() + 7);
    if (b != SDL_GAMEPAD_BUTTON_INVALID) return button(b);
  } else if (text.rfind("axis:", 0) == 0 && text.size() > 6) {
    const SDL_GamepadAxis a = SDL_GetGamepadAxisFromString(text.c_str() + 6);
    if (a != SDL_GAMEPAD_AXIS_INVALID) return axis(a, text[5] == '-' ? -1 : 1);
  } else if (text.rfind("key:", 0) == 0) {
    const SDL_Scancode s = SDL_GetScancodeFromName(text.c_str() + 4);
    if (s != SDL_SCANCODE_UNKNOWN) return key(s);
  }
  return {};
}

std::string Binding::label(SDL_Gamepad* pad) const {
  switch (kind) {
    case None: return "-";
    case Key: {
      const SDL_Scancode sc = static_cast<SDL_Scancode>(code);
      // Nom de la touche dans la disposition du clavier de l'utilisateur.
      const char* s = SDL_GetKeyName(SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, false));
      if (!s || !*s) s = SDL_GetScancodeName(sc);
      return s && *s ? s : "?";
    }
    case Axis:
      switch (code) {
        case SDL_GAMEPAD_AXIS_LEFTX: return dir < 0 ? "Stick G gauche" : "Stick G droite";
        case SDL_GAMEPAD_AXIS_LEFTY: return dir < 0 ? "Stick G haut" : "Stick G bas";
        case SDL_GAMEPAD_AXIS_RIGHTX: return dir < 0 ? "Stick D gauche" : "Stick D droite";
        case SDL_GAMEPAD_AXIS_RIGHTY: return dir < 0 ? "Stick D haut" : "Stick D bas";
        case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: return "Gâchette G";
        case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: return "Gâchette D";
        default: return "Axe ?";
      }
    case Button: {
      const SDL_GamepadButton b = static_cast<SDL_GamepadButton>(code);
      if (pad) {
        switch (SDL_GetGamepadButtonLabel(pad, b)) {
          case SDL_GAMEPAD_BUTTON_LABEL_A: return "A";
          case SDL_GAMEPAD_BUTTON_LABEL_B: return "B";
          case SDL_GAMEPAD_BUTTON_LABEL_X: return "X";
          case SDL_GAMEPAD_BUTTON_LABEL_Y: return "Y";
          case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return "Croix";
          case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return "Rond";
          case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return "Carré";
          case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return "Triangle";
          default: break;
        }
      }
      switch (b) {
        case SDL_GAMEPAD_BUTTON_SOUTH: return "Bouton bas";
        case SDL_GAMEPAD_BUTTON_EAST: return "Bouton droit";
        case SDL_GAMEPAD_BUTTON_WEST: return "Bouton gauche";
        case SDL_GAMEPAD_BUTTON_NORTH: return "Bouton haut";
        case SDL_GAMEPAD_BUTTON_BACK: return "Select";
        case SDL_GAMEPAD_BUTTON_GUIDE: return "Guide";
        case SDL_GAMEPAD_BUTTON_START: return "Start";
        case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "Clic stick G";
        case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "Clic stick D";
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return "Bouton L";
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return "Bouton R";
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return "Croix haut";
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "Croix bas";
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "Croix gauche";
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "Croix droite";
        default: break;
      }
      const char* s = SDL_GetGamepadStringForButton(b);
      return s ? s : "Bouton ?";
    }
  }
  return "-";
}

// Disposition d'office : les six boutons de la Saturn sur une manette à quatre boutons,
// C et Z sur les boutons de tranche, L et R sur les gâchettes ; croix et stick gauche.
void PlayerConfig::reset_pad() {
  for (auto& row : pad)
    for (auto& b : row) b = {};
  pad[kSatUp][0] = button(SDL_GAMEPAD_BUTTON_DPAD_UP), pad[kSatUp][1] = axis(SDL_GAMEPAD_AXIS_LEFTY, -1);
  pad[kSatDown][0] = button(SDL_GAMEPAD_BUTTON_DPAD_DOWN), pad[kSatDown][1] = axis(SDL_GAMEPAD_AXIS_LEFTY, 1);
  pad[kSatLeft][0] = button(SDL_GAMEPAD_BUTTON_DPAD_LEFT), pad[kSatLeft][1] = axis(SDL_GAMEPAD_AXIS_LEFTX, -1);
  pad[kSatRight][0] = button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT), pad[kSatRight][1] = axis(SDL_GAMEPAD_AXIS_LEFTX, 1);
  pad[kSatA][0] = button(SDL_GAMEPAD_BUTTON_SOUTH);
  pad[kSatB][0] = button(SDL_GAMEPAD_BUTTON_EAST);
  pad[kSatC][0] = button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
  pad[kSatX][0] = button(SDL_GAMEPAD_BUTTON_WEST);
  pad[kSatY][0] = button(SDL_GAMEPAD_BUTTON_NORTH);
  pad[kSatZ][0] = button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
  pad[kSatL][0] = axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 1);
  pad[kSatR][0] = axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1);
  pad[kSatStart][0] = button(SDL_GAMEPAD_BUTTON_START);
}

// Clavier d'office du joueur 1 (positions des touches, quelle que soit la disposition) :
// flèches, Entrée = Start, rangée du bas = A B C, rangée du milieu = X Y Z, au-dessus L R.
// Le joueur 2 n'a pas de touches d'office.
void PlayerConfig::reset_keys(unsigned player) {
  for (auto& k : key) k = {};
  if (player != 0) return;
  key[kSatUp] = kronos::key(SDL_SCANCODE_UP), key[kSatDown] = kronos::key(SDL_SCANCODE_DOWN);
  key[kSatLeft] = kronos::key(SDL_SCANCODE_LEFT), key[kSatRight] = kronos::key(SDL_SCANCODE_RIGHT);
  key[kSatA] = kronos::key(SDL_SCANCODE_Z), key[kSatB] = kronos::key(SDL_SCANCODE_X), key[kSatC] = kronos::key(SDL_SCANCODE_C);
  key[kSatX] = kronos::key(SDL_SCANCODE_A), key[kSatY] = kronos::key(SDL_SCANCODE_S), key[kSatZ] = kronos::key(SDL_SCANCODE_D);
  key[kSatL] = kronos::key(SDL_SCANCODE_Q), key[kSatR] = kronos::key(SDL_SCANCODE_E);
  key[kSatStart] = kronos::key(SDL_SCANCODE_RETURN);
}

InputConfig::InputConfig() {
  for (unsigned p = 0; p < 2; ++p) player[p].reset_pad(), player[p].reset_keys(p);
}

bool InputConfig::set(const std::string& key, const std::string& value) {
  // « input.<1|2>.<champ> »
  if (key.size() < 9 || key.compare(0, 6, "input.") != 0 || key[7] != '.' || (key[6] != '1' && key[6] != '2')) return false;
  PlayerConfig& c = player[key[6] - '1'];
  const std::string field = key.substr(8);
  if (field == "peripheral") {
    c.peripheral = value == "none" ? Peripheral::None : value == "3dpad" ? Peripheral::Pad3D : Peripheral::Pad;
  } else if (field == "device") {
    c.device = value;
  } else if (field == "deadzone") {
    c.deadzone = std::clamp(std::atoi(value.c_str()), 0, 50);
  } else if (field.compare(0, 4, "pad.") == 0 || field.compare(0, 4, "key.") == 0) {
    const std::string name = field.substr(4);
    int b = 0;
    while (b < kSaturnButtons && name != kIniName[b]) ++b;
    if (b == kSaturnButtons) return false;
    if (field[0] == 'k') {
      const Binding k = Binding::from_string(value);
      c.key[b] = k.kind == Binding::Key ? k : Binding{};
    } else {
      size_t start = 0;
      for (int slot = 0; slot < kPadSlots; ++slot) {
        const size_t bar = value.find('|', start);
        const Binding k = start <= value.size() ? Binding::from_string(value.substr(start, bar == std::string::npos ? bar : bar - start)) : Binding{};
        c.pad[b][slot] = k.kind == Binding::Button || k.kind == Binding::Axis ? k : Binding{};
        start = bar == std::string::npos ? value.size() + 1 : bar + 1;
      }
    }
  } else {
    return false;
  }
  return true;
}

void InputConfig::write(std::ostream& out) const {
  for (int p = 0; p < 2; ++p) {
    const PlayerConfig& c = player[p];
    const std::string prefix = "input." + std::to_string(p + 1) + ".";
    out << prefix << "peripheral=" << (c.peripheral == Peripheral::None ? "none" : c.peripheral == Peripheral::Pad3D ? "3dpad" : "pad") << "\n";
    out << prefix << "device=" << c.device << "\n";
    out << prefix << "deadzone=" << c.deadzone << "\n";
    for (int b = 0; b < kSaturnButtons; ++b) {
      out << prefix << "pad." << kIniName[b] << "=";
      for (int slot = 0; slot < kPadSlots; ++slot) out << (slot ? "|" : "") << c.pad[b][slot].to_string();
      out << "\n" << prefix << "key." << kIniName[b] << "=" << c.key[b].to_string() << "\n";
    }
  }
}

void InputManager::shutdown() {
  for (Device& d : devices_) SDL_CloseGamepad(d.pad);
  devices_.clear();
  seats_[0] = seats_[1] = 0;
}

void InputManager::init(const std::string& config_dir) {
  const std::string db = config_dir + "/gamecontrollerdb.txt";
  std::error_code ec;
  if (std::filesystem::exists(db, ec)) SDL_AddGamepadMappingsFromFile(db.c_str());
}

const InputManager::Device* InputManager::find(SDL_JoystickID id) const {
  for (const Device& d : devices_)
    if (d.id == id) return &d;
  return nullptr;
}

int InputManager::seat_of(SDL_JoystickID id) const {
  for (int p = 0; p < 2; ++p)
    if (id && seats_[p] == id) return p;
  return -1;
}

const InputManager::Device* InputManager::seated(unsigned player) const {
  return player < 2 && seats_[player] ? find(seats_[player]) : nullptr;
}

// Répartit les manettes branchées sur les deux ports. Une manette en place y reste (un
// débranchement ne décale pas l'autre joueur) ; la manette voulue par un port l'emporte sur
// celle qui l'occupait ; les manettes libres prennent les ports libres, dans l'ordre de
// branchement.
void InputManager::settle() {
  for (int p = 0; p < 2; ++p)
    if (!find(seats_[p]) || config_.player[p].device == "none") seats_[p] = 0;
  for (int p = 0; p < 2; ++p) {
    const std::string& want = config_.player[p].device;
    if (want.empty() || want == "none") continue;
    const Device* cur = find(seats_[p]);
    if (cur && cur->guid == want) continue;
    for (const Device& d : devices_) {
      if (d.guid != want) continue;
      const int q = seat_of(d.id);
      if (q >= 0 && config_.player[q].device == want) continue;  // déjà à sa place voulue
      if (q >= 0) seats_[q] = 0;
      seats_[p] = d.id;
      break;
    }
  }
  for (const Device& d : devices_) {
    if (seat_of(d.id) >= 0) continue;
    for (int p = 0; p < 2; ++p)
      if (!seats_[p] && config_.player[p].device != "none") {
        seats_[p] = d.id;
        break;
      }
  }
}

void InputManager::add(SDL_JoystickID id) {
  if (find(id)) return;
  SDL_Gamepad* pad = SDL_OpenGamepad(id);
  if (!pad) return;
  Device d;
  d.id = id;
  d.pad = pad;
  const char* name = SDL_GetGamepadName(pad);
  d.name = name && *name ? name : "Manette";
  d.guid = guid_of(id);
  devices_.push_back(d);
  settle();
  const int p = seat_of(id);
  message_ = "Manette connectée : " + d.name + (p >= 0 ? " (joueur " + std::to_string(p + 1) + ")" : " (sans joueur)");
}

void InputManager::remove(SDL_JoystickID id) {
  const auto it = std::find_if(devices_.begin(), devices_.end(), [id](const Device& d) { return d.id == id; });
  if (it == devices_.end()) return;
  const int p = seat_of(id);
  message_ = "Manette débranchée : " + it->name + (p >= 0 ? " (joueur " + std::to_string(p + 1) + ")" : "");
  SDL_CloseGamepad(it->pad);
  devices_.erase(it);
  settle();
}

void InputManager::choose_device(unsigned player, const std::string& guid) {
  if (player > 1) return;
  config_.player[player].device = guid;
  settle();
  dirty_ = true;
}

void InputManager::begin_capture(unsigned player, int button, int slot) {
  if (player > 1 || button < 0 || button >= kSaturnButtons || slot < 0 || slot > kPadSlots) return;
  capture_ = {true, player, button, slot};
}

bool InputManager::capturing(unsigned player, int button, int slot) const {
  return capture_.active && capture_.player == player && capture_.button == button && capture_.slot == slot;
}

void InputManager::clear_binding(unsigned player, int button, int slot) {
  if (player > 1 || button < 0 || button >= kSaturnButtons || slot < 0 || slot > kPadSlots) return;
  PlayerConfig& c = config_.player[player];
  (slot == kPadSlots ? c.key[button] : c.pad[button][slot]) = {};
  dirty_ = true;
}

bool InputManager::handle_event(const SDL_Event& e) {
  if (e.type == SDL_EVENT_GAMEPAD_ADDED) return add(e.gdevice.which), false;
  if (e.type == SDL_EVENT_GAMEPAD_REMOVED) return remove(e.gdevice.which), false;
  if (!capture_.active) return false;

  PlayerConfig& c = config_.player[capture_.player];
  const bool want_key = capture_.slot == kPadSlots;
  Binding got;
  switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
      if (e.key.scancode == SDL_SCANCODE_ESCAPE) return cancel_capture(), true;
      if (want_key && !e.key.repeat) got = key(e.key.scancode);
      break;
    case SDL_EVENT_KEY_UP: return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
      if (!want_key) got = button(static_cast<SDL_GamepadButton>(e.gbutton.button));
      break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
      if (!want_key && std::abs(static_cast<int>(e.gaxis.value)) > kCaptureThreshold)
        got = axis(static_cast<SDL_GamepadAxis>(e.gaxis.axis), e.gaxis.value < 0 ? -1 : 1);
      break;
    default: return false;
  }
  if (got.kind != Binding::None) {
    (want_key ? c.key[capture_.button] : c.pad[capture_.button][capture_.slot]) = got;
    capture_ = {};
    dirty_ = true;
  }
  return true;
}

bool InputManager::pressed(const Binding& b, SDL_Gamepad* pad, bool analog_stick_reserved, int16_t* analog) const {
  if (b.kind == Binding::Button) {
    if (!SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(b.code))) return false;
    *analog = 32767;
    return true;
  }
  if (b.kind != Binding::Axis) return false;
  // Manette 3D : le stick gauche est le stick analogique, il ne sert plus de croix.
  if (analog_stick_reserved && (b.code == SDL_GAMEPAD_AXIS_LEFTX || b.code == SDL_GAMEPAD_AXIS_LEFTY)) return false;
  const int v = std::clamp(SDL_GetGamepadAxis(pad, static_cast<SDL_GamepadAxis>(b.code)) * b.dir, 0, 32767);
  *analog = std::max<int16_t>(*analog, static_cast<int16_t>(v));
  return v > kDigitalThreshold;
}

PortState InputManager::state(unsigned player, bool with_keyboard) const {
  PortState s;
  if (player > 1 || capture_.active) return s;
  const PlayerConfig& c = config_.player[player];
  if (c.peripheral == Peripheral::None) return s;
  const Device* dev = seated(player);
  SDL_Gamepad* pad = dev ? dev->pad : nullptr;
  const bool is3d = c.peripheral == Peripheral::Pad3D;
  const bool* keys = with_keyboard ? SDL_GetKeyboardState(nullptr) : nullptr;

  for (int b = 0; b < kSaturnButtons; ++b) {
    bool on = false;
    int16_t analog = 0;
    if (pad)
      for (int slot = 0; slot < kPadSlots; ++slot) on |= pressed(c.pad[b][slot], pad, is3d, &analog);
    if (keys && c.key[b].kind == Binding::Key && keys[c.key[b].code]) on = true, analog = 32767;
    if (on) s.saturn |= 1u << b, s.buttons |= static_cast<uint16_t>(1u << kRetroId[b]);
    if (b == kSatL) s.l = analog;
    if (b == kSatR) s.r = analog;
  }
  if (is3d && pad) {
    // Zone morte ronde, puis la course restante ramenée à la pleine échelle.
    const double x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0, y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0;
    const double len = std::sqrt(x * x + y * y), dead = c.deadzone / 100.0;
    if (len > dead) {
      const double k = std::min(1.0, (len - dead) / (1.0 - dead)) / len;
      s.x = static_cast<int16_t>(std::clamp(x * k, -1.0, 1.0) * 32767.0);
      s.y = static_cast<int16_t>(std::clamp(y * k, -1.0, 1.0) * 32767.0);
    }
  }
  return s;
}

}  // namespace kronos
