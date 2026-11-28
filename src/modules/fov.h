#pragma once
#include <map>

#include "modules/module.h"

namespace mods {

// Centralized FOV provider. Reads FOV from game (options file/heap chain)
// with caching, supports manual override, and exposes the effective FOV
// for other modules (ESP, tracers, aim, etc.) so they don't each re-read it.
// Also tracks zoom state if a zoom module is active.
class FovModule : public Module {
public:
  FovModule();
  void update(const ModuleContext& ctx) override;

  // Effective vertical FOV in degrees for projection.
  float fovDeg() const { return effectiveFov_; }
  // Whether manual override is active.
  bool manual() const { return boolVal("fovManual"); }

  // Static accessor: finds the FOV module in the registry.
  static FovModule* get(ModuleRegistry& reg);

private:
  float effectiveFov_ = 70.f;
  float cachedFov_ = 70.f; // base fov (options.txt / heap chain)
  // GameRenderer double tracking: fields with a 1.0 baseline whose value
  // deviates are fov modifiers applied by the game (spyglass, effects, zoom).
  uint64_t grAddr_ = 0;
  std::map<int64_t, double> grBaseline_;
  // OkZoomer state (klass via CP walk, mirror via the _klass_offset scan).
  uint64_t zoomKlass_ = 0;
  uint64_t zoomMirror_ = 0;
  double zoomDivisor_ = 1.0;
  std::chrono::steady_clock::time_point lastFovRead_{};
  std::chrono::steady_clock::time_point lastZoomDiag_{};
};

} // namespace mods
