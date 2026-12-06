#pragma once

// Hooks the renderer cameras' projection rebuild, so their near plane can be tilted.
void installNearCulling();

// Moves the renderer's near clipping plane out, so nothing closer to the camera is drawn: it
// crosses the view's bottom edge at the bottom depth and its top edge at the top depth. Never
// nearer than the game's own plane.
void pushNearPlane( float bottom, float top );

// Puts the game's own near plane back.
void stopNearCulling();

// Half the renderer's view height over its depth, before any change to the view matrix; 0 outside
// the renderer's life.
float viewHalfHeight();
