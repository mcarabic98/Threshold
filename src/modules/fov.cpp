#include "modules/fov.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <spdlog/spdlog.h>

#include "core/util.h"
#include "ui/theme.h"

namespace mods {

FovModule::FovModule()
    : Module("fov", "FOV", 0xE7B3, ui::C_YELLOW, "Визуал",
             "Централизованный FOV: авто-чтение из игры, ручной оверрайд, "
             "адаптация под зум/изменения.",
             /*wide=*/false, /*defEnabled=*/true) {
  addBool("fovManual", "FOV вручную", false);
  addFloat("fov", "FOV", 70.f, 30.f, 110.f, "%.0f°");
}

void FovModule::update(const ModuleContext& ctx) {
  const bool fovManual = boolVal("fovManual");
  const float fovSet = std::clamp(floatVal("fov", 70.f), 30.f, 110.f);

  if (!ctx.attached || !ctx.modelValid) {
    grAddr_ = 0;
    grBaseline_.clear();
    zoomKlass_ = 0;
    zoomMirror_ = 0;
    if (fovManual) effectiveFov_ = fovSet;
    return;
  }

  // 1. Base fov from the game (options.txt / heap chain), cached for 1s.
  auto now = std::chrono::steady_clock::now();
  if (std::chrono::duration<double>(now - lastFovRead_).count() > 1.0) {
    lastFovRead_ = now;
    float fileFov = ctx.model->readFovFromFile(*ctx.proc);
    float heapFov = ctx.model->readFov(*ctx.proc);
    if (fileFov > 1.f)
      cachedFov_ = fileFov;
    else if (heapFov > 1.f)
      cachedFov_ = heapFov;
  }

  // 2. GameRenderer double fields: fov-affecting state (the vanilla fov-effect
  //    modifier, spyglass/zoom factors) carries a 1.0 baseline - the effective
  //    fov multiplies by every deviation from it. This mirrors ANY fov change
  //    the game applies (spyglass, sprint/speed effects, zoom mod factors).
  double prod = 1.0;
  uint64_t gr = ctx.model->gameRendererInstance(*ctx.proc);
  if (gr != grAddr_) {
    grAddr_ = gr;
    grBaseline_.clear();
  }
  static std::chrono::steady_clock::time_point lastZoomDiag{};
  bool diagNow = std::chrono::duration<double>(now - lastZoomDiag_).count() > 2.0;
  if (gr) {
    for (auto& [off, v] : ctx.model->gameRendererDoubles(*ctx.proc)) {
      auto it = grBaseline_.find(off);
      if (it == grBaseline_.end()) {
        if (std::abs(v - 1.0) < 0.001) grBaseline_[off] = v;
        continue;
      }
      double base = it->second;
      if (std::abs(base - 1.0) > 0.001) continue; // non-zoom semantics - skip
      if (v > 0.02 && v < 32.0 && std::abs(v - 1.0) > 1e-4) {
        prod *= v;
        if (diagNow)
          spdlog::debug("fov: gr double @ {} baseline=1.0 -> {:.4f}", off, v);
      }
    }
  }

  // 3. OkZoomer-style divisor: fov_eff = fov_base / divisor, the animated
  //    divisor lives in a static field (no heap instances for that class ->
  //    klass via CP walk, mirror via the _klass_offset scan). Divisor is read
  //    per frame because it eases while zooming. Nothing found -> 1.
  double divisor = 1.0;
  if (!zoomKlass_) {
    static const char* kZoomClass = "page/langeweile/ok_zoomer/zoom/Zoom";
    static const char* kZoomHosts[] = {
        "page/langeweile/ok_zoomer/OkZoomerClientMod",
        "page/langeweile/ok_zoomer/utils/ZoomUtils",
        "page/langeweile/ok_zoomer/utils/ForgeZoomUtils",
        "page/langeweile/ok_zoomer/events/ManageZoomEvent",
    };
    for (const char* zn : kZoomHosts)
      if ((zoomKlass_ = ctx.model->probeKlass(zn)) != 0) break;
    if (!zoomKlass_) {
      std::vector<uint64_t> hosts;
      for (const char* hn : kZoomHosts)
        if (uint64_t h = ctx.model->probeKlass(hn)) hosts.push_back(h);
      zoomKlass_ = ctx.model->findKlassByCP(*ctx.proc, hosts, kZoomClass);
    }
    if (zoomKlass_)
      zoomMirror_ = ctx.model->findMirror(*ctx.proc, zoomKlass_, kZoomClass);
  }
  if (zoomKlass_ && zoomMirror_) {
    double d = 0;
    if (ctx.model->readStaticDoubleAt(*ctx.proc, zoomMirror_, zoomKlass_, "zoomDivisor", &d) &&
        d > 0.01)
      divisor = d;
  }
  zoomDivisor_ = divisor;
  if (diagNow && (prod != 1.0 || divisor != 1.0)) {
    lastZoomDiag_ = now;
    spdlog::debug("fov: zoom state prod={:.4f} divisor={:.3f}", prod, divisor);
  }

  effectiveFov_ = std::clamp((float)(cachedFov_ * prod / divisor), 1.f, 175.f);

  if (enabled) {
    live = std::format("{:.0f}°", effectiveFov_);
    liveRows = {
        {"FOV", std::format("{:.1f}°", effectiveFov_)},
        {"Mode", fovManual ? "Manual" : "Auto"},
        {"Base", std::format("{:.0f}°", cachedFov_)},
        {"Zoom", std::format("x{:.3f}", prod / divisor)},
    };
  }
}

FovModule* FovModule::get(ModuleRegistry& reg) {
  Module* m = reg.find("fov");
  return m ? dynamic_cast<FovModule*>(m) : nullptr;
}

} // namespace mods
