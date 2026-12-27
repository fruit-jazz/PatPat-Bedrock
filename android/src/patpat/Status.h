#pragma once
// A few lines on the screen that say what works and what doesn't: on a phone there is no log at hand. Off by
// default, except for trouble, which shows for a while after the game starts.

#include <string_view>

namespace patpat::status {

enum Line { Found, Crash, Tap, Mob, Hand, Server, Receiving, LineCount };
void set(Line line, std::string_view text);

// Whether something the mod needs is missing in this version of the game.
void setIncomplete(bool incomplete);

// Every tick in a world: sends the lines to the screen if they changed.
void tick();

// Shows the lines again, after a setting changed.
void refresh();

} // namespace patpat::status
