// Bourne graphics presets. Tune the game's cost on the Switch here: edit the table, rebuild.
//
// Pick one at launch with --bourne_graphics=High|Medium|Low (default kDefaultPreset). Any single setting can also be
// set at launch without a rebuild, over the preset:
//   --bourne_scene_msaa=On|Off                  the game's 2x anti-aliasing of the 3D scene
//   --bourne_render_height_handheld=<lines>      render height in handheld mode (PC: always this one)
//   --bourne_render_height_docked=<lines>        render height docked
//   --bourne_shadow_scale=1|3/4|1/2              shadow maps' size, of the game's (864x864)
// Leave an override at Preset (heights: 0) to take the preset's value.
//
// Render heights the renderer can draw at: 360, 480, 540, 720 (the game's 1280x720), 1080, 1440, 2160. Anything else
// falls back to 720. Lower heights upscale to the screen; the HUD is drawn at the same scale.
#pragma once

#include <cstdint>

namespace bourne::graphics {

struct Preset {
  const char* name;
  bool scene_msaa;          // true: the game's 2x MSAA on the 3D scene (smooth edges); false: 1 sample (cheaper)
  int32_t height_handheld;  // render height in handheld mode (and on the PC)
  int32_t height_docked;    // render height docked
  uint32_t shadow_num;      // shadow map scale, shadow_num / shadow_den of the game's size: 1/1, 3/4 or 1/2
  uint32_t shadow_den;
};

// clang-format off
inline constexpr Preset kPresets[] = {
  //  name      scene_msaa  handheld  docked  shadow
  {"High",    true,       720,      1080,   1, 1},  // the console's look (1080 when docked)
  {"Medium",  false,      720,      720,    1, 1},  // no scene MSAA, 720 everywhere
  {"Low",     false,      540,      720,    1, 2},  // 540 handheld, half-size shadows
};
// clang-format on

inline constexpr const char* kDefaultPreset = "High";

// The values in force (launch overrides, then the preset). Read at start.
bool SceneMsaa();
int32_t RenderHeight(bool docked);
void ShadowScale(uint32_t& numerator, uint32_t& denominator);
const char* PresetName();

}  // namespace bourne::graphics
