#pragma once
#include <filesystem>

// Fills Call's submenu with a "Call <fiend>" command for each captured fiend that can be an ally.
// The randomizer lists those commands in data/mods/ffxrando_call.txt; without it Call has no list.
void installCallMenu( const std::filesystem::path& game_folder );

// The chr of the called fiend that still fights, or -1.
int fightingAllyChr();
