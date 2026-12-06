#include "CameraSize.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include "Patch.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <format>
#include <string>

namespace
{
  // Averages a chr query over a chr mask: (query, mask, -, out vector); returns the chrs counted.
  // Script functions 0x70B9 and 0x70BA ask it for a target's camera width and height.
  constexpr uintptr_t GROUP_QUERY = 0x795170;
  // push ebp; mov ebp,esp; push ecx; push ebx
  constexpr std::array<uint8_t, 5> GROUP_QUERY_START{ 0x55, 0x8B, 0xEC, 0x51, 0x53 };
  using group_query_t = int( __cdecl* )( int, uint32_t, int, float* );
  group_query_t original_group_query = nullptr;

  // The query numbers of 0x794060 and their one-chr functions: model +0x4f4 or +0x4ec times scale.
  constexpr int QUERY_CAMERA_HEIGHT = 0xa;
  constexpr int QUERY_CAMERA_WIDTH = 0xb;
  constexpr uintptr_t CHR_CAMERA_HEIGHT = 0x794a30;
  constexpr uintptr_t CHR_CAMERA_WIDTH = 0x794a70;
  using chr_size_t = float( __cdecl* )( int );

  constexpr uintptr_t ACTOR_OF_CHR = 0x794020;
  using actor_of_t = const uint8_t*( __cdecl* )( int );
  constexpr int CHR_COUNT = 0x1f;
  constexpr size_t ACTOR_IN_BATTLE = 0xdc8;
  constexpr size_t ACTOR_DEAD = 0xdcc;
  constexpr size_t ACTOR_GETS_TURNS = 0xdd6;
  constexpr size_t ACTOR_TARGETABLE = 0xdd9;
  constexpr size_t ACTOR_ONLY_TARGETABLE_BY = 0xdde;
  constexpr uint16_t ALLY_MARK = 0x3130;

  // On screen: not a waiting ally, nor a monster hidden by a summon or waiting as an aeon.
  bool isVisible( int chr )
  {
    const uint8_t* actor = gameFunction<actor_of_t>( ACTOR_OF_CHR )( chr );
    if (actor[ ACTOR_IN_BATTLE ] == 0 || actor[ ACTOR_DEAD ] != 0)
      return false;
    bool turnless = actor[ ACTOR_GETS_TURNS ] == 0;
    bool marked = *reinterpret_cast<const uint16_t*>( actor + ACTOR_ONLY_TARGETABLE_BY ) == ALLY_MARK;
    return !( turnless && ( marked || actor[ ACTOR_TARGETABLE ] == 0 ) );
  }

  int __cdecl groupQueryHook( int query, uint32_t mask, int unused, float* out )
  {
    int counted = original_group_query( query, mask, unused, out );
    bool size_query = query == QUERY_CAMERA_HEIGHT || query == QUERY_CAMERA_WIDTH;
    if (!size_query || counted <= 1 || std::popcount( mask ) <= 1)
      return counted;
    auto size_of = gameFunction<chr_size_t>( query == QUERY_CAMERA_HEIGHT ? CHR_CAMERA_HEIGHT : CHR_CAMERA_WIDTH );
    float biggest = 0.0f;
    for (int chr = 0; chr < CHR_COUNT; chr++)
      if (( mask >> chr & 1 ) != 0 && isVisible( chr ))
        biggest = std::max( biggest, size_of( chr ) );
    if (biggest <= 0.0f)
      return counted;
    std::string line = std::format( "camera: query {:#x} mask {:#x} average {:.1f} biggest {:.1f}", query, mask,
                                    out[ 0 ], biggest );
    static std::string last_line;
    if (line != last_line)
      logLine( line );
    last_line = line;
    out[ 0 ] = biggest;
    return counted;
  }
}

void installCameraSize()
{
  original_group_query = detour( GROUP_QUERY, GROUP_QUERY_START, GROUP_QUERY_START.size(), &groupQueryHook );
  logLine( "camera size installed" );
}
