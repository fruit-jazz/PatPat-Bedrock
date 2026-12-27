#pragma once
// The mobs being patted, and what a pat looks like at a given moment. Same numbers as in PatPat for Windows.

#include "Animations.h"
#include "game/Draw.h"
#include "game/Game.h"

#include <vector>

namespace patpat::pats {

// Which pat of a series this is (see Series.h), 1 if series are off; 0 if this mob was patted just a moment ago.
int start(void* mob, game::AABB const& bounds, animations::Look const& look);

// A pat by another player, not a part of any series. One of the player themself is only seen when they are: in third
// person.
void startOther(void* mob, game::AABB const& bounds, animations::Look const& look, bool isSelf);

// The time as the game's ticks and frames go. Mobs move once a tick and are drawn on the way there.
void tick();
void beginFrame();
// How much of the way from one tick to the next has passed by now, 0 to 1.
float tickPart();

// The mob is being drawn, with this much of its last step made. Returns how tall to draw it, 1 being as usual and for a
// mob that isn't being patted.
float drawn(void* mob, float part, float mobHeight);

bool isPatted(void* mob);
bool any(); // whether there is something to draw
void clear();

// What to draw over all patted mobs, as seen from the camera. True if all of them were drawn in this frame, so their
// place is exact.
bool collectQuads(game::Vec3 const& camera, std::vector<game::Quad>& quads);

// The squash and the frame of the animation, by how far the pat has gone, 0 to 1.
float scaleAt(float progress, float mobHeight);
int   frameAt(float progress, int frames);

} // namespace patpat::pats
