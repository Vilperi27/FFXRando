#include "Randomizer.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>

// Enemy summons. Some enemies become summoners; battles with one get an aeon waiting hidden and
// turnless in formation slot 7, or the three Magus Sisters in slots 5 to 7. A summoner's turn may call it: the aeon then appears, hides every
// other enemy, and brings the living ones back when it dies. A summoner that dies first takes the
// waiting aeon with it, so the battle can end.
//
// Every change is code appended to the monster's script. Summoners run their own turn and death
// handlers afterwards; aeons behave as before in their own battles.
//
// Necromancy: in random battles three fiends, picked when randomizing, wait hidden in the last
// formation slots. Each one the player has captured for the Monster Arena can be called with Call;
// it then stands beside the party, faces the enemies and attacks them with its own moves. The last
// enemy to die takes the allies along, so the battle can end. Any kill of a fiend captures it.
// With both on, a battle whose enemy can summon gets the summon instead of allies.

namespace
{
  constexpr uint16_t SUMMONER_CHANCE_PERCENT = 30;
  constexpr uint16_t SUMMON_CHANCE_PERCENT = 50;
  constexpr uint16_t OVERDRIVE_CHANCE_PERCENT = 15;
  constexpr uint16_t SKILL_CHANCE_PERCENT = 40;
  // A summon has this many times the HP of the enemies it replaces, plus the base.
  constexpr uint16_t SUMMON_HP_FACTOR = 2;
  constexpr uint16_t SUMMON_HP_BASE = 500;
  // A summon is as strong as the strongest enemy it replaces, within these limits.
  constexpr uint16_t MIN_SUMMON_STRENGTH = 18;
  constexpr uint16_t MAX_SUMMON_STRENGTH = 50;
  constexpr size_t AEON_FORMATION_SLOT = 7;
  constexpr uint16_t EMPTY_FORMATION_SLOT = 0xFFFF - 0x1000;

  // Aeon monster files that stand in battle normally, without a hidden-until-entrance appearance.
  // Most play their own exit when they die; Valefor has none, so it takes the fiend death.
  constexpr uint16_t KEEP_DEATH_ANIMATION = 0xFFFF;
  constexpr uint16_t DEATH_ANIMATION_FIEND = 0x03;
  // Whoever performs a summon command stands in the middle of its circle, so the aeon performs it.
  // Each aeon keeps its usual behaviour in its own battles, told apart by the battle ID the game
  // reports: (map index << 16) | battle number, as in kino04_40 = 0xE0 << 16 | 40.
  struct own_battle_t
  {
    const char* name;
    uint16_t map;
    uint16_t number;
  };
  constexpr own_battle_t NO_BATTLE{ nullptr, 0, 0 };
  // Skills and overdrives are the final battle's versions, made to be used on the party.
  struct aeon_t
  {
    uint16_t monster;
    uint16_t character;
    uint16_t summon;
    uint16_t attack;
    uint16_t skill;
    uint16_t overdrive;
    uint16_t strength_percent;
    uint16_t overdrive_strength_percent;
    uint16_t death_animation;
    std::array<own_battle_t, 2> own_battles;
  };
  // Valefor's is Energy Blast, because Energy Ray crashes underwater battles without Yuna.
  // Yojimbo's overdrive is the party-wide Wakizashi, because Zanmato always deals 10000.
  // Anima is weaker during its overdrive because Oblivion hits 16 times with its strength.
  constexpr std::array<aeon_t, 7> AEONS{ {
    { MON_VALFOR_02, 8, 0x408B, 0x30CB, 0x60D3, 0x60D4, 100, 100, DEATH_ANIMATION_FIEND, { { NO_BATTLE, NO_BATTLE } } },
    { MON_IFRIT_02, 9, 0x408C, 0x30CF, 0x60D6, 0x60D7, 100, 100, KEEP_DEATH_ANIMATION, { { { "kino04_40", 0xE0, 40 }, NO_BATTLE } } },
    { MON_IXION_01, 10, 0x408E, 0x30D2, 0x60D8, 0x60D9, 100, 100, KEEP_DEATH_ANIMATION, { { { "genk00_40", 0xF5, 40 }, { "lmyt01_02", 0x1BE, 2 } } } },
    { MON_SHIVA_01, 11, 0x408D, 0x30D5, 0x60DA, 0x60DB, 100, 100, KEEP_DEATH_ANIMATION, { { { "lmyt01_03", 0x1BE, 3 }, { "nagi00_40", 0x1A9, 40 } } } },
    { MON_BAHAMUT_01, 12, 0x408F, 0x30D8, 0x60DC, 0x60DD, 100, 100, KEEP_DEATH_ANIMATION, { { { "bvyt09_12", 0x1A3, 12 }, { "lmyt01_04", 0x1BE, 4 } } } },
    { MON_ANIMA_01, 13, 0x4091, 0x30DB, 0x60DE, 0x60DF, 100, 70, KEEP_DEATH_ANIMATION, { { { "lmyt01_06", 0x1BE, 6 }, NO_BATTLE } } },
    { MON_BODYGUARD_01, 14, 0x4090, 0x60E0, 0x60E1, 0x30E1, 100, 100, KEEP_DEATH_ANIMATION, { { { "lmyt01_05", 0x1BE, 5 }, { "nagi05_10", 0x1AE, 10 } } } },
  } };

  // Mindy, Sandy and Cindy, in the order of their own battle. Weaker each, because all three act.
  constexpr uint16_t NO_COMMAND = 0;
  constexpr std::array<aeon_t, 3> MAGUS_SISTERS{ {
    { MON_RAG_01, 17, NO_COMMAND, 0x30E8, 0x60E5, NO_COMMAND, 67, 67, DEATH_ANIMATION_FIEND, { { { "lmyt01_07", 0x1BE, 7 }, NO_BATTLE } } },
    { MON_DOG_03, 16, NO_COMMAND, 0x30E6, 0x40DA, NO_COMMAND, 67, 67, DEATH_ANIMATION_FIEND, { { { "lmyt01_07", 0x1BE, 7 }, NO_BATTLE } } },
    { MON_MAG_06, 15, 0x4092, 0x30E4, 0x40DB, 0x60E6, 67, 67, DEATH_ANIMATION_FIEND, { { { "lmyt01_07", 0x1BE, 7 }, NO_BATTLE } } },
  } };

  // Overdrives with no effect for underwater battles, where the game would crash, and their land effect.
  constexpr std::array<std::pair<uint16_t, uint16_t>, 2> LAND_OVERDRIVE_EFFECTS{ { { 0x60DF, 154 }, { 0x60E6, 515 } } };

  // Allies wait in the last formation slots, which no random encounter uses.
  constexpr size_t ALLY_SLOT_COUNT = 3;
  constexpr size_t ALLY_FIRST_SLOT = AEON_FORMATION_SLOT + 1 - ALLY_SLOT_COUNT;
  constexpr uint16_t ALLY_TARGET_CHANCE_PERCENT = 50;
  constexpr int16_t ALLY_FACING_OFFSET = -90;
  // Call is a copy of Move, which the Spectral Keeper's Circles react to, in the first spare
  // command record ("Extra 24"); the other spare records give up their text for its name and help.
  constexpr uint16_t MOVE_COMMAND = 0x3103;
  constexpr uint16_t ALLY_CALL_COMMAND = 0x3130;
  constexpr uint16_t LAST_SPARE_COMMAND = 0x313F;
  // With ffxrando-hook.dll, Call opens a submenu with a "Call <fiend>" command for each captured
  // fiend. Those come after the game's commands, with blank names that the hook writes in the game's
  // language; the hook lists them and treats them as Call. ffxrando_call.txt tells it which is which.
  constexpr uint16_t FIRST_FIEND_CALL_COMMAND = 0x3140;
  constexpr size_t FIEND_CALL_NAME_SIZE = 0x40;
  const std::string FIEND_CALL_LIST_FILE = "ffxrando_call.txt";
  // The fp texture monsters, so that the hook calls none into a battle that has one already.
  const std::string FP_TEXTURE_LIST_FILE = "ffxrando_fp.txt";
  // Tidus to Rikku; Tros adds and removes its commands by these indices.
  constexpr uint16_t PARTY_CHARACTER_COUNT = 7;

  // Aeons that appear together. They fill the last formation slots; the last one leads.
  using summon_t = std::vector<const aeon_t*>;

  std::vector<summon_t> allSummons()
  {
    std::vector<summon_t> summons;
    for (const aeon_t& aeon : AEONS)
      summons.push_back( { &aeon } );
    summons.push_back( { &MAGUS_SISTERS[ 0 ], &MAGUS_SISTERS[ 1 ], &MAGUS_SISTERS[ 2 ] } );
    return summons;
  }

  constexpr uint16_t BTL_CHR_SELF = 0xFFF3;
  constexpr uint16_t BTL_CHR_FIRST_MONSTER = 0x14;
  constexpr uint16_t AEON_BTL_CHR = BTL_CHR_FIRST_MONSTER + AEON_FORMATION_SLOT;
  // Enemies come before the first ally; the allies run to the last slot.
  constexpr uint16_t ALLY_FIRST_BTL_CHR = BTL_CHR_FIRST_MONSTER + ALLY_FIRST_SLOT;

  constexpr uint16_t FUNC_GET_RANDOM = 0x00A9;
  constexpr uint16_t FUNC_CURRENT_BATTLE = 0x7024;
  constexpr uint16_t FUNC_READ_PROPERTY = 0x700F;
  constexpr uint16_t FUNC_WRITE_PROPERTY = 0x7018;
  constexpr uint16_t FUNC_SET_NAME_TO_CHARACTER = 0x7091;
  constexpr uint16_t FUNC_SET_SUMMONER = 0x70D5;
  constexpr uint16_t FUNC_SET_COMMAND_EFFECTS = 0x7104;
  // Both in degrees.
  constexpr uint16_t FUNC_SET_FACING_ANGLE = 0x7032;
  constexpr uint16_t FUNC_GET_FACING_ANGLE = 0x70BE;
  constexpr uint16_t BTL_CHR_PARTY_FIRST = 0xFFFA;
  // Monster Arena captures by arena index, from the save data.
  constexpr uint16_t FUNC_GET_ARENA_CAPTURES = 0x01AC;
  constexpr uint16_t FUNC_INCREMENT_ARENA_CAPTURES = 0x01AD;
  // The Arena holds at most this many of each fiend.
  constexpr uint16_t MAX_ARENA_CAPTURES = 10;
  // Set when a Capture weapon took the kill, which the game counts itself.
  constexpr uint16_t PROP_WAS_CAPTURED = 0x156;
  constexpr uint16_t FUNC_ADD_COMMAND = 0x7037;
  constexpr uint16_t FUNC_REMOVE_COMMAND = 0x7038;
  // The command that hit this actor.
  constexpr uint16_t FUNC_USED_COMMAND = 0x7019;
  constexpr uint16_t PROP_ONLY_TARGETABLE_BY = 0x159;
  // Set on the Spectral Keeper's Circles, which only Move can target.
  constexpr uint16_t PROP_EVENT_CHR = 0x50;
  // Drop chances for both items and gear, normal and overkill AP, and gil. Sinspawn Gui clears
  // the same ones on itself.
  constexpr std::array<uint16_t, 6> REWARDS{ 0x8A, 0x8B, 0x8C, 0x12B, 0x12C, 0x12D };
  constexpr uint16_t PROP_HP = 0x00;
  constexpr uint16_t PROP_MAX_HP = 0x02;
  constexpr uint16_t PROP_STRENGTH = 0x09;
  constexpr uint16_t PROP_DEFENSE = 0x0A;
  constexpr uint16_t PROP_MAGIC = 0x0B;
  constexpr uint16_t PROP_MAGIC_DEFENSE = 0x0C;
  constexpr uint16_t PROP_AGILITY = 0x0D;
  constexpr uint16_t PROP_EVASION = 0x0F;
  constexpr uint16_t PROP_OVERKILL_THRESHOLD = 0x10C;
  constexpr uint16_t PROP_DEATH_ANIMATION = 0x4F;
  constexpr uint16_t PROP_GETS_TURNS = 0x51;
  constexpr uint16_t PROP_TARGETABLE = 0x52;
  constexpr uint16_t PROP_VISIBLE_ON_CTB = 0x53;
  constexpr uint16_t PROP_VISIBLE = 0x54;
  constexpr uint16_t PROP_SHOW_OVERDRIVE_BAR = 0x89;
  // isOnFrontline: cleared when a chr leaves the battle, also by running away with its HP.
  constexpr uint16_t PROP_IN_BATTLE = 0x15;
  constexpr uint16_t PROP_SHOWN = 0xAE;
  constexpr uint16_t PROP_TURN_DELAY = 0xE8;
  // Hiding an enemy stops its turns and removes it from targeting, the turn order and view.
  // The waiting aeon is hidden the same way; its GetsTurns doubles as "summoned".
  constexpr std::array<uint16_t, 4> PRESENCE{ PROP_GETS_TURNS, PROP_TARGETABLE, PROP_VISIBLE_ON_CTB, PROP_VISIBLE };
  // Seymour's Anima sets both visibility flags when it appears.
  constexpr std::array<uint16_t, 4> AEON_SHOWN{ PROP_TARGETABLE, PROP_VISIBLE_ON_CTB, PROP_VISIBLE, PROP_SHOWN };
  constexpr uint16_t FIND_SELECTOR_PROPERTY = 0x04;

  // Every summoned aeon shares these stats of Belgemine's Ifrit, set by script because its file also
  // serves its own battles.
  constexpr std::array<std::pair<uint16_t, uint16_t>, 5> SUMMONED_AEON_STATS{ {
    { PROP_OVERKILL_THRESHOLD, 560 }, { PROP_DEFENSE, 0 }, { PROP_MAGIC_DEFENSE, 0 },
    { PROP_AGILITY, 13 }, { PROP_EVASION, 0 },
  } };

  constexpr uint8_t OPCODE_EQ = 0x06;
  constexpr uint8_t OPCODE_GT = 0x0A;
  constexpr uint8_t OPCODE_LT = 0x0B;
  constexpr uint8_t OPCODE_SHIFT_LEFT = 0x12;
  constexpr uint8_t OPCODE_ADD = 0x14;
  constexpr uint8_t OPCODE_MULTIPLY = 0x16;
  constexpr uint8_t OPCODE_DIVIDE = 0x17;
  constexpr uint8_t OPCODE_MOD = 0x18;
  constexpr uint8_t OPCODE_RET = 0x3C;
  constexpr uint8_t OPCODE_JMP = 0xB0;
  // Pops a condition and jumps whatever it is.
  constexpr uint8_t OPCODE_POP_AND_JMP = 0xD5;
  constexpr uint8_t OPCODE_JMP_IF_TRUE = 0xD6;
  constexpr uint8_t OPCODE_JMP_IF_FALSE = 0xD7;

  // Battle areas in an encounter file's chunk 3; enemies take the area's positions in slot order.
  constexpr size_t ENCOUNTER_AREAS_CHUNK = 3;
  constexpr size_t BATTLE_AREA_HEADER_LENGTH = 0x60;
  constexpr size_t AREA_COUNT_OFFSET = 0x01;
  constexpr size_t AREA_PARTY_POSITION_COUNT_OFFSET = 0x04;
  constexpr size_t AREA_MONSTER_POSITION_COUNT_OFFSET = 0x06;
  constexpr size_t AREA_PARTY_POSITIONS_POINTER = 0x10;
  constexpr size_t AREA_MONSTER_POSITIONS_POINTER = 0x20;
  constexpr size_t AREA_MONSTER_SWITCH_POSITIONS_POINTER = 0x24;
  constexpr size_t POSITION_LENGTH = 0x10;
  // As far apart as the Magus Sisters stand in their own battle.
  constexpr float SUMMON_SPACING = 21.0f;

  // Where an encounter file points to its formation chunk, and the monster IDs inside it.
  constexpr size_t FORMATION_CHUNK_OFFSET = 0x0C;
  constexpr size_t FORMATION_MONSTERS_OFFSET = 0x0C;
  constexpr uint16_t FORMATION_ID_BASE = 0x1000;

  // Emits AI bytecode at a code-relative address. Jumped-to labels get jump table indices from
  // first_jump on; labels can also name existing code by address.
  class script_assembler_t
  {
  public:
    script_assembler_t( uint32_t base, uint16_t first_jump ) : base_( base ), first_jump_( first_jump ) {}

    uint32_t address() const { return static_cast< uint32_t >( base_ + code_.size() ); }
    const std::vector<char>& code() const { return code_; }

    void op( uint8_t opcode ) { code_.push_back( static_cast< char >( opcode ) ); }
    void op( uint8_t opcode, uint16_t operand )
    {
      op( opcode );
      code_.push_back( static_cast< char >( operand & 0xFF ) );
      code_.push_back( static_cast< char >( operand >> 8 ) );
    }
    void raw( const std::vector<char>& bytes ) { code_.insert( code_.end(), bytes.begin(), bytes.end() ); }
    void pushInt( uint16_t value ) { op( OPCODE_PUSHII, value ); }
    void call( uint16_t function, bool keep_result ) { op( keep_result ? OPCODE_CALL : OPCODE_CALLPOPA, function ); }
    void ret() { op( OPCODE_RET ); }
    void branch( uint8_t opcode, const std::string& label ) { op( opcode, indexOf( label ) ); }
    void jump( const std::string& label ) { branch( OPCODE_JMP, label ); }
    void jumpIfFalse( const std::string& label ) { branch( OPCODE_JMP_IF_FALSE, label ); }
    void jumpIfTrue( const std::string& label ) { branch( OPCODE_JMP_IF_TRUE, label ); }
    void label( const std::string& name ) { label_addresses_[ name ] = address(); }
    void labelAt( const std::string& name, uint32_t address ) { label_addresses_[ name ] = address; }

    void readProperty( uint16_t chr, uint16_t property )
    {
      pushInt( chr );
      pushInt( property );
      call( FUNC_READ_PROPERTY, true );
    }

    void writeProperty( uint16_t chr, uint16_t property, uint16_t value )
    {
      pushInt( chr );
      pushInt( property );
      pushInt( value );
      call( FUNC_WRITE_PROPERTY, false );
    }

    // Jumps to label unless chr.property <compare> value holds.
    void jumpUnless( uint16_t chr, uint16_t property, uint8_t compare, uint16_t value, const std::string& label )
    {
      readProperty( chr, property );
      pushInt( value );
      op( compare );
      jumpIfFalse( label );
    }

    // Jumps to label unless a roll succeeds.
    void jumpUnlessChance( uint16_t percent, const std::string& label )
    {
      call( FUNC_GET_RANDOM, true );
      pushInt( 100 );
      op( OPCODE_MOD );
      pushInt( percent );
      op( OPCODE_LT );
      jumpIfFalse( label );
    }

    void performCommand( uint16_t target, uint16_t command )
    {
      pushInt( target );
      pushInt( command );
      call( FUNC_PERFORM_COMMAND, false );
    }

    // Addresses of the new jump table entries, in index order from first_jump.
    std::vector<uint32_t> newJumps() const
    {
      std::vector<uint32_t> jumps( label_indices_.size() );
      for (const auto& [name, index] : label_indices_)
      {
        auto found = label_addresses_.find( name );
        if (found == label_addresses_.end())
          throw std::runtime_error( "script label " + name + " was never placed" );
        jumps[ index - first_jump_ ] = found->second;
      }
      return jumps;
    }

  private:
    uint16_t indexOf( const std::string& label )
    {
      auto found = label_indices_.find( label );
      if (found != label_indices_.end())
        return found->second;
      uint16_t index = static_cast< uint16_t >( first_jump_ + label_indices_.size() );
      label_indices_[ label ] = index;
      return index;
    }

    uint32_t base_;
    uint16_t first_jump_;
    std::vector<char> code_;
    std::map<std::string, uint16_t> label_indices_;
    std::map<std::string, uint32_t> label_addresses_;
  };

  // The AI worker's turn and death functions, each run by no other handler tag.
  struct handlers_t
  {
    ai_worker_t ai;
    uint16_t on_turn;
    uint16_t on_death;
  };

  handlers_t findHandlers( const enemy_data_t& monster )
  {
    handlers_t handlers{};
    if (!monster.aiWorker( handlers.ai ) || handlers.ai.tag_functions.size() <= TAG_ON_DEATH)
      throw std::runtime_error( "monster " + monster.monster_id + " has no battle AI handlers" );
    handlers.on_turn = handlers.ai.tag_functions[ TAG_ON_TURN ];
    handlers.on_death = handlers.ai.tag_functions[ TAG_ON_DEATH ];
    const std::vector<uint16_t>& tags = handlers.ai.tag_functions;
    for (uint16_t function : { handlers.on_turn, handlers.on_death })
      if (function == NO_FUNCTION || std::count( tags.begin(), tags.end(), function ) != 1)
        throw std::runtime_error( "monster " + monster.monster_id + " lacks separate turn and death handlers" );
    return handlers;
  }

  script_assembler_t extensionAssembler( const enemy_data_t& monster, const handlers_t& handlers )
  {
    script_worker_t worker = monster.scriptWorkers().at( handlers.ai.worker );
    return script_assembler_t( monster.scriptExtensionAddress(), worker.jump_count );
  }

  script_extension_t finish( const script_assembler_t& a, const handlers_t& handlers,
                             std::vector<std::pair<size_t, uint32_t>> entries )
  {
    return script_extension_t{ handlers.ai.worker, a.code(), a.newJumps(), std::move( entries ) };
  }

  // Pushes whether the current battle is this one.
  void emitIsBattleId( script_assembler_t& a, uint32_t battle_id )
  {
    a.call( FUNC_CURRENT_BATTLE, true );
    a.pushInt( static_cast< uint16_t >( battle_id >> 16 ) );
    a.pushInt( 16 );
    a.op( OPCODE_SHIFT_LEFT );
    a.pushInt( static_cast< uint16_t >( battle_id & 0xFFFF ) );
    a.op( OPCODE_ADD );
    a.op( OPCODE_EQ );
  }

  void emitIsBattle( script_assembler_t& a, const own_battle_t& battle )
  {
    emitIsBattleId( a, static_cast< uint32_t >( battle.map ) << 16 | battle.number );
  }

  // In its own battles the aeon runs its usual handler, told apart by battle ID as vanilla does.
  void emitJumpIfOwnBattle( script_assembler_t& a, const aeon_t& config, const std::string& label )
  {
    for (const own_battle_t& battle : config.own_battles)
    {
      if (battle.name == nullptr)
        continue;
      emitIsBattle( a, battle );
      a.jumpIfTrue( label );
    }
  }

  void emitAttack( script_assembler_t& a, uint16_t command )
  {
    a.pushInt( BTL_CHR_FRONTLINE );
    a.pushInt( FIND_SELECTOR_PROPERTY );
    a.pushInt( 0 );
    a.pushInt( 0 );
    a.call( FUNC_FIND_MATCHING_CHR, true );
    a.pushInt( command );
    a.call( FUNC_PERFORM_COMMAND, false );
  }

  uint32_t functionEnd( const enemy_data_t& monster, uint32_t start )
  {
    uint32_t end = bytes_mapper_t::read4Bytes( monster.script, SCRIPT_CODE_LENGTH_OFFSET );
    for (const script_worker_t& worker : monster.scriptWorkers())
      for (uint16_t i = 0; i < worker.function_count; i++)
      {
        uint32_t address = bytes_mapper_t::read4Bytes( monster.script, worker.function_table_offset + i * 4 );
        if (address > start && address < end)
          end = address;
      }
    return end;
  }

  // Where the aeon's battle start turns on its overdrive bar. The rest only sets up the bar, its
  // gauge and the summoner of its usual battle; a summon battle has none of them.
  size_t overdriveSetupStart( const enemy_data_t& aeon, uint32_t start )
  {
    size_t first = aeon.scriptCodeStart() + start;
    size_t last = aeon.scriptCodeStart() + functionEnd( aeon, start );
    std::vector<script_instruction_t> code = aeon.disassembleScript();
    for (size_t i = 0; i + 1 < code.size(); i++)
    {
      const script_instruction_t& ins = code[ i ];
      if (ins.offset < first || ins.offset >= last)
        continue;
      if (ins.opcode == OPCODE_JMP || ins.opcode == OPCODE_JMP_IF_TRUE || ins.opcode == OPCODE_JMP_IF_FALSE)
        throw std::runtime_error( "monster " + aeon.monster_id + " branches in its battle start" );
      const script_instruction_t& next = code[ i + 1 ];
      if (ins.opcode == OPCODE_PUSHII && ins.operand == BTL_CHR_SELF && next.opcode == OPCODE_PUSHII && next.operand == PROP_SHOW_OVERDRIVE_BAR)
        return ins.offset;
    }
    throw std::runtime_error( "monster " + aeon.monster_id + " does not set up an overdrive bar" );
  }

  uint16_t firstSummonChr( const summon_t& summon )
  {
    return static_cast< uint16_t >( AEON_BTL_CHR + 1 - summon.size() );
  }

  // Jumps to label if <HP> <compare> 0 holds for any other member of the summon.
  void emitJumpIfOthers( script_assembler_t& a, const summon_t& summon, size_t member, uint8_t compare, const std::string& label )
  {
    for (size_t other = 0; other < summon.size(); other++)
    {
      if (other == member)
        continue;
      a.readProperty( static_cast< uint16_t >( firstSummonChr( summon ) + other ), PROP_HP );
      a.pushInt( 0 );
      a.op( compare );
      a.jumpIfTrue( label );
    }
  }

  // Jumps to label when chr is one of Necromancy's allies, which may wait beside a lone aeon.
  void emitJumpIfAlly( script_assembler_t& a, uint16_t chr, const std::string& label )
  {
    if (chr < ALLY_FIRST_BTL_CHR)
      return;
    a.readProperty( chr, PROP_ONLY_TARGETABLE_BY );
    a.pushInt( ALLY_CALL_COMMAND );
    a.op( OPCODE_EQ );
    a.jumpIfTrue( label );
  }

  // Gives a member its share of the enemies' HP. Empty slots have 0 HP.
  void emitSummonHp( script_assembler_t& a, const summon_t& summon, uint16_t chr )
  {
    a.pushInt( chr );
    a.pushInt( PROP_MAX_HP );
    a.pushInt( 0 );
    for (uint16_t slot = BTL_CHR_FIRST_MONSTER; slot < firstSummonChr( summon ); slot++)
    {
      std::string next = "hp_" + std::to_string( chr ) + "_" + std::to_string( slot );
      emitJumpIfAlly( a, slot, next );
      a.readProperty( slot, PROP_MAX_HP );
      a.op( OPCODE_ADD );
      a.label( next );
    }
    a.pushInt( SUMMON_HP_FACTOR );
    a.op( OPCODE_MULTIPLY );
    a.pushInt( SUMMON_HP_BASE );
    a.op( OPCODE_ADD );
    a.pushInt( static_cast< uint16_t >( summon.size() ) );
    a.op( OPCODE_DIVIDE );
    a.call( FUNC_WRITE_PROPERTY, false );

    a.pushInt( chr );
    a.pushInt( PROP_HP );
    a.readProperty( chr, PROP_MAX_HP );
    a.call( FUNC_WRITE_PROPERTY, false );
  }

  // Sets chr.property to from.source * multiplier / divisor.
  void emitScaledProperty( script_assembler_t& a, uint16_t chr, uint16_t property, uint16_t from, uint16_t source, uint16_t multiplier, uint16_t divisor )
  {
    a.pushInt( chr );
    a.pushInt( property );
    a.readProperty( from, source );
    a.pushInt( multiplier );
    a.op( OPCODE_MULTIPLY );
    a.pushInt( divisor );
    a.op( OPCODE_DIVIDE );
    a.call( FUNC_WRITE_PROPERTY, false );
  }

  // Magic is two thirds of the summon's full strength, so strength can be worked out from it.
  void emitStrength( script_assembler_t& a, uint16_t chr, uint16_t percent )
  {
    emitScaledProperty( a, chr, PROP_STRENGTH, chr, PROP_MAGIC, 3 * percent, 200 );
  }

  // Raises the leader's strength to a replaced enemy's. Magic counts for less: equal magic hits weaker.
  void emitMatchStrength( script_assembler_t& a, uint16_t slot, uint16_t source, uint16_t multiplier, uint16_t divisor )
  {
    std::string next = "matched_" + std::to_string( slot ) + "_" + std::to_string( source );
    a.readProperty( slot, source );
    a.pushInt( multiplier );
    a.op( OPCODE_MULTIPLY );
    a.pushInt( divisor );
    a.op( OPCODE_DIVIDE );
    a.readProperty( BTL_CHR_SELF, PROP_STRENGTH );
    a.op( OPCODE_GT );
    a.jumpIfFalse( next );
    emitScaledProperty( a, BTL_CHR_SELF, PROP_STRENGTH, slot, source, multiplier, divisor );
    a.label( next );
  }

  // The leader takes the strength of the strongest enemy, then shares it out, itself last.
  void emitSummonStrength( script_assembler_t& a, const summon_t& summon )
  {
    uint16_t first = firstSummonChr( summon );
    a.writeProperty( BTL_CHR_SELF, PROP_STRENGTH, MIN_SUMMON_STRENGTH );
    for (uint16_t slot = BTL_CHR_FIRST_MONSTER; slot < first; slot++)
    {
      std::string next = "ally_not_matched_" + std::to_string( slot );
      emitJumpIfAlly( a, slot, next );
      emitMatchStrength( a, slot, PROP_STRENGTH, 1, 1 );
      emitMatchStrength( a, slot, PROP_MAGIC, 3, 4 );
      a.label( next );
    }
    a.jumpUnless( BTL_CHR_SELF, PROP_STRENGTH, OPCODE_GT, MAX_SUMMON_STRENGTH, "strength_set" );
    a.writeProperty( BTL_CHR_SELF, PROP_STRENGTH, MAX_SUMMON_STRENGTH );
    a.label( "strength_set" );
    for (size_t i = 0; i < summon.size(); i++)
    {
      uint16_t chr = static_cast< uint16_t >( first + i );
      emitScaledProperty( a, chr, PROP_MAGIC, BTL_CHR_SELF, PROP_STRENGTH, 2, 3 );
      emitStrength( a, chr, summon[ i ]->strength_percent );
    }
  }

  // The leader brings in the whole summon and replaces the other enemies. Summon leaves the model
  // without its idle; the attack in the same turn restarts it.
  void emitSummonTurn( script_assembler_t& a, const summon_t& summon )
  {
    uint16_t first = firstSummonChr( summon );
    emitSummonStrength( a, summon );
    for (size_t i = 0; i < summon.size(); i++)
    {
      uint16_t chr = static_cast< uint16_t >( first + i );
      emitSummonHp( a, summon, chr );
      for (uint16_t property : AEON_SHOWN)
        a.writeProperty( chr, property, 1 );
      a.pushInt( chr );
      a.pushInt( summon[ i ]->character );
      a.call( FUNC_SET_NAME_TO_CHARACTER, false );
      if (chr == AEON_BTL_CHR)
        continue;
      a.writeProperty( chr, PROP_GETS_TURNS, 1 );
      a.writeProperty( chr, PROP_TURN_DELAY, 0 );
    }
    for (uint16_t slot = BTL_CHR_FIRST_MONSTER; slot < first; slot++)
    {
      std::string next = "replaced_" + std::to_string( slot );
      emitJumpIfAlly( a, slot, next );
      for (uint16_t property : PRESENCE)
        a.writeProperty( slot, property, 0 );
      a.label( next );
    }
    const aeon_t& leader = *summon.back();
    a.performCommand( BTL_CHR_SELF, leader.summon );
    emitAttack( a, leader.attack );
    a.ret();
  }

  void emitOverdrive( script_assembler_t& a, uint16_t overdrive )
  {
    // Some overdrives animate the summoner and crash without one. Unset, it is Tidus.
    a.pushInt( BTL_CHR_FRONTLINE );
    a.call( FUNC_SET_SUMMONER, false );
    for (const auto& [command, effect] : LAND_OVERDRIVE_EFFECTS)
    {
      if (command != overdrive)
        continue;
      // The command, then its land and underwater effects.
      a.pushInt( command );
      a.pushInt( effect );
      a.pushInt( effect );
      a.call( FUNC_SET_COMMAND_EFFECTS, false );
    }
    a.performCommand( BTL_CHR_FRONTLINE, overdrive );
  }

  void emitFightingTurn( script_assembler_t& a, const summon_t& summon, size_t member )
  {
    const aeon_t& config = *summon[ member ];
    bool weaker_overdrive = config.overdrive_strength_percent != config.strength_percent;
    if (weaker_overdrive)
      emitStrength( a, BTL_CHR_SELF, config.strength_percent );
    if (config.overdrive != NO_COMMAND)
    {
      // The sisters' overdrive takes all three.
      emitJumpIfOthers( a, summon, member, OPCODE_EQ, "no_overdrive" );
      a.jumpUnlessChance( OVERDRIVE_CHANCE_PERCENT, "no_overdrive" );
      if (weaker_overdrive)
        emitStrength( a, BTL_CHR_SELF, config.overdrive_strength_percent );
      emitOverdrive( a, config.overdrive );
      a.ret();
      a.label( "no_overdrive" );
    }
    a.jumpUnlessChance( SKILL_CHANCE_PERCENT, "attack" );
    emitAttack( a, config.skill );
    a.ret();
    a.label( "attack" );
    emitAttack( a, config.attack );
    a.ret();
  }

  // The living enemies come back with the last member's death, then a lone aeon's own death handler
  // runs. The sisters' own one expects them in the slots of their usual battle.
  void emitSummonDeath( script_assembler_t& a, const summon_t& summon, size_t member )
  {
    emitJumpIfOthers( a, summon, member, OPCODE_GT, "others_fight_on" );
    for (uint16_t slot = BTL_CHR_FIRST_MONSTER; slot < firstSummonChr( summon ); slot++)
    {
      std::string next = "restored_" + std::to_string( slot );
      emitJumpIfAlly( a, slot, next );
      a.jumpUnless( slot, PROP_HP, OPCODE_GT, 0, next );
      for (uint16_t property : PRESENCE)
        a.writeProperty( slot, property, 1 );
      a.label( next );
    }
    if (summon.size() == 1)
    {
      a.jump( "own_death" );
      return;
    }
    a.label( "others_fight_on" );
    a.ret();
  }

  // A swap by the hook re-runs every monster's battle start, which would hide a summoned aeon again.
  // The summon hides the first enemy, which is targetable at battle start.
  void emitReturnIfSummoned( script_assembler_t& a )
  {
    a.jumpUnless( BTL_CHR_FIRST_MONSTER, PROP_TARGETABLE, OPCODE_EQ, 0, "first_start" );
    a.ret();
    a.label( "first_start" );
  }

  script_extension_t buildAeonExtension( const enemy_data_t& aeon, const summon_t& summon, size_t member )
  {
    const aeon_t& config = *summon[ member ];
    handlers_t handlers = findHandlers( aeon );
    size_t worker = handlers.ai.worker;
    uint32_t init = aeon.functionAddress( worker, 0 );
    uint16_t on_hit = handlers.ai.tag_functions[ TAG_ON_HIT ];
    if (on_hit == NO_FUNCTION)
      throw std::runtime_error( "monster " + aeon.monster_id + " has no hit handler" );
    auto script_start = aeon.script.begin();
    std::vector<char> init_copy( script_start + aeon.scriptCodeStart() + init, script_start + overdriveSetupStart( aeon, init ) );
    script_assembler_t a = extensionAssembler( aeon, handlers );
    a.labelAt( "own_start", init );
    a.labelAt( "own_turn", aeon.functionAddress( worker, handlers.on_turn ) );
    a.labelAt( "own_hit", aeon.functionAddress( worker, on_hit ) );
    a.labelAt( "own_death", aeon.functionAddress( worker, handlers.on_death ) );

    // Battle start: the usual setup without the overdrive bar, then wait hidden and turnless.
    uint32_t start = a.address();
    emitJumpIfOwnBattle( a, config, "own_start" );
    emitReturnIfSummoned( a );
    a.raw( init_copy );
    for (uint16_t property : PRESENCE)
      a.writeProperty( BTL_CHR_SELF, property, 0 );
    for (const auto& [property, value] : SUMMONED_AEON_STATS)
      a.writeProperty( BTL_CHR_SELF, property, value );
    if (config.death_animation != KEEP_DEATH_ANIMATION)
      a.writeProperty( BTL_CHR_SELF, PROP_DEATH_ANIMATION, config.death_animation );
    a.ret();

    uint32_t turn = a.address();
    emitJumpIfOwnBattle( a, config, "own_turn" );
    if (member + 1 == summon.size())
    {
      a.jumpUnless( BTL_CHR_SELF, PROP_TARGETABLE, OPCODE_EQ, 0, "later_turn" );
      emitSummonTurn( a, summon );
      a.label( "later_turn" );
    }
    emitFightingTurn( a, summon, member );

    // Hit: no overdrive gauge to charge, and no counterattacks or scenes from its own battles.
    uint32_t hit = a.address();
    emitJumpIfOwnBattle( a, config, "own_hit" );
    a.ret();

    uint32_t death = a.address();
    emitJumpIfOwnBattle( a, config, "own_death" );
    emitSummonDeath( a, summon, member );
    return finish( a, handlers, { { 0, start }, { handlers.on_turn, turn }, { on_hit, hit }, { handlers.on_death, death } } );
  }

  // While an aeon waits in slot 7, a roll calls it and hands it the next turn.
  void emitSummonerTurn( script_assembler_t& a, const std::string& no_summon )
  {
    // Necromancy's waiting allies also fill slot 7, hidden and turnless like a waiting aeon.
    emitJumpIfAlly( a, AEON_BTL_CHR, no_summon );
    a.jumpUnless( AEON_BTL_CHR, PROP_GETS_TURNS, OPCODE_EQ, 0, no_summon );
    a.jumpUnless( AEON_BTL_CHR, PROP_HP, OPCODE_GT, 0, no_summon );
    a.jumpUnlessChance( SUMMON_CHANCE_PERCENT, no_summon );
    a.writeProperty( AEON_BTL_CHR, PROP_GETS_TURNS, 1 );
    a.writeProperty( AEON_BTL_CHR, PROP_TURN_DELAY, 0 );
    a.ret();
  }

  // A waiting aeon goes with the summoner, so it cannot hold the battle open.
  void emitSummonerDeath( script_assembler_t& a )
  {
    emitJumpIfAlly( a, AEON_BTL_CHR, "no_waiting_aeon" );
    a.jumpUnless( AEON_BTL_CHR, PROP_GETS_TURNS, OPCODE_EQ, 0, "no_waiting_aeon" );
    a.jumpUnless( AEON_BTL_CHR, PROP_HP, OPCODE_GT, 0, "no_waiting_aeon" );
    a.writeProperty( AEON_BTL_CHR, PROP_HP, 0 );
    for (uint16_t sister = AEON_BTL_CHR - 2; sister < AEON_BTL_CHR; sister++)
    {
      std::string next = "not_waiting_" + std::to_string( sister );
      emitJumpIfAlly( a, sister, next );
      a.jumpUnless( sister, PROP_GETS_TURNS, OPCODE_EQ, 0, next );
      a.jumpUnless( sister, PROP_TARGETABLE, OPCODE_EQ, 0, next );
      a.jumpUnless( sister, PROP_HP, OPCODE_GT, 0, next );
      a.writeProperty( sister, PROP_HP, 0 );
      a.label( next );
    }
    a.label( "no_waiting_aeon" );
  }

  // Uses the command on a living, targetable enemy, the summoned aeon included: each in slot order
  // gets a chance, then the first one. Enemies hidden by a summon are untargetable.
  void emitAllyAttack( script_assembler_t& a, uint16_t command )
  {
    for (bool by_chance : { true, false })
      for (uint16_t slot = BTL_CHR_FIRST_MONSTER; slot <= AEON_BTL_CHR; slot++)
      {
        std::string next = "ally_" + std::to_string( command ) + ( by_chance ? "_roll_" : "_any_" ) + std::to_string( slot );
        emitJumpIfAlly( a, slot, next );
        a.jumpUnless( slot, PROP_HP, OPCODE_GT, 0, next );
        a.jumpUnless( slot, PROP_TARGETABLE, OPCODE_EQ, 1, next );
        if (by_chance)
          a.jumpUnlessChance( ALLY_TARGET_CHANCE_PERCENT, next );
        a.performCommand( slot, command );
        a.ret();
        a.label( next );
      }
    a.ret();
  }

  // The party's facing angle turns a monster 90 degrees away from the enemies, found in game.
  void emitFaceEnemies( script_assembler_t& a )
  {
    a.pushInt( BTL_CHR_SELF );
    a.pushInt( BTL_CHR_PARTY_FIRST );
    a.call( FUNC_GET_FACING_ANGLE, true );
    a.pushInt( static_cast< uint16_t >( ALLY_FACING_OFFSET ) );
    a.op( OPCODE_ADD );
    a.call( FUNC_SET_FACING_ANGLE, false );
  }

  bool isBranch( uint8_t opcode )
  {
    return opcode == OPCODE_JMP || opcode == OPCODE_POP_AND_JMP || opcode == OPCODE_JMP_IF_TRUE
           || opcode == OPCODE_JMP_IF_FALSE;
  }

  // Emits a copy of a worker function that continues at label "copy_end" instead of returning.
  // Its jumps go through the jump table, so each is pointed at the copy of its target.
  void emitFunctionCopy( script_assembler_t& a, const enemy_data_t& monster, size_t worker, uint32_t start )
  {
    uint32_t end = functionEnd( monster, start );
    size_t code_start = monster.scriptCodeStart();
    const script_worker_t info = monster.scriptWorkers().at( worker );
    auto copyLabel = [&]( uint32_t address )
    {
      if (address < start || address > end)
        throw std::runtime_error( "monster " + monster.monster_id + " jumps out of its battle start" );
      return address == end ? std::string( "copy_end" ) : "copy_" + std::to_string( address );
    };
    for (const script_instruction_t& ins : monster.disassembleScript())
    {
      if (ins.offset < code_start + start || ins.offset >= code_start + end)
        continue;
      uint32_t address = static_cast< uint32_t >( ins.offset - code_start );
      a.label( copyLabel( address ) );
      if (ins.opcode == OPCODE_RET)
      {
        if (address + 1 != end)
          a.jump( "copy_end" );
      }
      else if (isBranch( ins.opcode ))
      {
        if (ins.operand >= info.jump_count)
          throw std::runtime_error( "monster " + monster.monster_id + " has a jump outside its table" );
        a.branch( ins.opcode, copyLabel( bytes_mapper_t::read4Bytes( monster.script, info.jump_table_offset + ins.operand * 4 ) ) );
      }
      else
      {
        size_t length = ins.opcode < 0x80 || ins.opcode == 0xFF ? 1 : 3;
        a.raw( std::vector<char>( monster.script.begin() + ins.offset, monster.script.begin() + ins.offset + length ) );
      }
    }
    a.label( "copy_end" );
  }

  // Adds or removes the call command for every party member.
  void emitPartyCallCommand( script_assembler_t& a, uint16_t function )
  {
    for (uint16_t character = 0; character < PARTY_CHARACTER_COUNT; character++)
    {
      a.pushInt( character );
      a.pushInt( ALLY_CALL_COMMAND );
      a.call( function, false );
    }
  }

  // A waiting ally is hidden but stays targetable, by the call command alone.
  constexpr std::array<uint16_t, 3> ALLY_WAITING_HIDDEN{ PROP_GETS_TURNS, PROP_VISIBLE_ON_CTB, PROP_VISIBLE };

  // Jumps to label if any ally slot holds a callable ally: turnless and marked as an event actor.
  void emitJumpIfAllyWaiting( script_assembler_t& a, const std::string& label )
  {
    for (uint16_t slot = ALLY_FIRST_BTL_CHR; slot <= AEON_BTL_CHR; slot++)
    {
      std::string next = label + "_not_" + std::to_string( slot );
      a.jumpUnless( slot, PROP_EVENT_CHR, OPCODE_EQ, 1, next );
      a.jumpUnless( slot, PROP_GETS_TURNS, OPCODE_EQ, 0, next );
      a.jump( label );
      a.label( next );
    }
  }

  // The commands the monster's own script uses on the party, so it attacks with its own moves.
  std::vector<uint16_t> allyCommands( const enemy_data_t& ally )
  {
    std::vector<uint16_t> commands;
    for (const targeted_command_site_t& site : ally.findPartyTargetedCommandSites())
    {
      uint16_t command = bytes_mapper_t::read2Bytes( ally.script, site.command_offset );
      if (std::find( commands.begin(), commands.end(), command ) == commands.end())
        commands.push_back( command );
    }
    if (commands.empty())
      throw std::runtime_error( "monster " + ally.monster_id + " never attacks the party" );
    return commands;
  }

  // Each command is equally likely.
  void emitAllyTurnAttack( script_assembler_t& a, const std::vector<uint16_t>& commands )
  {
    for (size_t i = 0; i + 1 < commands.size(); i++)
    {
      std::string next = "attack_choice_" + std::to_string( i + 1 );
      a.jumpUnlessChance( static_cast< uint16_t >( 100 / ( commands.size() - i ) ), next );
      emitAllyAttack( a, commands[ i ] );
      a.label( next );
    }
    emitAllyAttack( a, commands.back() );
  }

  // Jumps to label in the battles where this fiend waits as an ally. It is never also an enemy there.
  void emitJumpIfAllyBattle( script_assembler_t& a, const std::vector<uint32_t>& battles, const std::string& label )
  {
    for (uint32_t battle : battles)
    {
      emitIsBattleId( a, battle );
      a.jumpIfTrue( label );
    }
  }

  // Jumps to label unless chr carries the ally mark, which allies set at battle start.
  void emitJumpUnlessAlly( script_assembler_t& a, uint16_t chr, const std::string& label )
  {
    a.jumpUnless( chr, PROP_ONLY_TARGETABLE_BY, OPCODE_EQ, ALLY_CALL_COMMAND, label );
  }

  struct ally_handlers_t
  {
    uint16_t on_hit;
    uint16_t on_targeted;
    size_t worker;
    uint32_t init;
    std::vector<uint16_t> commands;
  };

  ally_handlers_t allyHandlers( const enemy_data_t& fiend, const handlers_t& handlers )
  {
    ally_handlers_t ally{};
    ally.on_hit = handlers.ai.tag_functions[ TAG_ON_HIT ];
    ally.on_targeted = handlers.ai.tag_functions[ TAG_ON_TARGETED ];
    if (ally.on_hit == NO_FUNCTION || ally.on_targeted == NO_FUNCTION || ally.on_hit == ally.on_targeted)
      throw std::runtime_error( "monster " + fiend.monster_id + " lacks separate hit and targeted handlers" );
    ally.worker = handlers.ai.worker;
    ally.init = fiend.functionAddress( handlers.ai.worker, 0 );
    ally.commands = allyCommands( fiend );
    return ally;
  }

  // In an ally slot a captured fiend waits hidden until the party calls it, without rewards. Never
  // captured, it waits hidden and uncallable. Both carry the ally mark.
  uint32_t emitAllyStart( script_assembler_t& a, const enemy_data_t& fiend, const ally_handlers_t& ally,
                          uint16_t arena_id, const std::vector<uint32_t>& battles )
  {
    uint32_t start = a.address();
    // A swap by the hook re-runs every battle start; the mark shows this one already ran.
    a.jumpUnless( BTL_CHR_SELF, PROP_ONLY_TARGETABLE_BY, OPCODE_EQ, ALLY_CALL_COMMAND, "first_start" );
    a.ret();
    a.label( "first_start" );
    emitJumpIfAllyBattle( a, battles, "ally_start" );
    a.jump( "own_start" );
    a.label( "ally_start" );
    emitFunctionCopy( a, fiend, ally.worker, ally.init );
    for (uint16_t reward : REWARDS)
      a.writeProperty( BTL_CHR_SELF, reward, 0 );
    a.writeProperty( BTL_CHR_SELF, PROP_ONLY_TARGETABLE_BY, ALLY_CALL_COMMAND );
    a.pushInt( arena_id );
    a.call( FUNC_GET_ARENA_CAPTURES, true );
    a.pushInt( 0 );
    a.op( OPCODE_GT );
    a.jumpIfTrue( "captured" );
    for (uint16_t property : PRESENCE)
      a.writeProperty( BTL_CHR_SELF, property, 0 );
    a.ret();
    a.label( "captured" );
    // The first ally to wait offers the call; the others find it offered.
    emitJumpIfAllyWaiting( a, "call_offered" );
    emitPartyCallCommand( a, FUNC_ADD_COMMAND );
    a.label( "call_offered" );
    for (uint16_t property : ALLY_WAITING_HIDDEN)
      a.writeProperty( BTL_CHR_SELF, property, 0 );
    a.writeProperty( BTL_CHR_SELF, PROP_EVENT_CHR, 1 );
    a.ret();
    return start;
  }

  // A called ally fights the enemies with its own moves and leaves once they are dead.
  uint32_t emitAllyTurn( script_assembler_t& a, const ally_handlers_t& ally )
  {
    uint32_t turn = a.address();
    emitJumpUnlessAlly( a, BTL_CHR_SELF, "enemy_turn" );
    emitFaceEnemies( a );
    for (uint16_t slot = BTL_CHR_FIRST_MONSTER; slot < ALLY_FIRST_BTL_CHR; slot++)
    {
      a.readProperty( slot, PROP_HP );
      a.pushInt( 0 );
      a.op( OPCODE_GT );
      a.jumpIfTrue( "enemies_left" );
    }
    a.writeProperty( BTL_CHR_SELF, PROP_HP, 0 );
    a.ret();
    a.label( "enemies_left" );
    emitAllyTurnAttack( a, ally.commands );
    return turn;
  }

  // A command without damage, like the call, runs only the targeted handler, as the Circles show.
  uint32_t emitAllyTargeted( script_assembler_t& a )
  {
    uint32_t targeted = a.address();
    emitJumpUnlessAlly( a, BTL_CHR_SELF, "own_targeted" );
    a.call( FUNC_USED_COMMAND, true );
    a.pushInt( ALLY_CALL_COMMAND );
    a.op( OPCODE_EQ );
    a.jumpIfFalse( "targeted_done" );
    a.jumpUnless( BTL_CHR_SELF, PROP_GETS_TURNS, OPCODE_EQ, 0, "targeted_done" );
    for (uint16_t property : ALLY_WAITING_HIDDEN)
      a.writeProperty( BTL_CHR_SELF, property, 1 );
    // Untargetable, so the party's cursor never starts on it; the hook DLL lets enemies hit it.
    a.writeProperty( BTL_CHR_SELF, PROP_TARGETABLE, 0 );
    a.writeProperty( BTL_CHR_SELF, PROP_EVENT_CHR, 0 );
    a.writeProperty( BTL_CHR_SELF, PROP_TURN_DELAY, 0 );
    emitFaceEnemies( a );
    // One fiend at a time: the call comes back when this one dies.
    emitPartyCallCommand( a, FUNC_REMOVE_COMMAND );
    a.label( "targeted_done" );
    a.ret();
    return targeted;
  }

  // The last enemy to die takes the allies along, so the battle can end. A dying enemy's HP is 0;
  // one that ran away is gone too.
  void emitAlliesLeave( script_assembler_t& a )
  {
    for (uint16_t slot = BTL_CHR_FIRST_MONSTER; slot < ALLY_FIRST_BTL_CHR; slot++)
    {
      std::string gone = "enemy_gone_" + std::to_string( slot );
      a.jumpUnless( slot, PROP_IN_BATTLE, OPCODE_EQ, 1, gone );
      a.readProperty( slot, PROP_HP );
      a.pushInt( 0 );
      a.op( OPCODE_GT );
      a.jumpIfTrue( "allies_stay" );
      a.label( gone );
    }
    for (uint16_t slot = ALLY_FIRST_BTL_CHR; slot <= AEON_BTL_CHR; slot++)
    {
      std::string next = "ally_left_" + std::to_string( slot );
      emitJumpUnlessAlly( a, slot, next );
      a.writeProperty( slot, PROP_HP, 0 );
      a.label( next );
    }
    a.label( "allies_stay" );
  }

  // A monster that is no fiend: it may summon, and may take the allies along when it dies last.
  script_extension_t buildEnemyExtension( const enemy_data_t& enemy, bool summoner, bool takes_allies )
  {
    handlers_t handlers = findHandlers( enemy );
    size_t worker = handlers.ai.worker;
    script_assembler_t a = extensionAssembler( enemy, handlers );
    a.labelAt( "own_turn", enemy.functionAddress( worker, handlers.on_turn ) );
    a.labelAt( "own_death", enemy.functionAddress( worker, handlers.on_death ) );
    std::vector<std::pair<size_t, uint32_t>> entries;
    if (summoner)
    {
      entries.emplace_back( handlers.on_turn, a.address() );
      emitSummonerTurn( a, "own_turn" );
    }
    entries.emplace_back( handlers.on_death, a.address() );
    if (takes_allies)
      emitAlliesLeave( a );
    if (summoner)
      emitSummonerDeath( a );
    a.jump( "own_death" );
    return finish( a, handlers, std::move( entries ) );
  }

  // Killed as an enemy, a fiend counts as captured whatever the weapon. A Capture weapon's kill is
  // counted by the game already.
  void emitCapture( script_assembler_t& a, uint16_t arena_id )
  {
    a.jumpUnless( BTL_CHR_SELF, PROP_WAS_CAPTURED, OPCODE_EQ, 0, "own_death" );
    a.pushInt( arena_id );
    a.call( FUNC_GET_ARENA_CAPTURES, true );
    a.pushInt( MAX_ARENA_CAPTURES );
    a.op( OPCODE_LT );
    a.jumpIfFalse( "own_death" );
    a.pushInt( arena_id );
    a.call( FUNC_INCREMENT_ARENA_CAPTURES, false );
  }

  // As an enemy a fiend acts as usual, may summon, takes the allies along when it dies last and
  // counts as captured. In ally_battles it is an ally instead; its counters and scenes are skipped.
  script_extension_t buildFiendExtension( const enemy_data_t& fiend, uint16_t arena_id,
                                          const std::vector<uint32_t>& ally_battles, bool summoner )
  {
    handlers_t handlers = findHandlers( fiend );
    size_t worker = handlers.ai.worker;
    std::optional<ally_handlers_t> ally;
    if (!ally_battles.empty())
      ally = allyHandlers( fiend, handlers );
    script_assembler_t a = extensionAssembler( fiend, handlers );
    a.labelAt( "own_death", fiend.functionAddress( worker, handlers.on_death ) );
    a.labelAt( "own_turn", fiend.functionAddress( worker, handlers.on_turn ) );
    std::vector<std::pair<size_t, uint32_t>> entries;
    if (ally)
    {
      a.labelAt( "own_start", fiend.functionAddress( worker, 0 ) );
      a.labelAt( "own_hit", fiend.functionAddress( worker, ally->on_hit ) );
      a.labelAt( "own_targeted", fiend.functionAddress( worker, ally->on_targeted ) );
      entries.emplace_back( 0, emitAllyStart( a, fiend, *ally, arena_id, ally_battles ) );
      entries.emplace_back( handlers.on_turn, emitAllyTurn( a, *ally ) );
      uint32_t hit = a.address();
      emitJumpUnlessAlly( a, BTL_CHR_SELF, "own_hit" );
      a.ret();
      entries.emplace_back( ally->on_hit, hit );
      entries.emplace_back( ally->on_targeted, emitAllyTargeted( a ) );
    }
    if (summoner)
    {
      uint32_t enemy_turn = a.address();
      a.label( "enemy_turn" );
      emitSummonerTurn( a, "own_turn" );
      if (!ally)
        entries.emplace_back( handlers.on_turn, enemy_turn );
    }
    else
      a.labelAt( "enemy_turn", fiend.functionAddress( worker, handlers.on_turn ) );
    uint32_t death = a.address();
    // An ally never counts, and skips its own death handler, which may counter like Behemoth's Meteor.
    // A called one gives the call back while a captured fiend still waits.
    emitJumpUnlessAlly( a, BTL_CHR_SELF, "enemy_death" );
    emitJumpIfAllyWaiting( a, "offer_call_again" );
    a.ret();
    a.label( "offer_call_again" );
    emitPartyCallCommand( a, FUNC_ADD_COMMAND );
    a.ret();
    a.label( "enemy_death" );
    emitAlliesLeave( a );
    if (summoner)
      emitSummonerDeath( a );
    emitCapture( a, arena_id );
    a.jump( "own_death" );
    entries.emplace_back( handlers.on_death, death );
    return finish( a, handlers, std::move( entries ) );
  }

  struct map_range_t
  {
    const char* prefix;
    uint16_t first;
    uint16_t last_index;
  };

  // Battle map numbers by file prefix, from Karifean's FFX data parser.
  constexpr std::array<map_range_t, 29> MAP_RANGES{ {
    { "znkd", 0x000A, 14 }, { "bjyt", 0x001E, 12 }, { "cdsp", 0x0032, 8 }, { "bsil", 0x0041, 7 },
    { "slik", 0x005F, 11 }, { "klyt", 0x0083, 12 }, { "lchb", 0x00A5, 18 }, { "mihn", 0x00D2, 8 },
    { "kino", 0x00DC, 9 }, { "genk", 0x00F5, 16 }, { "kami", 0x012C, 4 }, { "mcfr", 0x0136, 14 },
    { "maca", 0x014A, 5 }, { "mcyt", 0x0154, 7 }, { "bika", 0x015E, 4 }, { "azit", 0x0168, 7 },
    { "hiku", 0x017C, 21 }, { "stbv", 0x0195, 1 }, { "bvyt", 0x019A, 13 }, { "nagi", 0x01A9, 7 },
    { "lmyt", 0x01BD, 2 }, { "mtgz", 0x01E5, 11 }, { "zkrn", 0x01F4, 6 }, { "dome", 0x0203, 7 },
    { "ssbt", 0x0235, 4 }, { "sins", 0x0244, 9 }, { "omeg", 0x024E, 1 }, { "zzzz", 0x0259, 3 },
    { "tori", 0x0262, 3 },
  } };

  // The ID the game gives a battle file such as klyt00_03: map number << 16 | battle number.
  std::optional<uint32_t> battleId( const std::string& name )
  {
    if (name.size() != 9 || name[ 6 ] != '_' || !std::isdigit( static_cast< unsigned char >( name[ 4 ] ) ) ||
         !std::isdigit( static_cast< unsigned char >( name[ 5 ] ) ) || !std::isdigit( static_cast< unsigned char >( name[ 7 ] ) ) ||
         !std::isdigit( static_cast< unsigned char >( name[ 8 ] ) ))
      return std::nullopt;
    uint16_t index = static_cast< uint16_t >( std::stoi( name.substr( 4, 2 ) ) );
    uint16_t number = static_cast< uint16_t >( std::stoi( name.substr( 7, 2 ) ) );
    for (const map_range_t& range : MAP_RANGES)
      if (name.compare( 0, 4, range.prefix ) == 0 && index <= range.last_index)
        return static_cast< uint32_t >( range.first + index ) << 16 | number;
    return std::nullopt;
  }

  // A command record's text fields: an offset into the strings after the records, then a key the
  // game keeps with it.
  constexpr std::array<size_t, 4> COMMAND_TEXT_FIELDS{ 0x00, 0x04, 0x08, 0x0C };
  constexpr size_t COMMAND_NAME_FIELD = 0x00;
  constexpr size_t COMMAND_EMPTY_TEXT_FIELD = 0x04;
  constexpr size_t COMMAND_HELP_FIELD = 0x08;
  // Menu flags; 0x01 puts the command in the top menu.
  constexpr size_t COMMAND_MENU_FLAGS_FIELD = 0x16;
  // The strings' offset from the records, after the record size in the kernel header.
  constexpr size_t KERNEL_STRINGS_OFFSET = 0x0E;

  struct call_text_t
  {
    const char* name;
    const char* help;
  };

  // Languages written in the Latin encoding; the others keep Move's text.
  const std::map<std::string, call_text_t> CALL_TEXTS{
    { "us", { "Call", "Call a captured fiend to fight beside you." } },
    { "de", { "Rufen", "Ruft ein gefangenes Monster zu Hilfe." } },
    { "fr", { "Appel", "Fait venir un monstre captif en renfort." } },
    { "it", { "Chiama", "Chiama in aiuto un mostro catturato." } },
    { "sp", { "Llamar", "Llama a un monstruo capturado en tu ayuda." } },
  };

  std::vector<char> encodeText( const std::string& text )
  {
    std::vector<char> bytes;
    for (char c : text)
    {
      if (c >= '0' && c <= '9')
        bytes.push_back( static_cast< char >( 0x30 + c - '0' ) );
      else if (c >= 'A' && c <= 'Z')
        bytes.push_back( static_cast< char >( 0x50 + c - 'A' ) );
      else if (c >= 'a' && c <= 'z')
        bytes.push_back( static_cast< char >( 0x70 + c - 'a' ) );
      else if (c == ' ')
        bytes.push_back( 0x3A );
      else if (c == '.')
        bytes.push_back( 0x48 );
      else
        throw std::runtime_error( std::string( "no game encoding for '" ) + c + "' in \"" + text + "\"" );
    }
    bytes.push_back( 0 );
    return bytes;
  }

  struct kernel_layout_t
  {
    size_t records;
    size_t record_size;
    size_t count;
    size_t strings;
  };

  kernel_layout_t kernelLayout( const std::vector<char>& bytes, const std::string& path )
  {
    if (bytes.size() < KERNEL_DATA_START_OFFSET + 4)
      throw std::runtime_error( "could not read " + path );
    kernel_layout_t layout{};
    layout.records = bytes_mapper_t::read4Bytes( bytes, KERNEL_DATA_START_OFFSET );
    layout.record_size = bytes_mapper_t::read2Bytes( bytes, KERNEL_RECORD_SIZE_OFFSET );
    layout.count = bytes_mapper_t::read2Bytes( bytes, KERNEL_LAST_INDEX_OFFSET ) + size_t{ 1 };
    layout.strings = layout.records + layout.count * layout.record_size;
    if (layout.count <= LAST_SPARE_COMMAND - COMMAND_BASE_ID || layout.strings > bytes.size())
      throw std::runtime_error( path + " has no spare command records" );
    return layout;
  }

  size_t recordOffset( const kernel_layout_t& layout, uint16_t command )
  {
    return layout.records + ( command - COMMAND_BASE_ID ) * layout.record_size;
  }

  size_t textOffset( const std::vector<char>& bytes, const kernel_layout_t& layout, uint16_t command, size_t field )
  {
    return layout.strings + bytes_mapper_t::read2Bytes( bytes, recordOffset( layout, command ) + field );
  }

  // Where a text ends, past its terminator.
  size_t textEnd( const std::vector<char>& bytes, size_t start, const std::string& path )
  {
    auto terminator = std::find( bytes.begin() + static_cast< std::ptrdiff_t >( start ), bytes.end(), 0 );
    if (terminator == bytes.end())
      throw std::runtime_error( path + " has an unterminated command text" );
    return static_cast< size_t >( terminator - bytes.begin() ) + 1;
  }

  // The bytes holding the spare records' texts, which no other record may use.
  std::pair<size_t, size_t> spareTextRange( const std::vector<char>& bytes, const kernel_layout_t& layout,
                                            const std::string& path )
  {
    size_t first = bytes.size();
    size_t last = 0;
    for (uint16_t command = ALLY_CALL_COMMAND; command <= LAST_SPARE_COMMAND; command++)
      for (size_t field : COMMAND_TEXT_FIELDS)
      {
        size_t start = textOffset( bytes, layout, command, field );
        first = std::min( first, start );
        last = std::max( last, textEnd( bytes, start, path ) );
      }
    for (size_t i = 0; i < layout.count; i++)
    {
      uint16_t command = static_cast< uint16_t >( COMMAND_BASE_ID + i );
      if (command >= ALLY_CALL_COMMAND && command <= LAST_SPARE_COMMAND)
        continue;
      for (size_t field : COMMAND_TEXT_FIELDS)
      {
        size_t start = textOffset( bytes, layout, command, field );
        if (start >= first && start < last)
          throw std::runtime_error( path + " shares the spare command texts" );
      }
    }
    return { first, last };
  }

  // Call copies Move. With text, the spare records' texts make room for its own name and help, and
  // the other spare records show the empty text instead. The file keeps its size.
  std::vector<char> withCallCommand( const std::vector<char>& bytes, const std::string& path, const call_text_t* text )
  {
    kernel_layout_t layout = kernelLayout( bytes, path );
    size_t move = recordOffset( layout, MOVE_COMMAND );
    size_t call = recordOffset( layout, ALLY_CALL_COMMAND );
    std::vector<char> result = bytes;
    std::copy( bytes.begin() + move, bytes.begin() + move + layout.record_size, result.begin() + call );
    if (text == nullptr)
      return result;

    auto [first, last] = spareTextRange( bytes, layout, path );
    std::vector<char> name = encodeText( text->name );
    std::vector<char> help = encodeText( text->help );
    if (name.size() + help.size() > last - first)
      throw std::runtime_error( path + " has too little spare command text room for Call" );
    uint16_t empty = bytes_mapper_t::read2Bytes( bytes, move + COMMAND_EMPTY_TEXT_FIELD );
    for (uint16_t command = ALLY_CALL_COMMAND + 1; command <= LAST_SPARE_COMMAND; command++)
      for (size_t field : COMMAND_TEXT_FIELDS)
        bytes_mapper_t::write2Bytes( result, recordOffset( layout, command ) + field, empty );
    std::fill( result.begin() + first, result.begin() + last, 0 );
    std::copy( name.begin(), name.end(), result.begin() + first );
    std::copy( help.begin(), help.end(), result.begin() + first + name.size() );
    bytes_mapper_t::write2Bytes( result, call + COMMAND_NAME_FIELD, static_cast< int >( first - layout.strings ) );
    bytes_mapper_t::write2Bytes( result, call + COMMAND_HELP_FIELD,
                                 static_cast< int >( first + name.size() - layout.strings ) );
    return result;
  }

  // Appends a copy of Call for each fiend, with a blank name after the strings. Each keeps Call's
  // target list, in its submenu fields, but not its place in the top menu.
  std::vector<char> withFiendCallCommands( const std::vector<char>& bytes, const std::string& path, size_t fiends )
  {
    kernel_layout_t layout = kernelLayout( bytes, path );
    if (FIRST_FIEND_CALL_COMMAND != COMMAND_BASE_ID + layout.count)
      throw std::runtime_error( path + " does not end at the first fiend call command" );
    size_t added = fiends * layout.record_size;
    size_t strings_offset = bytes_mapper_t::read2Bytes( bytes, KERNEL_STRINGS_OFFSET ) + added;
    size_t first_name = bytes.size() - layout.strings;
    if (strings_offset > UINT16_MAX || first_name + fiends * FIEND_CALL_NAME_SIZE > UINT16_MAX)
      throw std::runtime_error( path + " has no room for " + std::to_string( fiends ) + " fiend call commands" );

    auto strings = bytes.begin() + static_cast< std::ptrdiff_t >( layout.strings );
    std::vector<char> result( bytes.begin(), strings );
    size_t call = recordOffset( layout, ALLY_CALL_COMMAND );
    for (size_t i = 0; i < fiends; i++)
    {
      size_t record = result.size();
      result.insert( result.end(), bytes.begin() + static_cast< std::ptrdiff_t >( call ),
                     bytes.begin() + static_cast< std::ptrdiff_t >( call + layout.record_size ) );
      bytes_mapper_t::write2Bytes( result, record + COMMAND_NAME_FIELD, static_cast< int >( first_name + i * FIEND_CALL_NAME_SIZE ) );
      result[ record + COMMAND_MENU_FLAGS_FIELD ] = 0;
    }
    result.insert( result.end(), strings, bytes.end() );
    result.resize( result.size() + fiends * FIEND_CALL_NAME_SIZE, 0 );
    bytes_mapper_t::write2Bytes( result, KERNEL_LAST_INDEX_OFFSET, static_cast< int >( layout.count - 1 + fiends ) );
    bytes_mapper_t::write2Bytes( result, KERNEL_STRINGS_OFFSET, static_cast< int >( strings_offset ) );
    return result;
  }

  // command.bin with Call and the fiend calls, by kernel folder: the base one and every language's.
  std::map<std::string, std::vector<char>> callCommandFiles( size_t fiends )
  {
    std::vector<std::pair<std::string, const call_text_t*>> folders{ { BATTLE_KERNEL_FOLDER, nullptr } };
    for (const auto& [locale, folder] : LOCALIZATIONS)
    {
      auto text = CALL_TEXTS.find( locale );
      folders.emplace_back( folder, text == CALL_TEXTS.end() ? nullptr : &text->second );
    }
    std::map<std::string, std::vector<char>> files;
    for (const auto& [folder, text] : folders)
    {
      std::string path = INPUT_FOLDER + folder + "command.bin";
      files[ folder ] = withFiendCallCommands( withCallCommand( bytes_mapper_t::fileToBytes( path ), path, text ), path, fiends );
    }
    return files;
  }

  // Battles by monster ID, debug battles aside. The loaded encounter list only has random
  // encounters, so this reads every battle file.
  std::map<uint16_t, std::vector<std::string>> findBattlesByMonster()
  {
    std::map<uint16_t, std::vector<std::string>> battles;
    for (const auto& entry : std::filesystem::directory_iterator( INPUT_FOLDER + BTL_FOLDER ))
    {
      std::string name = entry.path().filename().string();
      std::filesystem::path file = entry.path() / ( name + ".bin" );
      if (name.rfind( "zzzz", 0 ) == 0 || name.rfind( "test", 0 ) == 0 || !std::filesystem::exists( file ))
        continue;
      std::vector<char> bytes = bytes_mapper_t::fileToBytes( file.string() );
      size_t monsters = bytes_mapper_t::read4Bytes( bytes, FORMATION_CHUNK_OFFSET ) + FORMATION_MONSTERS_OFFSET;
      for (size_t slot = 0; slot <= AEON_FORMATION_SLOT; slot++)
        battles[ static_cast< uint16_t >( bytes_mapper_t::read2Bytes( bytes, monsters + slot * 2 ) - FORMATION_ID_BASE ) ].push_back( name );
    }
    return battles;
  }

  // The aeon must appear in exactly its listed battles; any other would turn into a summon battle.
  void checkOwnBattles( const aeon_t& config, std::vector<std::string> battles )
  {
    std::vector<std::string> expected;
    for (const own_battle_t& battle : config.own_battles)
      if (battle.name != nullptr)
        expected.push_back( battle.name );
    std::sort( battles.begin(), battles.end() );
    std::sort( expected.begin(), expected.end() );
    if (battles == expected)
      return;
    std::string found;
    for (const std::string& battle : battles)
      found += " " + battle;
    throw std::runtime_error( "monster " + std::to_string( config.monster ) + " is not set up for exactly these battles:" + found );
  }

  std::string monsterFileName( const enemy_data_t& monster )
  {
    return "m" + monster.monster_id + ".bin";
  }

  // The name table is a count, that many offsets, and a path at each offset.
  std::map<std::string, size_t> readFileSizeOffsets()
  {
    std::vector<char> table = bytes_mapper_t::fileToBytes( INPUT_FOLDER + FILE_NAME_TABLE );
    size_t count = table.size() < 4 ? 0 : bytes_mapper_t::read4Bytes( table, 0 );
    if (count == 0 || ( count + 1 ) * 4 > table.size())
      throw std::runtime_error( FILE_NAME_TABLE + " is missing or damaged" );
    std::map<std::string, size_t> offsets;
    for (size_t i = 0; i < count; i++)
    {
      size_t start = bytes_mapper_t::read4Bytes( table, ( i + 1 ) * 4 );
      if (start >= table.size())
        throw std::runtime_error( FILE_NAME_TABLE + " is damaged" );
      std::string path( table.begin() + start, std::find( table.begin() + start, table.end(), '\0' ) );
      if (path.find( "/jppc/battle/" ) != std::string::npos)
        offsets.emplace( path.substr( path.rfind( '/' ) + 1 ), i * 4 );
    }
    return offsets;
  }

  // Fewest monster positions among the encounter's battle areas.
  size_t monsterPositionCapacity( const encounter_file_t& encounter )
  {
    const std::vector<char>& areas = encounter.chunks.at( ENCOUNTER_AREAS_CHUNK ).data;
    uint8_t area_count = static_cast< uint8_t >( bytes_mapper_t::read1Byte( areas, AREA_COUNT_OFFSET ) );
    size_t capacity = area_count == 0 ? 0 : SIZE_MAX;
    for (uint8_t i = 0; i < area_count; i++)
    {
      size_t header = i * BATTLE_AREA_HEADER_LENGTH;
      capacity = std::min<size_t>( capacity, static_cast< uint8_t >( bytes_mapper_t::read1Byte( areas, header + AREA_MONSTER_POSITION_COUNT_OFFSET ) ) );
    }
    return capacity;
  }

  using position_t = std::array<float, POSITION_LENGTH / sizeof( float )>;

  std::vector<position_t> readPositions( const std::vector<char>& areas, size_t header, size_t pointer, size_t count )
  {
    std::vector<position_t> positions( count );
    std::memcpy( positions.data(), &areas.at( bytes_mapper_t::read4Bytes( areas, header + pointer ) ), count * POSITION_LENGTH );
    return positions;
  }

  position_t middleOf( const std::vector<position_t>& positions )
  {
    position_t middle{};
    for (const position_t& position : positions)
      for (size_t axis = 0; axis < middle.size(); axis++)
        middle[ axis ] += position[ axis ] / positions.size();
    return middle;
  }

  // The enemy positions, then the summon side by side in the middle of them, facing the party.
  std::vector<position_t> withSummonPositions( std::vector<position_t> enemies, const std::vector<position_t>& party, size_t summon_size )
  {
    position_t middle = middleOf( enemies );
    position_t party_middle = middleOf( party );
    float forward_x = middle[ 0 ] - party_middle[ 0 ];
    float forward_z = middle[ 2 ] - party_middle[ 2 ];
    float distance = std::max( std::hypot( forward_x, forward_z ), 1.0f );
    for (size_t i = 0; i < summon_size; i++)
    {
      float sideways = ( i - ( summon_size - 1 ) / 2.0f ) * SUMMON_SPACING / distance;
      position_t position = middle;
      position[ 0 ] -= forward_z * sideways;
      position[ 2 ] += forward_x * sideways;
      enemies.push_back( position );
    }
    return enemies;
  }

  // Beside the party's line, past its outermost member on one side; later ones stand further out.
  position_t besideParty( const std::vector<position_t>& party, const std::vector<position_t>& enemies, size_t index )
  {
    position_t middle = middleOf( party );
    position_t enemy_middle = middleOf( enemies );
    float forward_x = enemy_middle[ 0 ] - middle[ 0 ];
    float forward_z = enemy_middle[ 2 ] - middle[ 2 ];
    float distance = std::max( std::hypot( forward_x, forward_z ), 1.0f );
    float side_x = -forward_z / distance;
    float side_z = forward_x / distance;
    float reach = 0.0f;
    for (const position_t& member : party)
      reach = std::max( reach, ( member[ 0 ] - middle[ 0 ] ) * side_x + ( member[ 2 ] - middle[ 2 ] ) * side_z );
    position_t position = middle;
    float offset = reach + SUMMON_SPACING * static_cast< float >( index + 1 );
    position[ 0 ] += side_x * offset;
    position[ 2 ] += side_z * offset;
    return position;
  }

  struct area_positions_t
  {
    size_t header;
    size_t count;
    std::vector<position_t> party;
  };

  std::vector<area_positions_t> readAreas( const std::vector<char>& areas )
  {
    std::vector<area_positions_t> result;
    uint8_t area_count = static_cast< uint8_t >( bytes_mapper_t::read1Byte( areas, AREA_COUNT_OFFSET ) );
    for (uint8_t i = 0; i < area_count; i++)
    {
      size_t header = i * BATTLE_AREA_HEADER_LENGTH;
      size_t count = static_cast< uint8_t >( bytes_mapper_t::read1Byte( areas, header + AREA_MONSTER_POSITION_COUNT_OFFSET ) );
      size_t party_count = static_cast< uint8_t >( bytes_mapper_t::read1Byte( areas, header + AREA_PARTY_POSITION_COUNT_OFFSET ) );
      result.push_back( { header, count, readPositions( areas, header, AREA_PARTY_POSITIONS_POINTER, party_count ) } );
    }
    return result;
  }

  // The new position lists go to the end of the areas, because other data follows the old ones.
  void writeMonsterPositions( std::vector<char>& areas, size_t header, const std::vector<position_t>& enemies, const std::vector<position_t>& switched )
  {
    for (const auto& [pointer, positions] : { std::pair( AREA_MONSTER_POSITIONS_POINTER, enemies ), std::pair( AREA_MONSTER_SWITCH_POSITIONS_POINTER, switched ) })
    {
      bytes_mapper_t::write4Bytes( areas, header + pointer, static_cast< int >( areas.size() ) );
      const char* data = reinterpret_cast< const char* >( positions.data() );
      areas.insert( areas.end(), data, data + positions.size() * POSITION_LENGTH );
    }
    bytes_mapper_t::write1Byte( areas, header + AREA_MONSTER_POSITION_COUNT_OFFSET, static_cast< int >( enemies.size() ) );
  }

  // Makes every battle area hold the enemies and the summon.
  void addSummonPositions( std::vector<char>& areas, size_t present, size_t summon_size )
  {
    for (const area_positions_t& area : readAreas( areas ))
    {
      if (area.count >= present + summon_size)
        continue;
      std::vector<position_t> enemies = readPositions( areas, area.header, AREA_MONSTER_POSITIONS_POINTER, present );
      std::vector<position_t> switched = readPositions( areas, area.header, AREA_MONSTER_SWITCH_POSITIONS_POINTER, present );
      enemies = withSummonPositions( enemies, area.party, summon_size );
      switched.resize( present + summon_size, middleOf( switched ) );
      writeMonsterPositions( areas, area.header, enemies, switched );
    }
  }

  // Monsters take positions in slot order, so the allies' go right after the enemies' in every
  // battle area, side by side beside the party; a summon's positions move up behind them.
  void addAllyPositions( std::vector<char>& areas, size_t present, size_t allies )
  {
    for (const area_positions_t& area : readAreas( areas ))
    {
      std::vector<position_t> enemies = readPositions( areas, area.header, AREA_MONSTER_POSITIONS_POINTER, area.count );
      std::vector<position_t> switched = readPositions( areas, area.header, AREA_MONSTER_SWITCH_POSITIONS_POINTER, area.count );
      std::vector<position_t> present_enemies( enemies.begin(), enemies.begin() + present );
      position_t switched_middle = middleOf( std::vector<position_t>( switched.begin(), switched.begin() + present ) );
      for (size_t i = 0; i < allies; i++)
      {
        auto at = static_cast< std::ptrdiff_t >( present + i );
        enemies.insert( enemies.begin() + at, besideParty( area.party, present_enemies, i ) );
        switched.insert( switched.begin() + at, switched_middle );
      }
      writeMonsterPositions( areas, area.header, enemies, switched );
    }
  }

  // Whether the size table holds this file's current size, so it can be grown.
  bool sizeIsListed( const std::vector<char>& table, const std::map<std::string, size_t>& offsets, const std::string& file, size_t size )
  {
    auto found = offsets.find( file );
    return found != offsets.end() && found->second + 4 <= table.size() && bytes_mapper_t::read4Bytes( table, found->second ) == size;
  }

  // Replaces the encounter's areas chunk by a longer one. The chunks are read again, so a later
  // change sees this one.
  void replaceAreas( encounter_file_t& encounter, const std::vector<char>& areas )
  {
    const chunk_t& chunk = encounter.chunks.at( ENCOUNTER_AREAS_CHUNK );
    std::vector<char> bytes = encounter.bytes;
    size_t chunk_end = chunk.initial_offset + chunk.data.size();
    uint32_t offset_count = bytes_mapper_t::read4Bytes( bytes, 0 );
    for (uint32_t i = 1; i <= offset_count; i++)
    {
      size_t offset = bytes_mapper_t::read4Bytes( bytes, i * 4 );
      if (offset >= chunk_end)
        bytes_mapper_t::write4Bytes( bytes, i * 4, static_cast< int >( offset + areas.size() - chunk.data.size() ) );
    }
    bytes.erase( bytes.begin() + chunk.initial_offset, bytes.begin() + chunk_end );
    bytes.insert( bytes.begin() + chunk.initial_offset, areas.begin(), areas.end() );
    encounter.bytes = std::move( bytes );
    auto chunk_count = static_cast< uint16_t >( bytes_mapper_t::read4Bytes( encounter.bytes, 0 ) );
    encounter.chunks = bytes_mapper_t::bytesToChunks( encounter.bytes, chunk_count, 4 );
  }
}

// Summons that can be used, each as the monsters that fill the last formation slots.
std::vector<std::vector<uint16_t>> randomizer_t::prepareSummons()
{
  std::vector<std::vector<uint16_t>> summons;
  std::map<uint16_t, std::vector<std::string>> battles = findBattlesByMonster();
  for (const summon_t& summon : allSummons())
  {
    try
    {
      std::vector<uint16_t> monsters;
      std::vector<script_extension_t> extensions;
      for (size_t member = 0; member < summon.size(); member++)
      {
        const aeon_t& config = *summon[ member ];
        const enemy_data_t& aeon = *data_pack.enemy_data.at( config.monster );
        checkOwnBattles( config, battles[ config.monster ] );
        extensions.push_back( buildAeonExtension( aeon, summon, member ) );
        monsters.push_back( config.monster );
      }
      for (size_t member = 0; member < summon.size(); member++)
        pending_script_extensions[ monsters[ member ] ] = std::move( extensions[ member ] );
      summons.push_back( monsters );
    }
    catch (const std::exception& e)
    {
      std::cerr << "Summon skipped: " << e.what() << std::endl;
    }
  }
  return summons;
}

std::set<uint16_t> randomizer_t::prepareSummoners()
{
  std::vector<int> ids;
  for (const auto& [id, enemy] : data_pack.enemy_data)
    ids.push_back( id );
  std::sort( ids.begin(), ids.end() );

  std::set<uint16_t> summoners;
  for (int id : ids)
  {
    enemy_data_t& enemy = *data_pack.enemy_data.at( id );
    // Aeons already have their extensions.
    if (pending_script_extensions.count( id ) > 0 || !isAbilityRandomizable( enemy ) || uniform<uint16_t>( 0, 99 ) >= SUMMONER_CHANCE_PERCENT)
      continue;
    try
    {
      buildEnemyExtension( enemy, true, false );
      summoners.insert( static_cast< uint16_t >( id ) );
      printf( "Monster %s can summon\n", enemy.monster_id.c_str() );
    }
    catch (const std::exception&)
    {
      // Monsters without separate turn and death handlers cannot summon; that is expected.
    }
  }
  return summoners;
}

void randomizer_t::loadFileSizeTable()
{
  std::vector<char> table = bytes_mapper_t::fileToBytes( INPUT_FOLDER + FILE_SIZE_TABLE );
  file_size_offsets = readFileSizeOffsets();
  for (const auto& [id, enemy] : data_pack.unmodified_enemy_data)
  {
    auto found = file_size_offsets.find( monsterFileName( *enemy ) );
    if (found == file_size_offsets.end() || found->second + 4 > table.size() || bytes_mapper_t::read4Bytes( table, found->second ) != enemy->bytes.size())
      throw std::runtime_error( FILE_SIZE_TABLE + " does not list the size of monster " + enemy->monster_id );
  }
  file_size_table = std::move( table );
}

void randomizer_t::writeFileSizeTable()
{
  std::filesystem::path path = OUTPUT_FOLDER + prefix + FILE_SIZE_TABLE;
  std::filesystem::create_directories( path.parent_path() );
  bytes_mapper_t::writeBytesToNewFile( file_size_table, path.string() );
}

// The game reserves memory by this table; a larger file would be overwritten by the next one.
void randomizer_t::changeFileSize( const std::string& file, size_t size )
{
  bytes_mapper_t::write4Bytes( file_size_table, file_size_offsets.at( file ), static_cast< int >( size ) );
}

// Adds enemy positions when the encounter has too few for its enemies and the summon.
bool randomizer_t::makeRoomForSummon( encounter_file_t& encounter, size_t present, size_t summon_size )
{
  size_t capacity = monsterPositionCapacity( encounter );
  if (present + summon_size <= capacity)
    return true;
  std::string file = encounter.name + ".bin";
  if (present > capacity || !sizeIsListed( file_size_table, file_size_offsets, file, encounter.bytes.size() ))
    return false;
  std::vector<char> areas = encounter.chunks.at( ENCOUNTER_AREAS_CHUNK ).data;
  addSummonPositions( areas, present, summon_size );
  replaceAreas( encounter, areas );
  changeFileSize( file, encounter.bytes.size() );
  return true;
}

// A battle gets a summon when one of its enemies can summon one, and Necromancy's allies may wait in
// the ally slots the summon leaves. Fiends carry the summoner's code in their own extension, since
// a monster takes only one.
void randomizer_t::addBattleScripts()
{
  if (!options_pack.necromancy && !options_pack.enemies_summon)
    return;
  try
  {
    loadFileSizeTable();
  }
  catch (const std::exception& e)
  {
    std::cerr << "Necromancy and enemy summons skipped: " << e.what() << std::endl;
    return;
  }
  std::vector<std::vector<uint16_t>> summons;
  std::set<uint16_t> summoners;
  if (options_pack.enemies_summon)
  {
    summons = prepareSummons();
    summoners = prepareSummoners();
  }
  std::set<uint16_t> fiends;
  std::set<uint16_t> bystanders;
  std::vector<uint16_t> allies;
  std::map<std::string, std::vector<char>> command_files;
  bool necromancy =
    options_pack.necromancy && prepareAllies( summoners, fiends, bystanders, allies, command_files );
  std::set<uint16_t> leavers = fiends;
  leavers.insert( bystanders.begin(), bystanders.end() );

  std::map<uint16_t, std::vector<uint32_t>> ally_battles;
  std::set<uint16_t> used_bystanders;
  size_t battles = 0;
  for (encounter_file_t* encounter : data_pack.encounter_files)
  {
    size_t summon_size = addSummonTo( *encounter, summons, summoners );
    if (!necromancy || !addAlliesTo( *encounter, allies, leavers, ally_battles, summon_size ))
      continue;
    battles++;
    for (uint16_t id : encounter->formation->monster_ids)
      if (bystanders.count( id ) > 0)
        used_bystanders.insert( id );
  }
  for (uint16_t monster : fiends)
  {
    const enemy_data_t& enemy = *data_pack.enemy_data.at( monster );
    bool summoner = summoners.count( monster ) > 0;
    pending_script_extensions[ monster ] = buildFiendExtension( enemy, enemy.stats_data->arena_id, ally_battles[ monster ], summoner );
  }
  std::set<uint16_t> enemies = summoners;
  enemies.insert( used_bystanders.begin(), used_bystanders.end() );
  for (uint16_t monster : enemies)
    if (fiends.count( monster ) == 0)
      pending_script_extensions[ monster ] = buildEnemyExtension(
        *data_pack.enemy_data.at( monster ), summoners.count( monster ) > 0, used_bystanders.count( monster ) > 0 );
  if (!necromancy)
    return;
  for (const auto& [kernel_folder, bytes] : command_files)
  {
    std::string output = OUTPUT_FOLDER + prefix + kernel_folder;
    std::filesystem::create_directories( output );
    bytes_mapper_t::writeBytesToNewFile( bytes, output + "command.bin" );
  }
  writeFiendCallList( allies );
  writeFpTextureList();
  printf( "%zu fiends can be allies; %zu battles have allies waiting\n", allies.size(), battles );
}

// For ffxrando-hook.dll: a line per fiend call command, with the fiend and its arena index, in hex.
void randomizer_t::writeFiendCallList( const std::vector<uint16_t>& allies ) const
{
  std::ofstream list( OUTPUT_FOLDER + FIEND_CALL_LIST_FILE, std::ios::trunc );
  for (size_t i = 0; i < allies.size(); i++)
  {
    uint16_t monster = allies[ i ];
    list << std::hex << FIRST_FIEND_CALL_COMMAND + i << " " << monster << " "
         << data_pack.enemy_data.at( monster )->stats_data->arena_id << "\n";
  }
  if (!list)
    throw std::runtime_error( "could not write " + OUTPUT_FOLDER + FIEND_CALL_LIST_FILE );
}

// For ffxrando-hook.dll: a line per monster whose model has fp textures, in hex.
void randomizer_t::writeFpTextureList() const
{
  std::ofstream list( OUTPUT_FOLDER + FP_TEXTURE_LIST_FILE, std::ios::trunc );
  for (uint16_t monster : fp_texture_monsters)
    list << std::hex << monster << "\n";
  if (!list)
    throw std::runtime_error( "could not write " + OUTPUT_FOLDER + FP_TEXTURE_LIST_FILE );
}

// The monster numbers whose model folder (mNNN) has an fp folder.
static std::set<uint16_t> fpTextureMonsters()
{
  std::filesystem::path models = INPUT_FOLDER + MONSTER_MODEL_FOLDER;
  if (!std::filesystem::is_directory( models ))
    throw std::runtime_error( "no monster models in " + models.string() + "; extract input/ from FFX_Data.vbf again" );
  std::set<uint16_t> monsters;
  for (const auto& entry : std::filesystem::directory_iterator( models ))
  {
    std::string name = entry.path().filename().string();
    bool numbered = name.size() > 1 && name[ 0 ] == 'm' &&
                    std::all_of( name.begin() + 1, name.end(), []( char c ) { return std::isdigit( static_cast< unsigned char >( c ) ) != 0; } );
    if (numbered && std::filesystem::is_directory( entry.path() / "fp" ))
      monsters.insert( static_cast< uint16_t >( std::stoi( name.substr( 1 ) ) ) );
  }
  return monsters;
}

// Places a summon in the last formation slots when an enemy can summon it; returns its size, or 0.
size_t randomizer_t::addSummonTo( encounter_file_t& encounter, const std::vector<std::vector<uint16_t>>& summons,
                                const std::set<uint16_t>& summoners )
{
  std::vector<uint16_t>& ids = encounter.formation->monster_ids;
  if (std::none_of( ids.begin(), ids.end(), [ & ]( uint16_t id ) { return summoners.count( id ) > 0; } ))
    return 0;
  auto is_empty = []( uint16_t id ) { return id == EMPTY_FORMATION_SLOT; };
  std::vector<std::vector<uint16_t>> fitting;
  for (const std::vector<uint16_t>& summon : summons)
    if (std::all_of( ids.end() - summon.size(), ids.end(), is_empty ))
      fitting.push_back( summon );
  if (fitting.empty())
    return 0;
  std::vector<uint16_t> summon = randomElement( fitting );
  size_t present = ids.size() - std::count_if( ids.begin(), ids.end(), is_empty );
  if (!makeRoomForSummon( encounter, present, summon.size() ))
    return 0;
  std::copy( summon.begin(), summon.end(), ids.end() - summon.size() );
  encounter.writeFormationData();
  std::string folder = OUTPUT_FOLDER + prefix + BTL_FOLDER + encounter.name;
  std::filesystem::create_directories( folder );
  encounter.writeBytesToNewFile( encounter.bytes, folder + "/" + encounter.name + ".bin" );
  printf( "Encounter %s can summon monster %d\n", encounter.name.c_str(), summon.back() );
  return summon.size();
}

// Every capturable fiend gets a script that counts any kill as a capture; those whose scripts allow
// it can also be allies. Trial builds tell which, before the battle lists are known.
bool randomizer_t::prepareAllies( const std::set<uint16_t>& summoners, std::set<uint16_t>& fiends,
                                  std::set<uint16_t>& bystanders, std::vector<uint16_t>& allies, std::map<std::string, std::vector<char>>& command_files )
{
  for (const auto& [id, enemy] : data_pack.enemy_data)
  {
    uint16_t monster = static_cast< uint16_t >( id );
    if (!isAbilityRandomizable( *enemy ))
      continue;
    bool summoner = summoners.count( monster ) > 0;
    // Random battle monsters that are no fiends, such as Mech Guard, only take the allies along.
    if (!isArenaFiend( monster ))
    {
      try
      {
        buildEnemyExtension( *enemy, summoner, true );
        bystanders.insert( monster );
      }
      catch (const std::exception& e)
      {
        std::cerr << "Monster " << monster << " keeps its battles without allies: " << e.what() << std::endl;
      }
      continue;
    }
    uint16_t arena_id = enemy->stats_data->arena_id;
    try
    {
      buildFiendExtension( *enemy, arena_id, { 0 }, summoner );
      allies.push_back( monster );
      fiends.insert( monster );
    }
    catch (const std::exception& ally_error)
    {
      try
      {
        buildFiendExtension( *enemy, arena_id, {}, summoner );
        fiends.insert( monster );
        std::cerr << "Monster " << monster << " cannot be an ally: " << ally_error.what() << std::endl;
      }
      catch (const std::exception& e)
      {
        std::cerr << "Monster " << monster << " skipped by Necromancy: " << e.what() << std::endl;
      }
    }
  }
  // The map's order is not fixed, and the picks must follow the seed alone.
  std::sort( allies.begin(), allies.end() );
  try
  {
    fp_texture_monsters = fpTextureMonsters();
    if (allies.size() < ALLY_SLOT_COUNT * 2)
      throw std::runtime_error( "too few fiends can be allies" );
    command_files = callCommandFiles( allies.size() );
  }
  catch (const std::exception& e)
  {
    std::cerr << "Necromancy skipped: " << e.what() << std::endl;
    fiends.clear();
    allies.clear();
    return false;
  }
  return true;
}

// Only battles of leavers qualify, fiends or bystanders with the script: any of them may be the last
// to die, and must take the allies along; a summon's aeon leaves no enemy behind. An ally is never one of the battle's
// enemies, whose script would make it an ally too. A summon of summon_size fills the last ally slots.
bool randomizer_t::addAlliesTo( encounter_file_t& encounter, const std::vector<uint16_t>& allies,
                                const std::set<uint16_t>& leavers, std::map<uint16_t, std::vector<uint32_t>>& ally_battles,
                                size_t summon_size )
{
  std::optional<uint32_t> battle = battleId( encounter.name );
  std::vector<uint16_t>& ids = encounter.formation->monster_ids;
  if (ids.size() != AEON_FORMATION_SLOT + 1 || summon_size >= ALLY_SLOT_COUNT)
    return false;
  size_t ally_count = ALLY_SLOT_COUNT - summon_size;
  size_t present = 0;
  for (size_t slot = 0; slot < ids.size() - summon_size; slot++)
  {
    if (ids[ slot ] == EMPTY_FORMATION_SLOT)
      continue;
    if (slot >= ALLY_FIRST_SLOT || leavers.count( ids[ slot ] ) == 0)
      return false;
    present++;
  }
  std::string file = encounter.name + ".bin";
  if (!battle || present == 0 || present > monsterPositionCapacity( encounter ) ||
       !sizeIsListed( file_size_table, file_size_offsets, file, encounter.bytes.size() ))
    return false;

  bool has_fp_textures = std::any_of( ids.begin(), ids.end(), [ & ]( uint16_t id ) { return fp_texture_monsters.count( id ) > 0; } );
  std::vector<uint16_t> picks;
  while (picks.size() < ally_count)
  {
    std::vector<uint16_t> fitting;
    for (uint16_t ally : allies)
    {
      bool enemy = std::find( ids.begin(), ids.end(), ally ) != ids.end();
      bool picked = std::find( picks.begin(), picks.end(), ally ) != picks.end();
      bool clashes = has_fp_textures && fp_texture_monsters.count( ally ) > 0;
      if (!enemy && !picked && !clashes)
        fitting.push_back( ally );
    }
    if (fitting.empty())
      return false;
    uint16_t pick = randomElement( fitting );
    has_fp_textures = has_fp_textures || fp_texture_monsters.count( pick ) > 0;
    picks.push_back( pick );
  }
  std::vector<char> areas = encounter.chunks.at( ENCOUNTER_AREAS_CHUNK ).data;
  addAllyPositions( areas, present, picks.size() );
  replaceAreas( encounter, areas );
  changeFileSize( file, encounter.bytes.size() );
  for (size_t i = 0; i < picks.size(); i++)
  {
    ids.at( ALLY_FIRST_SLOT + i ) = picks[ i ];
    ally_battles[ picks[ i ] ].push_back( *battle );
  }
  encounter.writeFormationData();
  std::string folder = OUTPUT_FOLDER + prefix + BTL_FOLDER + encounter.name;
  std::filesystem::create_directories( folder );
  encounter.writeBytesToNewFile( encounter.bytes, folder + "/" + file );
  std::string waiting;
  for (uint16_t pick : picks)
    waiting += " " + std::to_string( pick );
  printf( "Encounter %s has allies%s waiting\n", encounter.name.c_str(), waiting.c_str() );
  return true;
}

void randomizer_t::applyScriptExtension( enemy_data_t* enemy )
{
  int id = std::stoi( enemy->monster_id );
  auto found = pending_script_extensions.find( id );
  if (found == pending_script_extensions.end())
    return;
  enemy->extendScript( found->second );
  changeFileSize( monsterFileName( *enemy ), enemy->bytes.size() );
}
