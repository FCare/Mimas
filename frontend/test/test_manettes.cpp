// Test des manettes de l'interface autonome, sans fenêtre ni matériel : SDL fournit des
// manettes virtuelles qu'on branche, débranche et actionne par programme.
//   manettes-build/test-manettes     (code de retour 0 si tout est conforme)
// Les vraies manettes branchées sur la machine sont écartées pour la durée du test.
#include <SDL3/SDL.h>
#include <libretro.h>

#include <cstdio>
#include <sstream>
#include <string>

#include "app/input.h"

using namespace kronos;

namespace {

int g_failed = 0, g_checked = 0;

void check(bool ok, const char* what) {
  ++g_checked;
  if (!ok) ++g_failed;
  std::printf("%s  %s\n", ok ? "conforme" : "ÉCART   ", what);
}

SDL_JoystickID attach(const char* name, Uint16 product) {
  SDL_VirtualJoystickDesc desc;
  SDL_INIT_INTERFACE(&desc);
  desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
  desc.vendor_id = 0x1209;
  desc.product_id = product;
  desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
  desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
  desc.name = name;
  return SDL_AttachVirtualJoystick(&desc);
}

void pump(InputManager& in) {
  for (int i = 0; i < 3; ++i) {
    SDL_PumpEvents();
    SDL_Event e;
    while (SDL_PollEvent(&e)) in.handle_event(e);
  }
}

void set_button(InputManager& in, SDL_JoystickID id, SDL_GamepadButton b, bool down) {
  SDL_SetJoystickVirtualButton(SDL_GetJoystickFromID(id), b, down);
  pump(in);
}

void set_axis(InputManager& in, SDL_JoystickID id, SDL_GamepadAxis a, Sint16 v) {
  SDL_SetJoystickVirtualAxis(SDL_GetJoystickFromID(id), a, v);
  pump(in);
}

bool has(const PortState& s, unsigned retro_id) { return s.buttons & (1u << retro_id); }
bool seated_is(const InputManager& in, unsigned p, SDL_JoystickID id) { return in.seated(p) && in.seated(p)->id == id; }

}  // namespace

int main() {
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, "0x1209/0x5301,0x1209/0x5302");
  if (!SDL_Init(SDL_INIT_GAMEPAD)) {
    std::fprintf(stderr, "erreur : SDL_Init : %s\n", SDL_GetError());
    return 2;
  }

  // Réglages : écrits puis relus à l'identique.
  {
    InputConfig a, b;
    a.player[0].pad[kSatC][1] = {Binding::Axis, SDL_GAMEPAD_AXIS_RIGHTY, -1};
    a.player[1].key[kSatStart] = {Binding::Key, SDL_SCANCODE_KP_ENTER, 1};
    a.player[1].peripheral = Peripheral::Pad3D;
    a.player[1].device = "none";
    for (auto& p : b.player) {
      for (auto& row : p.pad) row[0] = row[1] = {};
      for (auto& k : p.key) k = {};
    }
    std::stringstream text;
    a.write(text);
    std::string line;
    bool all_known = true;
    while (std::getline(text, line)) {
      const auto eq = line.find('=');
      all_known &= b.set(line.substr(0, eq), line.substr(eq + 1));
    }
    bool same = all_known;
    for (int p = 0; p < 2; ++p) {
      same &= a.player[p].peripheral == b.player[p].peripheral && a.player[p].device == b.player[p].device;
      for (int k = 0; k < kSaturnButtons; ++k)
        same &= a.player[p].key[k] == b.player[p].key[k] && a.player[p].pad[k][0] == b.player[p].pad[k][0] &&
                a.player[p].pad[k][1] == b.player[p].pad[k][1];
    }
    check(same, "réglages écrits puis relus à l'identique");
    check(!b.set("input.3.device", "x") && !b.set("input.1.pad.w", "none") && !b.set("recent", "x"), "clés inconnues refusées");
  }

  InputConfig config;
  InputManager in(config);
  pump(in);
  check(in.devices().empty(), "aucune manette au départ (les vraies sont écartées)");

  // Branchement à chaud.
  const SDL_JoystickID a = attach("Manette virtuelle A", 0x5301);
  pump(in);
  check(in.devices().size() == 1 && seated_is(in, 0, a) && !in.seated(1), "première manette branchée : joueur 1");
  check(!in.take_message().empty(), "message au branchement");
  const SDL_JoystickID b = attach("Manette virtuelle B", 0x5302);
  pump(in);
  check(in.devices().size() == 2 && seated_is(in, 0, a) && seated_is(in, 1, b), "seconde manette branchée : joueur 2");
  check(in.devices()[0].guid != in.devices()[1].guid, "identifiants distincts");
  const std::string guid_a = in.devices()[0].guid, guid_b = in.devices()[1].guid;

  // Correspondance d'office.
  check(in.state(0, false).buttons == 0 && in.state(1, false).buttons == 0, "rien d'appuyé au repos (gâchettes comprises)");
  set_button(in, a, SDL_GAMEPAD_BUTTON_SOUTH, true);
  check(in.state(0, false).buttons == (1u << RETRO_DEVICE_ID_JOYPAD_B) && in.state(1, false).buttons == 0,
        "bouton du bas de A = A Saturn du joueur 1 seulement");
  check(in.state(0, false).saturn == (1u << kSatA), "bouton Saturn signalé à l'écran de réglage");
  set_button(in, a, SDL_GAMEPAD_BUTTON_SOUTH, false);
  set_button(in, b, SDL_GAMEPAD_BUTTON_DPAD_LEFT, true);
  set_button(in, b, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
  check(in.state(1, false).buttons == ((1u << RETRO_DEVICE_ID_JOYPAD_LEFT) | (1u << RETRO_DEVICE_ID_JOYPAD_R)) &&
            in.state(0, false).buttons == 0,
        "croix gauche et bouton de tranche droit de B = Gauche et C du joueur 2");
  set_button(in, b, SDL_GAMEPAD_BUTTON_DPAD_LEFT, false);
  set_button(in, b, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, false);
  set_axis(in, a, SDL_GAMEPAD_AXIS_LEFTX, -32768);
  set_axis(in, a, SDL_GAMEPAD_AXIS_LEFTY, 32767);
  check(in.state(0, false).buttons == ((1u << RETRO_DEVICE_ID_JOYPAD_LEFT) | (1u << RETRO_DEVICE_ID_JOYPAD_DOWN)),
        "stick gauche en bas à gauche = Gauche et Bas");
  set_axis(in, a, SDL_GAMEPAD_AXIS_LEFTX, 6000);
  set_axis(in, a, SDL_GAMEPAD_AXIS_LEFTY, 0);
  check(in.state(0, false).buttons == 0, "stick à peine incliné : rien");
  set_axis(in, a, SDL_GAMEPAD_AXIS_LEFTX, 0);
  set_axis(in, a, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767);
  check(in.state(0, false).buttons == (1u << RETRO_DEVICE_ID_JOYPAD_R2) && in.state(0, false).r > 30000, "gâchette droite = R");
  set_axis(in, a, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);

  // Débranchement : l'autre joueur ne bouge pas ; rebranchement : la place libre.
  SDL_DetachVirtualJoystick(a);
  pump(in);
  check(in.devices().size() == 1 && !in.seated(0) && seated_is(in, 1, b), "A débranchée : B reste joueur 2");
  check(!in.take_message().empty(), "message au débranchement");
  check(in.state(0, false).buttons == 0, "port sans manette : rien");
  const SDL_JoystickID a2 = attach("Manette virtuelle A", 0x5301);
  pump(in);
  check(seated_is(in, 0, a2) && seated_is(in, 1, b), "A rebranchée : de nouveau joueur 1");

  // Choix de la manette d'un joueur.
  in.choose_device(0, guid_b);
  check(seated_is(in, 0, b) && seated_is(in, 1, a2), "B choisie pour le joueur 1 : les deux manettes échangent");
  check(in.take_dirty() && config.player[0].device == guid_b, "choix retenu dans les réglages");
  SDL_DetachVirtualJoystick(a2);
  SDL_DetachVirtualJoystick(b);
  pump(in);
  check(in.devices().empty(), "tout débranché");
  const SDL_JoystickID a3 = attach("Manette virtuelle A", 0x5301);
  pump(in);
  check(seated_is(in, 0, a3), "A seule : joueur 1 en attendant la manette choisie");
  const SDL_JoystickID b2 = attach("Manette virtuelle B", 0x5302);
  pump(in);
  check(seated_is(in, 0, b2) && seated_is(in, 1, a3), "B revient : elle reprend le joueur 1, A passe joueur 2");
  in.choose_device(1, "none");
  check(seated_is(in, 0, b2) && !in.seated(1), "joueur 2 sans manette");
  in.choose_device(1, "");
  check(seated_is(in, 1, a3), "joueur 2 de nouveau d'office");
  in.choose_device(0, "");
  check(seated_is(in, 0, b2) && seated_is(in, 1, a3), "retour à d'office : personne ne bouge");
  in.take_dirty();

  // Saisie d'une commande.
  in.begin_capture(0, kSatA, 0);
  check(in.capturing(0, kSatA, 0), "saisie en cours");
  set_button(in, b2, SDL_GAMEPAD_BUTTON_NORTH, true);
  check(!in.capturing() && config.player[0].pad[kSatA][0] == Binding{Binding::Button, SDL_GAMEPAD_BUTTON_NORTH, 1} && in.take_dirty(),
        "bouton saisi pour A");
  check(has(in.state(0, false), RETRO_DEVICE_ID_JOYPAD_B) && has(in.state(0, false), RETRO_DEVICE_ID_JOYPAD_X),
        "bouton du haut = A (nouveau) et Y (d'office)");
  set_button(in, b2, SDL_GAMEPAD_BUTTON_NORTH, false);
  set_button(in, b2, SDL_GAMEPAD_BUTTON_SOUTH, true);
  check(in.state(0, false).buttons == 0, "bouton du bas ne fait plus rien");
  set_button(in, b2, SDL_GAMEPAD_BUTTON_SOUTH, false);
  in.begin_capture(0, kSatB, 1);
  set_axis(in, b2, SDL_GAMEPAD_AXIS_RIGHTX, -32768);
  check(config.player[0].pad[kSatB][1] == Binding{Binding::Axis, SDL_GAMEPAD_AXIS_RIGHTX, -1}, "demi-axe saisi pour B");
  check(has(in.state(0, false), RETRO_DEVICE_ID_JOYPAD_A), "stick droit à gauche = B");
  set_axis(in, b2, SDL_GAMEPAD_AXIS_RIGHTX, 0);
  in.take_dirty();
  SDL_Event ke{};
  ke.type = SDL_EVENT_KEY_DOWN;
  ke.key.scancode = SDL_SCANCODE_K;
  in.begin_capture(0, kSatA, 0);
  check(in.handle_event(ke) && in.capturing(), "touche ignorée (et consommée) pendant la saisie d'un bouton de manette");
  ke.key.scancode = SDL_SCANCODE_ESCAPE;
  check(in.handle_event(ke) && !in.capturing() && !in.take_dirty(), "Échap annule la saisie");
  in.begin_capture(1, kSatStart, kPadSlots);
  ke.key.scancode = SDL_SCANCODE_K;
  check(in.handle_event(ke) && config.player[1].key[kSatStart] == Binding{Binding::Key, SDL_SCANCODE_K, 1}, "touche saisie pour Start du joueur 2");
  check(!in.handle_event(ke), "hors saisie, les touches ne sont pas consommées");
  in.clear_binding(0, kSatB, 1);
  check(config.player[0].pad[kSatB][1].kind == Binding::None, "commande effacée");

  // Manette 3D.
  config.player[0].peripheral = Peripheral::Pad3D;
  set_axis(in, b2, SDL_GAMEPAD_AXIS_LEFTX, 20000);
  PortState s = in.state(0, false);
  check(s.x > 12000 && s.x < 20000 && s.y == 0 && s.buttons == 0, "manette 3D : stick analogique, sans croix");
  set_axis(in, b2, SDL_GAMEPAD_AXIS_LEFTX, 2000);
  check(in.state(0, false).x == 0, "manette 3D : zone morte");
  set_axis(in, b2, SDL_GAMEPAD_AXIS_LEFTX, 32767);
  check(in.state(0, false).x == 32767, "manette 3D : pleine course");
  set_axis(in, b2, SDL_GAMEPAD_AXIS_LEFTX, 0);
  set_axis(in, b2, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -16384);
  s = in.state(0, false);
  check(s.l > 6000 && s.l < 10000 && s.buttons == 0, "manette 3D : gâchette au quart, analogique sans appui");
  set_button(in, b2, SDL_GAMEPAD_BUTTON_DPAD_UP, true);
  check(has(in.state(0, false), RETRO_DEVICE_ID_JOYPAD_UP), "manette 3D : la croix reste numérique");
  config.player[0].peripheral = Peripheral::None;
  check(in.state(0, false).buttons == 0, "port sans périphérique : rien");

  in.shutdown();
  SDL_Quit();
  std::printf("%d vérifications, %d écarts\n", g_checked, g_failed);
  return g_failed ? 1 : 0;
}
