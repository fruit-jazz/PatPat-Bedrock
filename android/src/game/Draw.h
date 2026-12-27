#pragma once
// Coloured rectangles in the world, through the game's own Tessellator.

#include "Game.h"

#include <span>

namespace game {

struct Quad {
    Vec3  corners[4]; // relative to the camera
    float r, g, b;
};

enum class DrawResult { Drawn, DrawnThroughWalls, NoFunctions, NoMaterial, NoContext };

// Only while the world is being drawn.
DrawResult drawQuads(void* screenContext, void* levelRendererPlayer, std::span<Quad const> quads, bool hideBehindWalls);

} // namespace game
