#pragma once

using battle_frame_handler_t = void ( * )( bool running );

// Runs handlers at the start of every battle frame, before the game's own work; running is false
// while the battle loads or ends.
void addBattleFrameHandler( battle_frame_handler_t handler );

void installBattleFrame();
