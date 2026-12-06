#include "CallMenu.hpp"
#include "BattleFrame.hpp"
#include "Game.hpp"
#include "Log.hpp"
#include "MonsterLoad.hpp"
#include "MonsterText.hpp"
#include "Patch.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <fstream>
#include <intrin.h>
#include <set>
#include <string>
#include <vector>

namespace
{
  constexpr const char* CALL_LIST_FILE = "data/mods/ffxrando_call.txt";
  // Monsters whose models have fp textures; two in one battle crash the game.
  constexpr const char* FP_TEXTURE_LIST_FILE = "data/mods/ffxrando_fp.txt";
  // The randomizer's submenu category for Call; the game leaves it unused.
  constexpr int CALL_SUBMENU = 0x10;
  // As many entries as the game's longest submenus.
  constexpr size_t MAX_LISTED = 0x20;
  constexpr uint16_t NO_COMMAND = 0xff;
  // The randomizer leaves this much blank room for each name.
  constexpr size_t NAME_SIZE = 0x40;

  // Returns a character's submenu list (command words, NO_COMMAND when empty) and its length.
  constexpr uintptr_t SUBMENU_LIST = 0x785410;
  // push ebp; mov ebp,esp; push ecx; push ebx
  constexpr std::array<uint8_t, 5> SUBMENU_LIST_START{ 0x55, 0x8B, 0xEC, 0x51, 0x53 };
  // The command record, and its strings through the second argument.
  constexpr uintptr_t COMMAND_RECORD = 0x790a90;
  constexpr size_t COMMAND_NAME_FIELD = 0x00;
  // Without this module Call works directly; with it, Call opens the submenu.
  constexpr uint16_t CALL_COMMAND = 0x3130;
  constexpr size_t COMMAND_MENU_FLAGS_FIELD = 0x16;
  constexpr std::array<size_t, 2> COMMAND_SUBMENU_FIELDS{ 0x17, 0x18 };
  constexpr uint8_t MENU_TOP_LEVEL_SUBMENU = 0x11;
  // One capture count byte per arena index.
  constexpr uintptr_t ARENA_CAPTURES = 0x1130c9c;

  struct fiend_call_t
  {
    uint16_t command;
    uint16_t monster;
    uint16_t arena_id;
  };

  // Adds a command to the menus of the chrs a selector picks: (self chr, command, selector, position).
  constexpr uintptr_t ADD_COMMAND = 0x7ac840;
  constexpr int ADD_COMMAND_POSITION = 1;
  // Commands added this way, per actor: a count and up to four words.
  constexpr size_t ACTOR_ADDED_COUNT = 0x6cb;
  constexpr size_t ACTOR_ADDED_COMMANDS = 0x71a;
  constexpr uintptr_t ACTOR_OF_CHR = 0x794020;
  // Tidus to Rikku, as the ally script offers Call.
  constexpr int PARTY_CHARACTERS = 7;
  // The randomizer's waiting allies use the last three formation slots.
  constexpr int FIRST_ALLY_SLOT = 5;
  constexpr int FIRST_MONSTER_CHR = 0x14;
  constexpr uint16_t MONSTER_ID_BASE = 0x1000;
  constexpr uint16_t EMPTY_MONSTER = 0xffff;
  // push ebp; mov ebp,esp; sub esp,0x10
  constexpr std::array<uint8_t, 6> ADD_COMMAND_START{ 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10 };
  using add_command_t = int( __cdecl* )( int, int, int, int );
  add_command_t original_add_command = nullptr;
  constexpr uintptr_t ACTOR_OF_MONSTER_SLOT = 0x795aa0;
  constexpr size_t ACTOR_MONSTER = 0x0e;
  constexpr int MONSTER_SLOTS = 8;
  using actor_of_t = const uint8_t*( __cdecl* )( int );

  using submenu_list_t = uint16_t*( __cdecl* )( int, int, int* );
  using command_record_t = const uint8_t*( __cdecl* )( int, char** );

  // Set a menu window's layout and its callbacks by its category (window +6); unknown categories get
  // neither, and the window divides by a zero column count or calls a null callback.
  constexpr uintptr_t SET_WINDOW_LAYOUT = 0x8a10d0;
  constexpr uintptr_t SET_WINDOW_CALLBACKS = 0x8a0de0;
  // push ebp; mov ebp,esp; push esi; mov esi,[ebp+8]
  constexpr std::array<uint8_t, 7> SET_WINDOW_START{ 0x55, 0x8B, 0xEC, 0x56, 0x8B, 0x75, 0x08 };
  constexpr size_t WINDOW_CATEGORY = 0x06;
  // An ability list, as with Tidus' Skill menu.
  constexpr int16_t CALL_WINDOW_LIKE = 0x4;
  using set_window_t = int( __cdecl* )( uint8_t* );
  set_window_t original_set_window_layout = nullptr;
  set_window_t original_set_window_callbacks = nullptr;

  // What choosing a command leads to: its submenu category, 0xfe or 0xff for target selection, or < 0.
  constexpr uintptr_t COMMAND_CHOSEN = 0x89aca0;
  // push ebp; mov ebp,esp; push ecx; push esi
  constexpr std::array<uint8_t, 5> COMMAND_CHOSEN_START{ 0x55, 0x8B, 0xEC, 0x51, 0x56 };
  // Menu drawing asks too, for each listed command; only the other callers are choices.
  constexpr std::array<uintptr_t, 3> DRAWING_RETURNS{ 0x89ff7d, 0x8a210e, 0x8a670d };
  using command_chosen_t = int( __cdecl* )( int, int );
  command_chosen_t original_command_chosen = nullptr;
  // 2 when a chr may be targeted only by another command (property 0x159): (chr, command).
  constexpr uintptr_t TARGET_BLOCKED = 0x794f20;
  // push ebp; mov ebp,esp; push esi; mov esi,[ebp+8]
  constexpr std::array<uint8_t, 7> TARGET_BLOCKED_START{ 0x55, 0x8B, 0xEC, 0x56, 0x8B, 0x75, 0x08 };
  using target_blocked_t = int( __cdecl* )( int, int );
  target_blocked_t original_target_blocked = nullptr;
  // Battle script function 0x7019: the command that hit the script's chr.
  constexpr uintptr_t USED_COMMAND = 0x7a62d0;
  // push ebp; mov ebp,esp; push dword [ebp+8]
  constexpr std::array<uint8_t, 6> USED_COMMAND_START{ 0x55, 0x8B, 0xEC, 0xFF, 0x75, 0x08 };
  using used_command_t = int( __cdecl* )( int );
  used_command_t original_used_command = nullptr;
  submenu_list_t original_submenu_list = nullptr;
  std::vector<fiend_call_t> fiend_calls;
  std::array<uint16_t, MAX_LISTED> call_list{};
  // The menu may ask every frame; the log notes changes only.
  size_t last_listed = SIZE_MAX;

  std::vector<fiend_call_t> readFiendCalls( const std::filesystem::path& path )
  {
    std::ifstream in( path );
    std::vector<fiend_call_t> calls;
    unsigned command = 0;
    unsigned monster = 0;
    unsigned arena_id = 0;
    while (in >> std::hex >> command >> monster >> arena_id)
      calls.push_back( { static_cast<uint16_t>( command ), static_cast<uint16_t>( monster ), static_cast<uint16_t>( arena_id ) } );
    return calls;
  }

  std::set<uint16_t> fp_texture_monsters;

  std::set<uint16_t> readMonsterList( const std::filesystem::path& path )
  {
    std::ifstream in( path );
    std::set<uint16_t> monsters;
    unsigned monster = 0;
    while (in >> std::hex >> monster)
      monsters.insert( static_cast<uint16_t>( monster ) );
    return monsters;
  }

  bool isCaptured( const fiend_call_t& call )
  {
    return reinterpret_cast<const uint8_t*>( gameAddress( ARENA_CAPTURES ) )[ call.arena_id ] > 0;
  }

  // The randomizer leaves the names blank; the game's monster names are in its own language.
  void writeName( const fiend_call_t& call )
  {
    char* strings = nullptr;
    const uint8_t* record = gameFunction<command_record_t>( COMMAND_RECORD )( call.command, &strings );
    char* name = strings + *reinterpret_cast<const uint16_t*>( record + COMMAND_NAME_FIELD );
    const char* source = monsterText( call.monster, monster_text_t::name );
    if (source == nullptr)
      return;
    size_t length = strnlen( source, NAME_SIZE - 1 );
    memset( name, 0, NAME_SIZE );
    memcpy( name, source, length );
  }

  bool clashesWithFpTextures( uint16_t monster );

  uint16_t* buildCallList()
  {
    call_list.fill( NO_COMMAND );
    size_t listed = 0;
    for (const fiend_call_t& call : fiend_calls)
    {
      if (!isCaptured( call ) || clashesWithFpTextures( call.monster ))
        continue;
      if (listed == call_list.size())
      {
        logLine( std::format( "call menu: more than {} captured fiends, the rest left out", MAX_LISTED ) );
        break;
      }
      writeName( call );
      call_list[ listed++ ] = call.command;
    }
    if (listed != last_listed)
      logLine( std::format( "call menu: listed {} captured fiends", listed ) );
    last_listed = listed;
    return call_list.data();
  }

  bool hasAddedCall( int chr );

  // The game adds a command again when a chr has it; Call is offered by the script and the hook both.
  int __cdecl addCommandHook( int who, int command, int target, int position )
  {
    bool party_chr = target >= 0 && target < PARTY_CHARACTERS;
    if (command == CALL_COMMAND && party_chr && hasAddedCall( target ))
      return 0;
    return original_add_command( who, command, target, position );
  }

  bool anyCaptured()
  {
    for (const fiend_call_t& call : fiend_calls)
      if (isCaptured( call ))
        return true;
    return false;
  }

  constexpr size_t ACTOR_IN_BATTLE = 0xdc8;
  constexpr size_t ACTOR_GETS_TURNS = 0xdd6;
  // Property 0x159; the randomizer marks allies with the Call command.
  constexpr size_t ACTOR_ONLY_TARGETABLE_BY = 0xdde;

  uint8_t* monsterActor( int slot )
  {
    return const_cast<uint8_t*>( gameFunction<actor_of_t>( ACTOR_OF_MONSTER_SLOT )( slot ) );
  }

  // An ally slot whose fiend is still waiting: marked, and turnless until called.
  bool isWaitingAlly( int slot )
  {
    const uint8_t* actor = monsterActor( slot );
    return actor != nullptr && actor[ ACTOR_IN_BATTLE ] != 0 && actor[ ACTOR_GETS_TURNS ] == 0 &&
           *reinterpret_cast<const uint16_t*>( actor + ACTOR_ONLY_TARGETABLE_BY ) == CALL_COMMAND;
  }

  // Current HP in the stats block (+0x540), as Fahrenheit's ChrRam.current_hp has it.
  constexpr size_t ACTOR_CURRENT_HP = 0x6e4;

  // A called fiend still fighting: marked, with turns and HP.
  bool isFightingAlly( int slot )
  {
    const uint8_t* actor = monsterActor( slot );
    // The game has no actors for a battle that is still loading.
    return actor != nullptr && actor[ ACTOR_IN_BATTLE ] != 0 && actor[ ACTOR_GETS_TURNS ] != 0 &&
           *reinterpret_cast<const uint16_t*>( actor + ACTOR_ONLY_TARGETABLE_BY ) == CALL_COMMAND &&
           *reinterpret_cast<const int32_t*>( actor + ACTOR_CURRENT_HP ) > 0;
  }

  bool anyFightingAlly()
  {
    for (int slot = FIRST_ALLY_SLOT; slot < MONSTER_SLOTS; slot++)
      if (isFightingAlly( slot ))
        return true;
    return false;
  }

  int firstWaitingSlot()
  {
    for (int slot = FIRST_ALLY_SLOT; slot < MONSTER_SLOTS; slot++)
      if (isWaitingAlly( slot ))
        return slot;
    return -1;
  }

  // The monster a slot holds, or none for a battle that is still loading.
  uint16_t heldMonster( int slot )
  {
    const uint8_t* actor = monsterActor( slot );
    if (actor == nullptr)
      return EMPTY_MONSTER;
    return *reinterpret_cast<const uint16_t*>( actor + ACTOR_MONSTER );
  }

  // The waiting slot for a fiend: one that holds it already, else the first waiting one, else -1.
  int waitingSlotFor( uint16_t monster )
  {
    for (int slot = FIRST_ALLY_SLOT; slot < MONSTER_SLOTS; slot++)
      if (isWaitingAlly( slot ) && heldMonster( slot ) == MONSTER_ID_BASE + monster)
        return slot;
    return firstWaitingSlot();
  }

  // An fp texture fiend may not join a battle whose other slots hold one; dead monsters' stay loaded.
  bool clashesWithFpTextures( uint16_t monster )
  {
    if (fp_texture_monsters.count( monster ) == 0)
      return false;
    int target = waitingSlotFor( monster );
    for (int slot = 0; slot < MONSTER_SLOTS; slot++)
    {
      uint16_t held = heldMonster( slot );
      bool loaded = held != EMPTY_MONSTER && held >= MONSTER_ID_BASE;
      if (slot != target && loaded && fp_texture_monsters.count( held - MONSTER_ID_BASE ) > 0)
        return true;
    }
    return false;
  }

  // The script leaves a waiting fiend callable only if it is captured itself; the hook makes the
  // chosen slot so, as the script would: targetable (property 0x52) and an event chr (0x50), still
  // hidden. The other waiting slots turn untargetable, so the call cannot land on them.
  constexpr size_t ACTOR_TARGETABLE = 0xdd9;
  constexpr size_t ACTOR_EVENT_CHR = 0xddd;

  void makeAllyCallable( int chosen )
  {
    for (int slot = FIRST_ALLY_SLOT; slot < MONSTER_SLOTS; slot++)
      if (slot != chosen && isWaitingAlly( slot ))
        monsterActor( slot )[ ACTOR_TARGETABLE ] = 0;
    uint8_t* actor = monsterActor( chosen );
    actor[ ACTOR_TARGETABLE ] = 1;
    actor[ ACTOR_EVENT_CHR ] = 1;
  }

  const fiend_call_t* fiendCall( int command )
  {
    for (const fiend_call_t& call : fiend_calls)
      if (call.command == ( command & 0xffff ))
        return &call;
    return nullptr;
  }

  bool call_opens_submenu = false;

  // Without this module Call is a direct command; with it, Call opens the fiend list instead.
  void openCallAsSubmenu()
  {
    if (call_opens_submenu)
      return;
    char* strings = nullptr;
    auto* record = const_cast<uint8_t*>( gameFunction<command_record_t>( COMMAND_RECORD )( CALL_COMMAND, &strings ) );
    record[ COMMAND_MENU_FLAGS_FIELD ] = MENU_TOP_LEVEL_SUBMENU;
    for (size_t field : COMMAND_SUBMENU_FIELDS)
      record[ field ] = static_cast<uint8_t>( CALL_SUBMENU );
    call_opens_submenu = true;
    logLine( "call menu: Call now opens its submenu" );
  }

  // The chosen fiend takes the callable slot; the game then treats its entry as Call, which brings
  // that slot in.
  void chooseFiend( const fiend_call_t& call )
  {
    int slot = waitingSlotFor( call.monster );
    if (slot < 0)
    {
      logLine( std::format( "call menu: chose fiend {:#x}, but no ally is waiting", call.monster ) );
      return;
    }
    makeAllyCallable( slot );
    uint16_t waiting = heldMonster( slot );
    bool loads = waiting == MONSTER_ID_BASE + call.monster || loadMonster( slot, call.monster );
    logLine( std::format( "call menu: chose fiend {:#x} for slot {} holding {:#x}{}", call.monster, slot, waiting,
                          loads ? "" : ", but cannot load it now" ) );
  }

  // A fiend's entry counts as Call wherever the game or the ally script checks for Call.
  int asCall( int command )
  {
    return fiendCall( command ) != nullptr ? CALL_COMMAND : command;
  }

  int __cdecl targetBlockedHook( int chr, int command )
  {
    return original_target_blocked( chr, asCall( command ) );
  }

  int __cdecl usedCommandHook( int worker )
  {
    return asCall( original_used_command( worker ) );
  }

  bool isDrawing( uintptr_t return_address )
  {
    uintptr_t caller = disassembledAddress( return_address );
    return std::find( DRAWING_RETURNS.begin(), DRAWING_RETURNS.end(), caller ) != DRAWING_RETURNS.end();
  }

  int __cdecl commandChosenHook( int chr, int command )
  {
    int result = original_command_chosen( chr, command );
    uintptr_t return_address = reinterpret_cast<uintptr_t>( _ReturnAddress() );
    const fiend_call_t* call = fiendCall( command );
    if (call == nullptr || isDrawing( return_address ))
      return result;
    logLine( std::format( "call menu: chr {:#x} chose {:#x} from {:x}, result {:#x}", chr, command,
                          disassembledAddress( return_address ), result ) );
    chooseFiend( *call );
    return result;
  }

  bool hasAddedCall( int chr )
  {
    const uint8_t* actor = gameFunction<actor_of_t>( ACTOR_OF_CHR )( chr );
    const auto* commands = reinterpret_cast<const uint16_t*>( actor + ACTOR_ADDED_COMMANDS );
    for (uint8_t i = 0; i < actor[ ACTOR_ADDED_COUNT ]; i++)
      if (commands[ i ] == CALL_COMMAND)
        return true;
    return false;
  }

  // The ally script offers Call while a captured fiend waits and none fights; with the submenu any
  // waiting slot and any capture will do. One fiend fights at a time.
  void offerCall()
  {
    int ally = firstWaitingSlot();
    if (ally < 0 || !anyCaptured() || anyFightingAlly())
      return;
    for (int chr = 0; chr < PARTY_CHARACTERS; chr++)
      if (!hasAddedCall( chr ))
      {
        original_add_command( FIRST_MONSTER_CHR + ally, CALL_COMMAND, chr, ADD_COMMAND_POSITION );
        logLine( std::format( "call menu: offered Call to chr {}, waiting slot {}", chr, ally ) );
      }
  }

  // Waiting slots, and whether a fiend fights, in one number that changes on each call and death.
  int allyState()
  {
    int state = anyFightingAlly() ? MONSTER_SLOTS : 0;
    for (int slot = FIRST_ALLY_SLOT; slot < MONSTER_SLOTS; slot++)
      if (isWaitingAlly( slot ))
        state++;
    return state;
  }

  // Offers Call at battle start and whenever the allies change: the script takes it away on a call.
  int last_ally_state = -1;

  // A chr's HP as battle scripts read it (property 0), and their property setter:
  // (self chr, property, target chr, value).
  constexpr uintptr_t CHR_HP = 0x79add0;
  constexpr uintptr_t SET_CHR_PROPERTY = 0x7b4b70;
  constexpr int PROPERTY_HP = 0;
  using chr_hp_t = int( __cdecl* )( int );
  using set_chr_property_t = int( __cdecl* )( int, int, int, int );
  // Set on a monster that ran away (property 0xad); it keeps its HP.
  constexpr size_t ACTOR_ESCAPED = 0xdcd;
  // Which monster slots had run away by the last frame.
  std::array<bool, MONSTER_SLOTS> escaped{};

  bool isMarkedAlly( const uint8_t* actor )
  {
    return *reinterpret_cast<const uint16_t*>( actor + ACTOR_ONLY_TARGETABLE_BY ) == CALL_COMMAND;
  }

  bool isAlive( int slot )
  {
    return gameFunction<chr_hp_t>( CHR_HP )( FIRST_MONSTER_CHR + slot ) > 0;
  }

  bool anyEnemyLeft()
  {
    for (int slot = 0; slot < MONSTER_SLOTS; slot++)
    {
      const uint8_t* actor = monsterActor( slot );
      bool enemy = actor != nullptr && !isMarkedAlly( actor ) && actor[ ACTOR_ESCAPED ] == 0;
      if (enemy && isAlive( slot ))
        return true;
    }
    return false;
  }

  // The last enemy's death sends the allies away. A last enemy that runs away dies not, so its
  // escape sends them as that death would have.
  void sendAlliesAwayAfterLastEscape()
  {
    bool newly_escaped = false;
    for (int slot = 0; slot < MONSTER_SLOTS; slot++)
    {
      const uint8_t* actor = monsterActor( slot );
      bool now = actor != nullptr && !isMarkedAlly( actor ) && actor[ ACTOR_ESCAPED ] != 0;
      newly_escaped = newly_escaped || ( now && !escaped[ slot ] );
      escaped[ slot ] = now;
    }
    if (!newly_escaped || anyEnemyLeft())
      return;
    for (int slot = FIRST_ALLY_SLOT; slot < MONSTER_SLOTS; slot++)
    {
      const uint8_t* actor = monsterActor( slot );
      if (actor == nullptr || !isMarkedAlly( actor ) || !isAlive( slot ))
        continue;
      int chr = FIRST_MONSTER_CHR + slot;
      logLine( std::format( "call menu: the last enemy ran away; ally chr {:#x} leaves", chr ) );
      gameFunction<set_chr_property_t>( SET_CHR_PROPERTY )( chr, PROPERTY_HP, chr, 0 );
    }
  }

  void onBattleFrame( bool running )
  {
    if (!running)
    {
      last_ally_state = -1;
      escaped = {};
      return;
    }
    sendAlliesAwayAfterLastEscape();
    int state = allyState();
    if (state != last_ally_state)
      offerCall();
    last_ally_state = state;
  }

  // The Call window is set up as an ability list; its entries still come from submenuListHook.
  int setCallWindowLike( set_window_t original, uint8_t* window )
  {
    auto* category = reinterpret_cast<int16_t*>( window + WINDOW_CATEGORY );
    if (*category != CALL_SUBMENU)
      return original( window );
    *category = CALL_WINDOW_LIKE;
    int result = original( window );
    *category = CALL_SUBMENU;
    return result;
  }

  int __cdecl setWindowLayoutHook( uint8_t* window )
  {
    return setCallWindowLike( original_set_window_layout, window );
  }

  int __cdecl setWindowCallbacksHook( uint8_t* window )
  {
    return setCallWindowLike( original_set_window_callbacks, window );
  }

  uint16_t* __cdecl submenuListHook( int chr, int category, int* count )
  {
    openCallAsSubmenu();
    if (( category & 0xff ) != CALL_SUBMENU)
      return original_submenu_list( chr, category, count );
    if (count != nullptr)
      *count = static_cast<int>( call_list.size() );
    return buildCallList();
  }
}

int fightingAllyChr()
{
  for (int slot = FIRST_ALLY_SLOT; slot < MONSTER_SLOTS; slot++)
    if (isFightingAlly( slot ))
      return FIRST_MONSTER_CHR + slot;
  return -1;
}

void installCallMenu( const std::filesystem::path& game_folder )
{
  std::filesystem::path path = game_folder / CALL_LIST_FILE;
  fiend_calls = readFiendCalls( path );
  fp_texture_monsters = readMonsterList( game_folder / FP_TEXTURE_LIST_FILE );
  if (fiend_calls.empty())
  {
    logLine( std::format( "call menu off: no fiend calls in {}", path.string() ) );
    return;
  }
  original_add_command = detour( ADD_COMMAND, ADD_COMMAND_START, ADD_COMMAND_START.size(), &addCommandHook );
  original_target_blocked =
    detour( TARGET_BLOCKED, TARGET_BLOCKED_START, TARGET_BLOCKED_START.size(), &targetBlockedHook );
  original_used_command =
    detour( USED_COMMAND, USED_COMMAND_START, USED_COMMAND_START.size(), &usedCommandHook );
  original_set_window_layout =
    detour( SET_WINDOW_LAYOUT, SET_WINDOW_START, SET_WINDOW_START.size(), &setWindowLayoutHook );
  original_set_window_callbacks =
    detour( SET_WINDOW_CALLBACKS, SET_WINDOW_START, SET_WINDOW_START.size(), &setWindowCallbacksHook );
  original_command_chosen =
    detour( COMMAND_CHOSEN, COMMAND_CHOSEN_START, COMMAND_CHOSEN_START.size(), &commandChosenHook );
  // Last: it turns Call into a submenu, which needs the window hooks above to be in.
  original_submenu_list =
    detour( SUBMENU_LIST, SUBMENU_LIST_START, SUBMENU_LIST_START.size(), &submenuListHook );
  addBattleFrameHandler( &onBattleFrame );
  logLine( std::format( "call menu installed: {} fiend calls, {} fp texture monsters", fiend_calls.size(),
                        fp_texture_monsters.size() ) );
}
