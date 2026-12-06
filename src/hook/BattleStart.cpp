#include "BattleStart.hpp"
#include "BattleFrame.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include <cstdint>
#include <cstring>
#include <format>
#include <string>

namespace
{
  // "<field>_<number>", e.g. sins04_07, written as the battle loads.
  constexpr uintptr_t BATTLE_NAME = 0x112c25a;
  constexpr size_t BATTLE_NAME_SIZE = 14;
  constexpr uintptr_t ACTOR_OF_MONSTER_SLOT = 0x795aa0;
  constexpr size_t ACTOR_MONSTER = 0x0e;
  constexpr int MONSTER_SLOTS = 8;
  constexpr uint16_t MONSTER_ID_BASE = 0x1000;
  constexpr uint16_t EMPTY_MONSTER = 0xffff;
  using actor_of_t = const uint8_t*( __cdecl* )( int );

  bool was_running = false;

  // A slot's monster as its model folder names it (m044), or "-".
  std::string slotMonster( int slot )
  {
    const uint8_t* actor = gameFunction<actor_of_t>( ACTOR_OF_MONSTER_SLOT )( slot );
    if (actor == nullptr)
      return "-";
    uint16_t monster = *reinterpret_cast<const uint16_t*>( actor + ACTOR_MONSTER );
    if (monster == EMPTY_MONSTER || monster < MONSTER_ID_BASE)
      return "-";
    return std::format( "m{:03}", monster - MONSTER_ID_BASE );
  }

  void onBattleFrame( bool running )
  {
    if (running && !was_running)
    {
      const char* name = reinterpret_cast<const char*>( gameAddress( BATTLE_NAME ) );
      std::string line = "battle " + std::string( name, strnlen( name, BATTLE_NAME_SIZE ) ) + ":";
      for (int slot = 0; slot < MONSTER_SLOTS; slot++)
        line += " " + slotMonster( slot );
      logLine( line );
    }
    was_running = running;
  }
}

void installBattleStart()
{
  addBattleFrameHandler( &onBattleFrame );
  logLine( "battle start installed" );
}
