// FFXRando's game module, loaded by ffgriever's FF10 module loader from <game>/modules.
#include "ArenaScale.hpp"
#include "BattleFrame.hpp"
#include "BattleStart.hpp"
#include "CallMenu.hpp"
#include "CameraSize.hpp"
#include "CrashTrace.hpp"
#include "EffectChrs.hpp"
#include "EnemyTargets.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include "MonsterLoad.hpp"
#include "PartyFacing.hpp"
#include <windows.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace
{
  constexpr const char* LOG_FILE_NAME = "ffxrando-hook.log";
  // The randomizer's build, seed and options for the installed files.
  constexpr const char* RUN_INFO_FILE = "data/mods/ffxrando_run.txt";

  std::filesystem::path moduleFolder( HMODULE module )
  {
    std::array<wchar_t, MAX_PATH> path{};
    DWORD length = GetModuleFileNameW( module, path.data(), static_cast<DWORD>( path.size() ) );
    if (length == 0 || length == path.size())
      throw std::runtime_error( "cannot read the hook module's path" );
    return std::filesystem::path( path.data() ).parent_path();
  }

  void logRunInfo( const std::filesystem::path& game )
  {
    std::ifstream in( game / RUN_INFO_FILE );
    if (!in)
    {
      logLine( std::string( "no " ) + RUN_INFO_FILE + "; randomize with FFXRando to install it" );
      return;
    }
    std::string line;
    while (std::getline( in, line ))
      logLine( "run: " + line );
  }

  // A failure must not take the game down; the log says what went wrong.
  void start( HMODULE module )
  {
    try
    {
      std::filesystem::path modules = moduleFolder( module );
      openLog( modules / LOG_FILE_NAME );
      logLine( std::string( "FFXRando hook, built " ) + __DATE__ + " " + __TIME__ );
      logRunInfo( modules.parent_path() );
      initGameModule();
      installCrashTrace();
      installBattleFrame();
      installBattleStart();
      installMonsterLoad();
      installCallMenu( modules.parent_path() );
      installPartyFacing();
      installEnemyTargets();
      installEffectChrs();
      installArenaScale();
      installCameraSize();
    }
    catch (const std::exception& e)
    {
      logLine( std::string( "hook disabled: " ) + e.what() );
    }
  }
}

// The module loader's interface, as ff10-file-loader.dll exports it.
struct tVersion
{
  uint32_t major;
  uint32_t minor;
  uint32_t step;
};

extern "C" __declspec( dllexport ) const char* __cdecl FF10HgetName()
{
  return "FFXRando hook";
}

extern "C" __declspec( dllexport ) tVersion __cdecl FF10HgetVer()
{
  return { 0, 1, 0 };
}

BOOL APIENTRY DllMain( HMODULE module, DWORD reason, LPVOID )
{
  if (reason == DLL_PROCESS_ATTACH)
    start( module );
  return TRUE;
}
