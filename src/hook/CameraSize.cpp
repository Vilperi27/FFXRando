#include "CameraSize.hpp"
#include "BattleFrame.hpp"
#include "CallMenu.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include "Patch.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <vector>

namespace
{
  struct point_t
  {
    float x;
    float y;
    float z;
  };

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
  // How fast the wider view eases in and out, per frame. It eases out only once the game's eye has
  // moved this far from where it waited, so a Defend or the gap between two turns keeps it.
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

  // The eye turns around the look-at point in these steps, easing toward the turn that costs least.
  // The turn is chosen over the first frames of each command view, then held.
  constexpr float TURN_STEP = 0.1745f;
  constexpr int TURN_STEPS = 5;
  constexpr float TURN_EASING = 0.05f;
  constexpr int DECIDING_FRAMES = 30;
  // Half the view's width over its depth before widening, measured from screenshots, and how much
  // of it the fiend may fill.
  constexpr float VIEW_HALF_WIDTH = 0.38f;
  constexpr float FRAME_MARGIN = 0.9f;
  // A hidden chr is worth up to four steps of turning, a fiend partly out of the frame two: the game's
  // own eye is inside the arena, and a far turn can put the eye in a wall.
  constexpr float HIDDEN_COST = 1.7f;
  constexpr float OUT_OF_FRAME_COST = 0.9f;
  constexpr float STEP_COST = 0.4f;

  // An upright cylinder from its base up (towards negative y) by its height.
  struct cylinder_t
  {
    point_t base;
    float height;
    float radius;
  };

  // Set each battle frame; the camera also runs outside battles, where there are no actors to ask.
  float pull_back = 1.0f;
  // 0 while the game's own camera runs, 1 while the battle waits for a command.
  float blend = 0.0f;
  bool was_waiting = false;
  bool camera_left = false;
  point_t waiting_eye{};
  cylinder_t fiend_body{};
  std::vector<point_t> others;
  float turn = 0.0f;
  float chosen_turn = 0.0f;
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

  // The centers of the party on the field and the visible enemies.
  void readOthers( int fiend )
  {
    others.clear();
    auto height_of = gameFunction<chr_size_t>( CHR_CAMERA_HEIGHT );
    for (int chr = 0; chr < FIRST_MONSTER_CHR + MONSTER_CHRS; chr++)
    {
      bool shown = chr < FIRST_MONSTER_CHR ? isOnTheField( chr ) : isVisibleEnemy( chr, fiend );
      if (!shown)
        continue;
      point_t center = positionOf( actorOf( chr ) );
      center.y -= height_of( chr ) / 2.0f;
      others.push_back( center );
    }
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
    if (waiting != was_waiting)
      logLine( std::format( "camera: {}", waiting ? "waiting for a command" : "not waiting" ) );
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
    {
      camera_left = true;
      logLine( "camera: the game's camera left the command view" );
    }
  }

  void onBattleFrame( bool running )
  {
    int fiend = running ? fightingAllyChr() : -1;
    if (fiend < 0 || modelOf( actorOf( fiend ) ) == nullptr)
    {
      pull_back = 1.0f;
      blend = 0.0f;
      camera_left = false;
      turn = 0.0f;
      chosen_turn = 0.0f;
      deciding_frames = 0;
      others.clear();
      return;
    }
    updateBlend();
    float height = gameFunction<chr_size_t>( CHR_CAMERA_HEIGHT )( fiend );
    float radius = gameFunction<chr_size_t>( CHR_CAMERA_WIDTH )( fiend ) / 2.0f;
    pull_back = std::clamp( height / FITTING_HEIGHT, 1.0f, MAX_PULL_BACK );
    fiend_body = { positionOf( actorOf( fiend ) ), height, radius };
    readOthers( fiend );
  }

  // Whether the line from the eye to the point passes through the cylinder before reaching the point.
  bool blocks( const cylinder_t& body, const point_t& eye, const point_t& point )
  {
    float dx = point.x - eye.x;
    float dz = point.z - eye.z;
    float length = dx * dx + dz * dz;
    if (length <= 0.0f)
      return false;
    // Where along the line, seen from above, it comes closest to the cylinder's axis.
    float along = ( ( body.base.x - eye.x ) * dx + ( body.base.z - eye.z ) * dz ) / length;
    if (along <= 0.0f || along >= 1.0f)
      return false;
    float ox = eye.x + dx * along - body.base.x;
    float oz = eye.z + dz * along - body.base.z;
    if (ox * ox + oz * oz > body.radius * body.radius)
      return false;
    float y = eye.y + ( point.y - eye.y ) * along;
    return y <= body.base.y && y >= body.base.y - body.height;
  }

  // The eye turned by the angle around the upright axis through the target.
  point_t turned( const point_t& eye, const point_t& target, float angle )
  {
    float dx = eye.x - target.x;
    float dz = eye.z - target.z;
    float c = std::cos( angle );
    float s = std::sin( angle );
    return { target.x + dx * c - dz * s, eye.y, target.z + dx * s + dz * c };
  }

  // Whether the fiend's whole width is in the widened view, seen from above.
  bool fiendInFrame( const point_t& eye, const point_t& target )
  {
    float fx = target.x - eye.x;
    float fz = target.z - eye.z;
    float length = std::sqrt( fx * fx + fz * fz );
    if (length <= 0.0f)
      return true;
    float vx = fiend_body.base.x - eye.x;
    float vz = fiend_body.base.z - eye.z;
    float depth = ( vx * fx + vz * fz ) / length;
    float side = std::abs( vx * fz - vz * fx ) / length;
    if (depth <= fiend_body.radius)
      return false;
    return side + fiend_body.radius <= depth * VIEW_HALF_WIDTH * pull_back * FRAME_MARGIN;
  }

  struct view_t
  {
    float angle;
    int hidden;
    bool in_frame;
    float cost;
  };

  view_t viewAt( const point_t& eye, const point_t& target, float angle, int steps )
  {
    point_t from = turned( eye, target, angle );
    auto hidden = std::count_if( others.begin(), others.end(),
                                 [ & ]( const point_t& center ) { return blocks( fiend_body, from, center ); } );
    bool in_frame = fiendInFrame( from, target );
    float cost = static_cast<float>( hidden ) * HIDDEN_COST + ( in_frame ? 0.0f : OUT_OF_FRAME_COST ) +
                 static_cast<float>( steps ) * STEP_COST;
    return { angle, static_cast<int>( hidden ), in_frame, cost };
  }

  // The turn that costs least, the smaller and the way it already turns winning ties.
  view_t bestView( const point_t& eye, const point_t& target )
  {
    float way = turn < 0.0f ? -1.0f : 1.0f;
    view_t best = viewAt( eye, target, 0.0f, 0 );
    for (int step = 1; step <= TURN_STEPS; step++)
      for (float sign : { way, -way })
      {
        view_t view = viewAt( eye, target, sign * TURN_STEP * static_cast<float>( step ), step );
        if (view.cost < best.cost)
          best = view;
      }
    return best;
  }

  void decideTurn( const point_t& eye, const point_t& target )
  {
    if (deciding_frames <= 0)
      return;
    view_t best = bestView( eye, target );
    chosen_turn = best.angle;
    if (--deciding_frames > 0)
      return;
    view_t unturned = viewAt( eye, target, 0.0f, 0 );
    logLine( std::format( "camera: turn {:.2f}, hiding {} {}; unturned hiding {} {}", best.angle, best.hidden,
                          best.in_frame ? "in frame" : "out of frame", unturned.hidden,
                          unturned.in_frame ? "in frame" : "out of frame" ) );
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

  // Turns the eye so the fiend hides no one, then widens the view.
  void __cdecl lookAtHook( float* out, const float* eye, const float* target, void* camera, float roll )
  {
    bool battle_view = out == reinterpret_cast<float*>( gameAddress( BATTLE_VIEW_MATRIX ) );
    point_t from{ eye[ 0 ], eye[ 1 ], eye[ 2 ] };
    if (battle_view)
      followGameEye( from );
    if (!battle_view || blend <= 0.0f)
    {
      original_look_at( out, eye, target, camera, roll );
      return;
    }
    point_t to{ target[ 0 ], target[ 1 ], target[ 2 ] };
    decideTurn( from, to );
    turn += ( chosen_turn - turn ) * TURN_EASING;
    point_t eye_turned = turned( from, to, turn * blend );
    std::array<float, 4> moved{ eye_turned.x, eye_turned.y, eye_turned.z, eye[ 3 ] };
    original_look_at( out, moved.data(), target, camera, roll );
    widen( out, zoom() );
  }
}

void installCameraSize()
{
  original_look_at = detour( LOOK_AT, LOOK_AT_START, LOOK_AT_START.size(), &lookAtHook );
  addBattleFrameHandler( &onBattleFrame );
  logLine( "camera size installed" );
}
