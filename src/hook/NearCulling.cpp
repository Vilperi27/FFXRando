#include "NearCulling.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <format>

namespace
{
  // The renderer and its two perspective cameras; the battle's field of view and aspect go to both
  // (0x66cda0, 0x66cbe0). Each builds its frustum (0x455fe0) from its near and far planes.
  constexpr uintptr_t RENDERER = 0xccb9d8;
  constexpr std::array<size_t, 2> RENDERER_CAMERAS{ 0xdc, 0x654 };
  constexpr size_t CAMERA_NEAR = 0xb8;
  constexpr size_t CAMERA_FAR = 0xbc;
  // The frustum's top over its depth; its bottom is the negative (0x455fe0).
  constexpr size_t CAMERA_HALF_HEIGHT = 0x154;
  // The camera's virtual rebuild of its projection, as the game's setters call it.
  constexpr size_t REBUILD_SLOT = 1;
  using rebuild_t = void( __thiscall* )( uint8_t* );

  // The game's own near plane, read before the first push; 0 while nothing is pushed.
  float own_near = 0.0f;

  uint8_t* camera( size_t offset )
  {
    auto* renderer = *reinterpret_cast<uint8_t**>( gameAddress( RENDERER ) );
    return renderer == nullptr ? nullptr : *reinterpret_cast<uint8_t**>( renderer + offset );
  }

  float& nearOf( uint8_t* camera )
  {
    return *reinterpret_cast<float*>( camera + CAMERA_NEAR );
  }

  void setNear( float distance )
  {
    for (size_t offset : RENDERER_CAMERAS)
    {
      uint8_t* each = camera( offset );
      if (each == nullptr || nearOf( each ) == distance)
        continue;
      nearOf( each ) = distance;
      auto* table = *reinterpret_cast<rebuild_t**>( each );
      table[ REBUILD_SLOT ]( each );
    }
  }
}

void pushNearPlane( float distance )
{
  uint8_t* main = camera( RENDERER_CAMERAS[ 0 ] );
  if (main == nullptr)
    return;
  if (own_near == 0.0f)
  {
    own_near = nearOf( main );
    logLine( std::format( "near culling: own near {:.2f}, far {:.0f}", own_near,
                          *reinterpret_cast<float*>( main + CAMERA_FAR ) ) );
  }
  setNear( std::max( distance, own_near ) );
}

float viewHalfHeight()
{
  uint8_t* main = camera( RENDERER_CAMERAS[ 0 ] );
  return main == nullptr ? 0.0f : *reinterpret_cast<float*>( main + CAMERA_HALF_HEIGHT );
}

void restoreNearPlane()
{
  if (own_near == 0.0f)
    return;
  setNear( own_near );
  own_near = 0.0f;
}
