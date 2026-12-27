#pragma once
// The sound of a pat. Played by the mod itself through Android, not by the game's sound engine.

#include "Animations.h"

namespace patpat::sound {

// Returns at once: the work is done on a thread of its own.
void play(animations::PatSound sound, float pitch = 1, float volume = 1);

// How fast a sound is read to be heard at another pitch on this output, in source samples per output sample.
double stepFor(int soundRate, int outputRate, double pitch);

// Adds a piece of a sound to the output. `position` moves on; false once the sound is over.
bool mix(short const* samples, int count, double& position, double step, float volume, float* output, int frames);

} // namespace patpat::sound
