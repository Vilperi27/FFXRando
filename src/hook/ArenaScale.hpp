#pragma once
#include "Raycast.hpp"

// Hooks Phyre's visibility job, which sets where the arena is drawn.
void installArenaScale();

// Draws the arena grown by the factor around the pivot, a battle position; 1 draws it as built.
void scaleArena( float factor, const point_t& pivot );

// Drops what is known of the arena, whose pieces go with the battle.
void forgetArena();
