#include "CameraSize.hpp"
#include "BattleFrame.hpp"
#include "CallMenu.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include "NearCulling.hpp"
#include "Patch.hpp"
#include "Raycast.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <vector>

namespace
{
  // Builds a view matrix: (out, eye, look-at point, camera, roll). The battle camera passes them from
  // the live camera (+0x65c, +0x40) and writes the matrix it draws with.
  constexpr uintptr_t LOOK_AT = 0x7c1be0;
  // push ebp; mov ebp,esp; sub esp,0x30
  constexpr std::array<uint8_t, 6> LOOK_AT_START{ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x30 };
  constexpr uintptr_t BATTLE_VIEW_MATRIX = 0x2311440;
  using look_at_t = void( __cdecl* )( float*, const float*, const float*, void*, float );
  look_at_t original_look_at = nullptr;

  // The view matrix: 4x4 floats, the translation either in the last four (column vectors) or in the
  // last element of each row.
  constexpr size_t MATRIX_SIZE = 4;

  // The battle waits for a command: one is to be chosen and none is queued or acted out.
  constexpr uintptr_t BATTLE = 0x112a8d0;
  constexpr size_t BATTLE_INPUT_CUES = 0x1510;
  constexpr size_t BATTLE_ATTACK_CUES = 0x1511;
  // How fast the view eases in and out, per frame. It eases out only once the game's eye has moved
  // this far from where it waited, so a Defend or the gap between two turns keeps it.
  constexpr float BLEND_STEP = 0.1f;
  constexpr float LEAVING_DISTANCE = 10.0f;

  // A chr's camera height and width: its model's +0x4f4 or +0x4ec times its scale.
  constexpr uintptr_t CHR_CAMERA_HEIGHT = 0x794a30;
  constexpr uintptr_t CHR_CAMERA_WIDTH = 0x794a70;
  using chr_size_t = float( __cdecl* )( int );
  // The fixed shots fit monsters of this height on the party's side; taller fiends widen the view.
  constexpr float FITTING_HEIGHT = 40.0f;
  constexpr float MAX_PULL_BACK = 1.4f;

  constexpr uintptr_t ACTOR_OF_CHR = 0x794020;
  using actor_of_t = const uint8_t*( __cdecl* )( int );
  // The chr's model, whose position is at +0xc; the y axis points down.
  constexpr size_t ACTOR_MODEL_OBJECT = 0x00;
  constexpr size_t MODEL_POSITION = 0x0c;
  constexpr int FIRST_MONSTER_CHR = 0x14;
  constexpr int MONSTER_CHRS = 8;
  constexpr size_t ACTOR_IN_BATTLE = 0xdc8;
  constexpr size_t ACTOR_DEAD = 0xdcc;
  constexpr size_t ACTOR_GETS_TURNS = 0xdd6;
  constexpr size_t ACTOR_TARGETABLE = 0xdd9;
  constexpr size_t ACTOR_ONLY_TARGETABLE_BY = 0xdde;
  constexpr uint16_t ALLY_MARK = 0x3130;

  // The view is chosen over the first frames of each command view, then held; the shown view eases
  // toward it.
  constexpr int DECIDING_FRAMES = 30;
  constexpr float VIEW_EASING = 0.05f;
  // Half the view's width over its depth before widening, measured from screenshots, and how much
  // of it the two largest may fill.
  constexpr float VIEW_HALF_WIDTH = 0.38f;
  constexpr float FRAME_MARGIN = 0.9f;
  // Closer than this, the two largest give no direction to look across.
  constexpr float MIN_SPAN = 1.0f;
  // The near plane tilts: at the view's top edge it goes this share of the way to the closest chr,
  // so walls in front are not drawn; at its bottom edge, this share of the way to the floor.
  constexpr float NEAR_SHARE = 0.8f;
  constexpr float FLOOR_SHARE = 0.9f;

  struct body_t
  {
    int chr;
    point_t base;
    float height;
    float radius;
  };

  struct view_t
  {
    point_t eye;
    point_t target;
  };

  // Set each battle frame; the camera also runs outside battles, where there are no actors to ask.
  float pull_back = 1.0f;
  // 0 while the game's own camera runs, 1 while the battle waits for a command.
  float blend = 0.0f;
  bool was_waiting = false;
  bool camera_left = false;
  point_t waiting_eye{};
  std::vector<body_t> team;
  std::vector<body_t> enemies;
  view_t chosen{};
  view_t shown{};
  int deciding_frames = 0;

  const uint8_t* actorOf( int chr )
  {
    return gameFunction<actor_of_t>( ACTOR_OF_CHR )( chr );
  }

  const uint8_t* modelOf( const uint8_t* actor )
  {
    return *reinterpret_cast<const uint8_t* const*>( actor + ACTOR_MODEL_OBJECT );
  }

  point_t positionOf( const uint8_t* actor )
  {
    const auto* position = reinterpret_cast<const float*>( modelOf( actor ) + MODEL_POSITION );
    return { position[ 0 ], position[ 1 ], position[ 2 ] };
  }

  // On screen and on the other side: not a waiting ally, nor a monster hidden by a summon.
  bool isVisibleEnemy( int chr, int fiend )
  {
    const uint8_t* actor = actorOf( chr );
    if (chr == fiend || actor == nullptr || modelOf( actor ) == nullptr)
      return false;
    if (actor[ ACTOR_IN_BATTLE ] == 0 || actor[ ACTOR_DEAD ] != 0)
      return false;
    bool turnless = actor[ ACTOR_GETS_TURNS ] == 0;
    bool marked = *reinterpret_cast<const uint16_t*>( actor + ACTOR_ONLY_TARGETABLE_BY ) == ALLY_MARK;
    return !( turnless && ( marked || actor[ ACTOR_TARGETABLE ] == 0 ) );
  }

  bool isOnTheField( int chr )
  {
    const uint8_t* actor = actorOf( chr );
    return actor != nullptr && modelOf( actor ) != nullptr && actor[ ACTOR_IN_BATTLE ] != 0;
  }

  body_t bodyOf( int chr )
  {
    float height = gameFunction<chr_size_t>( CHR_CAMERA_HEIGHT )( chr );
    float radius = gameFunction<chr_size_t>( CHR_CAMERA_WIDTH )( chr ) / 2.0f;
    return { chr, positionOf( actorOf( chr ) ), height, radius };
  }

  // The party on the field with the fiend, and the visible enemies.
  void readBodies( int fiend )
  {
    team.clear();
    enemies.clear();
    for (int chr = 0; chr < FIRST_MONSTER_CHR; chr++)
      if (isOnTheField( chr ))
        team.push_back( bodyOf( chr ) );
    team.push_back( bodyOf( fiend ) );
    for (int chr = FIRST_MONSTER_CHR; chr < FIRST_MONSTER_CHR + MONSTER_CHRS; chr++)
      if (isVisibleEnemy( chr, fiend ))
        enemies.push_back( bodyOf( chr ) );
  }

  const body_t& tallest( const std::vector<body_t>& bodies )
  {
    return *std::max_element( bodies.begin(), bodies.end(),
                              []( const body_t& a, const body_t& b ) { return a.height < b.height; } );
  }

  const uint8_t* battle()
  {
    return reinterpret_cast<const uint8_t*>( gameAddress( BATTLE ) );
  }

  bool waitsForCommand()
  {
    return battle()[ BATTLE_INPUT_CUES ] > 0 && battle()[ BATTLE_ATTACK_CUES ] == 0;
  }

  // Eases in while a command is awaited, out once the game's camera has left that view, else holds.
  void updateBlend()
  {
    bool waiting = waitsForCommand();
    if (waiting && !was_waiting)
      deciding_frames = DECIDING_FRAMES;
    was_waiting = waiting;
    if (waiting)
    {
      camera_left = false;
      blend = std::min( blend + BLEND_STEP, 1.0f );
    }
    else if (camera_left)
      blend = std::max( blend - BLEND_STEP, 0.0f );
  }

  // Keeps the eye of the command view: a new view while waiting is chosen for again, and when not
  // waiting it notes the game's camera moving away.
  void followGameEye( const point_t& eye )
  {
    float dx = eye.x - waiting_eye.x;
    float dy = eye.y - waiting_eye.y;
    float dz = eye.z - waiting_eye.z;
    bool moved = dx * dx + dy * dy + dz * dz > LEAVING_DISTANCE * LEAVING_DISTANCE;
    if (was_waiting)
    {
      if (moved)
        deciding_frames = DECIDING_FRAMES;
      waiting_eye = eye;
      return;
    }
    if (!camera_left && moved)
      camera_left = true;
  }

  void onBattleFrame( bool running )
  {
    int fiend = running ? fightingAllyChr() : -1;
    if (fiend < 0 || modelOf( actorOf( fiend ) ) == nullptr)
    {
      pull_back = 1.0f;
      blend = 0.0f;
      camera_left = false;
      deciding_frames = 0;
      stopNearCulling();
      team.clear();
      enemies.clear();
      return;
    }
    updateBlend();
    pull_back = std::clamp( gameFunction<chr_size_t>( CHR_CAMERA_HEIGHT )( fiend ) / FITTING_HEIGHT, 1.0f,
                            MAX_PULL_BACK );
    readBodies( fiend );
  }

  // Which side of the line through the middle, along the normal, the eye goes: where the smaller chrs
  // are, so the two largest stand behind them; with none to go by, the game's own side.
  float eyeSide( const body_t& ours, const body_t& theirs, const point_t& middle, float nx, float nz,
                 const point_t& game_eye )
  {
    float lean = 0.0f;
    for (const std::vector<body_t>* bodies : { &team, &enemies })
      for (const body_t& body : *bodies)
        if (body.chr != ours.chr && body.chr != theirs.chr)
          lean += ( body.base.x - middle.x ) * nx + ( body.base.z - middle.z ) * nz;
    if (lean == 0.0f)
      lean = ( game_eye.x - middle.x ) * nx + ( game_eye.z - middle.z ) * nz;
    return lean < 0.0f ? -1.0f : 1.0f;
  }

  // Looks at the middle of the two largest, one on each side, from the side of the smaller chrs, at
  // the game's distance or as far as it takes to fit both.
  view_t backView( const point_t& eye, const point_t& target )
  {
    if (team.empty() || enemies.empty())
      return { eye, target };
    const body_t& ours = tallest( team );
    const body_t& theirs = tallest( enemies );
    float dx = theirs.base.x - ours.base.x;
    float dz = theirs.base.z - ours.base.z;
    float span = std::sqrt( dx * dx + dz * dz );
    if (span < MIN_SPAN)
      return { eye, target };
    float nx = -dz / span;
    float nz = dx / span;
    point_t middle{ ( ours.base.x + theirs.base.x ) / 2.0f, target.y, ( ours.base.z + theirs.base.z ) / 2.0f };
    float side = eyeSide( ours, theirs, middle, nx, nz, eye );
    float game_distance = std::hypot( eye.x - target.x, eye.z - target.z );
    float fitting = ( span / 2.0f + std::max( ours.radius, theirs.radius ) ) /
                    ( VIEW_HALF_WIDTH * pull_back * FRAME_MARGIN );
    float distance = std::max( game_distance, fitting );
    point_t from{ middle.x + side * nx * distance, eye.y, middle.z + side * nz * distance };
    if (deciding_frames == 1)
      logLine( std::format( "camera: between chr {:#x} (h {:.0f}) and chr {:#x} (h {:.0f}), distance {:.0f} "
                            "(game {:.0f})",
                            ours.chr, ours.height, theirs.chr, theirs.height, distance, game_distance ) );
    return { from, middle };
  }

  point_t ease( const point_t& from, const point_t& to, float amount )
  {
    return { from.x + ( to.x - from.x ) * amount, from.y + ( to.y - from.y ) * amount,
             from.z + ( to.z - from.z ) * amount };
  }

  // How far in front of the eye the nearest chr's bounding sphere begins.
  float closestDepth( const point_t& eye, const point_t& target )
  {
    float fx = target.x - eye.x;
    float fy = target.y - eye.y;
    float fz = target.z - eye.z;
    float length = std::sqrt( fx * fx + fy * fy + fz * fz );
    if (length <= 0.0f)
      return 0.0f;
    float closest = length;
    for (const std::vector<body_t>* bodies : { &team, &enemies })
      for (const body_t& body : *bodies)
      {
        float half = body.height / 2.0f;
        float depth = ( ( body.base.x - eye.x ) * fx + ( body.base.y - half - eye.y ) * fy +
                        ( body.base.z - eye.z ) * fz ) / length;
        closest = std::min( closest, depth - std::max( body.radius, half ) );
      }
    return std::max( closest, 0.0f );
  }

  // How far in front of the eye the floor shows at the bottom edge of the view; the chrs stand on
  // the floor. None while the view's bottom edge does not reach it.
  float floorDepth( const point_t& eye, const point_t& target, float widening )
  {
    float floor = 0.0f;
    size_t count = 0;
    for (const std::vector<body_t>* bodies : { &team, &enemies })
      for (const body_t& body : *bodies)
      {
        floor += body.base.y;
        count++;
      }
    float below = count == 0 ? 0.0f : floor / static_cast<float>( count ) - eye.y;
    float across = std::hypot( target.x - eye.x, target.z - eye.z );
    float pitch = std::atan2( target.y - eye.y, across );
    float bottom = pitch + std::atan( viewHalfHeight() * widening );
    if (below <= 0.0f || bottom <= 0.0f)
      return std::numeric_limits<float>::max();
    return below / std::sin( bottom ) * std::cos( bottom - pitch );
  }

  float zoom()
  {
    return 1.0f + ( pull_back - 1.0f ) * blend;
  }

  // Shrinks the view's sideways and upward axes, which the perspective then shows as a wider view.
  void widen( float* matrix, float factor )
  {
    bool translation_last = matrix[ 3 ] == 0.0f && matrix[ 7 ] == 0.0f && matrix[ 11 ] == 0.0f;
    for (size_t i = 0; i < MATRIX_SIZE; i++)
      for (size_t axis = 0; axis < 2; axis++)
        matrix[ translation_last ? i * MATRIX_SIZE + axis : axis * MATRIX_SIZE + i ] /= factor;
  }

  // Moves the command view to look across the two largest, then widens it.
  void __cdecl lookAtHook( float* out, const float* eye, const float* target, void* camera, float roll )
  {
    bool battle_view = out == reinterpret_cast<float*>( gameAddress( BATTLE_VIEW_MATRIX ) );
    point_t game_eye{ eye[ 0 ], eye[ 1 ], eye[ 2 ] };
    point_t game_target{ target[ 0 ], target[ 1 ], target[ 2 ] };
    if (battle_view)
      followGameEye( game_eye );
    if (!battle_view || blend <= 0.0f)
    {
      if (battle_view)
        stopNearCulling();
      shown = { game_eye, game_target };
      original_look_at( out, eye, target, camera, roll );
      return;
    }
    if (deciding_frames > 0)
    {
      chosen = backView( game_eye, game_target );
      deciding_frames--;
    }
    shown = { ease( shown.eye, chosen.eye, VIEW_EASING ), ease( shown.target, chosen.target, VIEW_EASING ) };
    point_t to_eye = ease( game_eye, shown.eye, blend );
    point_t to_target = ease( game_target, shown.target, blend );
    std::array<float, 4> moved_eye{ to_eye.x, to_eye.y, to_eye.z, eye[ 3 ] };
    std::array<float, 4> moved_target{ to_target.x, to_target.y, to_target.z, target[ 3 ] };
    original_look_at( out, moved_eye.data(), moved_target.data(), camera, roll );
    widen( out, zoom() );
    float by_chrs = closestDepth( to_eye, to_target ) * NEAR_SHARE;
    float floor = floorDepth( to_eye, to_target, zoom() );
    float by_floor = floor == std::numeric_limits<float>::max() ? by_chrs : floor * FLOOR_SHARE;
    pushNearPlane( by_floor * blend, by_chrs * blend );
  }
}

void installCameraSize()
{
  original_look_at = detour( LOOK_AT, LOOK_AT_START, LOOK_AT_START.size(), &lookAtHook );
  addBattleFrameHandler( &onBattleFrame );
  logLine( "camera size installed" );
}
