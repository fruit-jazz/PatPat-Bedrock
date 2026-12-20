#pragma once

#include <functional>
#include <optional>
#include <string>

class MinecraftUIRenderContext;

namespace patpat {
struct Animation;
struct Config;
} // namespace patpat

// The look and behaviour of the settings menu. It knows nothing about the game's screens and input: Menu.cpp
// hosts it, gathers the input of every frame and provides the actions.

namespace patpat::ui {

struct Point {
    float x = 0, y = 0;
};

struct MenuFrame {
    MinecraftUIRenderContext& context;
    Config&                   config;
    std::string               version;

    // In GUI units.
    float                width = 0, height = 0;
    Point                pointer;
    std::optional<Point> click;        // left button pressed since the last frame
    bool                 held  = false; // left button is down
    int                  wheel = 0;     // mouse wheel steps, positive is up
    int                  tab   = 0;     // pages to move by with Tab
    double               now   = 0;     // seconds, steadily growing

    std::function<void()>                 changed; // the config was changed
    std::function<void()>                 turnedOff;
    std::function<void()>                 close;
    std::function<void()>                 clickSound;
    std::function<void(Animation const&, float pitch)> playPat; // the animation's sound
    std::function<std::string(std::string const&)>     playerFace; // texture of a player's face, by name
};

void drawMenuView(MenuFrame& frame);
void resetMenuView(); // the menu was opened again
bool menuViewBack();  // Esc: false when there is nothing to go back from, so the menu should close

} // namespace patpat::ui
