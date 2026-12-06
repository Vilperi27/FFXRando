#include "BattleFrame.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include "Patch.hpp"
#include <array>
#include <vector>

namespace
{
  constexpr uintptr_t BATTLE_LOAD_STATE = 0x112a8e0;
  constexpr int8_t BATTLE_RUNNING = 1;
  // The first call of each battle frame.
  constexpr uintptr_t BATTLE_FRAME_START = 0x783020;
  // push ebx; xor ebx,ebx; then cmp [flag],bl, relocated
  constexpr std::array<uint8_t, 5> BATTLE_FRAME_START_CODE{ 0x53, 0x33, 0xDB, 0x38, 0x1D };
  constexpr size_t BATTLE_FRAME_START_STOLEN = 9;

  using frame_t = int( __cdecl* )();

  frame_t original_frame_start = nullptr;
  std::vector<battle_frame_handler_t> handlers;

  int __cdecl battleFrameStartHook()
  {
    bool running = *reinterpret_cast<const int8_t*>( gameAddress( BATTLE_LOAD_STATE ) ) == BATTLE_RUNNING;
    for (battle_frame_handler_t handler : handlers)
      handler( running );
    return original_frame_start();
  }
}

void addBattleFrameHandler( battle_frame_handler_t handler )
{
  handlers.push_back( handler );
}

void installBattleFrame()
{
  original_frame_start =
    detour( BATTLE_FRAME_START, BATTLE_FRAME_START_CODE, BATTLE_FRAME_START_STOLEN, &battleFrameStartHook );
  logLine( "battle frame installed" );
}
