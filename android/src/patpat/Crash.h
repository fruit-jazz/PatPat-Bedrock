#pragma once
// Remembers what the mod was doing when the game crashed, to show it on the next start: a phone gives no other
// way to find out. A step the game crashed in is left out from then on, until the next version of the mod.

#include <filesystem>
#include <string>

namespace patpat::crash {

enum Step { Swing, Squash, Hand, Sound, Network, StepCount };

// Reads what the last crash left behind.
void load(std::filesystem::path const& directory);

// Starts watching for crashes, once. Late, so it comes before the game's own crash handler.
void watch();

// A mob was tapped: a crash within the next seconds is worth a record even outside the steps below.
void tapped();

bool isAllowed(Step step);

// What happened before, for the screen. Empty if nothing did.
std::string const& report();

// Marks this thread as busy with a step.
class Scope {
public:
    explicit Scope(Step step);
    ~Scope();
    Scope(Scope const&)            = delete;
    Scope& operator=(Scope const&) = delete;

private:
    Step mStep;
    int  mBefore;
};

} // namespace patpat::crash
