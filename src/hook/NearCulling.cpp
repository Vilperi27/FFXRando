#include "NearCulling.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include "Patch.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>

namespace
{
  // The renderer and its two perspective cameras; the battle's field of view and aspect go to both
  // (0x66cda0, 0x66cbe0).
  constexpr uintptr_t RENDERER = 0xccb9d8;
  constexpr std::array<size_t, 2> RENDERER_CAMERAS{ 0xdc, 0x654 };
  constexpr size_t CAMERA_NEAR = 0xb8;
  // The vertical field of view, in radians.
  constexpr size_t CAMERA_FIELD_OF_VIEW = 0x154;
  // The projection, clip[k] = sum of view[i] * m[4i + k], view y up (0x456b80), copied for
  // drawing at 0x668c10. Drawn depth is K - m[6]·y, K twice the near field.
  constexpr size_t CAMERA_PROJECTION = 0x34;
  constexpr size_t SHEAR = 6;
  // The perspective camera's projection rebuild: vtable 0xb11240, slot 1.
  constexpr uintptr_t REBUILD_PROJECTION = 0x456d10;
  // push ebp; mov ebp,esp; sub esp,0x40
  constexpr std::array<uint8_t, 6> REBUILD_START{ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x40 };
  constexpr size_t REBUILD_SLOT = 1;
  using rebuild_t = void( __thiscall* )( uint8_t* );
  rebuild_t original_rebuild = nullptr;

  // The game's own near field, read before the first push; 0 while nothing is pushed.
  float own_near = 0.0f;
  // Where the pushed plane crosses the view's bottom and top edges.
  float bottom_depth = 0.0f;
  float top_depth = 0.0f;

  uint8_t* camera( size_t offset )
  {
    auto* renderer = *reinterpret_cast<uint8_t**>( gameAddress( RENDERER ) );
    return renderer == nullptr ? nullptr : *reinterpret_cast<uint8_t**>( renderer + offset );
  }

  bool isRendererCamera( const uint8_t* each )
  {
    return std::ranges::any_of( RENDERER_CAMERAS,
                                [ each ]( size_t offset ) { return camera( offset ) == each; } );
  }

  float& nearOf( uint8_t* each )
  {
    return *reinterpret_cast<float*>( each + CAMERA_NEAR );
  }

  void setNear( float distance )
  {
    for (size_t offset : RENDERER_CAMERAS)
    {
      uint8_t* each = camera( offset );
      if (each == nullptr)
        continue;
      nearOf( each ) = distance;
      auto* table = *reinterpret_cast<rebuild_t**>( each );
      table[ REBUILD_SLOT ]( each );
    }
  }

  // Tilts the near plane through the two edge depths: K - shear·y meets the view depth at the
  // top edge's top depth and the bottom edge's bottom depth when K = 2·bottom·top/(bottom + top).
  void __fastcall rebuildHook( uint8_t* each, void* )
  {
    original_rebuild( each );
    if (own_near == 0.0f || !isRendererCamera( each ))
      return;
    auto* m = reinterpret_cast<float*>( each + CAMERA_PROJECTION );
    float half_height = 1.0f / m[ 5 ];
    m[ SHEAR ] = ( bottom_depth - top_depth ) / ( ( bottom_depth + top_depth ) * half_height );
  }
}

void installNearCulling()
{
  void* hook = reinterpret_cast<void*>( &rebuildHook );
  void* original = detour( REBUILD_PROJECTION, REBUILD_START, REBUILD_START.size(), hook );
  original_rebuild = reinterpret_cast<rebuild_t>( original );
  logLine( "near culling installed" );
}

void pushNearPlane( float bottom, float top )
{
  uint8_t* main = camera( RENDERER_CAMERAS[ 0 ] );
  if (main == nullptr)
    return;
  if (own_near == 0.0f)
  {
    own_near = nearOf( main );
    logLine( std::format( "near culling: own near {:.2f}", own_near ) );
  }
  bottom_depth = std::max( bottom, 2.0f * own_near );
  top_depth = std::max( top, 2.0f * own_near );
  setNear( bottom_depth * top_depth / ( bottom_depth + top_depth ) );
}

float viewHalfHeight()
{
  uint8_t* main = camera( RENDERER_CAMERAS[ 0 ] );
  if (main == nullptr)
    return 0.0f;
  return std::tan( *reinterpret_cast<float*>( main + CAMERA_FIELD_OF_VIEW ) / 2.0f );
}

void stopNearCulling()
{
  if (own_near == 0.0f)
    return;
  float game_near = own_near;
  own_near = 0.0f;
  setNear( game_near );
}
