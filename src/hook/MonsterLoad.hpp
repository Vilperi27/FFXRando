#pragma once
#include <cstdint>

// Finishes mid-battle monster loads once their models are ready.
void installMonsterLoad();

// Loads a monster into a filled monster slot mid-battle; false while another load is under way.
bool loadMonster( int slot, uint16_t monster );
