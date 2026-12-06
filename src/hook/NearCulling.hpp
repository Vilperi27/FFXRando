#pragma once

// Moves the renderer's near clipping plane out to the distance, so nothing closer to the camera is
// drawn; never nearer than the game's own plane. Takes effect with the next projection rebuild,
// which the battle camera does every frame.
void pushNearPlane( float distance );

// Puts the game's own near plane back.
void restoreNearPlane();

// Half the renderer's view height over its depth, before any change to the view matrix; 0 outside
// the renderer's life.
float viewHalfHeight();
