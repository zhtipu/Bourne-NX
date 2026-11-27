// Bourne graphics presets: the launch options over the table in bourne_graphics.h.
#include "bourne_graphics.h"

#include <string>

#include <rex/cvar.h>

REXCVAR_DEFINE_STRING(bourne_graphics, bourne::graphics::kDefaultPreset, "Bourne/Graphics",
                      "Graphics preset (src/bourne_graphics.h): High = the console's look, Medium = no scene MSAA, "
                      "Low = no scene MSAA, 540 lines handheld, half-size shadows")
    .allowed({"High", "Medium", "Low"})
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_STRING(bourne_scene_msaa, "Preset", "Bourne/Graphics",
                      "The game's 2x anti-aliasing of the 3D scene: Preset, On or Off")
    .allowed({"Preset", "On", "Off"})
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(bourne_render_height_handheld, 0, "Bourne/Graphics",
                     "Render height in handheld mode (and on the PC): 360, 480, 540, 720, 1080, 1440 or 2160; "
                     "0 = the preset's")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(bourne_render_height_docked, 0, "Bourne/Graphics",
                     "Render height docked: 360, 480, 540, 720, 1080, 1440 or 2160; 0 = the preset's")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_STRING(bourne_shadow_scale, "Preset", "Bourne/Graphics",
                      "Shadow maps' size, of the game's 864x864: Preset, 1, 3/4 or 1/2")
    .allowed({"Preset", "1", "3/4", "1/2"})
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace bourne::graphics {

namespace {

const Preset& Current() {
  static const Preset& preset = [&]() -> const Preset& {
    const std::string name = REXCVAR_GET(bourne_graphics);
    for (const Preset& p : kPresets) {
      if (name == p.name)
        return p;
    }
    for (const Preset& p : kPresets) {
      if (std::string(kDefaultPreset) == p.name)
        return p;
    }
    return kPresets[0];
  }();
  return preset;
}

}  // namespace

bool SceneMsaa() {
  static const bool on = [] {
    const std::string v = REXCVAR_GET(bourne_scene_msaa);
    return v == "On" ? true : v == "Off" ? false : Current().scene_msaa;
  }();
  return on;
}

int32_t RenderHeight(bool docked) {
  static const int32_t handheld = [] {
    const int32_t v = REXCVAR_GET(bourne_render_height_handheld);
    return v > 0 ? v : Current().height_handheld;
  }();
  static const int32_t dock = [] {
    const int32_t v = REXCVAR_GET(bourne_render_height_docked);
    return v > 0 ? v : Current().height_docked;
  }();
  return docked ? dock : handheld;
}

void ShadowScale(uint32_t& numerator, uint32_t& denominator) {
  const std::string v = REXCVAR_GET(bourne_shadow_scale);
  if (v == "1") {
    numerator = denominator = 1;
  } else if (v == "3/4") {
    numerator = 3;
    denominator = 4;
  } else if (v == "1/2") {
    numerator = 1;
    denominator = 2;
  } else {
    numerator = Current().shadow_num;
    denominator = Current().shadow_den;
  }
}

const char* PresetName() { return Current().name; }

}  // namespace bourne::graphics
