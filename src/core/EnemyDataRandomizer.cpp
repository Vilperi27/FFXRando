#include "Randomizer.hpp"


void randomizer_t::randomizeEnemyDrops( enemy_data_t* enemy )
{
  enemy_loot_data_t& loot = *enemy->loot_data;
  if (options_pack.keep_things_sane)
  {
    if (loot.gil > 0)
      loot.gil = normal<uint16_t>( loot.gil, loot.gil / 2, loot.gil * 0.05, static_cast< uint16_t >( std::min<double>( loot.gil * 3, UINT16_MAX ) ) );
    else
      loot.gil = 0;
    if (loot.ap > 0)
      loot.ap = normal<uint16_t>( loot.ap, loot.ap / 2, loot.ap * 0.05, static_cast< uint16_t >( std::min<double>( loot.ap * 3, UINT16_MAX ) ) );
    else
      loot.ap = 0;
    if (loot.ap_overkill > 0)
      loot.ap_overkill = normal<uint16_t>( loot.ap_overkill, loot.ap_overkill / 2, loot.ap_overkill * 0.05, static_cast< uint16_t >( std::min<double>( loot.ap_overkill * 3, UINT16_MAX ) ) );
    else
      loot.ap_overkill = 0;
  }
  else
  {
    loot.gil = uniform<uint16_t>( 1, UINT16_MAX );
    loot.ap = uniform<uint16_t>( 1, UINT16_MAX );
    loot.ap_overkill = uniform<uint16_t>( 1, UINT16_MAX );
  }

  // Normal Item Drop
  item_t* normal_drop = getRandomItem();
  int normal_drop_quantity = getRandomItemQuantity( normal_drop );
  loot.primary_normal_drop = normal_drop->id;
  loot.n_primary_normal_drop = normal_drop_quantity;

  // Rare Item Drop
  item_t* rare_drop = getRandomItem();
  int rare_drop_quantity = getRandomItemQuantity( rare_drop );
  loot.primary_normal_drop_rare = rare_drop->id;
  loot.n_primary_normal_drop_rare = rare_drop_quantity;

  // Secondary Item Drop
  item_t* secondary_normal_drop = getRandomItem();
  int secondary_normal_drop_quantity = getRandomItemQuantity( secondary_normal_drop );
  loot.secondary_normal_drop = secondary_normal_drop->id;
  loot.n_secondary_normal_drop = secondary_normal_drop_quantity;

  // Secondary Rare Item Drop
  item_t* secondary_rare_drop = getRandomItem();
  int secondary_rare_drop_quantity = getRandomItemQuantity( secondary_rare_drop );
  loot.secondary_normal_drop_rare = secondary_rare_drop->id;
  loot.n_secondary_normal_drop_rare = secondary_rare_drop_quantity;

  // Normal Overkill Drop
  item_t* normal_overkill_drop = getRandomItem();
  int normal_overkill_drop_quantity = getRandomItemQuantity( normal_overkill_drop );
  loot.primary_normal_drop_overkill = normal_overkill_drop->id;
  loot.n_primary_normal_drop_overkill = normal_overkill_drop_quantity;

  // Rare Overkill Drop
  item_t* rare_overkill_drop = getRandomItem();
  int rare_overkill_drop_quantity = getRandomItemQuantity( rare_overkill_drop );
  loot.primary_normal_drop_overkill_rare = rare_overkill_drop->id;
  loot.n_primary_normal_drop_overkill_rare = rare_overkill_drop_quantity;

  // Secondary Overkill Drop
  item_t* secondary_overkill_drop = getRandomItem();
  int secondary_overkill_drop_quantity = getRandomItemQuantity( secondary_overkill_drop );
  loot.secondary_normal_drop_overkill = secondary_overkill_drop->id;
  loot.n_secondary_normal_drop_overkill = secondary_overkill_drop_quantity;

  // Secondary Rare Overkill Drop
  item_t* secondary_rare_overkill_drop = getRandomItem();
  int secondary_rare_overkill_drop_quantity = getRandomItemQuantity( secondary_rare_overkill_drop );
  loot.secondary_normal_drop_overkill_rare = secondary_rare_overkill_drop->id;
  loot.n_secondary_normal_drop_overkill_rare = secondary_rare_overkill_drop_quantity;

  if (options_pack.keep_things_sane && loot.primary_drop_chance > 0)
    loot.primary_drop_chance = normal<uint8_t>( loot.primary_drop_chance, loot.primary_drop_chance / 2, 0, 255 );
  else
    loot.primary_drop_chance = uniform<uint8_t>( 0, 255 );

  if (options_pack.keep_things_sane && loot.secondary_drop_chance > 0)
    loot.secondary_drop_chance = normal<uint8_t>( loot.secondary_drop_chance, loot.secondary_drop_chance / 2, 0, 255 );
  else
    loot.secondary_drop_chance = uniform<uint8_t>( 0, 255 );

  loot.writeToBytes();
  enemy->loot_data = &loot;
  enemy->writeLootData( loot );
};

void randomizer_t::randomizeEnemySteal( enemy_data_t* enemy )
{
  enemy_loot_data_t& loot = *enemy->loot_data;
  item_t* steal_item = getRandomItem();
  int steal_item_quantity = getRandomItemQuantity( steal_item );
  item_t* rare_steal_item = getRandomItem();
  int rare_steal_item_quantity = getRandomItemQuantity( rare_steal_item );
  loot.steal_chance = 255;
  loot.steal_item = steal_item->id;
  loot.steal_item_rare = rare_steal_item->id;
  loot.n_steal_item = steal_item_quantity;
  loot.n_steal_item_rare = rare_steal_item_quantity;
  if (loot.n_gil_steal > 0)
  {
    if (options_pack.keep_things_sane)
      loot.n_gil_steal = normal<uint8_t>( loot.n_gil_steal, loot.n_gil_steal / 2, 1, UINT8_MAX );
    else
      loot.n_gil_steal = uniform<uint8_t>( 1, UINT8_MAX );
  }
  loot.writeToBytes();
  enemy->loot_data = &loot;
  enemy->writeLootData( loot );
}

void randomizer_t::randomizeEnemyBribe( enemy_data_t* enemy )
{
  enemy_loot_data_t& loot = *enemy->loot_data;
  item_t* bribe_item = getRandomItem();
  int bribe_item_quantity = getRandomItemQuantity( bribe_item );
  loot.bribe_item = bribe_item->id;
  loot.n_bribe_item = bribe_item_quantity;
  loot.writeToBytes();
  enemy->loot_data = &loot;
  enemy->writeLootData( loot );
}

void randomizer_t::randomizeEnemyStatsNormal( enemy_data_t* enemy )
{
  int m_id = std::stoi( enemy->monster_id );
  if (m_id == MON_TREASURE_CHEST_01 || m_id == MON_TREASURE_CHEST_TUTORIAL)
    return;
  enemy_stat_data_t& stats = *enemy->stats_data;
  if (stats.hp <= 1)
    return;
  if (stats.hp > 1)
    stats.hp = normal<uint32_t>( stats.hp, stats.hp / 2, std::floor( stats.hp * 0.5 ), stats.hp * 3 );
  if (stats.hp < 50)
    stats.hp = 50;
  stats.mp = normal<uint32_t>( stats.mp, stats.mp / 2, 1, 999 );
  stats.overkill_threshold = normal<uint32_t>( stats.overkill_threshold / 2, stats.overkill_threshold, 1, 99999 );
  if (options_pack.keep_things_sane)
  {
    double mult = 5 / 3;
    stats.str = normal<uint8_t>( stats.str, stats.str / 3, stats.str / 3, std::clamp( static_cast< int >( std::round( stats.str * mult ) ), 0, 255 ) );
    stats.def = normal<uint8_t>( stats.def, stats.def / 3, stats.def / 3, std::clamp( static_cast< int >( std::round( stats.def * mult ) ), 0, 255 ) );
    stats.mag = normal<uint8_t>( stats.mag, stats.mag / 3, stats.mag / 3, std::clamp( static_cast< int >( std::round( stats.mag * mult ) ), 0, 255 ) );
    stats.mdef = normal<uint8_t>( stats.mdef, stats.mdef / 3, stats.mdef / 3, std::clamp( static_cast< int >( std::round( stats.mdef * mult ) ), 0, 255 ) );
    stats.agi = normal<uint8_t>( stats.agi, stats.agi / 3, stats.agi / 3, std::clamp( static_cast< int >( std::round( stats.agi * mult ) ), 0, 255 ) );
    stats.acc = normal<uint8_t>( stats.acc, stats.acc / 3, stats.acc / 3, std::clamp( static_cast< int >( std::round( stats.acc * mult ) ), 0, 255 ) );
  }
  else
  {
    stats.str = normal<uint8_t>( stats.str, stats.str / 2, 0, UINT8_MAX );
    stats.def = normal<uint8_t>( stats.def, stats.def / 2, 0, UINT8_MAX );
    stats.mag = normal<uint8_t>( stats.mag, stats.mag / 2, 0, UINT8_MAX );
    stats.mdef = normal<uint8_t>( stats.mdef, stats.mdef / 2, 0, UINT8_MAX );
    stats.agi = normal<uint8_t>( stats.agi, stats.agi / 2, 0, UINT8_MAX );
    stats.acc = normal<uint8_t>( stats.acc, stats.acc / 2, 0, UINT8_MAX );
  }
  stats.flags1.bits.armored = rand() % 4 == 0;
  stats.writeToBytes();
  enemy->stats_data = &stats;
  enemy->writeStatsData( stats );
}

void randomizer_t::addEnemyDefenses( enemy_data_t* enemy )
{
  enemy_stat_data_t& stats = *enemy->stats_data;
  if (stats.hp <= 1)
    return;
  def_pool.push_back( stats.def );
  mdef_pool.push_back( stats.mdef );
  eva_pool.push_back( stats.eva );
}

void randomizer_t::randomizeEnemyStatsDefensiveNormalization( enemy_data_t* enemy )
{
  int m_id = std::stoi( enemy->monster_id );
  if (m_id == MON_TREASURE_CHEST_01 || m_id == MON_TREASURE_CHEST_TUTORIAL)
    return;
  enemy_stat_data_t& stats = *enemy->stats_data;
  if (stats.hp <= 1)
    return;

  if (stats.mp > 0)
    stats.mp = normal<uint32_t>( stats.mp, stats.mp / 2, 1, 999 );

  stats.overkill_threshold = normal<uint32_t>( stats.overkill_threshold, stats.overkill_threshold / 2, 1, UINT32_MAX );

  std::uniform_int_distribution<size_t> dist( 0, def_pool.size() - 1 );
  uint8_t def = def_pool[ dist( rng ) ];
  stats.def = def;
  double def_factor = 1;
  if (def != 0)
    def_factor = ( 1.0 - ( def / 255.0 ) / 3 );

  std::uniform_int_distribution<size_t> dist2( 0, mdef_pool.size() - 1 );
  uint8_t mdef = mdef_pool[ dist2( rng ) ];
  stats.mdef = mdef;
  double mdef_factor = 1;
  if (mdef != 0)
    mdef_factor = ( 1.0 - ( mdef / 255.0 ) / 3 );

  std::uniform_int_distribution<size_t> dist3( 0, eva_pool.size() - 1 );
  uint8_t eva = eva_pool[ dist3( rng ) ];
  stats.eva = eva;
  double evasion_factor = 1;
  if (eva != 0)
    evasion_factor = ( 1.0 - ( eva / 255.0 ) / 3 );

  double defensive_factor = ( def_factor + mdef_factor + evasion_factor ) * 2;
  if (defensive_factor < 0.33)
    stats.flags1.bits.armored = 0;
  else
    stats.flags1.bits.armored = rand() % 4 == 0;

  uint32_t base_hp = 1;
  if (stats.hp > 1)
    base_hp = stats.hp * defensive_factor;
  if (base_hp <= 1)
    base_hp = 50;
  uint32_t hp = normal<uint32_t>( base_hp, base_hp / 2, 50, UINT32_MAX );
  stats.hp = hp;
  if (stats.hp < 50)
    stats.hp = 50;
  double mult = 5 / 3;
  stats.str = normal<uint8_t>( stats.str, stats.str / 3, stats.str / 3, std::clamp( static_cast< int >( std::round( stats.str * mult ) ), 0, 255 ) );
  stats.mag = normal<uint8_t>( stats.mag, stats.mag / 3, stats.mag / 3, std::clamp( static_cast< int >( std::round( stats.mag * mult ) ), 0, 255 ) );
  stats.agi = normal<uint8_t>( stats.agi, stats.agi / 3, stats.agi / 3, std::clamp( static_cast< int >( std::round( stats.agi * mult ) ), 0, 255 ) );
  stats.acc = normal<uint8_t>( stats.acc, stats.acc / 3, stats.acc / 3, std::clamp( static_cast< int >( std::round( stats.acc * mult ) ), 0, 255 ) );
  enemy->loot_data->gil /= defensive_factor;
  enemy->loot_data->ap /= defensive_factor;
  stats.writeToBytes();
  enemy->stats_data = &stats;
  enemy->writeStatsData( stats );
}

void randomizer_t::shuffleEnemyStats( enemy_data_t* enemy )
{
  int m_id = std::stoi( enemy->monster_id );
  if (m_id == MON_TREASURE_CHEST_01 || m_id == MON_TREASURE_CHEST_TUTORIAL)
    return;
  enemy_stat_data_t& stats = *enemy->stats_data;
  if (stats.hp <= 1)
    return;
  // Pick a random index to pull the stats from
  std::uniform_int_distribution<size_t> dist( 0, data_pack.enemy_data.size() - 1 );
  int index = dist( rng );
  if (stats.hp > 1)
    stats.hp = normal<uint32_t>( stats.hp, stats.hp / 2, 50, UINT32_MAX );
  if (stats.hp < 50)
    stats.hp = 50;
  stats.mp = normal<uint32_t>( stats.mp, stats.mp / 2, 1, 9999 );
  stats.overkill_threshold = normal<uint32_t>( stats.overkill_threshold / 2, stats.overkill_threshold, 1, UINT32_MAX );
  stats.str = normal<uint8_t>( stats.str, stats.str / 2, 0, UINT8_MAX );
  stats.def = def_pool[ index ];
  stats.mdef = mdef_pool[ index ];
  stats.eva = eva_pool[ index ];
  stats.flags1.bits.armored = rand() % 4 == 0;
  stats.agi = normal<uint8_t>( stats.agi, stats.agi / 2, 0, UINT8_MAX );
  stats.luck = normal<uint8_t>( stats.luck, stats.luck / 2, 0, UINT8_MAX );
  stats.acc = normal<uint8_t>( stats.acc, stats.acc / 2, 0, UINT8_MAX );
  stats.writeToBytes();
  enemy->stats_data = &stats;
  enemy->writeStatsData( stats );
}

void randomizer_t::randomizeEnemyElementalAffinities( enemy_data_t* enemy )
{
  enemy_stat_data_t& stats = *enemy->stats_data;
  if (stats.hp <= 1)
    return;

  int fire_roll = uniform<int>( 0, 69 );
  int ice_roll = uniform<int>( 0, 69 );
  int lightning_roll = uniform<int>( 0, 69 );
  int water_roll = uniform<int>( 0, 69 );
  int holy_roll = uniform<int>( 0, 69 );

  stats.element_weakness_flags.bits.fire = fire_roll < 20;
  stats.element_weakness_flags.bits.ice = ice_roll < 20;
  stats.element_weakness_flags.bits.lightning = lightning_roll < 20;
  stats.element_weakness_flags.bits.water = water_roll < 20;
  stats.element_weakness_flags.bits.holy = holy_roll < 20;

  stats.element_resist_flags.bits.fire = fire_roll < 25 && fire_roll >= 20;
  stats.element_resist_flags.bits.ice = ice_roll < 25 && ice_roll >= 20;
  stats.element_resist_flags.bits.lightning = lightning_roll < 25 && lightning_roll >= 20;
  stats.element_resist_flags.bits.water = water_roll < 25 && water_roll >= 20;
  stats.element_resist_flags.bits.holy = holy_roll < 25 && holy_roll >= 20;

  stats.element_immune_flags.bits.fire = fire_roll < 30 && fire_roll >= 25;
  stats.element_immune_flags.bits.ice = ice_roll < 30 && ice_roll >= 25;
  stats.element_immune_flags.bits.lightning = lightning_roll < 30 && lightning_roll >= 25;
  stats.element_immune_flags.bits.water = water_roll < 30 && water_roll >= 25;
  stats.element_immune_flags.bits.holy = holy_roll < 30 && holy_roll >= 25;

  stats.element_absorb_flags.bits.fire = fire_roll < 35 && fire_roll >= 30;
  stats.element_absorb_flags.bits.ice = ice_roll < 35 && ice_roll >= 30;
  stats.element_absorb_flags.bits.lightning = lightning_roll < 35 && lightning_roll >= 30;
  stats.element_absorb_flags.bits.water = water_roll < 35 && water_roll >= 30;
  stats.element_absorb_flags.bits.holy = holy_roll < 35 && holy_roll >= 30;

  stats.writeToBytes();
  enemy->stats_data = &stats;
  enemy->writeStatsData( stats );
}

void randomizer_t::randomizeEnemyGearDrops( enemy_data_t* enemy )
{
  enemy_loot_data_t& loot = *enemy->loot_data;
  if (options_pack.keep_things_sane)
  {
    loot.gear_slot_count_byte = uniform<uint8_t>( 0, 16 );
    loot.gear_ability_count_byte = uniform<uint8_t>( 0, 16 );
  }
  else
  {
    loot.gear_slot_count_byte = uniform<uint8_t>( 0, 20 );
    loot.gear_ability_count_byte = uniform<uint8_t>( 0, 20 );
  }

  if (options_pack.keep_things_sane && loot.gear_drop_chance > 0)
    loot.gear_drop_chance = normal<uint8_t>( loot.gear_drop_chance, loot.gear_drop_chance / 2, 0, 101 );
  else
    loot.gear_drop_chance = uniform<uint8_t>( 0, 255 );

  if (options_pack.randomize_weapon_attack_power && loot.gear_attack_power > 0)
  {
    if (options_pack.keep_things_sane)
      loot.gear_attack_power = normal<uint8_t>( loot.gear_attack_power, loot.gear_attack_power / 2, 1, 24 );
    else
      loot.gear_attack_power = uniform<uint8_t>( 1, 100 );
  }

  if (options_pack.randomize_weapon_crit && loot.gear_crit_bonus > 0)
  {
    if (options_pack.keep_things_sane)
      loot.gear_crit_bonus = normal<uint8_t>( loot.gear_crit_bonus, loot.gear_crit_bonus / 2, 0, 100 );
    else
      loot.gear_crit_bonus = uniform<uint8_t>( 1, 100 );
  }

  if (options_pack.randomize_weapon_damage_formula && loot.gear_damage_calc > 0)
    loot.gear_damage_calc = getRandomFormula();

  if (loot.gear_damage_calc == WEAPON_FORMULA_NONE)
    loot.gear_damage_calc = WEAPON_FORMULA_STR_VS_DEF;

  for (int chr = 0; chr < 7; chr++)
    for (int i = 0; i < 8; i++)
      loot.weapon_abilities_by_char.at( chr ) = getRandomAbility();

  for (int chr = 0; chr < 7; chr++)
    for (int i = 0; i < 8; i++)
      loot.gear_abilities_by_char.at( chr ) = getRandomAbility();

  loot.writeToBytes();
  enemy->loot_data = &loot;
  enemy->writeLootData( loot );
}

// Records of a battle kernel file such as item.bin or command.bin, in ID order.
static std::vector<std::vector<char>> readKernelRecords( const std::string& filename )
{
  std::vector<char> bytes = bytes_mapper_t::fileToBytes( INPUT_FOLDER + BATTLE_KERNEL_FOLDER + filename );
  if (bytes.empty())
  {
    std::cerr << "Could not read " << filename << ", enemy abilities and items from it will not be randomized" << std::endl;
    return {};
  }

  uint16_t last_index = bytes_mapper_t::read2Bytes( bytes, KERNEL_LAST_INDEX_OFFSET );
  uint16_t record_size = bytes_mapper_t::read2Bytes( bytes, KERNEL_RECORD_SIZE_OFFSET );
  uint32_t data_start = bytes_mapper_t::read4Bytes( bytes, KERNEL_DATA_START_OFFSET );
  std::vector<std::vector<char>> records;
  for (uint32_t i = 0; i <= last_index; i++)
  {
    size_t start = data_start + i * record_size;
    if (start + record_size > bytes.size())
      break;
    records.emplace_back( bytes.begin() + start, bytes.begin() + start + record_size );
  }
  return records;
}

void randomizer_t::loadCommandPoolKeys( const std::string& filename, uint16_t base_id )
{
  std::vector<std::vector<char>> records = readKernelRecords( filename );
  // Player spells cost MP and monster abilities don't, so they get separate pools.
  uint16_t source_bit = base_id == COMMAND_BASE_ID ? 0x200 : 0;
  for (size_t i = 0; i < records.size(); i++)
  {
    uint8_t caster_anim = static_cast< uint8_t >( records[ i ][ COMMAND_CASTER_ANIM_OFFSET ] );
    bool targets_enemies = ( records[ i ][ COMMAND_TARGETING_OFFSET ] & TARGETING_ENEMIES_FLAG ) != 0;
    uint16_t key = source_bit | ( targets_enemies ? 0x100 : 0 ) | caster_anim;
    command_pool_keys[ static_cast< uint16_t >( base_id + i ) ] = key;
  }
}

void randomizer_t::loadBattleItems()
{
  // Items usable in battle can target something and have an effect animation.
  std::vector<std::vector<char>> records = readKernelRecords( "item.bin" );
  for (size_t i = 0; i < records.size(); i++)
  {
    bool can_target = ( records[ i ][ COMMAND_TARGETING_OFFSET ] & TARGETING_ENABLED_FLAG ) != 0;
    bool has_effect = bytes_mapper_t::read2Bytes( records[ i ], COMMAND_EFFECT_ANIM_OFFSET ) != 0;
    if (can_target && has_effect)
      battle_items.push_back( static_cast< uint16_t >( ITEM_BASE_ID + i ) );
  }
}

void randomizer_t::addEnemyItemUse( enemy_data_t* enemy )
{
  if (!isAbilityRandomizable( *enemy ) || battle_items.empty())
    return;

  // Only monsters with another action keep attacking after one action becomes an item.
  std::set<uint16_t> actions;
  for (size_t offset : enemy->findPerformedCommandOffsets())
    actions.insert( bytes_mapper_t::read2Bytes( enemy->script, offset ) );
  std::vector<targeted_command_site_t> sites = enemy->findPartyTargetedCommandSites();
  if (actions.size() < 2 || sites.empty())
    return;

  const targeted_command_site_t& site = randomElement( sites );
  uint16_t item = randomElement( battle_items );
  enemy->writeScriptWord( site.command_offset, item );
  enemy->writeScriptWord( site.group_offset, BTL_CHR_ALL_ACTORS );
  printf( "Monster %s may now use item %#06x on anyone\n", enemy->monster_id.c_str(), item );
}

bool randomizer_t::isAbilityRandomizable( const enemy_data_t& enemy ) const
{
  // Same eligibility as encounter randomization, which keeps tutorial and story-scripted fights intact.
  uint16_t id = static_cast< uint16_t >( std::stoi( enemy.monster_id ) );
  return std::find( random_monster_encounter_ids.begin(), random_monster_encounter_ids.end(), id ) != random_monster_encounter_ids.end();
}

void randomizer_t::populateMonsterCommandPools()
{
  loadCommandPoolKeys( "command.bin", COMMAND_BASE_ID );
  loadCommandPoolKeys( "monmagic1.bin", MONMAGIC1_BASE_ID );
  loadCommandPoolKeys( "monmagic2.bin", MONMAGIC2_BASE_ID );

  // Pool only commands some monster actually performs. Pools share a caster animation, so the
  // replacement uses a motion slot the monster's model is likely to have, and a target side.
  std::map<uint16_t, std::set<uint16_t>> pools;
  for (auto& enemy : data_pack.enemy_data)
  {
    if (!isAbilityRandomizable( *enemy.second ))
      continue;
    for (size_t offset : enemy.second->findPerformedCommandOffsets())
    {
      uint16_t command = bytes_mapper_t::read2Bytes( enemy.second->script, offset );
      auto key = command_pool_keys.find( command );
      if (key != command_pool_keys.end())
        pools[ key->second ].insert( command );
    }
  }

  for (auto& [key, commands] : pools)
    commands_by_pool[ key ] = std::vector<uint16_t>( commands.begin(), commands.end() );
}

void randomizer_t::randomizeEnemyAbilities( enemy_data_t* enemy )
{
  if (!isAbilityRandomizable( *enemy ))
    return;

  // Same original command maps to the same replacement throughout one monster's script.
  std::unordered_map<uint16_t, uint16_t> replacements;
  for (size_t offset : enemy->findPerformedCommandOffsets())
  {
    uint16_t original = bytes_mapper_t::read2Bytes( enemy->script, offset );
    auto key = command_pool_keys.find( original );
    if (key == command_pool_keys.end())
      continue;

    auto [replacement, inserted] = replacements.try_emplace( original, original );
    if (inserted)
      replacement->second = randomElement( commands_by_pool.at( key->second ) );
    enemy->writeScriptWord( offset, replacement->second );
  }
}

// An earlier run in this session changed the loaded data; its script code must not be added twice.
void randomizer_t::restoreOriginalEnemies()
{
  for (auto& [id, enemy] : data_pack.enemy_data)
  {
    const enemy_data_t& original = *data_pack.unmodified_enemy_data.at( id );
    delete enemy;
    enemy = new enemy_data_t( original.monster_id, original.bytes );
  }
  for (encounter_file_t*& encounter : data_pack.encounter_files)
  {
    std::string name = encounter->name;
    std::vector<char> bytes = bytes_mapper_t::fileToBytes( INPUT_FOLDER + BTL_FOLDER + name + "/" + name + ".bin" );
    delete encounter;
    encounter = new encounter_file_t( bytes, name );
  }
}

void randomizer_t::doEnemyRandomization()
{
  if (!options_pack.randomize_enemy_drops && !options_pack.randomize_enemy_steals && !options_pack.randomize_enemy_bribes && !options_pack.randomize_enemy_gear_drops &&
       !options_pack.randomize_enemy_stats && !options_pack.randomize_enemy_stats_defensive && !options_pack.randomize_enemy_stats_shuffle &&
       !options_pack.randomize_enemy_elemental_affinities && !options_pack.randomize_enemy_abilities && !options_pack.enemies_use_items && !options_pack.enemies_summon &&
       !options_pack.swap_random_stats && !options_pack.scale_encounter_stats)
    return;

  doRandomEcnounterRandomization();

  // Generate the enemy defensive stats pool before going into the main loop
  if (options_pack.randomize_enemy_stats_defensive || options_pack.randomize_enemy_stats_shuffle)
    for (auto& enemy : data_pack.enemy_data)
      addEnemyDefenses( enemy.second );

  if (options_pack.randomize_enemy_abilities)
    populateMonsterCommandPools();
  if (options_pack.enemies_use_items)
    loadBattleItems();
  if (options_pack.enemies_summon)
    addEnemySummons();

  for (auto& enemy : data_pack.enemy_data)
  {
    if (options_pack.randomize_enemy_drops)
    {
      printf( "Randomizing Enemy Drops for monster %s\n", enemy.second->monster_id.c_str() );
      randomizeEnemyDrops( enemy.second );
    }
    if (options_pack.randomize_enemy_steals)
    {
      printf( "Randomizing Enemy Steals for monster %s\n", enemy.second->monster_id.c_str() );
      randomizeEnemySteal( enemy.second );
    }
    if (options_pack.randomize_enemy_bribes)
    {
      printf( "Randomizing Enemy Bribes for monster %s\n", enemy.second->monster_id.c_str() );
      randomizeEnemyBribe( enemy.second );
    }
    if (options_pack.randomize_enemy_gear_drops)
    {
      printf( "Randomizing Enemy Gear Drops for monster %s\n", enemy.second->monster_id.c_str() );
      randomizeEnemyGearDrops( enemy.second );
    }
    if (options_pack.randomize_enemy_stats)
    {
      printf( "Randomizing Enemy Stats for monster %s\n", enemy.second->monster_id.c_str() );
      randomizeEnemyStatsNormal( enemy.second );
    }
    if (options_pack.randomize_enemy_stats_defensive)
    {
      printf( "Randomizing Enemy Defensive for monster %s\n", enemy.second->monster_id.c_str() );
      randomizeEnemyStatsDefensiveNormalization( enemy.second );
    }
    if (options_pack.randomize_enemy_stats_shuffle)
    {
      printf( "Shuffling Enemy Stats for monster %s\n", enemy.second->monster_id.c_str() );
      shuffleEnemyStats( enemy.second );
    }
    if (options_pack.randomize_enemy_elemental_affinities)
    {
      printf( "Randomizing Enemy Elemental Affinities for monster %s\n", enemy.second->monster_id.c_str() );
      randomizeEnemyElementalAffinities( enemy.second );
    }
    if (options_pack.randomize_enemy_abilities)
    {
      printf( "Randomizing Enemy Abilities for monster %s\n", enemy.second->monster_id.c_str() );
      randomizeEnemyAbilities( enemy.second );
    }
    if (options_pack.enemies_use_items)
      addEnemyItemUse( enemy.second );
    // Last, because it moves the chunks the edits above write into.
    if (options_pack.enemies_summon)
      applyScriptExtension( enemy.second );

    printf( "Reconstructing files for for monster %s\n", enemy.second->monster_id.c_str() );
    std::string pathstr = OUTPUT_FOLDER + prefix + MONSTER_FOLDER + "_m" + enemy.second->monster_id;
    std::filesystem::path path = pathstr;
    std::filesystem::create_directories( path );
    std::string filepath = pathstr + "/m" + enemy.second->monster_id + ".bin";
    enemy.second->writeBytesToNewFile( enemy.second->bytes, filepath );
  }
  if (!file_size_table.empty())
    writeFileSizeTable();
}