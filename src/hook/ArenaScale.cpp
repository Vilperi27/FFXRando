#include "ArenaScale.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include "Patch.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <mutex>
#include <unordered_map>

namespace
{
  // Phyre's visibility job run: (job, 3 stack words). It tests pieces at +0x10, count +0x14,
  // stride +0x18, each placed by its node at piece +0xc, before they are drawn.
  constexpr uintptr_t JOB_RUN = 0x9f3160;
  // push ebp; mov ebp,esp; sub esp,0x1fc
  constexpr std::array<uint8_t, 9> JOB_START{ 0x55, 0x8B, 0xEC, 0x81, 0xEC,
                                              0xFC, 0x01, 0x00, 0x00 };
  using job_t = uint32_t( __thiscall* )( uint8_t*, uint32_t, uint32_t, uint32_t );
  job_t original_job = nullptr;
  constexpr size_t JOB_PIECES = 0x10;
  constexpr size_t JOB_COUNT = 0x14;
  constexpr size_t JOB_STRIDE = 0x18;
  constexpr size_t PIECE_NODE = 0x0c;

  // A node is 3x4 floats (0x451080): x axis (3, 7, 11), y axis (0, 1, 2), z axis (4, 5, 6),
  // position (8, 9, 10). Phyre's x and y are the battle's negated.
  using node_t = std::array<float, 12>;
  constexpr std::array<size_t, 9> NODE_AXES{ 0, 1, 2, 3, 4, 5, 6, 7, 11 };
  constexpr std::array<size_t, 3> NODE_POSITION{ 8, 9, 10 };
  // Arena pieces are placed by a bare uniform scale, the same for every piece.
  constexpr std::array<size_t, 3> SCALE_ENTRIES{ 1, 3, 6 };
  constexpr size_t MIN_ARENA_PIECES = 2;

  std::mutex arena_mutex;
  std::unordered_map<node_t*, node_t> built;
  float factor = 1.0f;
  std::array<float, 3> pivot{};

  bool isBareScale( const node_t& node )
  {
    float scale = node[ SCALE_ENTRIES[ 0 ] ];
    if (scale <= 0.0f)
      return false;
    for (size_t i = 0; i < node.size(); i++)
    {
      bool on_diagonal = std::ranges::find( SCALE_ENTRIES, i ) != SCALE_ENTRIES.end();
      if (node[ i ] != ( on_diagonal ? scale : 0.0f ))
        return false;
    }
    return true;
  }

  node_t* nodeOf( uint8_t* pieces, uint32_t stride, uint32_t i )
  {
    return *reinterpret_cast<node_t**>( pieces + i * stride + PIECE_NODE );
  }

  bool isArena( uint8_t* pieces, uint32_t count, uint32_t stride )
  {
    if (count < MIN_ARENA_PIECES)
      return false;
    for (uint32_t i = 0; i < count; i++)
    {
      node_t* node = nodeOf( pieces, stride, i );
      if (node == nullptr)
        return false;
      auto known = built.find( node );
      if (!isBareScale( known == built.end() ? *node : known->second ))
        return false;
    }
    return true;
  }

  void place( node_t* node, const node_t& as_built )
  {
    for (size_t i : NODE_AXES)
      ( *node )[ i ] = as_built[ i ] * factor;
    for (size_t axis = 0; axis < NODE_POSITION.size(); axis++)
    {
      size_t i = NODE_POSITION[ axis ];
      ( *node )[ i ] = as_built[ i ] * factor + pivot[ axis ] * ( 1.0f - factor );
    }
  }

  void scalePieces( uint8_t* job )
  {
    auto* pieces = *reinterpret_cast<uint8_t**>( job + JOB_PIECES );
    uint32_t count = *reinterpret_cast<uint32_t*>( job + JOB_COUNT );
    uint32_t stride = *reinterpret_cast<uint32_t*>( job + JOB_STRIDE );
    std::lock_guard lock( arena_mutex );
    if (pieces == nullptr || ( factor == 1.0f && built.empty() ))
      return;
    if (!isArena( pieces, count, stride ))
      return;
    for (uint32_t i = 0; i < count; i++)
    {
      node_t* node = nodeOf( pieces, stride, i );
      auto [ known, added ] = built.try_emplace( node, *node );
      if (added && built.size() == 1)
        logLine( std::format( "arena scale: {} pieces, built at scale {:.2f}", count,
                              ( *node )[ SCALE_ENTRIES[ 0 ] ] ) );
      place( node, known->second );
    }
    if (factor == 1.0f)
      built.clear();
  }

  uint32_t __fastcall jobHook( uint8_t* job, void*, uint32_t a, uint32_t b, uint32_t c )
  {
    scalePieces( job );
    return original_job( job, a, b, c );
  }
}

void installArenaScale()
{
  void* hook = reinterpret_cast<void*>( &jobHook );
  original_job = reinterpret_cast<job_t>( detour( JOB_RUN, JOB_START, JOB_START.size(), hook ) );
  logLine( "arena scale installed" );
}

void scaleArena( float grown, const point_t& around )
{
  std::lock_guard lock( arena_mutex );
  factor = grown;
  pivot = { -around.x, -around.y, around.z };
}

void forgetArena()
{
  std::lock_guard lock( arena_mutex );
  factor = 1.0f;
  built.clear();
}
