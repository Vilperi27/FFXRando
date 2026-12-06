#include "MonsterLoad.hpp"
#include "BattleFrame.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include "MonsterText.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <utility>
#include <vector>

namespace
{
  // The game's file functions, by byte offset in their table.
  constexpr uintptr_t FILE_API = 0x2310c40;
  constexpr size_t FILE_READ = 0x00;
  constexpr size_t FILE_SELECT_FOLDER = 0x10;
  constexpr size_t FILE_SIZE = 0x14;
  constexpr int MONSTER_FOLDER = 0x10;
  // Allocates as the monster loader does: (size, folder, pool, name, -1).
  constexpr uintptr_t ALLOCATE = 0x83f0a0;
  constexpr int MONSTER_POOL = 5;
  constexpr uintptr_t MONSTER_ALLOCATION_NAME = 0xb54920;

  constexpr uintptr_t ACTOR_OF_MONSTER_SLOT = 0x795aa0;
  // Sets the actor's model and motion IDs from its monster ID and returns the monster's file index.
  constexpr uintptr_t MONSTER_FILE_INDEX = 0x79a440;
  constexpr uintptr_t BIND_MONSTER_FILE = 0x783b00;
  // The game's own names: Ch_Dispose frees a model instance, Ch_DataDispose its data unless still in use.
  constexpr uintptr_t DETACH_MODEL = 0x793d90;
  constexpr uintptr_t DISPOSE_MODEL = 0x8266f0;
  constexpr uintptr_t DISPOSE_MODEL_DATA = 0x824f00;
  constexpr uintptr_t QUEUE_RESOURCE = 0x7ad3f0;
  // Releases a motion: (motion id, actor +0x20). Battle end (0x796e00) does this for each actor
  // unless +0x3e is set, then clears +0x38, and frees the file +0x48 from the monster pool.
  constexpr uintptr_t RELEASE_MOTION = 0x836830;
  constexpr size_t ACTOR_MOTION_SLOT = 0x20;
  constexpr size_t ACTOR_MOTION_LOADED = 0x38;
  constexpr size_t ACTOR_KEEPS_DATA = 0x3e;
  constexpr uintptr_t FREE_IN_POOL = 0x83f090;
  // The stats section; the stats builder (0x79b4f0) takes the motion id from its +0x74.
  constexpr size_t ACTOR_STATS_SECTION = 0xf80;
  constexpr size_t STATS_MOTION = 0x74;
  constexpr int MONSTER_SLOTS = 8;
  // Model setup (0x793670) points this at the model data's effect bank unless it is set already;
  // the old one is freed with the old model.
  constexpr size_t ACTOR_EFFECT_BANK = 0x4c;
  // Battle start sets the entrance mode to 3 (bit 2: still to enter); entering sets it to 0.
  constexpr size_t ACTOR_ENTRANCE = 0x43d;
  constexpr uint8_t ENTRANCE_DONE = 0;
  constexpr size_t ACTOR_ABSENT = 0x433;
  // Set by a monster's own script or its entrance; the waiting fiend's would leave the new one flying.
  constexpr size_t ACTOR_FLYING = 0x505;
  // The flying height, and the home height that 0x7ab300(chr) works out from it; the model's y
  // follows the home height each frame. Height mode 1, as chrs start, keeps the home height at 0.
  constexpr size_t ACTOR_FLYING_HEIGHT = 0x538;
  constexpr size_t ACTOR_HEIGHT_MODE = 0x50c;
  constexpr uint8_t ON_THE_GROUND = 1;
  constexpr uint8_t IN_THE_AIR = 0;
  constexpr uintptr_t UPDATE_HOME_HEIGHT = 0x7ab300;
  // The monster file's script: its start and end at +4 and +8; in it the code's length at +0 and
  // its start at +0x30. Its code pushes 1 (PUSHII 0xae) for a call (0xd8) to set a flag.
  constexpr size_t FILE_SCRIPT_START = 0x04;
  constexpr size_t FILE_SCRIPT_END = 0x08;
  constexpr size_t SCRIPT_CODE_LENGTH = 0x00;
  constexpr size_t SCRIPT_CODE_START = 0x30;
  constexpr std::array<uint8_t, 3> CALL_SET_FLOATING{ 0xd8, 0x29, 0x70 };
  // setSelfGravity (0x7009) with 1 turns the actor's gravity flag (+0x34) off through 0x796070.
  constexpr std::array<uint8_t, 3> CALL_SET_NO_GRAVITY{ 0xd8, 0x09, 0x70 };
  constexpr uintptr_t SET_GRAVITY = 0x796070;
  constexpr uint8_t PUSH_INT = 0xae;
  constexpr size_t PUSH_SIZE = 3;

  // Battle start registers each monster's animation section in group 1 (0x797a40), then 0x798390
  // builds animation record 3 from the group; battle end undoes it as below.
  constexpr uintptr_t MONSTER_ANIMATION_GROUP = 0x1134470 + 0x54;
  constexpr int MONSTER_GROUP = 1;
  constexpr int MONSTER_ANIMATION_RECORD = 3;
  constexpr size_t GROUP_COUNT = 0x00;
  constexpr size_t GROUP_BUFFER_A = 0x04;
  constexpr size_t GROUP_SIZE_A = 0x08;
  constexpr size_t GROUP_BUFFER_B = 0x0c;
  constexpr size_t GROUP_SIZE_B = 0x10;
  constexpr size_t GROUP_SECTIONS = 0x14;
  constexpr uintptr_t RELEASE_ANIMATION_RECORD = 0x875ad0;
  constexpr uintptr_t BUILD_ANIMATION_GROUP = 0x798390;
  constexpr uintptr_t FREE = 0x687010;
  // The battle script's actor reset, as for a monster changing form: stats from the file, scale, idle motion.
  constexpr uintptr_t RESET_ACTORS = 0x7a89c0;
  constexpr int NO_WORKER = 0;

  // Texts the battle-start loader copies onto the actor, and their room there.
  struct actor_text_t
  {
    monster_text_t text;
    size_t actor_offset;
    size_t size;
  };
  constexpr std::array<actor_text_t, 3> ACTOR_TEXTS{ {
    { monster_text_t::name, 0x50, 0x40 },
    { monster_text_t::sensor, 0x90, 0x100 },
    { monster_text_t::scan, 0x190, 0x200 },
  } };

  constexpr int RESOURCE_MODEL = 0;
  constexpr int RESOURCE_MOTION = 2;
  constexpr int DONE_NOTHING = 0;
  constexpr int DONE_SET_UP_ACTOR = 3;
  constexpr uint16_t MONSTER_ID_BASE = 0x1000;
  constexpr int FIRST_MONSTER_CHR = 0x14;

  constexpr size_t ACTOR_MODEL_OBJECT = 0x00;
  constexpr size_t ACTOR_MODEL = 0x04;
  constexpr size_t ACTOR_MOTION = 0x08;
  constexpr size_t ACTOR_MONSTER = 0x0e;
  constexpr size_t ACTOR_FILE = 0x48;
  constexpr size_t ACTOR_ANIMATION_SECTION = 0xf78;
  // Bind numbers each monster's animation entry from a counter; a rebind must keep the old number.
  constexpr size_t ACTOR_ANIMATION_ENTRY = 0xdf5;
  constexpr uintptr_t NEXT_ANIMATION_ENTRY = 0x112ca80;

  // The read copies the words from +0xC into its record, which the callback gets.
  struct read_context_t
  {
    std::array<uint32_t, 3> unused;
    int32_t slot;
    std::array<uint32_t, 3> spare;
    // Not copied into the record; read from read_context.
    uint32_t old_model;
    uint32_t old_motion;
    void* old_file;
    int old_file_size;
    uint16_t monster;
  };

  // Animation records, each running players whose channels step through animation scripts. A
  // record's header counts its players by kind; they follow each other from its player base.
  constexpr uintptr_t ANIMATION_RECORDS = 0x1325ba0;
  constexpr uintptr_t ANIMATION_RECORD_SIZE = 0x238;
  // The battle builds records 2 to 4 from its animation groups 0 to 2 (0x798390).
  constexpr int FIRST_BATTLE_RECORD = 2;
  constexpr int BATTLE_RECORDS = 3;
  constexpr size_t RECORD_PLAYERS = 0x0c;
  constexpr size_t RECORD_MIDDLE_PLAYERS = 0x14;
  constexpr size_t RECORD_SMALL_PLAYERS = 0x16;
  constexpr size_t RECORD_LEAST_PLAYERS = 0x18;
  constexpr size_t RECORD_PLAYER_BASE = 0x1c;
  // In 0x86a830's order: the rest, then small, middle and least.
  constexpr size_t LARGE_PLAYER_SIZE = 0xb58;
  constexpr size_t SMALL_PLAYER_SIZE = 0x558;
  constexpr size_t MIDDLE_PLAYER_SIZE = 0x5b8;
  constexpr size_t LEAST_PLAYER_SIZE = 0x2e8;
  // Bit 0x2 of the flags: the player runs.
  constexpr size_t PLAYER_FLAGS = 0x34;
  constexpr uint16_t PLAYER_RUNS = 0x2;
  constexpr size_t PLAYER_CHANNELS = 0x12c;
  constexpr size_t CHANNEL_SIZE = 0x4c;
  constexpr size_t MAX_CHANNELS = 9;
  // The channel's place in its animation script.
  constexpr size_t CHANNEL_SCRIPT = 0x18;

  using int_of_int_t = int( __cdecl* )( int );
  using int_of_two_t = int( __cdecl* )( int, int );
  using free_t = void( __cdecl* )( void*, int );
  using actor_of_t = uint8_t*( __cdecl* )( int );
  using read_done_t = void( __cdecl* )( const read_context_t* );
  using read_t = int( __cdecl* )( int, void*, read_done_t, read_context_t* );
  using allocate_t = void*( __cdecl* )( int, int, int, const char*, int );
  using queue_t = int( __cdecl* )( int, int, int, int, int );

  read_context_t read_context{};
  bool loading = false;
  // The battle ended while the file was read; its callback must not touch the next one.
  bool abandoned = false;
  // Set once the file is bound; the reset waits until setup has made the new model.
  int reset_chr = -1;

  template <typename Function>
  Function fileFunction( size_t offset )
  {
    return *reinterpret_cast<Function*>( gameAddress( FILE_API ) + offset );
  }

  uint8_t* actorOf( int slot )
  {
    return gameFunction<actor_of_t>( ACTOR_OF_MONSTER_SLOT )( slot );
  }

  template <typename Value>
  Value& field( uint8_t* actor, size_t offset )
  {
    return *reinterpret_cast<Value*>( actor + offset );
  }

  std::string describe( uint8_t* actor )
  {
    return std::format( "monster={:#x} model={:#x} motion={:#x} file={:#x}", field<uint16_t>( actor, ACTOR_MONSTER ),
                        field<uint32_t>( actor, ACTOR_MODEL ), field<uint32_t>( actor, ACTOR_MOTION ),
                        field<uint32_t>( actor, ACTOR_FILE ) );
  }

  // Whether the monster's own script calls this with 1, which its init does not do for a called one.
  bool scriptSets( const uint8_t* file, const std::array<uint8_t, 3>& call )
  {
    uint32_t script_start = *reinterpret_cast<const uint32_t*>( file + FILE_SCRIPT_START );
    uint32_t script_end = *reinterpret_cast<const uint32_t*>( file + FILE_SCRIPT_END );
    if (script_end < script_start || script_end - script_start < SCRIPT_CODE_START + 4)
      return false;
    const uint8_t* script = file + script_start;
    uint32_t code_length = *reinterpret_cast<const uint32_t*>( script + SCRIPT_CODE_LENGTH );
    uint32_t code_start = *reinterpret_cast<const uint32_t*>( script + SCRIPT_CODE_START );
    if (code_start > script_end - script_start || code_length > script_end - script_start - code_start)
      return false;
    const uint8_t* code = script + code_start;
    for (size_t i = PUSH_SIZE; i + CALL_SET_FLOATING.size() <= code_length; i++)
    {
      bool calls = std::equal( call.begin(), call.end(), code + i );
      if (calls && code[ i - PUSH_SIZE ] == PUSH_INT && ( code[ i - PUSH_SIZE + 1 ] & 1 ) != 0)
        return true;
    }
    return false;
  }

  // The model step skips an actor that has a model object, so free the old one as a model change does.
  void disposeModel( uint8_t* actor, uint32_t old_model )
  {
    int object = field<int>( actor, ACTOR_MODEL_OBJECT );
    if (object == 0)
      return;
    gameFunction<int_of_int_t>( DETACH_MODEL )( reinterpret_cast<int>( actor ) );
    gameFunction<int_of_int_t>( DISPOSE_MODEL )( object );
    int result = gameFunction<int_of_two_t>( DISPOSE_MODEL_DATA )( static_cast<int>( old_model ), 0 );
    field<int>( actor, ACTOR_MODEL_OBJECT ) = 0;
    logLine( std::format( "load: disposed model {:#x} object {:#x}, data result {}", old_model, object, result ) );
  }

  // Whether another slot uses the file or the motion, whose data may be in the file.
  bool sharedByAnotherSlot( int slot )
  {
    for (int other = 0; other < MONSTER_SLOTS; other++)
    {
      if (other == slot)
        continue;
      uint8_t* actor = actorOf( other );
      if (field<void*>( actor, ACTOR_FILE ) == read_context.old_file ||
          field<uint32_t>( actor, ACTOR_MOTION ) == read_context.old_motion)
        return true;
    }
    return false;
  }

  bool pointsInto( uintptr_t pointer, const void* begin, int size )
  {
    auto first = reinterpret_cast<uintptr_t>( begin );
    return pointer >= first && pointer < first + static_cast<uintptr_t>( size );
  }

  // Whether one of the running player's channels steps through a script in the block.
  bool runsFrom( uint8_t* player, size_t player_size, const void* begin, int size )
  {
    if (( field<uint16_t>( player, PLAYER_FLAGS ) & PLAYER_RUNS ) == 0)
      return false;
    size_t channels = std::min( MAX_CHANNELS, ( player_size - PLAYER_CHANNELS ) / CHANNEL_SIZE );
    for (size_t channel = 0; channel < channels; channel++)
    {
      auto script = field<uintptr_t>( player, PLAYER_CHANNELS + channel * CHANNEL_SIZE + CHANNEL_SCRIPT );
      if (pointsInto( script, begin, size ))
        return true;
    }
    return false;
  }

  // Whether an animation player of the battle still runs a script from the block. The slot's own
  // player carries on from the old monster's script until its next animation.
  bool aPlayerRunsFrom( const void* begin, int size )
  {
    for (int record = FIRST_BATTLE_RECORD; record < FIRST_BATTLE_RECORD + BATTLE_RECORDS; record++)
    {
      auto* header = reinterpret_cast<uint8_t*>( gameAddress( ANIMATION_RECORDS ) + record * ANIMATION_RECORD_SIZE );
      auto* player = field<uint8_t*>( header, RECORD_PLAYER_BASE );
      int middle = field<uint16_t>( header, RECORD_MIDDLE_PLAYERS );
      int small = field<uint16_t>( header, RECORD_SMALL_PLAYERS );
      int least = field<uint16_t>( header, RECORD_LEAST_PLAYERS );
      int large = field<uint16_t>( header, RECORD_PLAYERS ) - middle - small - least;
      if (player == nullptr || large < 0)
        continue;
      const std::array<std::pair<int, size_t>, 4> kinds{ { { large, LARGE_PLAYER_SIZE },
                                                          { small, SMALL_PLAYER_SIZE },
                                                          { middle, MIDDLE_PLAYER_SIZE },
                                                          { least, LEAST_PLAYER_SIZE } } };
      for (const auto& [count, player_size] : kinds)
        for (int i = 0; i < count; i++, player += player_size)
          if (runsFrom( player, player_size, begin, size ))
            return true;
    }
    return false;
  }

  // Old files a player still ran from when they were let go; freed once none does.
  struct held_file_t
  {
    void* file;
    int size;
  };
  std::vector<held_file_t> held_files;

  // Whether the file was freed now rather than held.
  bool freeOrHold( void* file, int size )
  {
    if (aPlayerRunsFrom( file, size ))
    {
      held_files.push_back( { file, size } );
      return false;
    }
    gameFunction<free_t>( FREE_IN_POOL )( file, MONSTER_POOL );
    return true;
  }

  // Each running battle frame; a new battle's records no longer run from them.
  void freeReleasedFiles()
  {
    std::erase_if( held_files, []( const held_file_t& held ) {
      if (aPlayerRunsFrom( held.file, held.size ))
        return false;
      gameFunction<free_t>( FREE_IN_POOL )( held.file, MONSTER_POOL );
      logLine( std::format( "load: freed held file {}", held.file ) );
      return true;
    } );
  }

  // As battle end does for the monster that leaves, unless another slot still uses its data. A kept
  // motion keeps the file too: the motion's animations point into it.
  void releaseOldData( int slot, uint8_t* actor )
  {
    bool shared = sharedByAnotherSlot( slot );
    bool keeps = field<uint8_t>( actor, ACTOR_KEEPS_DATA ) != 0;
    if (read_context.old_motion != 0 && !shared && !keeps)
    {
      gameFunction<int_of_two_t>( RELEASE_MOTION )( static_cast<int>( read_context.old_motion ),
                                                    field<int8_t>( actor, ACTOR_MOTION_SLOT ) );
      field<uint8_t>( actor, ACTOR_MOTION_LOADED ) = 0;
    }
    void* old_file = read_context.old_file;
    bool kept = shared || ( keeps && read_context.old_motion != 0 );
    bool freed = old_file != nullptr && !kept && freeOrHold( old_file, read_context.old_file_size );
    const char* fate = shared ? "shared, kept"
                       : keeps ? "motion kept, file kept"
                       : freed ? "freed"
                               : "held while an animation player runs from it";
    logLine( std::format( "load: released motion {:#x}, file {} ({})", read_context.old_motion, old_file, fate ) );
  }

  // Points the monster's animation registration at the new section and rebuilds the record.
  void rebuildAnimations( int old_section, int new_section )
  {
    auto* group = reinterpret_cast<uint8_t*>( gameAddress( MONSTER_ANIMATION_GROUP ) );
    int count = field<int>( group, GROUP_COUNT );
    int replaced = 0;
    for (int i = 0; i < count; i++)
    {
      int& section = field<int>( group, GROUP_SECTIONS + i * 4 );
      if (section == old_section)
      {
        section = new_section;
        replaced++;
      }
    }
    if (replaced == 0)
    {
      logLine( std::format( "load: section {:#x} not among {} registered", old_section, count ) );
      return;
    }
    gameFunction<int_of_int_t>( RELEASE_ANIMATION_RECORD )( MONSTER_ANIMATION_RECORD );
    auto free_memory = gameFunction<int_of_int_t>( FREE );
    for (size_t buffer : { GROUP_BUFFER_A, GROUP_BUFFER_B })
    {
      int& pointer = field<int>( group, buffer );
      if (pointer != 0)
        free_memory( pointer );
      pointer = 0;
    }
    field<int>( group, GROUP_SIZE_A ) = 0;
    field<int>( group, GROUP_SIZE_B ) = 0;
    gameFunction<int_of_int_t>( BUILD_ANIMATION_GROUP )( MONSTER_GROUP );
    logLine( std::format( "load: rebuilt {} animation sections, replaced {}, sizes {:#x} {:#x}", count, replaced,
                          field<int>( group, GROUP_SIZE_A ), field<int>( group, GROUP_SIZE_B ) ) );
  }

  void copyMonsterTexts( uint8_t* actor, uint16_t number )
  {
    for (const actor_text_t& text : ACTOR_TEXTS)
    {
      const char* source = monsterText( number, text.text );
      if (source == nullptr)
      {
        logLine( std::format( "load: no text table for monster {:#x}", number ) );
        return;
      }
      char* target = reinterpret_cast<char*>( actor + text.actor_offset );
      size_t length = strnlen( source, text.size - 1 );
      memset( target, 0, text.size );
      memcpy( target, source, length );
    }
  }

  // As state 0xE does for each monster once its file is in.
  void __cdecl monsterFileRead( const read_context_t* record )
  {
    if (abandoned)
    {
      logLine( std::format( "load: file for slot {} came in after its battle ended",
                            record->slot ) );
      abandoned = false;
      loading = false;
      return;
    }
    int slot = record->slot;
    uint8_t* actor = actorOf( slot );
    logLine( std::format( "load: file read for slot {}, {}", slot, describe( actor ) ) );
    disposeModel( actor, read_context.old_model );
    field<uint32_t>( actor, ACTOR_EFFECT_BANK ) = 0;
    copyMonsterTexts( actor, read_context.monster );
    int old_section = field<int>( actor, ACTOR_ANIMATION_SECTION );
    int8_t entry = field<int8_t>( actor, ACTOR_ANIMATION_ENTRY );
    gameFunction<int_of_int_t>( BIND_MONSTER_FILE )( slot );
    field<int8_t>( actor, ACTOR_ANIMATION_ENTRY ) = entry;
    ( *reinterpret_cast<int*>( gameAddress( NEXT_ANIMATION_ENTRY ) ) )--;
    rebuildAnimations( old_section, field<int>( actor, ACTOR_ANIMATION_SECTION ) );
    releaseOldData( slot, actor );
    // As the stats builder sets it at battle start; it can differ from the monster's own id.
    const uint8_t* stats = field<const uint8_t*>( actor, ACTOR_STATS_SECTION );
    if (stats != nullptr)
      field<uint32_t>( actor, ACTOR_MOTION ) = *reinterpret_cast<const uint16_t*>( stats + STATS_MOTION );
    else
      logLine( std::format( "load: slot {} has no stats section; motion stays {:#x}", slot,
                            field<uint32_t>( actor, ACTOR_MOTION ) ) );
    // Battle start gives monsters an entrance still to make; setup (0x7839b0) would then mark the
    // new one absent (+0x433), and the turn loop skips absent chrs. A waiting slot never entered.
    field<uint8_t>( actor, ACTOR_ENTRANCE ) = ENTRANCE_DONE;
    field<uint8_t>( actor, ACTOR_ABSENT ) = 0;
    int chr = FIRST_MONSTER_CHR + slot;
    auto queue = gameFunction<queue_t>( QUEUE_RESOURCE );
    queue( RESOURCE_MODEL, chr, chr, static_cast<int>( field<uint32_t>( actor, ACTOR_MODEL ) ), DONE_NOTHING );
    queue( RESOURCE_MOTION, chr, chr, static_cast<int>( field<uint32_t>( actor, ACTOR_MOTION ) ), DONE_SET_UP_ACTOR );
    logLine( std::format( "load: bound and queued, {}", describe( actor ) ) );
    reset_chr = chr;
    loading = false;
  }

  // As the battle-start loader does for one slot, with this module's callback; false if it cannot.
  bool startLoad( int slot, uint16_t monster )
  {
    uint8_t* actor = actorOf( slot );
    logLine( std::format( "load: slot {} before, {}", slot, describe( actor ) ) );
    uint16_t old_monster = field<uint16_t>( actor, ACTOR_MONSTER );
    uint32_t old_model = field<uint32_t>( actor, ACTOR_MODEL );
    uint32_t old_motion = field<uint32_t>( actor, ACTOR_MOTION );
    void* old_file = field<void*>( actor, ACTOR_FILE );
    fileFunction<int_of_int_t>( FILE_SELECT_FOLDER )( MONSTER_FOLDER );
    int old_index = gameFunction<int_of_int_t>( MONSTER_FILE_INDEX )( reinterpret_cast<int>( actor ) );
    int old_file_size = fileFunction<int_of_int_t>( FILE_SIZE )( old_index );
    field<uint16_t>( actor, ACTOR_MONSTER ) = static_cast<uint16_t>( MONSTER_ID_BASE + monster );
    int index = gameFunction<int_of_int_t>( MONSTER_FILE_INDEX )( reinterpret_cast<int>( actor ) );
    int size = fileFunction<int_of_int_t>( FILE_SIZE )( index );
    void* buffer = nullptr;
    if (size > 0)
    {
      const char* name = reinterpret_cast<const char*>( gameAddress( MONSTER_ALLOCATION_NAME ) );
      buffer = gameFunction<allocate_t>( ALLOCATE )( size, MONSTER_FOLDER, MONSTER_POOL, name, -1 );
    }
    if (buffer == nullptr)
    {
      logLine( std::format( "load: cannot load index {:#x} ({:#x} bytes); the slot keeps its fiend",
                            index, size ) );
      field<uint16_t>( actor, ACTOR_MONSTER ) = old_monster;
      field<uint32_t>( actor, ACTOR_MODEL ) = old_model;
      field<uint32_t>( actor, ACTOR_MOTION ) = old_motion;
      return false;
    }
    field<void*>( actor, ACTOR_FILE ) = buffer;
    read_context = {};
    read_context.slot = slot;
    read_context.old_model = old_model;
    read_context.old_motion = old_motion;
    read_context.old_file = old_file;
    read_context.old_file_size = std::max( old_file_size, 0 );
    read_context.monster = monster;
    loading = true;
    fileFunction<read_t>( FILE_READ )( index, buffer, &monsterFileRead, &read_context );
    logLine( std::format( "load: reading index {:#x}, {:#x} bytes, {}", index, size, describe( actor ) ) );
    return true;
  }

  void resetWhenModelReady()
  {
    uint8_t* actor = actorOf( reset_chr - FIRST_MONSTER_CHR );
    if (field<int>( actor, ACTOR_MODEL_OBJECT ) == 0)
      return;
    gameFunction<int_of_two_t>( RESET_ACTORS )( NO_WORKER, 1 << reset_chr );
    // As the monster's own script has it, not as the waiting fiend's left it.
    const uint8_t* file = field<const uint8_t*>( actor, ACTOR_FILE );
    bool floats = scriptSets( file, CALL_SET_FLOATING );
    bool gravity = !scriptSets( file, CALL_SET_NO_GRAVITY );
    logLine( std::format( "load: reset chr {:#x}, {}, {}, gravity {}", reset_chr, describe( actor ),
                          floats ? "floats" : "stands", gravity ) );
    gameFunction<int_of_two_t>( SET_GRAVITY )( reset_chr, gravity ? 1 : 0 );
    field<uint8_t>( actor, ACTOR_FLYING ) = floats ? 1 : 0;
    field<uint8_t>( actor, ACTOR_HEIGHT_MODE ) = floats ? IN_THE_AIR : ON_THE_GROUND;
    field<float>( actor, ACTOR_FLYING_HEIGHT ) = 0.0f;
    gameFunction<int_of_int_t>( UPDATE_HOME_HEIGHT )( reset_chr );
    reset_chr = -1;
  }

  void onBattleFrame( bool running )
  {
    if (!running)
    {
      reset_chr = -1;
      abandoned = abandoned || loading;
      return;
    }
    if (reset_chr >= 0)
      resetWhenModelReady();
    freeReleasedFiles();
  }
}

bool loadMonster( int slot, uint16_t monster )
{
  if (loading || reset_chr >= 0)
    return false;
  return startLoad( slot, monster );
}

void installMonsterLoad()
{
  addBattleFrameHandler( &onBattleFrame );
  logLine( "monster load installed" );
}
