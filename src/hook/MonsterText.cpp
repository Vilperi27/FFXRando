#include "MonsterText.hpp"
#include "Game.hpp"
#include <array>

namespace
{
  // As the battle-start loader reads them: 0x7844c0 loads three tables, split by monster number;
  // 0x7ab870(number, table, &base) finds the entry, whose words are offsets from base.
  constexpr uintptr_t LOAD_MONSTER_TEXT_TABLES = 0x7844c0;
  constexpr uintptr_t FIND_MONSTER_TEXT = 0x7ab870;
  constexpr uintptr_t MONSTER_TEXT_TABLES = 0x112ca6c;
  constexpr uint16_t SECOND_TABLE_FIRST = 0x65;
  constexpr uint16_t SECOND_TABLE_LAST = 0x65 + 0x4f;

  using load_tables_t = void( __cdecl* )();
  using find_text_t = const uint16_t*( __cdecl* )( int, const void*, const char** );
}

const char* monsterText( uint16_t number, monster_text_t text )
{
  gameFunction<load_tables_t>( LOAD_MONSTER_TEXT_TABLES )();
  size_t table_index = 2;
  if (number < SECOND_TABLE_FIRST)
    table_index = 0;
  else if (number <= SECOND_TABLE_LAST)
    table_index = 1;
  const void* table = reinterpret_cast<const void* const*>( gameAddress( MONSTER_TEXT_TABLES ) )[ table_index ];
  if (table == nullptr)
    return nullptr;
  const char* base = nullptr;
  const uint16_t* entry = gameFunction<find_text_t>( FIND_MONSTER_TEXT )( number, table, &base );
  return base + entry[ static_cast<size_t>( text ) / 2 ];
}
