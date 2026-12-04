// doax2 - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <rex/rex_app.h>

#include "doax2_debug_menu.h"
#include "doax2_fps_telemetry.h"

#include <rex/ui/imgui_dialog.h>
#include <rex/ui/keybinds.h>

class Doax2App : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<Doax2App>(new Doax2App(ctx, "doax2",
        PPCImageConfig));
  }

  void OnPostSetup() override {
    SetGuestFrameStats([] {
      rex::ui::FrameStats stats;
      stats.fps = Doax2EngineFramesPerSecond();
      stats.frame_time_ms = stats.fps > 0.0 ? 1000.0 / stats.fps : 0.0;
      stats.frame_count = Doax2EngineFrameCount();
      return stats;
    });
  }

  // F2 debug menu and the breast physics mode badge (F11).
  void OnConfigureFonts(ImFontAtlas* atlas) override { doax2_debug_menu::ConfigureFonts(atlas); }
  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    debug_menu_ = doax2_debug_menu::Create(drawer);
  }
  // Destroy the dialog before ReXApp tears down its ImGui drawer.
  void OnShutdown() override {
    rex::ui::UnregisterBind("bind_doax2_debug_menu");
    rex::ui::UnregisterBind("bind_doax2_bust_cycle");
    debug_menu_.reset();
  }

  // Override virtual hooks for customization:
  // void OnPostInitLogging() override {}
  // void OnPreSetup(rex::RuntimeConfig& config) override {}
  // void OnLoadXexImage(std::string& xex_image) override {}
  // void OnPostLoadXexImage() override {}
  // void OnPostSetup() override {}
  // std::unique_ptr<rex::ui::ImGuiDialog> CreateAchievementsOverlay() override;
  // std::unique_ptr<rex::ui::AchievementNotificationDialog>
  // CreateAchievementNotificationDialog() override;
  // void OnConfigurePaths(rex::PathConfig& paths) override {}

 private:
  std::unique_ptr<rex::ui::ImGuiDialog> debug_menu_;
};
