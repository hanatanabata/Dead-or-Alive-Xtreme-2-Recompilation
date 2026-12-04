// Optional "realistic" breast physics.
//
// The title deforms each girl's chest with blend shapes, not bones. Per
// deformation slot (0..3) the state lives at kStateBase + 384 * slot and holds
// three 112-byte spring blocks:
//   +16 position (float4), +32 previous position, +48 velocity,
//   +64/+80 anchor (chest bone) positions, +96/+100/+104 kick timer state.
// 82489D68(girl r3, slot r4) advances one fixed step for all three blocks:
//   a   = pos * stiffness[type] + anchor delta * gain[type] + gravity term
//   vel = clamp((vel + a) * damping[type]),  pos = clamp(pos + vel)
// (type = state +348; tables at 83C0A700..83C0A830). 8248A640 calls it once
// per whole tick of the title clock, blends +32 -> +16 into +0, then 8248A348
// turns block0.y and block1.y (one vertical spring per breast) and block2.x/z
// (shared sideways / front-back) into blend weights.
//
// The two vertical springs are never coupled, so the breasts bounce
// independently and keep ringing after the body stops. With
// doax2_bust_physics = 1..4 this hook runs after each original step and
// - pulls blocks 0 and 1 toward their common motion (position and velocity),
// - damps every block's velocity further,
// - scales displacement toward rest.
// Each is a convex blend toward a state the original clamp already allows, so
// the result stays inside the original limits. Mode 0 leaves the title as is.
//
// The debug menu (doax2_debug_menu.cpp, F2) and F11 change the mode live.
#include "generated/default/doax2_pch.h"
#include "doax2_bust_physics.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <mutex>
#include <string>

REXCVAR_DEFINE_INT32(doax2_bust_physics, 0, "DOAX2",
                     "Breast physics: 0 = original, 1 = soft, 2 = medium, 3 = firm, "
                     "4 = custom (doax2_bust_coupling/damping/amplitude), 9 = debug: freeze the springs");
REXCVAR_DEFINE_DOUBLE(doax2_bust_coupling, 0.3, "DOAX2",
                      "Custom breast physics: share of the left/right difference removed per step (0..1)");
REXCVAR_DEFINE_DOUBLE(doax2_bust_damping, 0.93, "DOAX2",
                      "Custom breast physics: extra velocity multiplier per step (0..1, lower settles faster)");
REXCVAR_DEFINE_DOUBLE(doax2_bust_amplitude, 1.0, "DOAX2",
                      "Custom breast physics: displacement multiplier per step (0..1, lower moves less)");

REX_EXTERN(__imp__sub_82489D68);

namespace doax2_bust {
namespace {

constexpr uint32_t kStateBase = 0x833A10D0;
constexpr uint32_t kStateStride = 384;
constexpr uint32_t kBlockStride = 112;
constexpr uint32_t kPosition = 16;
constexpr uint32_t kVelocity = 48;
constexpr uint32_t kTypeOffset = 348;
constexpr uint32_t kTableBase = 0x83C0A700;
constexpr uint32_t kTableBytes = 0x130;

// The adjustments compound once per solver step (about 30 per second), so
// they must stay close to 1. The original vertical spring keeps 97% of its
// velocity per step (damping ratio ~0.05: rings for seconds); the presets bring
// that to about 0.93 / 0.90 / 0.86 (ratio ~0.12 / 0.18 / 0.25).
struct Preset {
  const char* name;
  float coupling, damping, amplitude;
};
constexpr Preset kPresets[] = {
    {"Original", 0, 1, 1},
    {"Soft", 0.15f, 0.96f, 1},
    {"Medium", 0.3f, 0.93f, 1},
    {"Firm", 0.5f, 0.89f, 1},
};

using Clock = std::chrono::steady_clock;
using Vec = std::array<float, 4>;

std::mutex mutex;
bool initialized = false;
Settings settings;
Clock::time_point mode_changed{};
std::array<SlotView, kSlots> slots;
std::array<Clock::time_point, kSlots> slot_stepped{};

float Clamp01(double value) { return static_cast<float>(std::clamp(value, 0.0, 1.0)); }

// Caller holds the mutex.
void InitializeLocked() {
  if (initialized) return;
  initialized = true;
  settings.coupling = Clamp01(REXCVAR_GET(doax2_bust_coupling));
  settings.damping = Clamp01(REXCVAR_GET(doax2_bust_damping));
  settings.amplitude = Clamp01(REXCVAR_GET(doax2_bust_amplitude));
  const int32_t mode = REXCVAR_GET(doax2_bust_physics);
  settings.mode = mode;
  if (mode >= kOriginal && mode <= kFirm) {
    settings.coupling = kPresets[mode].coupling;
    settings.damping = kPresets[mode].damping;
    settings.amplitude = kPresets[mode].amplitude;
  }
}
void SetModeLocked(int32_t mode) {
  settings.mode = mode;
  if (mode >= kOriginal && mode <= kFirm) {
    settings.coupling = kPresets[mode].coupling;
    settings.damping = kPresets[mode].damping;
    settings.amplitude = kPresets[mode].amplitude;
  }
  mode_changed = Clock::now();
  REXLOG_INFO("DOAX2 bust physics: mode {} ({}), coupling {:.3f} damping {:.3f} amplitude {:.3f}", mode,
              ModeName(mode), settings.coupling, settings.damping, settings.amplitude);
}

Vec Load(uint8_t* base, uint32_t address) {
  Vec v;
  for (uint32_t i = 0; i < 4; ++i) v[i] = std::bit_cast<float>(REX_LOAD_U32(address + 4 * i));
  return v;
}
void Store(uint8_t* base, uint32_t address, const Vec& v) {
  for (uint32_t i = 0; i < 4; ++i) REX_STORE_U32(address + 4 * i, std::bit_cast<uint32_t>(v[i]));
}

void LogTablesOnce(uint8_t* base) {
  static std::atomic<bool> logged{false};
  if (logged.exchange(true)) return;
  std::string text;
  for (uint32_t offset = 0; offset < kTableBytes; offset += 16) {
    const Vec v = Load(base, kTableBase + offset);
    text += fmt::format("\n  {:08X}: {:.5g} {:.5g} {:.5g} {:.5g}", kTableBase + offset, v[0], v[1], v[2], v[3]);
  }
  REXLOG_INFO("DOAX2 bust physics: parameter tables{}", text);
}

void Record(uint32_t slot, uint32_t type, const Vec (&p)[3]) {
  std::lock_guard lock(mutex);
  SlotView& view = slots[slot];
  view.type = type;
  view.y0 = p[0][1];
  view.y1 = p[1][1];
  view.x = p[2][0];
  view.z = p[2][2];
  std::rotate(view.history0.begin(), view.history0.begin() + 1, view.history0.end());
  std::rotate(view.history1.begin(), view.history1.begin() + 1, view.history1.end());
  view.history0.back() = view.y0;
  view.history1.back() = view.y1;
  slot_stepped[slot] = Clock::now();
}

}  // namespace

const char* ModeName(int32_t mode) {
  if (mode >= kOriginal && mode <= kFirm) return kPresets[mode].name;
  if (mode == kCustom) return "Custom";
  if (mode == kFrozen) return "Frozen (debug)";
  return "Unknown";
}

Settings Get() {
  std::lock_guard lock(mutex);
  InitializeLocked();
  return settings;
}

void SetMode(int32_t mode) {
  std::lock_guard lock(mutex);
  InitializeLocked();
  SetModeLocked(mode);
}

void SetCustom(float coupling, float damping, float amplitude) {
  std::lock_guard lock(mutex);
  InitializeLocked();
  settings.coupling = Clamp01(coupling);
  settings.damping = Clamp01(damping);
  settings.amplitude = Clamp01(amplitude);
  if (settings.mode != kCustom) SetModeLocked(kCustom);
}

void CycleMode() {
  std::lock_guard lock(mutex);
  InitializeLocked();
  const int32_t m = settings.mode;
  SetModeLocked(m >= kSoft && m < kFirm ? m + 1 : m == kOriginal ? kSoft : kOriginal);
}

int64_t MillisecondsSinceModeChange() {
  std::lock_guard lock(mutex);
  if (mode_changed == Clock::time_point{}) return INT64_MAX;
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - mode_changed).count();
}

std::array<SlotView, kSlots> Slots() {
  std::lock_guard lock(mutex);
  auto copy = slots;
  const auto now = Clock::now();
  for (int i = 0; i < kSlots; ++i)
    copy[i].active = slot_stepped[i] != Clock::time_point{} && now - slot_stepped[i] < std::chrono::milliseconds(500);
  return copy;
}

}  // namespace doax2_bust

REX_HOOK_RAW(sub_82489D68) {
  using namespace doax2_bust;
  const uint32_t slot = ctx.r4.u32;
  __imp__sub_82489D68(ctx, base);
  if (slot >= kSlots) return;
  const Settings s = Get();
  const uint32_t state = kStateBase + kStateStride * slot;
  const uint32_t pos[3] = {state + kPosition, state + kBlockStride + kPosition,
                           state + 2 * kBlockStride + kPosition};
  const uint32_t vel[3] = {state + kVelocity, state + kBlockStride + kVelocity,
                           state + 2 * kBlockStride + kVelocity};
  Vec p[3], v[3];
  for (int b = 0; b < 3; ++b) {
    p[b] = Load(base, pos[b]);
    v[b] = Load(base, vel[b]);
  }
  if (s.mode == kFrozen) {
    for (int b = 0; b < 3; ++b) p[b] = v[b] = Vec{};
  } else if (s.mode >= kSoft && s.mode <= kCustom) {
    LogTablesOnce(base);
    // Only xyz: w is not part of the spring.
    for (int i = 0; i < 3; ++i) {
      const float p_mean = 0.5f * (p[0][i] + p[1][i]), p_half = 0.5f * (p[0][i] - p[1][i]) * (1 - s.coupling);
      const float v_mean = 0.5f * (v[0][i] + v[1][i]), v_half = 0.5f * (v[0][i] - v[1][i]) * (1 - s.coupling);
      p[0][i] = p_mean + p_half;
      p[1][i] = p_mean - p_half;
      v[0][i] = v_mean + v_half;
      v[1][i] = v_mean - v_half;
      for (int b = 0; b < 3; ++b) {
        p[b][i] *= s.amplitude;
        v[b][i] *= s.damping;
      }
    }
  }
  if (s.mode != kOriginal) {
    for (int b = 0; b < 3; ++b) {
      Store(base, pos[b], p[b]);
      Store(base, vel[b], v[b]);
    }
  }
  Record(slot, REX_LOAD_U32(state + kTypeOffset), p);
}
