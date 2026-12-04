#include "Randomizer.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>

// Enemy summons. Some enemies become summoners; battles with one get an aeon waiting hidden and
// turnless in formation slot 7, or the three Magus Sisters in slots 5 to 7. A summoner's turn may call it: the aeon then appears, hides every
// other enemy, and brings the living ones back when it dies. A summoner that dies first takes the
// waiting aeon with it, so the battle can end.
//
// Every change is code appended to the monster's script. Summoners run their own turn and death
// handlers afterwards; aeons behave as before in their own battles.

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
  constexpr size_t VBF_BLOCK_SIZE = 0x10000;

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

  constexpr uint16_t FUNC_GET_RANDOM = 0x00A9;
  constexpr uint16_t FUNC_CURRENT_BATTLE = 0x7024;
  constexpr uint16_t FUNC_READ_PROPERTY = 0x700F;
  constexpr uint16_t FUNC_WRITE_PROPERTY = 0x7018;
  constexpr uint16_t FUNC_SET_NAME_TO_CHARACTER = 0x7091;
  constexpr uint16_t FUNC_SET_SUMMONER = 0x70D5;
  constexpr uint16_t FUNC_SET_COMMAND_EFFECTS = 0x7104;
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
    void jump( const std::string& label ) { op( OPCODE_JMP, indexOf( label ) ); }
    void jumpIfFalse( const std::string& label ) { op( OPCODE_JMP_IF_FALSE, indexOf( label ) ); }
    void jumpIfTrue( const std::string& label ) { op( OPCODE_JMP_IF_TRUE, indexOf( label ) ); }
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

  // In its own battles the aeon runs its usual handler, told apart by battle ID as vanilla does.
  void emitJumpIfOwnBattle( script_assembler_t& a, const aeon_t& config, const std::string& label )
  {
    for (const own_battle_t& battle : config.own_battles)
    {
      if (battle.name == nullptr)
        continue;
      a.call( FUNC_CURRENT_BATTLE, true );
      a.pushInt( battle.map );
      a.pushInt( 16 );
      a.op( OPCODE_SHIFT_LEFT );
      a.pushInt( battle.number );
      a.op( OPCODE_ADD );
      a.op( OPCODE_EQ );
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

  // Gives a member its share of the summon's HP. Empty slots have 0 HP.
  void emitSummonHp( script_assembler_t& a, const summon_t& summon, uint16_t chr )
  {
    a.pushInt( chr );
    a.pushInt( PROP_MAX_HP );
    a.pushInt( 0 );
    for (uint16_t slot = BTL_CHR_FIRST_MONSTER; slot < firstSummonChr( summon ); slot++)
    {
      a.readProperty( slot, PROP_MAX_HP );
      a.op( OPCODE_ADD );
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
      emitMatchStrength( a, slot, PROP_STRENGTH, 1, 1 );
      emitMatchStrength( a, slot, PROP_MAGIC, 3, 4 );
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
      for (uint16_t property : PRESENCE)
        a.writeProperty( slot, property, 0 );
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

  script_extension_t buildSummonerExtension( const enemy_data_t& summoner )
  {
    handlers_t handlers = findHandlers( summoner );
    size_t worker = handlers.ai.worker;
    script_assembler_t a = extensionAssembler( summoner, handlers );
    a.labelAt( "own_turn", summoner.functionAddress( worker, handlers.on_turn ) );
    a.labelAt( "own_death", summoner.functionAddress( worker, handlers.on_death ) );

    // Turn: while an aeon waits in slot 7, a roll calls it and hands it the next turn.
    uint32_t turn = a.address();
    a.jumpUnless( AEON_BTL_CHR, PROP_GETS_TURNS, OPCODE_EQ, 0, "own_turn" );
    a.jumpUnless( AEON_BTL_CHR, PROP_HP, OPCODE_GT, 0, "own_turn" );
    a.jumpUnlessChance( SUMMON_CHANCE_PERCENT, "own_turn" );
    a.writeProperty( AEON_BTL_CHR, PROP_GETS_TURNS, 1 );
    a.writeProperty( AEON_BTL_CHR, PROP_TURN_DELAY, 0 );
    a.ret();

    // Death: a waiting aeon goes too, so it cannot hold the battle open.
    uint32_t death = a.address();
    a.jumpUnless( AEON_BTL_CHR, PROP_GETS_TURNS, OPCODE_EQ, 0, "own_death" );
    a.jumpUnless( AEON_BTL_CHR, PROP_HP, OPCODE_GT, 0, "own_death" );
    a.writeProperty( AEON_BTL_CHR, PROP_HP, 0 );
    for (uint16_t sister = AEON_BTL_CHR - 2; sister < AEON_BTL_CHR; sister++)
    {
      std::string next = "not_waiting_" + std::to_string( sister );
      a.jumpUnless( sister, PROP_GETS_TURNS, OPCODE_EQ, 0, next );
      a.jumpUnless( sister, PROP_TARGETABLE, OPCODE_EQ, 0, next );
      a.jumpUnless( sister, PROP_HP, OPCODE_GT, 0, next );
      a.writeProperty( sister, PROP_HP, 0 );
      a.label( next );
    }
    a.jump( "own_death" );
    return finish( a, handlers, { { handlers.on_turn, turn }, { handlers.on_death, death } } );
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

  // The VBF patcher can only replace a file with one of the same number of 64 KiB blocks.
  bool fitsInSameBlocks( size_t size_before, size_t size_after )
  {
    return ( size_before + VBF_BLOCK_SIZE - 1 ) / VBF_BLOCK_SIZE == ( size_after + VBF_BLOCK_SIZE - 1 ) / VBF_BLOCK_SIZE;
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

  // Makes every battle area hold the enemies and the summon. The longer position lists go to the end
  // of the areas, because other data follows the old ones.
  void addSummonPositions( std::vector<char>& areas, size_t present, size_t summon_size )
  {
    uint8_t area_count = static_cast< uint8_t >( bytes_mapper_t::read1Byte( areas, AREA_COUNT_OFFSET ) );
    for (uint8_t i = 0; i < area_count; i++)
    {
      size_t header = i * BATTLE_AREA_HEADER_LENGTH;
      size_t count = static_cast< uint8_t >( bytes_mapper_t::read1Byte( areas, header + AREA_MONSTER_POSITION_COUNT_OFFSET ) );
      if (count >= present + summon_size)
        continue;
      size_t party_count = static_cast< uint8_t >( bytes_mapper_t::read1Byte( areas, header + AREA_PARTY_POSITION_COUNT_OFFSET ) );
      std::vector<position_t> party = readPositions( areas, header, AREA_PARTY_POSITIONS_POINTER, party_count );
      std::vector<position_t> enemies = readPositions( areas, header, AREA_MONSTER_POSITIONS_POINTER, present );
      std::vector<position_t> switched = readPositions( areas, header, AREA_MONSTER_SWITCH_POSITIONS_POINTER, present );
      enemies = withSummonPositions( enemies, party, summon_size );
      switched.resize( present + summon_size, middleOf( switched ) );
      for (const auto& [pointer, positions] : { std::pair( AREA_MONSTER_POSITIONS_POINTER, enemies ), std::pair( AREA_MONSTER_SWITCH_POSITIONS_POINTER, switched ) })
      {
        bytes_mapper_t::write4Bytes( areas, header + pointer, static_cast< int >( areas.size() ) );
        const char* data = reinterpret_cast< const char* >( positions.data() );
        areas.insert( areas.end(), data, data + positions.size() * POSITION_LENGTH );
      }
      bytes_mapper_t::write1Byte( areas, header + AREA_MONSTER_POSITION_COUNT_OFFSET, static_cast< int >( present + summon_size ) );
    }
  }

  // The encounter file with its areas chunk replaced by a longer one.
  std::vector<char> withAreas( const encounter_file_t& encounter, const std::vector<char>& areas )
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
    return bytes;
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
        if (!fitsInSameBlocks( aeon.bytes.size(), aeon.extendedFileSize( extensions.back() ) ))
          throw std::runtime_error( "monster " + aeon.monster_id + " would outgrow its VBF blocks" );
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
    if (!isAbilityRandomizable( enemy ) || uniform<uint16_t>( 0, 99 ) >= SUMMONER_CHANCE_PERCENT)
      continue;
    try
    {
      script_extension_t extension = buildSummonerExtension( enemy );
      if (!fitsInSameBlocks( enemy.bytes.size(), enemy.extendedFileSize( extension ) ))
        continue;
      pending_script_extensions[ id ] = std::move( extension );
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
  auto found = file_size_offsets.find( file );
  if (present > capacity || found == file_size_offsets.end() || found->second + 4 > file_size_table.size() ||
       bytes_mapper_t::read4Bytes( file_size_table, found->second ) != encounter.bytes.size())
    return false;
  std::vector<char> areas = encounter.chunks.at( ENCOUNTER_AREAS_CHUNK ).data;
  addSummonPositions( areas, present, summon_size );
  std::vector<char> bytes = withAreas( encounter, areas );
  if (!fitsInSameBlocks( encounter.bytes.size(), bytes.size() ))
    return false;
  encounter.bytes = std::move( bytes );
  changeFileSize( file, encounter.bytes.size() );
  return true;
}

void randomizer_t::addEnemySummons()
{
  try
  {
    loadFileSizeTable();
  }
  catch (const std::exception& e)
  {
    std::cerr << "Enemy summons skipped: " << e.what() << std::endl;
    return;
  }
  std::vector<std::vector<uint16_t>> summons = prepareSummons();
  std::set<uint16_t> summoners = prepareSummoners();

  for (encounter_file_t* encounter : data_pack.encounter_files)
  {
    std::vector<uint16_t>& ids = encounter->formation->monster_ids;
    if (std::none_of( ids.begin(), ids.end(), [ & ]( uint16_t id ) { return summoners.count( id ) > 0; } ))
      continue;
    auto is_empty = []( uint16_t id ) { return id == EMPTY_FORMATION_SLOT; };
    std::vector<std::vector<uint16_t>> fitting;
    for (const std::vector<uint16_t>& summon : summons)
      if (std::all_of( ids.end() - summon.size(), ids.end(), is_empty ))
        fitting.push_back( summon );
    if (fitting.empty())
      continue;
    std::vector<uint16_t> summon = randomElement( fitting );
    size_t present = ids.size() - std::count_if( ids.begin(), ids.end(), is_empty );
    if (!makeRoomForSummon( *encounter, present, summon.size() ))
      continue;
    std::copy( summon.begin(), summon.end(), ids.end() - summon.size() );
    encounter->writeFormationData();
    std::string folder = OUTPUT_FOLDER + prefix + BTL_FOLDER + encounter->name;
    std::filesystem::create_directories( folder );
    encounter->writeBytesToNewFile( encounter->bytes, folder + "/" + encounter->name + ".bin" );
    printf( "Encounter %s can summon monster %d\n", encounter->name.c_str(), summon.back() );
  }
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
