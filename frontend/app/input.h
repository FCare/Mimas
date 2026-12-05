// Entrées de l'interface autonome : manettes (API gamepad de SDL, branchement à chaud),
// clavier, et correspondance réglable vers les périphériques Saturn des deux ports.
//
// Trois notions :
//  - le périphérique Saturn branché sur un port (manette numérique, manette 3D, rien) ;
//  - la manette de l'ordinateur qui tient ce port (choisie ou attribuée d'office) ;
//  - la correspondance : pour chaque bouton Saturn, deux commandes de manette et une touche.
// Les commandes sont celles de la manette « normalisée » de SDL (bouton du bas, gâchette
// gauche...) : une même correspondance vaut donc pour toutes les manettes que SDL reconnaît.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

namespace kronos {

enum SaturnButton {
  kSatUp, kSatDown, kSatLeft, kSatRight,
  kSatA, kSatB, kSatC, kSatX, kSatY, kSatZ,
  kSatL, kSatR, kSatStart,
  kSaturnButtons
};
const char* saturn_button_label(int button);  // pour l'écran : « Haut », « A »...

// Une commande : bouton de manette, demi-axe de manette (stick d'un côté, gâchette) ou touche.
struct Binding {
  enum Kind : uint8_t { None, Button, Axis, Key };
  Kind kind = None;
  int code = 0;  // SDL_GamepadButton, SDL_GamepadAxis ou SDL_Scancode
  int dir = 1;   // demi-axe : +1 ou -1

  bool operator==(const Binding&) const = default;
  std::string to_string() const;                    // forme du fichier de réglages
  static Binding from_string(const std::string&);   // None si le texte n'est pas reconnu
  // Nom pour l'écran ; `pad` (facultatif) donne les lettres gravées sur la manette.
  std::string label(SDL_Gamepad* pad = nullptr) const;
};

enum class Peripheral { None = 0, Pad = 1, Pad3D = 2 };

constexpr int kPadSlots = 2;  // commandes de manette par bouton Saturn

struct PlayerConfig {
  Peripheral peripheral = Peripheral::Pad;
  // Manette voulue pour ce port : GUID SDL, vide (attribution d'office) ou « none » (clavier seul).
  std::string device;
  Binding pad[kSaturnButtons][kPadSlots];
  Binding key[kSaturnButtons];
  int deadzone = 12;  // zone morte du stick analogique de la manette 3D, en pour cent

  void reset_pad();
  void reset_keys(unsigned player);
};

struct InputConfig {
  PlayerConfig player[2];

  InputConfig();
  // Fichier de réglages : clés « input.<joueur>.<...> ».
  bool set(const std::string& key, const std::string& value);  // false : clé inconnue
  void write(std::ostream& out) const;
};

// État d'un port, dans la forme que libretro attend.
struct PortState {
  uint16_t buttons = 0;       // masque des RETRO_DEVICE_ID_JOYPAD_*
  int16_t x = 0, y = 0;       // stick analogique (manette 3D), -32768..32767
  int16_t l = 0, r = 0;       // gâchettes analogiques, 0..32767
  uint32_t saturn = 0;        // les mêmes boutons, par SaturnButton (pour l'écran de réglage)
};

class InputManager {
 public:
  struct Device {
    SDL_JoystickID id = 0;
    SDL_Gamepad* pad = nullptr;
    std::string name, guid;
  };

  explicit InputManager(InputConfig& config) : config_(config) {}
  ~InputManager() { shutdown(); }
  void shutdown();  // ferme les manettes ; à appeler avant SDL_Quit

  InputConfig& config() { return config_; }
  void mark_dirty() { dirty_ = true; }

  // Charge les descriptions de manettes supplémentaires (`gamecontrollerdb.txt` du dossier
  // de réglages, s'il existe). À appeler après SDL_Init.
  void init(const std::string& config_dir);

  // Branchements, débranchements et saisie d'une commande. Renvoie true si l'événement a
  // été consommé (saisie en cours) et ne doit pas servir à autre chose.
  bool handle_event(const SDL_Event& e);

  // État du port `player` (0 ou 1). Vide pendant une saisie.
  PortState state(unsigned player, bool with_keyboard) const;

  const std::vector<Device>& devices() const { return devices_; }
  const Device* seated(unsigned player) const;  // manette qui tient ce port, ou nul
  // Choix de l'utilisateur : `guid` vide = d'office, « none » = aucune, sinon cette manette.
  void choose_device(unsigned player, const std::string& guid);

  // Saisie : la prochaine commande reçue devient celle du bouton. `slot` < kPadSlots :
  // commande de manette ; `slot` == kPadSlots : touche. Échap annule.
  void begin_capture(unsigned player, int button, int slot);
  void cancel_capture() { capture_ = {}; }
  bool capturing() const { return capture_.active; }
  bool capturing(unsigned player, int button, int slot) const;
  void clear_binding(unsigned player, int button, int slot);

  // Vrai une fois après chaque changement de réglage (à enregistrer).
  bool take_dirty() { const bool d = dirty_; dirty_ = false; return d; }
  // Message à montrer (« Manette connectée... »), vide s'il n'y en a pas de nouveau.
  std::string take_message() { std::string m; m.swap(message_); return m; }

 private:
  void add(SDL_JoystickID id);
  void remove(SDL_JoystickID id);
  void settle();
  int seat_of(SDL_JoystickID id) const;
  const Device* find(SDL_JoystickID id) const;
  bool pressed(const Binding& b, SDL_Gamepad* pad, bool analog_stick_reserved, int16_t* analog) const;

  struct Capture { bool active = false; unsigned player = 0; int button = 0, slot = 0; };

  InputConfig& config_;
  std::vector<Device> devices_;      // dans l'ordre de branchement
  SDL_JoystickID seats_[2] = {0, 0};
  Capture capture_;
  bool dirty_ = false;
  std::string message_;
};

}  // namespace kronos
