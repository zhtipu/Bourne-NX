// Bourne installed as an NSP (nsp/): the loader starts bourne.nro from the NSP's RomFS, and the game data
// (game_root.nxpack + .nxidx), the shader package (deko3d_glsl.bin) and the settings chosen when the NSP was made
// (bourne_settings.toml) are in that RomFS too. The RomFS is mounted as a file system device, so the asset pack's Switch
// storage reads it the same way as on the SD card. Kept apart from the app header because switch.h brings u8/Result
// into the global namespace.
#include <cstdio>
#include <string>

#if defined(__SWITCH__)
#include <sys/stat.h>

#include <switch.h>
#endif

namespace bourne {

// Mounts the NSP's RomFS as "bournerom:" once. It stays mounted only when it holds the game pack or the shader package;
// for an NRO started from the homebrew menu (whose process RomFS is some other title's or none) it is unmounted again.
bool EnsureRomfsMounted() {
#if defined(__SWITCH__)
  static bool tried = false;
  static bool mounted = false;
  if (tried) return mounted;
  tried = true;
  FsFileSystem fs;
  if (R_FAILED(fsOpenDataFileSystemByCurrentProcess(&fs))) return false;
  if (fsdevMountDevice("bournerom", fs) == -1) return false;  // fsdev closes fs on failure
  struct stat st;
  mounted = (stat("bournerom:/game_root.nxpack", &st) == 0 && stat("bournerom:/game_root.nxidx", &st) == 0) ||
            stat("bournerom:/deko3d_glsl.bin", &st) == 0;
  if (!mounted) fsdevUnmountDevice("bournerom");
  return mounted;
#else
  return false;
#endif
}

// The game data in the running NSP's RomFS, as "bournerom:/game_root", or empty when this is not the NSP (or the NSP
// has no game pack).
std::string MountNspGameData() {
#if defined(__SWITCH__)
  static std::string root;
  static bool tried = false;
  if (tried) return root;
  tried = true;
  if (!EnsureRomfsMounted()) return root;
  struct stat st;
  if (stat("bournerom:/game_root.nxpack", &st) == 0 && stat("bournerom:/game_root.nxidx", &st) == 0)
    root = "bournerom:/game_root";
  return root;
#else
  return {};
#endif
}

// The settings chosen in NX Porting Kit when this NSP was made (bourne_settings.toml in its RomFS: graphics preset,
// render heights, anti-aliasing, shadows), or empty. They come after the built-in settings and before bourne.toml on
// the SD card, which can still override any of them.
std::string NspSettings() {
#if defined(__SWITCH__)
  std::string text;
  if (!EnsureRomfsMounted()) return text;
  FILE *f = std::fopen("bournerom:/bourne_settings.toml", "rb");
  if (!f) return text;
  char buffer[4096];
  size_t n;
  while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0 && text.size() < 65536)
    text.append(buffer, n);
  std::fclose(f);
  if (!text.empty() && text.back() != '\n') text.push_back('\n');
  return text;
#else
  return {};
#endif
}

}  // namespace bourne

// "bournerom:/<name>" when the running NSP's RomFS has that file, else null (used by the shader loader).
extern "C" const char *rex_nsp_romfs_file(const char *name) {
#if defined(__SWITCH__)
  static std::string path;
  if (!bourne::EnsureRomfsMounted()) return nullptr;
  path = std::string("bournerom:/") + name;
  struct stat st;
  return stat(path.c_str(), &st) == 0 ? path.c_str() : nullptr;
#else
  (void)name;
  return nullptr;
#endif
}
