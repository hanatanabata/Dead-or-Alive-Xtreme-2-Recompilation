#include "generated/default/doax2_pch.h"
#include "doax2_debug_menu.h"

#include "doax2_bust_physics.h"

#include <rex/ui/imgui_dialog.h>
#include <rex/ui/keybinds.h>
#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#if defined(_WIN32)
#include <windows.h>
#endif

namespace doax2_debug_menu {
namespace {

std::atomic<bool> menu_open{false};
std::atomic<bool> badge_always{false};

// The SDK's ImGui renderer uses a static font atlas (no ImGui 1.92 dynamic
// font sizes), so text cannot be scaled at draw time. ConfigureFonts bakes
// fonts sized for the screen: 13 px per 1080 lines for the menu, 1.5x that
// for the badge.
ImFont* menu_font = nullptr;
ImFont* badge_font = nullptr;
float ui_scale = 1.0f;

void PushSized(ImFont* font) {
  if (font) ImGui::PushFont(font, font->LegacySize);
}
void PopSized(ImFont* font) {
  if (font) ImGui::PopFont();
}

constexpr int32_t kModeChoices[] = {doax2_bust::kOriginal, doax2_bust::kSoft,   doax2_bust::kMedium,
                                    doax2_bust::kFirm,     doax2_bust::kCustom, doax2_bust::kFrozen};

void DrawBadge(ImGuiIO& io, const doax2_bust::Settings& s) {
  char label[64];
  std::snprintf(label, sizeof(label), "Breast physics: %s", doax2_bust::ModeName(s.mode));
  PushSized(badge_font);
  ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, 10), ImGuiCond_Always, ImVec2(0.5f, 0));
  ImGui::SetNextWindowBgAlpha(0.55f);
  if (ImGui::Begin("##doax2_bust_badge", nullptr,
                   ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
                       ImGuiWindowFlags_NoFocusOnAppearing))
    ImGui::TextUnformatted(label);
  ImGui::End();
  PopSized(badge_font);
}

void DrawBustSection() {
  doax2_bust::Settings s = doax2_bust::Get();
  if (ImGui::BeginCombo("Mode", doax2_bust::ModeName(s.mode))) {
    for (int32_t mode : kModeChoices)
      if (ImGui::Selectable(doax2_bust::ModeName(mode), mode == s.mode)) doax2_bust::SetMode(mode);
    ImGui::EndCombo();
  }
  ImGui::TextDisabled("F11 cycles Original > Soft > Medium > Firm");

  // Applied once per physics step (~30/s): small changes matter a lot.
  bool changed = false;
  changed |= ImGui::SliderFloat("Left/right sync", &s.coupling, 0.0f, 1.0f, "%.3f");
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip("Share of the left/right difference removed per step.\n0 = independent (original), 1 = locked together.");
  changed |= ImGui::SliderFloat("Velocity kept", &s.damping, 0.5f, 1.0f, "%.3f");
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip("Extra velocity multiplier per step.\n1 = original ringing, lower settles faster.");
  changed |= ImGui::SliderFloat("Swing size", &s.amplitude, 0.8f, 1.0f, "%.3f");
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip("Displacement multiplier per step.\n1 = original size. Compounds quickly: keep near 1.");
  if (changed) doax2_bust::SetCustom(s.coupling, s.damping, s.amplitude);
  if (s.mode == doax2_bust::kOriginal || s.mode == doax2_bust::kFrozen)
    ImGui::TextDisabled("Sliders have no effect in this mode; moving one switches to Custom.");

  ImGui::Separator();
  ImGui::TextUnformatted("Live springs (vertical: left = A, right = B)");
  const auto slots = doax2_bust::Slots();
  bool any = false;
  for (int i = 0; i < doax2_bust::kSlots; ++i) {
    const auto& v = slots[i];
    if (!v.active) continue;
    any = true;
    ImGui::PushID(i);
    ImGui::Text("Girl slot %d (params %u)  A %+.3f  B %+.3f  side %+.3f  front %+.3f", i, v.type, v.y0, v.y1, v.x,
                v.z);
    ImGui::PlotLines("A", v.history0.data(), doax2_bust::kHistory, 0, nullptr, -1.0f, 1.0f, ImVec2(0, 40 * ImGui::GetFontSize() / 13.0f));
    ImGui::PlotLines("B", v.history1.data(), doax2_bust::kHistory, 0, nullptr, -1.0f, 1.0f, ImVec2(0, 40 * ImGui::GetFontSize() / 13.0f));
    ImGui::PopID();
  }
  if (!any) ImGui::TextDisabled("No girl is being simulated right now.");
}

class DebugMenuDialog : public rex::ui::ImGuiDialog {
 public:
  explicit DebugMenuDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

 protected:
  void OnDraw(ImGuiIO& io) override {
    const doax2_bust::Settings s = doax2_bust::Get();
    if (badge_always.load() || doax2_bust::MillisecondsSinceModeChange() < 2500) DrawBadge(io, s);
    if (!menu_open.load()) return;
    const float scale = ui_scale;
    ImGui::SetNextWindowPos(ImVec2(40 * scale, 60 * scale), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(620 * scale, 0), ImGuiCond_FirstUseEver);
    bool open = true;
    PushSized(menu_font);
    if (ImGui::Begin("DOAX2 Debug (F2)", &open, ImGuiWindowFlags_NoSavedSettings)) {
      if (ImGui::CollapsingHeader("Breast physics", ImGuiTreeNodeFlags_DefaultOpen)) DrawBustSection();
      ImGui::Separator();
      bool always = badge_always.load();
      if (ImGui::Checkbox("Always show the mode badge", &always)) badge_always.store(always);
    }
    ImGui::End();
    PopSized(menu_font);
    if (!open) menu_open.store(false);
  }
};

}  // namespace

void ConfigureFonts(ImFontAtlas* atlas) {
  float height = 1080.0f;
#if defined(_WIN32)
  height = (std::max)(height, static_cast<float>(GetSystemMetrics(SM_CYSCREEN)));
#endif
  ui_scale = height / 1080.0f;
  ImFontConfig config;
  config.SizePixels = 13.0f * ui_scale;
  menu_font = atlas->AddFontDefault(&config);
  config.SizePixels = 13.0f * 1.5f * ui_scale;
  badge_font = atlas->AddFontDefault(&config);
  REXLOG_INFO("DOAX2 debug menu: screen height {}, menu font {} px", height, 13.0f * ui_scale);
}

std::unique_ptr<rex::ui::ImGuiDialog> Create(rex::ui::ImGuiDrawer* drawer) {
  rex::ui::RegisterBind("bind_doax2_debug_menu", "F2", "Toggle the DOAX2 debug menu",
                        [] { menu_open.store(!menu_open.load()); });
  rex::ui::RegisterBind("bind_doax2_bust_cycle", "F11", "Cycle the breast physics mode",
                        [] { doax2_bust::CycleMode(); });
  return std::make_unique<DebugMenuDialog>(drawer);
}

}  // namespace doax2_debug_menu
