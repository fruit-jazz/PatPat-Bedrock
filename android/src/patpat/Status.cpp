#include "Status.h"

#include "Settings.h"

#include <array>
#include <mutex>
#include <string>
#include <vector>

#include <pl/ModMenu.hpp>

namespace patpat::status {
namespace {

constexpr int kTroubleTicks = 30 * 20;

std::mutex                         gMutex;
std::array<std::string, LineCount> gLines;
bool                               gIncomplete = false;
int                                gTicks      = 0;
bool                               gChanged    = false;

bool isShown(int line) {
    if (settings().status) {
        return true;
    }
    return gTicks < kTroubleTicks && (line == Crash || (line == Found && gIncomplete));
}

void show() {
    std::vector<pl::modmenu::DrawCommand> commands;
    {
        std::scoped_lock lock(gMutex);
        if (!gChanged) {
            return;
        }
        gChanged = false;
        float y  = 120;
        for (int i = 0; i < LineCount; ++i) {
            // Long lines go on below, a phone screen is narrow.
            constexpr std::size_t kWidth = 70;
            for (std::size_t from = 0; isShown(i) && from < gLines[i].size(); from += kWidth) {
                pl::modmenu::DrawCommand command;
                command.type  = pl::modmenu::DrawCommandType::Text;
                command.x     = 40;
                command.y     = y;
                command.w     = 1200;
                command.h     = 36;
                command.color = 0xFFFFFFFF;
                command.size  = 28;
                command.text  = gLines[i].substr(from, kWidth);
                commands.push_back(std::move(command));
                y += 36;
            }
        }
    }
    pl::modmenu::submitDrawCommands(menu::kModule, commands);
}

} // namespace

void set(Line line, std::string_view text) {
    std::scoped_lock lock(gMutex);
    if (gLines[line] != text) {
        gLines[line] = text;
        gChanged     = true;
    }
}

void setIncomplete(bool incomplete) {
    std::scoped_lock lock(gMutex);
    gIncomplete = incomplete;
    gChanged    = true;
}

void tick() {
    {
        std::scoped_lock lock(gMutex);
        if (gTicks < kTroubleTicks && ++gTicks == kTroubleTicks) {
            gChanged = true;
        }
    }
    show();
}

void refresh() {
    {
        std::scoped_lock lock(gMutex);
        gChanged = true;
    }
    show();
}

} // namespace patpat::status
