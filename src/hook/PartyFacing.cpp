#include "PartyFacing.hpp"
#include "BattleFrame.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include "Patch.hpp"
#include <array>
#include <cstdint>

namespace
{
  // The center of the chrs in [first, first + count) that are in battle: (first, count, vector out).
  // Its only caller, 0x793ba0, turns each chr toward the other side's center.
  constexpr uintptr_t GROUP_CENTER = 0x794b70;
  // push ebp; mov ebp,esp; sub esp,0x18
  constexpr std::array<uint8_t, 6> GROUP_CENTER_START{ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x18 };
  using group_center_t = void( __cdecl* )( int, int, float* );
  group_center_t original_group_center = nullptr;

  constexpr uintptr_t ACTOR_OF_CHR = 0x794020;
  using actor_of_t = uint8_t*( __cdecl* )( int );
  constexpr int FIRST_MONSTER_CHR = 0x14;
  constexpr int MONSTER_CHRS = 8;
  constexpr size_t ACTOR_IN_BATTLE = 0xdc8;
  constexpr size_t ACTOR_GETS_TURNS = 0xdd6;
  constexpr size_t ACTOR_TARGETABLE = 0xdd9;
  // Property 0x159; the randomizer marks allies with the Call command.
  constexpr size_t ACTOR_ONLY_TARGETABLE_BY = 0xdde;
  constexpr uint16_t ALLY_MARK = 0x3130;

  // A waiting or called ally, a waiting aeon, or an enemy hidden by a summon.
  bool isOutOfSight( const uint8_t* actor )
  {
    if (*reinterpret_cast<const uint16_t*>( actor + ACTOR_ONLY_TARGETABLE_BY ) == ALLY_MARK)
      return true;
    return actor[ ACTOR_GETS_TURNS ] == 0 && actor[ ACTOR_TARGETABLE ] == 0;
  }

  // Leaves those monsters out by clearing their in-battle flag for the original's count.
  void __cdecl groupCenterHook( int first, int count, float* center )
  {
    if (( first & 0xff ) != FIRST_MONSTER_CHR || count != MONSTER_CHRS)
    {
      original_group_center( first, count, center );
      return;
    }
    std::array<uint8_t*, MONSTER_CHRS> left_out{};
    size_t left_out_count = 0;
    int counted = 0;
    for (int i = 0; i < MONSTER_CHRS; i++)
    {
      uint8_t* actor = gameFunction<actor_of_t>( ACTOR_OF_CHR )( FIRST_MONSTER_CHR + i );
      if (actor[ ACTOR_IN_BATTLE ] == 0)
        continue;
      if (isOutOfSight( actor ))
        left_out[ left_out_count++ ] = actor;
      else
        counted++;
    }
    // With nobody in sight, the game's own center is the better guess.
    if (counted == 0)
      left_out_count = 0;
    std::array<uint8_t, MONSTER_CHRS> in_battle{};
    for (size_t i = 0; i < left_out_count; i++)
    {
      in_battle[ i ] = left_out[ i ][ ACTOR_IN_BATTLE ];
      left_out[ i ][ ACTOR_IN_BATTLE ] = 0;
    }
    original_group_center( first, count, center );
    for (size_t i = 0; i < left_out_count; i++)
      left_out[ i ][ ACTOR_IN_BATTLE ] = in_battle[ i ];
  }

  // The facing toward the other side's center: (chr, actor). Battle loading (0x793cb0) stores it
  // for every chr before the monster scripts mark and hide the allies.
  constexpr uintptr_t FACING_TOWARD_OTHERS = 0x793ba0;
  using facing_t = float( __cdecl* )( int, uint8_t* );
  constexpr int PARTY_CHRS = 0x12;
  // Facings by mode (+0x511): 0 at rest, 1 while the camera turns everyone, 2 and 3 for states.
  constexpr size_t ACTOR_REST_FACING = 0x514;
  constexpr size_t ACTOR_TURN_FACING = 0x518;
  // The model's angle: the rest facing while loading, the facing plus pi once 0x793260 sets it.
  constexpr size_t ACTOR_MODEL_ANGLE = 0x49c;
  constexpr uintptr_t APPLY_FACING = 0x793260;
  using apply_facing_t = void( __cdecl* )( uint8_t* );
  // Turns the chr's model now: (chr, yaw), in the units of the rest facing.
  constexpr uintptr_t SET_MODEL_YAW = 0x795dd0;
  using set_yaw_t = void( __cdecl* )( int, float );

  float& floatAt( uint8_t* actor, size_t offset )
  {
    return *reinterpret_cast<float*>( actor + offset );
  }

  // As battle loading does, for the party alone, once the monster scripts have run; in a running
  // battle as an action's end does.
  void faceParty( bool battle_running )
  {
    for (int chr = 0; chr < PARTY_CHRS; chr++)
    {
      uint8_t* actor = gameFunction<actor_of_t>( ACTOR_OF_CHR )( chr );
      if (actor[ ACTOR_IN_BATTLE ] == 0)
        continue;
      float facing = gameFunction<facing_t>( FACING_TOWARD_OTHERS )( chr, actor );
      floatAt( actor, ACTOR_REST_FACING ) = facing;
      floatAt( actor, ACTOR_TURN_FACING ) = facing;
      if (battle_running)
        gameFunction<apply_facing_t>( APPLY_FACING )( actor );
      else
        floatAt( actor, ACTOR_MODEL_ANGLE ) = facing;
      // Party models carry over from the last battle with its yaw; loading does not turn them.
      gameFunction<set_yaw_t>( SET_MODEL_YAW )( chr, facing );
    }
  }

  // The battle load state: monster scripts run at the end of 0xD, and 1 is a running battle. 0x22
  // and 0xA come first.
  constexpr uintptr_t BATTLE_STATE = 0x112a8e0;
  constexpr uint8_t FIRST_LOAD_STATE = 0x22;
  constexpr uint8_t FILES_FIRST_STATE = 0xa;
  constexpr uint8_t SCRIPTS_RAN_STATE = 0xe;
  constexpr uint8_t LAST_LOAD_STATE = 0x16;
  bool aimed = false;

  void onBattleFrame( bool running )
  {
    uint8_t state = *reinterpret_cast<const uint8_t*>( gameAddress( BATTLE_STATE ) );
    if (state == FIRST_LOAD_STATE || ( state >= FILES_FIRST_STATE && state < SCRIPTS_RAN_STATE ))
    {
      aimed = false;
      return;
    }
    // Outside a battle the actors are not set up.
    bool scripts_ran = state <= LAST_LOAD_STATE && state >= SCRIPTS_RAN_STATE;
    if (aimed || !( running || scripts_ran ))
      return;
    faceParty( running );
    aimed = true;
  }
}

void installPartyFacing()
{
  original_group_center =
    detour( GROUP_CENTER, GROUP_CENTER_START, GROUP_CENTER_START.size(), &groupCenterHook );
  addBattleFrameHandler( &onBattleFrame );
  logLine( "party facing installed" );
}
