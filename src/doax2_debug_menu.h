#pragma once
// In-game ImGui debug menu (F2) for DOAX2 tweaks, plus a small badge that
// shows the breast physics mode after it changes (F11 cycles it).
#include <memory>

struct ImFontAtlas;

namespace rex::ui {
class ImGuiDrawer;
class ImGuiDialog;
}  // namespace rex::ui

namespace doax2_debug_menu {
// Adds the menu fonts to the ImGui atlas. Call from Doax2App::OnConfigureFonts.
void ConfigureFonts(ImFontAtlas* atlas);
// Creates the always-present dialog and registers its key binds. Call from
// Doax2App::OnCreateDialogs; the app keeps the returned dialog alive.
std::unique_ptr<rex::ui::ImGuiDialog> Create(rex::ui::ImGuiDrawer* drawer);
}  // namespace doax2_debug_menu
