#pragma once
// Live settings and readouts of the optional breast physics
// (doax2_bust_physics.cpp), shared by the solver hook (guest thread) and the
// debug menu (UI thread).
#include <array>
#include <cstdint>

namespace doax2_bust {

enum Mode : int32_t { kOriginal = 0, kSoft = 1, kMedium = 2, kFirm = 3, kCustom = 4, kFrozen = 9 };

struct Settings {
  int32_t mode = kOriginal;
  float coupling = 0;   // share of the left/right difference removed per step
  float damping = 1;    // extra velocity multiplier per step
  float amplitude = 1;  // displacement multiplier per step
};

constexpr int kSlots = 4;
constexpr int kHistory = 120;

struct SlotView {
  bool active = false;  // stepped within the last half second
  uint32_t type = 0;    // parameter set (state +348)
  float y0 = 0, y1 = 0, x = 0, z = 0;  // spring displacements after the step
  std::array<float, kHistory> history0{}, history1{};  // y0 / y1, oldest first
};

const char* ModeName(int32_t mode);
Settings Get();
// Presets load their values; kCustom keeps the current values.
void SetMode(int32_t mode);
// Switches to kCustom with these values.
void SetCustom(float coupling, float damping, float amplitude);
// original -> soft -> medium -> firm -> original (custom / frozen -> original)
void CycleMode();
// Milliseconds since the mode last changed (large if never).
int64_t MillisecondsSinceModeChange();
std::array<SlotView, kSlots> Slots();

}  // namespace doax2_bust
