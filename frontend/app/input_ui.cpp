#include "input_ui.h"

#include <imgui.h>

#include <cfloat>
#include <string>

namespace kronos {

namespace {

void draw_player(InputManager& input, unsigned p) {
  PlayerConfig& c = input.config().player[p];
  const InputManager::Device* dev = input.seated(p);

  static const char* const kPeripherals[] = {"Aucun", "Manette numérique", "Manette 3D (analogique)"};
  int peripheral = static_cast<int>(c.peripheral);
  ImGui::SetNextItemWidth(300);
  if (ImGui::Combo("Périphérique Saturn", &peripheral, kPeripherals, 3)) {
    c.peripheral = static_cast<Peripheral>(peripheral);
    input.mark_dirty();
  }

  std::string preview;
  if (c.device.empty()) preview = dev ? "D'office : " + dev->name : "D'office (aucune branchée)";
  else if (c.device == "none") preview = "Aucune (clavier seul)";
  else preview = dev && dev->guid == c.device ? dev->name : dev ? dev->name + " (en attendant la manette choisie)" : "Manette choisie débranchée";
  ImGui::SetNextItemWidth(300);
  if (ImGui::BeginCombo("Manette", preview.c_str())) {
    if (ImGui::Selectable("D'office (dans l'ordre de branchement)", c.device.empty())) input.choose_device(p, "");
    if (ImGui::Selectable("Aucune (clavier seul)", c.device == "none")) input.choose_device(p, "none");
    // choose_device peut changer la répartition, pas la liste : l'itération reste valable.
    for (size_t i = 0; i < input.devices().size(); ++i) {
      const InputManager::Device& d = input.devices()[i];
      ImGui::PushID(static_cast<int>(i));
      if (ImGui::Selectable(d.name.c_str(), dev && dev->id == d.id && c.device == d.guid)) input.choose_device(p, d.guid);
      ImGui::PopID();
    }
    ImGui::EndCombo();
  }

  if (c.peripheral == Peripheral::Pad3D) {
    ImGui::SetNextItemWidth(300);
    if (ImGui::SliderInt("Zone morte du stick (%)", &c.deadzone, 0, 40)) input.mark_dirty();
    ImGui::TextDisabled("Le stick gauche est le stick analogique (il ne sert plus de croix) ;\n"
                        "L et R suivent la course des gâchettes.");
  }
  ImGui::Spacing();

  const PortState st = input.state(p, true);
  dev = input.seated(p);
  if (ImGui::BeginTable("commandes", 2 + kPadSlots, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
    ImGui::TableSetupColumn("Saturn", ImGuiTableColumnFlags_WidthFixed, 70);
    ImGui::TableSetupColumn("Manette");
    ImGui::TableSetupColumn("Manette (2)");
    ImGui::TableSetupColumn("Clavier");
    ImGui::TableHeadersRow();
    for (int b = 0; b < kSaturnButtons; ++b) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      // Le nom s'allume quand le bouton est tenu : on vérifie ses commandes sans lancer de jeu.
      if (st.saturn & (1u << b)) ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1), "%s", saturn_button_label(b));
      else ImGui::TextUnformatted(saturn_button_label(b));
      for (int slot = 0; slot <= kPadSlots; ++slot) {
        ImGui::TableNextColumn();
        ImGui::PushID(b * 8 + slot);
        const Binding& k = slot == kPadSlots ? c.key[b] : c.pad[b][slot];
        const bool capturing = input.capturing(p, b, slot);
        const std::string label = capturing ? (slot == kPadSlots ? "Appuyez sur une touche..." : "Actionnez la manette...")
                                            : k.label(dev ? dev->pad : nullptr);
        if (ImGui::Button(label.c_str(), ImVec2(-FLT_MIN, 0))) input.begin_capture(p, b, slot);
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
          input.cancel_capture();
          input.clear_binding(p, b, slot);
        }
        ImGui::PopID();
      }
    }
    ImGui::EndTable();
  }
  ImGui::TextDisabled("Clic : changer la commande. Clic droit : l'effacer. Échap : annuler.");
  if (ImGui::Button("Manette d'office")) {
    c.reset_pad();
    input.mark_dirty();
  }
  ImGui::SameLine();
  if (ImGui::Button("Clavier d'office")) {
    c.reset_keys(p);
    input.mark_dirty();
  }
}

}  // namespace

void draw_input_window(InputManager& input, bool* open) {
  ImGui::SetNextWindowSize(ImVec2(680, 0), ImGuiCond_Appearing);
  if (ImGui::Begin("Manettes et clavier", open)) {
    if (input.devices().empty()) {
      ImGui::TextDisabled("Aucune manette branchée. Une manette est reconnue dès qu'on la branche.");
    } else {
      for (const InputManager::Device& d : input.devices()) {
        const bool p1 = input.seated(0) && input.seated(0)->id == d.id, p2 = input.seated(1) && input.seated(1)->id == d.id;
        ImGui::BulletText("%s : %s", d.name.c_str(), p1 ? "joueur 1" : p2 ? "joueur 2" : "sans joueur");
      }
    }
    ImGui::Separator();
    if (ImGui::BeginTabBar("joueurs")) {
      for (unsigned p = 0; p < 2; ++p)
        if (ImGui::BeginTabItem(p == 0 ? "Joueur 1" : "Joueur 2")) {
          ImGui::PushID(static_cast<int>(p));
          draw_player(input, p);
          ImGui::PopID();
          ImGui::EndTabItem();
        }
      ImGui::EndTabBar();
    }
  }
  ImGui::End();
}

}  // namespace kronos
