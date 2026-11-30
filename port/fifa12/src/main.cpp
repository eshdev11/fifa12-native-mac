#include <sys/stat.h>
// FIFA 12 (PC 1.5.0.0) on the x86recomp Win32 runtime.
//
//   fifa12 [game dir]
//
// The game dir is the host folder holding fifa.exe (".../FIFA 12/Game"),
// with msvcr90.dll and msvcp90.dll from the game's own VC++ 2008 SP1
// redistributable next to it. Default: $FIFA12_GAME_DIR.

#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <filesystem>
#endif
#include <cstdio>
#include <cstdlib>
#include <string>

#include "win32/process.h"

namespace {

constexpr const char* kInstallDir = "C:\\Program Files\\EA SPORTS\\FIFA 12\\";

recomp::win32::GameConfig MakeConfig() {
  recomp::win32::GameConfig g;
  g.id = "fifa12";
  g.offline_winsock = true;
  // fifa.exe runs from <Install Dir>Game\ and exits otherwise
  // ("Game not running from installed location").
  g.guest_dir = std::string(kInstallDir) + "Game";
  g.exe_name = "fifa.exe";
  g.registry = {
      {"HKLM\\Software\\EA Sports\\FIFA 12", "Install Dir", kInstallDir},
  };
  g.video_memory_mb = 1024;  // under 2 GB: 32-bit games read it signed

  // The VC++ 2008 runtime, translated from the game's own redistributable:
  // static imports, attached before fifa.exe starts. msvcp90 imports
  // msvcr90, so msvcr90 comes first.
  g.lifted_dlls.push_back({"msvcr90.dll", 0, true});
  g.lifted_dlls.push_back({"msvcp90.dll", 0, true});
  // D3DX 9 from Wine (its i386 d3dx9_41.dll, translated like the game):
  // effects, textures and image loading on the d3d9 device. It prefers
  // 0x10000000, which the dlc DLLs use, so it moves to 0x14000000.
  g.lifted_dlls.push_back({"d3dx9_41.dll", 0x14000000, true});

  // The game's own DLLs it LoadLibrary's from dlc\. They all prefer
  // 0x10000000, so each gets a base of its own (the lifter's --base).
  g.lifted_dlls.push_back(
      {"dlc\\dlc_FootballCompEng\\dlc\\FootballCompEng\\FootballCompEngzf.dll", 0x10000000});
  g.lifted_dlls.push_back({"dlc\\dlc_CardsDLL\\dlc\\CardsDLLzf.dll", 0x11000000});
  g.lifted_dlls.push_back({"dlc\\dlc_eurodll\\dlc\\eurodll\\eurodllzf.dll", 0x12000000});
  g.lifted_dlls.push_back({"dlc\\dlc_powdll\\dlc\\powdll\\powdllzf.dll", 0x13000000});
  return g;
}

}  // namespace

// FIFA 12 reads its graphics settings from My Documents\FIFA 12\fifasetup.ini,
// which its Windows setup tool (fifaconfig.exe) writes. Without one it uses
// fifasetup_default.ini: rendering quality 1, the lowest. On first run this
// writes the highest level instead (VideoCardsLevelDetails.xml's level 3);
// an existing file, the player's own choice, is never replaced.
static void WriteDefaultSettings() {
  std::string base;
  if (const char* x = std::getenv("XDG_DATA_HOME"); x && *x)
    base = std::string(x) + "/fifa12";
  else if (const char* h = std::getenv("HOME"); h && *h)
    base = std::string(h) + "/Library/Application Support/fifa12";
  else
    return;
  const std::string dir = base + "/drive_c/Documents and Settings/Player/My Documents/FIFA 12";
  const std::string ini = dir + "/fifasetup.ini";
  if (std::FILE* f = std::fopen(ini.c_str(), "rb")) {
    std::fclose(f);
    return;
  }
  for (size_t i = 1; i <= dir.size(); i++)
    if (i == dir.size() || dir[i] == '/') mkdir(dir.substr(0, i).c_str(), 0755);
  if (std::FILE* f = std::fopen(ini.c_str(), "wb")) {
    std::fputs("RESOLUTIONWIDTH = 1920\r\nRESOLUTIONHEIGHT = 1080\r\nASPECTRATIO = 1.77777\r\n"
               "RENDERINGQUALITY = 3\r\nMSAA_LEVEL = 0\r\nWAITFORVSYNC = 1\r\nVOICECHAT = 0\r\n",
               f);
    std::fclose(f);
  }
}

int main(int argc, char** argv) {
  std::string game_dir;
  if (argc > 1)
    game_dir = argv[1];
  else if (const char* env = std::getenv("FIFA12_GAME_DIR"))
    game_dir = env;
#ifdef __APPLE__
  if (game_dir.empty()) {
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string path(size, '\0');
    if (_NSGetExecutablePath(path.data(), &size) == 0) {
      auto data = std::filesystem::path(path.c_str()).parent_path().parent_path() / "Resources/Game";
      if (std::filesystem::is_regular_file(data / "fifa.exe")) game_dir = data.string();
    }
  }
#endif
  if (game_dir.empty()) {
    std::fprintf(stderr, "usage: fifa12 <path to \"FIFA 12/Game\">  (or set FIFA12_GAME_DIR)\n");
    return 2;
  }
  while (game_dir.size() > 1 && game_dir.back() == '/') game_dir.pop_back();
  // The runtime's hang watchdog dumps a backtrace when no frame is presented
  // for a while; FIFA 12 loads for seconds between frames, and the dump's
  // stack walk faults on macOS. Off unless asked for.
  setenv("FIFA12_WATCHDOG_SECS", "0", 0);
  // FIFA12_HUD=1: macOS's Metal performance HUD (fps, frame and GPU time,
  // memory) over the game, as the GTA IV port's launcher offers. Set before
  // the first Metal device is made.
  if (const char* hud = std::getenv("FIFA12_HUD"); hud && *hud == '1')
    setenv("MTL_HUD_ENABLED", "1", 1);
  WriteDefaultSettings();
  return recomp::RunProcess(MakeConfig(), game_dir + "/fifa.exe", game_dir);
}
