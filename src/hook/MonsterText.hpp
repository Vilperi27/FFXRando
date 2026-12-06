#pragma once
#include <cstddef>
#include <cstdint>

// A monster's texts in the game's language and encoding, by their offset in its text entry.
enum class monster_text_t : size_t
{
  name = 0x0,
  sensor = 0x4,
  scan = 0xc,
};

// The text, or nullptr when the game has no text table for the monster.
const char* monsterText( uint16_t number, monster_text_t text );
