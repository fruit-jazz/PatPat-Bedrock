#include "patpat/ui/MenuView.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "patpat/Animations.h"
#include "patpat/Config.h"
#include "patpat/Series.h"
#include "patpat/Stats.h"
#include "patpat/Text.h"
#include "patpat/ui/Canvas.h"

namespace patpat::ui {

namespace {

// ---------------------------------------------------------------------------------------------------------
// Pictures

constexpr float kIconSize = 9;

Icon const kPaw{{"...#.#...", "..##.##..", "#.##.##.#", "##.....##", "##.###.##", "..#####..", ".#######.", ".#######.",
                 "..##.##.."}};
Icon const kEye{{".........", "..#####..", ".##...##.", "##.###.##", "#..###..#", "##.###.##", ".##...##.", "..#####..",
                 "........."}};
Icon const kSpark{{"....#....", "....#....", "...###...", "..#####..", "#########", "..#####..", "...###...", "....#....",
                   "....#...."}};
Icon const kFace{{"#########", "#########", "#..###..#", "#..###..#", "####.####", "###...###", "###...###", "###.#.###",
                  "#########"}};
Icon const kBars{{"......##.", "......##.", "......##.", "...##.##.", "...##.##.", "...##.##.", "##.##.##.", "##.##.##.",
                  "##.##.##."}};
Icon const kGear{{"...###...", ".#.###.#.", ".#######.", "###...###", "###...###", "###...###", ".#######.", ".#.###.#.",
                  "...###..."}};
Icon const kCross{{"#.....#", ".#...#.", "..#.#..", "...#...", "..#.#..", ".#...#.", "#.....#"}};
Icon const kBack{{"...#.", "..##.", ".##..", "##...", ".##..", "..##.", "...#."}};
Icon const kCheck{{"......#", ".....##", "#...##.", "##.##..", ".###...", "..#...."}};

// Living vanilla mobs, for the "who can be patted" page.
constexpr std::array kVanillaMobs{
    "allay",          "armadillo",     "axolotl",        "bat",         "bee",           "blaze",
    "bogged",         "breeze",        "camel",          "camel_husk",  "cat",           "cave_spider",
    "chicken",        "cod",           "copper_golem",   "cow",         "creaking",      "creeper",
    "dolphin",        "donkey",        "drowned",        "elder_guardian", "ender_dragon", "enderman",
    "endermite",      "evocation_illager", "fox",        "frog",        "ghast",         "glow_squid",
    "goat",           "guardian",      "happy_ghast",    "hoglin",      "horse",         "husk",
    "iron_golem",     "llama",         "magma_cube",     "mooshroom",   "mule",          "nautilus",
    "ocelot",         "panda",         "parched",        "parrot",      "phantom",       "pig",
    "piglin",         "piglin_brute",  "pillager",       "polar_bear",  "pufferfish",    "rabbit",
    "ravager",        "salmon",        "sheep",          "shulker",     "silverfish",    "skeleton",
    "skeleton_horse", "slime",         "sniffer",        "snow_golem",  "spider",        "squid",
    "stray",          "strider",       "tadpole",        "trader_llama", "tropicalfish", "turtle",
    "vex",            "villager_v2",   "vindicator",     "wandering_trader", "warden",   "witch",
    "wither",         "wither_skeleton", "wolf",         "zoglin",      "zombie",        "zombie_horse",
    "zombie_nautilus", "zombie_pigman", "zombie_villager_v2",
};

// "minecraft:cow" -> "cow"
std::string plainId(std::string const& id) { return id.starts_with("minecraft:") ? id.substr(10) : id; }

bool isVanilla(std::string const& plain) {
    return std::ranges::any_of(kVanillaMobs, [&](char const* each) { return plain == each; });
}

// The game's spawn egg of a mob is its picture here; empty for mobs without one (players, add-ons).
std::string mobPicture(std::string const& id) {
    static std::unordered_map<std::string, std::string> const renamed{
        {"evocation_illager", "evoker"},
        {"villager_v2", "villager"},
        {"zombie_pigman", "zombified_piglin"},
        {"zombie_villager_v2", "zombie_villager"},
    };
    auto plain = plainId(id);
    if (!isVanilla(plain)) {
        return {};
    }
    auto it = renamed.find(plain);
    return "textures/items/spawn_eggs/spawn_egg_" + (it == renamed.end() ? plain : it->second);
}

std::string mobName(std::string const& id) {
    auto plain = plainId(id);
    if (plain == "player") {
        return tr("Players", "Игроки");
    }
    if (plain == "camel" && isRussianGame()) {
        return "Верблюд"; // the game itself calls it a camel rider
    }
    for (auto const& key : {"entity." + plain + ".name", "entity." + id + ".name"}) {
        if (auto name = translateKey(key); !name.empty()) {
            return name;
        }
    }
    // cave_spider -> Cave spider
    std::string name = plain.substr(plain.find(':') == std::string::npos ? 0 : plain.find(':') + 1);
    std::ranges::replace(name, '_', ' ');
    if (!name.empty()) {
        name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    }
    return name;
}

// ---------------------------------------------------------------------------------------------------------
// State

enum class Page { Home, Look, Animations, Mobs, Stats, Other, Count };
constexpr int kPages = static_cast<int>(Page::Count);

struct State {
    Page   page       = Page::Home;
    double openedAt   = -1;
    double pageSince  = -1;
    double lastFrame  = -1;
    float  dt         = 0;
    float  scroll     = 0, scrollTarget = 0;
    float  pageHeight = 0;
    std::string mob;            // the mob opened on the Mobs page, empty for the list
    float       listScroll = 0, listHeight = 0; // the list as it was left

    std::string                            dragging; // slider being dragged
    std::unordered_map<std::string, float> eased;    // animated values by widget
    std::string                            confirming;
    double                                 confirmUntil = 0;

    double patAt = -10; // last pat of the preview
    int    series = 0;           // pats the player gave it without a break
    double seriesAt = -10;
    bool   previewHeld = false;
};
State gState;

// Moves a widget's value smoothly towards `target`; the first time it starts there.
float ease(std::string const& key, float target, float speed = 16) {
    auto [it, added] = gState.eased.try_emplace(key, target);
    it->second += (target - it->second) * (1 - std::exp(-speed * gState.dt));
    if (std::abs(target - it->second) < .002F) {
        it->second = target;
    }
    return it->second;
}

float easeOut(float t) {
    t = std::clamp(t, 0.F, 1.F);
    return 1 - (1 - t) * (1 - t) * (1 - t);
}

// ---------------------------------------------------------------------------------------------------------
// Widgets

constexpr float kGap  = 4;
constexpr float kLine = 10; // from one wrapped line to the next
constexpr float kSwitchW = 20, kSwitchH = 11;

struct Ui {
    MenuFrame& frame;
    Canvas     canvas;
    Config&    config;
    Rect       page;    // visible part of the page
    float      y  = 0;  // where the next row of the page goes
    std::string tip;    // explains what the mouse is over
    bool        inPage = false;

    [[nodiscard]] bool hovers(Rect const& area) const {
        return area.contains(frame.pointer.x, frame.pointer.y)
            && (!inPage || page.contains(frame.pointer.x, frame.pointer.y)) && gState.dragging.empty();
    }
    // Takes the click if it hit the area.
    bool clicked(Rect const& area) {
        if (!frame.click || !area.contains(frame.click->x, frame.click->y)
            || (inPage && !page.contains(frame.click->x, frame.click->y))) {
            return false;
        }
        frame.click.reset();
        frame.clickSound();
        return true;
    }
    [[nodiscard]] bool visible(Rect const& area) const { return area.y < page.y + page.h && area.y + area.h > page.y; }
};

// A card that lights up under the mouse; returns how lit it is.
float card(Ui& ui, std::string const& id, Rect const& area, bool selected = false, int radius = 3) {
    float lit = ease("card/" + id, ui.hovers(area) ? 1.F : 0.F);
    if (selected) {
        ui.canvas.round(area, palette::accent, 1, radius);
        ui.canvas.round(area.inset(1), mix(palette::card, palette::accentDeep, .35F + .1F * lit), 1, radius - 1);
    } else {
        ui.canvas.round(area, mix(palette::card, palette::cardHover, lit), 1, radius);
    }
    return lit;
}

void drawSwitch(Ui& ui, std::string const& id, float x, float y, bool on) {
    float t = ease("switch/" + id, on ? 1.F : 0.F, 20);
    ui.canvas.round({x, y, kSwitchW, kSwitchH}, mix(palette::off, palette::accent, t), 1, 3);
    float knob = kSwitchH - 4;
    float at   = x + 2 + (kSwitchW - 4 - knob) * t;
    ui.canvas.round({at, y + 2, knob, knob}, mix(palette::dim, palette::white, t), 1, 2);
}

bool button(Ui& ui, std::string const& id, Rect const& area, std::string const& text, Rgb color = palette::accent) {
    float lit = ease("button/" + id, ui.hovers(area) ? 1.F : 0.F);
    ui.canvas.round(area, mix(palette::cardHover, color, .25F + .55F * lit), 1, 2);
    ui.canvas.textCenter(area.x + area.w / 2, area.y + (area.h - 9) / 2, text, mix(palette::text, palette::white, lit), 1, 1,
                         area.w - 6);
    return ui.clicked(area);
}

// A button that has to be pressed twice.
bool confirmButton(Ui& ui, std::string const& id, Rect const& area, std::string const& text) {
    bool asking = gState.confirming == id && ui.frame.now < gState.confirmUntil;
    if (!button(ui, id, area, asking ? tr("Sure?", "Точно?") : text, palette::danger)) {
        return false;
    }
    gState.confirming   = asking ? std::string{} : id;
    gState.confirmUntil = ui.frame.now + 3;
    return asking;
}

void sectionTitle(Ui& ui, float x, std::string const& text) {
    ui.y += 4;
    ui.canvas.text(x, ui.y, text, palette::faint);
    ui.y += 13;
}

struct RowText {
    std::vector<std::string> lines;
    float                    height = 0;
};

// Draws the card of an option with its name and description, and moves on to the next row.
Rect optionCard(Ui& ui, std::string const& id, float x, float w, std::string const& name, std::string const& description,
                float right, float below = 0) {
    auto  lines = ui.canvas.wrap(description, w - 16 - right, 3);
    Rect  area{x, ui.y, w, 21 + kLine * static_cast<float>(lines.size()) + below};
    ui.y += area.h + kGap;
    if (!ui.visible(area)) {
        return area;
    }
    card(ui, id, area);
    ui.canvas.text(area.x + 8, area.y + 6, name, palette::text, 1, 1, w - 12 - right);
    float line = area.y + 17;
    for (auto& each : lines) {
        ui.canvas.text(area.x + 8, line, std::move(each), palette::dim, .85F);
        line += kLine;
    }
    return area;
}

bool toggle(Ui& ui, std::string const& id, float x, float w, bool& value, std::string const& name,
            std::string const& description) {
    auto area = optionCard(ui, id, x, w, name, description, kSwitchW + 8);
    if (!ui.visible(area)) {
        return false;
    }
    bool hit = ui.clicked(area);
    if (hit) {
        value = !value;
        ui.frame.changed();
    }
    drawSwitch(ui, id, area.x + area.w - kSwitchW - 8, area.y + (area.h - kSwitchH) / 2, value);
    return hit;
}

struct SliderSpec {
    float       min, max, step;
    float       display = 1; // shown value = value * display
    int         decimals = 2;
    std::string unit;
    bool        centered = false; // filled from zero instead of from the left
};

std::string shownValue(float value, SliderSpec const& spec) {
    float scale  = spec.decimals == 0 ? 1.F : 100.F;
    long  number = std::lround(value * spec.display * scale);
    auto  digits = std::to_string(std::abs(number));
    if (spec.decimals > 0) {
        digits.insert(0, digits.size() < 3 ? 3 - digits.size() : 0, '0');
        digits.insert(digits.size() - 2, ".");
    }
    return (number < 0 ? "-" : spec.centered && number > 0 ? "+" : "") + digits + spec.unit;
}

void slider(Ui& ui, std::string const& id, float x, float w, float& value, std::string const& name,
            std::string const& description, SliderSpec const& spec) {
    auto area = optionCard(ui, id, x, w, name, description, 34, 11);
    if (!ui.visible(area)) {
        return;
    }
    Rect track{area.x + 8, area.y + area.h - 10, area.w - 16, 4};
    Rect grab{track.x - 4, track.y - 5, track.w + 8, track.h + 10};
    if (ui.clicked(grab)) {
        gState.dragging = id;
    }
    bool active = gState.dragging == id;
    if (active) {
        float at    = std::clamp((ui.frame.pointer.x - track.x) / track.w, 0.F, 1.F);
        float moved = std::round((spec.min + at * (spec.max - spec.min)) / spec.step) * spec.step;
        moved       = std::clamp(moved, spec.min, spec.max);
        if (moved != value) {
            value = moved;
            ui.frame.changed();
        }
    }
    auto  place = [&](float v) { return track.x + track.w * std::clamp((v - spec.min) / (spec.max - spec.min), 0.F, 1.F); };
    float knob  = ease("knob/" + id, place(value) - track.x, 30) + track.x;
    float from  = spec.centered ? place(0) : track.x;
    float lit   = ease("grab/" + id, active || ui.hovers(grab) ? 1.F : 0.F);

    ui.canvas.round(track, palette::off, 1, 1);
    Rect filled{std::min(from, knob), track.y, std::abs(knob - from), track.h};
    ui.canvas.round(filled, palette::accent, 1, spec.centered ? 0 : 1);
    if (spec.centered) {
        ui.canvas.rect({from - .5F, track.y - 1, 1, track.h + 2}, palette::faint);
    }
    float size = 8 + 2 * lit;
    ui.canvas.round({knob - size / 2, track.y + track.h / 2 - size / 2, size, size}, palette::white, 1, 3);
    ui.canvas.textRight(area.x + area.w - 8, area.y + 6, shownValue(value, spec), active ? palette::white : palette::accent);
}

// ---------------------------------------------------------------------------------------------------------
// The preview: a spawn egg being patted with the current settings, the way Hooks.cpp draws it over mobs

struct Pat {
    float progress = 1; // 0..1, 1 when idle
    float eased    = 1;
};

// Milliseconds since the player's last pat of the preview.
float sinceSeries(Ui& ui) { return static_cast<float>((ui.frame.now - gState.seriesAt) * 1000); }

// The player pats the preview by clicking or holding it, in series like in the world. Left alone, it is patted
// over and over with a break in between.
Pat previewPat(Ui& ui, Animation const& animation, Rect const& area) {
    auto&  state = gState;
    double now   = ui.frame.now;
    if (sinceSeries(ui) > series::kGapMs) {
        state.series = 0;
    }
    float  speed  = series::speed(std::max(state.series, 1));
    double length = std::max(animation.durationMs, 50.F) / 1000;

    state.previewHeld &= ui.frame.held;
    bool clicked = ui.clicked(area);
    state.previewHeld |= clicked;
    if (clicked || (state.previewHeld && ui.hovers(area) && now - state.seriesAt > .2 / speed)) {
        state.series   = ui.config.seriesEnabled ? state.series + 1 : 1;
        state.seriesAt = state.patAt = now;
        speed                        = series::speed(state.series);
        ui.frame.playPat(animation, series::pitch(speed));
    } else if (state.series == 0 && now - state.patAt > length + .55) {
        state.patAt = now;
    }
    float t = std::clamp(static_cast<float>((now - state.patAt) / (length / speed)), 0.F, 1.F);
    return {t, 1 - (1 - t) * (1 - t)};
}

// "x10", as Hooks.cpp draws it next to the hand. Starts at x, or further left to end before `right`.
void drawCounter(Ui& ui, int count, float sinceMs, float x, float right, float y, float height) {
    float       tall = height * series::pop(count, sinceMs), wide = tall * series::kGlyphAspect;
    std::string text = "x" + std::to_string(count);
    auto        letters = static_cast<float>(text.size());
    float       rest    = height * series::kGlyphAspect * letters; // width between the jumps
    float       left    = std::min(x, right - rest) + (rest - wide * letters) / 2;
    for (char each : text) {
        auto column = static_cast<float>(each == 'x' ? 0 : each - '0' + 1);
        ui.canvas.image(series::kTexture, {left, y - tall / 2, wide, tall}, 1,
                        {column / series::kColumns, static_cast<float>(series::tier(count)) / series::kTiers,
                         series::kGlyphU / series::kColumns, series::kGlyphV / series::kTiers});
        left += wide;
    }
}

void drawHand(Ui& ui, Animation const& animation, Pat const& pat, float x, float y, float block) {
    int   frames = std::max(animation.frames, 1);
    int   frame  = std::clamp(static_cast<int>(static_cast<float>(frames) * pat.eased), 0, frames - 1);
    float w = .85F * block * std::abs(animation.scaleX), h = .85F * block * std::abs(animation.scaleY);
    Rect  uv{static_cast<float>(frame) / static_cast<float>(frames), 0, 1.F / static_cast<float>(frames), 1};
    if (animation.scaleX < 0) {
        uv.x += uv.w;
        uv.w = -uv.w;
    }
    if (animation.scaleY < 0) {
        uv = {uv.x, 1, uv.w, -1};
    }
    ui.canvas.image(animation.texture, {x - w / 2, y - h / 2, w, h}, 1, uv);
}

constexpr float kTile = 16;

// Dusk over a meadow; returns where the ground starts.
float sky(Canvas& canvas, Rect const& area) {
    constexpr Rgb   kHigh{.200F, .165F, .310F}, kLow{.780F, .420F, .510F};
    constexpr float kBands = 6;
    canvas.round(area, kHigh, 1, 2);
    float ground = std::floor(area.y + area.h - kTile + 1);
    float tall   = (ground - area.y) / (kBands + 1);
    for (float i = 1; i <= kBands; ++i) {
        float top = std::floor(area.y + i * tall);
        canvas.rect({area.x, top, area.w, std::floor(area.y + (i + 1) * tall) - top}, mix(kHigh, kLow, i / kBands));
    }
    return ground;
}

void grass(Canvas& canvas, Rect const& area, float centre, float ground) {
    float first = centre - kTile / 2 - kTile * std::ceil((centre - kTile / 2 - area.x) / kTile);
    for (float x = first; x < area.x + area.w; x += kTile) {
        canvas.image("textures/blocks/grass_side_carried", {x, ground, kTile, kTile});
    }
}

void preview(Ui& ui, Rect const& area, std::string const& mob, std::string const& presetId, float block) {
    auto&       canvas    = ui.canvas;
    auto const& config    = ui.config;
    auto const& animation = AnimationRegistry::getInstance().preview(presetId);
    if (!ui.visible(area)) {
        return;
    }
    auto outer  = canvas.clip;
    canvas.clip = area;
    if (outer) {
        float top = std::max(area.y, outer->y), bottom = std::min(area.y + area.h, outer->y + outer->h);
        canvas.clip = Rect{area.x, top, area.w, bottom - top};
    }
    float centre = std::floor(area.x + area.w / 2);
    float ground = sky(canvas, area);

    auto  pat    = previewPat(ui, animation, area);
    float dip    = std::sin(std::numbers::pi_v<float> * pat.eased) * std::min(config.patWeight, 1.F);

    float size   = block * 1.15F;
    float squash = config.squishEnabled ? 1 - dip : 1.F;
    float spread = 1 + (1 - squash) * .18F;
    canvas.image(mobPicture(mob), {centre - size * spread / 2, ground + size * .13F - size * squash, size * spread, size * squash});
    grass(canvas, area, centre, ground);

    float head = ground - (.72F + .5F) * block * (1 - dip) - .11F * block;
    if (!config.hidingNicknameEnabled || pat.progress >= 1) {
        auto  name = mobName(mob);
        float w    = canvas.width(name) + 5;
        float y    = ground - size - 13;
        canvas.rect({std::floor(centre - w / 2), y, w, 10}, {0, 0, 0}, .45F);
        canvas.textCenter(centre, y + 1, name, palette::text);
    }
    if (config.handEnabled && pat.progress < 1) {
        drawHand(
            ui,
            animation,
            pat,
            centre + (animation.offsetX + .85F * config.animationOffsetX) * block,
            head - (animation.offsetY + config.animationOffsetY) * block,
            block
        );
    }
    if (config.seriesEnabled && config.seriesCounterEnabled && gState.series >= series::kShownFrom
        && sinceSeries(ui) < series::kGapMs) {
        drawCounter(ui, gState.series, sinceSeries(ui), centre + .36F * block, area.x + area.w - 5, ground - 1.5F * block, .34F * block);
    }

    canvas.clip = outer;
}

std::string const& animationOf(Config const& config, std::string const& mob) {
    auto const* own = ownAnimation(config, mob);
    return own ? *own : config.animation;
}

// The mob shown in the previews: your favourite, or a cat.
std::string previewMob() {
    for (auto const& [type, count] : Stats::getInstance().perEntity()) {
        if (!mobPicture(type).empty()) {
            return type;
        }
    }
    return "minecraft:cat";
}

void mobImage(Ui& ui, std::string const& id, Rect const& area, float alpha = 1) {
    if (auto picture = mobPicture(id); !picture.empty()) {
        ui.canvas.image(picture, area, alpha);
    } else {
        float pixel = std::floor(area.w / kIconSize);
        float inset = (area.w - pixel * kIconSize) / 2;
        ui.canvas.icon(kPaw, area.x + inset, area.y + inset, palette::dim, alpha, pixel);
    }
}

// ---------------------------------------------------------------------------------------------------------
// Pages

// "Shift" + "right click", as keycaps.
float keycap(Ui& ui, float x, float y, std::string const& text) {
    float w = ui.canvas.width(text) + 9;
    ui.canvas.round({x, y, w, 15}, palette::off, 1, 2);
    ui.canvas.round({x, y, w, 13}, palette::cardHover, 1, 2);
    ui.canvas.text(x + 5, y + 2, text, palette::text);
    return x + w;
}

std::string grouped(uint64_t number) {
    auto text = std::to_string(number);
    for (int at = static_cast<int>(text.size()) - 3; at > 0; at -= 3) {
        text.insert(static_cast<size_t>(at), " ");
    }
    return text;
}

void homePage(Ui& ui, float x, float w) {
    auto& config = ui.config;
    Rect  hero{x, ui.y, w, 88};
    ui.y += hero.h + kGap;
    if (ui.visible(hero)) {
        ui.canvas.round(hero, palette::card, 1, 3);
        float stage = std::min(112.F, std::floor(w * .42F));
        preview(ui, {hero.x + 4, hero.y + 4, stage, hero.h - 8}, previewMob(), animationOf(config, previewMob()), 32);
        float left = hero.x + stage + 14, room = hero.x + hero.w - left - 6;
        ui.canvas.text(left, hero.y + 10, tr("How to pat", "Как гладить"), palette::dim, 1, 1, room);
        float at = left;
        if (config.requireSneak) {
            at = keycap(ui, at, hero.y + 22, "Shift");
            ui.canvas.text(at + 4, hero.y + 24, "+", palette::dim);
            at += 13;
        }
        keycap(ui, at, hero.y + 22, tr("Right click", "ПКМ"));
        float line = hero.y + 43;
        for (auto& each : ui.canvas.wrap(
                 config.requireEmptyHand ? tr("Empty-handed, on any mob. Hold to keep patting.",
                                              "Пустой рукой, любого моба. Можно удерживать.")
                                         : tr("On any mob. Hold to keep patting.", "Любого моба. Можно удерживать."),
                 room,
                 2
             )) {
            ui.canvas.text(left, line, std::move(each), palette::dim, .85F);
            line += kLine;
        }
        ui.canvas.icon(kPaw, left, hero.y + 70, palette::accent);
        ui.canvas.text(left + 13, hero.y + 69, tr("Patted: ", "Поглажено: ") + grouped(Stats::getInstance().total()),
                       palette::accent, 1, 1, room - 13);
    }

    sectionTitle(ui, x + 2, tr("Rules", "Правила"));
    toggle(ui, "sneak", x, w, config.requireSneak, tr("Only while sneaking", "Только присев"),
           tr("Off: a right click is enough.", "Если выключить, хватит одной ПКМ."));
    toggle(ui, "empty", x, w, config.requireEmptyHand, tr("Only with an empty hand", "Только пустой рукой"),
           tr("With an item in hand, the item is used instead.", "С предметом в руке используется сам предмет."));
    toggle(ui, "players", x, w, config.patPlayers, tr("Pat players", "Гладить игроков"),
           tr("Other players deserve pats too.", "Другие игроки тоже этого заслуживают."));

    sectionTitle(ui, x + 2, tr("Series", "Серии"));
    toggle(ui, "series", x, w, config.seriesEnabled, tr("Pat series", "Серии поглаживаний"),
           tr("The longer you pat, the faster the hand and the higher the sound. Hold the mob above to try.",
              "Чем дольше гладите, тем быстрее рука и выше звук. Попробуйте: зажмите моба вверху."));
    if (config.seriesEnabled) {
        toggle(ui, "counter", x, w, config.seriesCounterEnabled, tr("Counter next to the hand", "Счётчик рядом с рукой"),
               tr("x10, x20... It starts with the third pat.", "x10, x20... Появляется с третьего раза."));
    }

    sectionTitle(ui, x + 2, tr("Sound", "Звук"));
    toggle(ui, "sounds", x, w, config.soundsEnabled, tr("Pat sounds", "Звуки поглаживания"),
           tr("Every animation has its own.", "У каждой анимации свой звук."));
    slider(ui, "volume", x, w, config.soundsVolume, tr("Volume", "Громкость"),
           tr("Click the mob above to listen.", "Нажмите на моба вверху, чтобы послушать."), {0, 1, .05F, 100, 0, "%"});
}

void goTo(Page page, double now) {
    if (gState.page != page || !gState.mob.empty()) {
        gState.mob.clear();
        gState.page      = page;
        gState.pageSince = now;
        gState.scroll = gState.scrollTarget = 0;
        gState.confirming.clear();
    }
}

// Opens a mob on the Mobs page; an empty id leads back to the list, where it was left.
void openMob(std::string const& mob, double now) {
    if (gState.mob.empty()) {
        gState.listScroll = gState.scroll;
        gState.listHeight = gState.pageHeight;
    } else if (mob.empty()) {
        gState.pageHeight = gState.listHeight;
    }
    gState.mob       = mob;
    gState.pageSince = now;
    gState.patAt     = -10;
    gState.series    = 0;
    gState.scroll = gState.scrollTarget = mob.empty() ? gState.listScroll : 0;
}

std::string presetName(std::string const& id) {
    for (auto const& preset : AnimationRegistry::getInstance().presets()) {
        if (preset.id == id) {
            return isRussianGame() ? preset.nameRu : preset.nameEn;
        }
    }
    return tr("PatPat hand", "Рука PatPat");
}

void lookPage(Ui& ui, float x, float w) {
    auto& config = ui.config;
    if (w < 250) { // no room for two columns
        preview(ui, {x, ui.y, w, 84}, previewMob(), config.animation, 30);
        ui.y += 84 + kGap;
    } else {
        // The preview stays in place while the options scroll past it.
        float stage = std::clamp(std::floor(w * .34F), 84.F, 120.F);
        Rect  inUse{x + w - stage, ui.page.y + ui.page.h - 55, stage, 53};
        Rect  side{inUse.x, ui.page.y, stage, inUse.y - ui.page.y - kGap};
        preview(ui, side, previewMob(), config.animation, std::floor(std::min(stage * .38F, side.h * .3F)));
        ui.canvas.round(inUse, palette::card, 1, 3);
        ui.canvas.text(inUse.x + 7, inUse.y + 6, tr("Patting with", "Чем гладим"), palette::dim, 1, 1, stage - 10);
        ui.canvas.text(inUse.x + 7, inUse.y + 17, presetName(config.animation), palette::text, 1, 1, stage - 10);
        if (button(ui, "change", {inUse.x + 5, inUse.y + 32, stage - 10, 16}, tr("Change", "Сменить"))) {
            goTo(Page::Animations, ui.frame.now);
        }
        w -= stage + kGap + 2;
    }

    sectionTitle(ui, x + 2, tr("Mob", "Моб"));
    toggle(ui, "hand", x, w, config.handEnabled, tr("Patting hand", "Рука над мобом"),
           tr("The animated hand itself.", "Та самая анимированная рука."));
    toggle(ui, "squish", x, w, config.squishEnabled, tr("Squash the mob", "Прижимать моба"),
           tr("It sinks a little with every pat.", "Он чуть приседает от каждого касания."));
    slider(ui, "weight", x, w, config.patWeight, tr("Squash depth", "Сила прижатия"), tr("How low it sinks.", "Насколько низко он приседает."),
           {.05F, 1, .05F, 100, 0, "%"});
    toggle(ui, "name", x, w, config.hidingNicknameEnabled, tr("Hide the name tag", "Прятать ник"),
           tr("So it doesn't cover the hand.", "Чтобы не закрывал руку."));
    toggle(ui, "react", x, w, config.reactionsEnabled, tr("Mobs react", "Реакция мобов"),
           tr("It turns its head to you and makes its sound: a cat purrs.",
              "Поворачивает голову к вам и подаёт голос: кошка мурлычет."));

    sectionTitle(ui, x + 2, tr("You", "Вы"));
    toggle(ui, "swing", x, w, config.swingHand, tr("Swing the arm", "Взмах рукой"),
           tr("Other players see it.", "Его видят и другие игроки."));
    toggle(ui, "camera", x, w, config.cameraShakeEnabled, tr("Camera dip", "Камера приседает"),
           tr("When another player pats you.", "Когда другой игрок гладит вас."));

    sectionTitle(ui, x + 2, tr("Hand position", "Положение руки"));
    SliderSpec offset{-1, 1, .05F, 1, 2, "", true};
    slider(ui, "offsetX", x, w, config.animationOffsetX, tr("Sideways", "Вбок"), tr("Left and right.", "Влево и вправо."), offset);
    slider(ui, "offsetY", x, w, config.animationOffsetY, tr("Height", "Высота"), tr("Up and down.", "Вверх и вниз."), offset);
    slider(ui, "offsetZ", x, w, config.animationOffsetZ, tr("Depth", "Глубина"), tr("Closer and further.", "Ближе и дальше."),
           offset);
    if (config.animationOffsetX != 0 || config.animationOffsetY != 0 || config.animationOffsetZ != 0) {
        if (button(ui, "offsetReset", {x, ui.y, w, 16}, tr("Put the hand back", "Вернуть руку на место"))) {
            config.animationOffsetX = config.animationOffsetY = config.animationOffsetZ = 0;
            ui.frame.changed();
        }
        ui.y += 16 + kGap;
    }
}

// A sprite strip playing in a small area, whatever size the hand has in the world.
void presetSprite(Ui& ui, Rect const& area, Animation const& animation, bool moving) {
    double length = std::max(animation.durationMs, 50.F) / 1000 * 1.6;
    float  t      = moving ? std::min(static_cast<float>(std::fmod(ui.frame.now, length + .35) / length), .999F) : .24F;
    float  longest = std::max(std::abs(animation.scaleX), std::abs(animation.scaleY)) * .85F;
    drawHand(ui, animation, {t, 1 - (1 - t) * (1 - t)}, area.x + area.w / 2, area.y + area.h / 2,
             std::min(area.h, area.w) / longest);
}

// Cards of the default hand and the whole collection. With `common`, the first card means "like everyone",
// which is what a null `picked` stands for. Returns true once another card has been picked.
bool presetGrid(Ui& ui, float x, float w, std::optional<std::string>& picked, std::string const* common = nullptr) {
    auto&           registry = AnimationRegistry::getInstance();
    auto const&     presets  = registry.presets();
    auto            columns  = static_cast<size_t>(std::max(2, static_cast<int>((w + kGap) / 92)));
    float           cell     = std::floor((w - kGap * static_cast<float>(columns - 1)) / static_cast<float>(columns));
    constexpr float kTall    = 62;

    bool   changed = false;
    size_t before  = common ? 2 : 1; // cards ahead of the collection
    size_t count   = presets.size() + before;
    for (size_t i = 0; i < count; ++i) {
        Rect area{x + static_cast<float>(i % columns) * (cell + kGap), ui.y, cell, kTall};
        if ((i + 1) % columns == 0 || i + 1 == count) {
            ui.y += kTall + kGap;
        }
        if (!ui.visible(area)) {
            continue;
        }
        auto const*                preset = i < before ? nullptr : &presets[i - before];
        std::optional<std::string> value;
        if (!common || i > 0) {
            value = preset ? preset->id : std::string{};
        }
        auto const& animation = registry.preview(value ? *value : *common);
        if (ui.clicked(area)) {
            changed |= picked != value;
            picked   = value;
            ui.frame.playPat(animation, 1);
        }
        bool selected = picked == value, hovered = ui.hovers(area);
        card(ui, "preset/" + (value ? *value : "*"), area, selected);

        Rect stage{area.x + 3, area.y + 3, area.w - 6, area.h - 18};
        ui.canvas.round(stage, palette::stage, selected ? .55F : .8F, 2);
        // Still until hovered or chosen: showing every one at once is too busy.
        presetSprite(ui, stage.inset(1), animation, hovered || selected);
        ui.canvas.textCenter(area.x + area.w / 2, area.y + area.h - 12,
                             value ? presetName(*value) : tr("Like everyone", "Как у всех"),
                             selected ? palette::white : palette::dim, 1, 1, area.w - 8);
        if (selected) {
            ui.canvas.round({area.x + area.w - 15, area.y + 4, 11, 11}, palette::accent, 1, 3);
            ui.canvas.icon(kCheck, area.x + area.w - 13, area.y + 7, palette::white);
        }
        if (hovered) {
            ui.tip = !value ? tr("Now: ", "Сейчас: ") + presetName(*common)
                   : preset ? tr("By ", "Автор: ") + preset->author + "  -  " + preset->license
                            : tr("The original hand by LopyMine", "Оригинальная рука, автор LopyMine");
        }
    }
    return changed;
}

void animationsPage(Ui& ui, float x, float w) {
    std::optional<std::string> picked = ui.config.animation;
    if (presetGrid(ui, x, w, picked)) {
        ui.config.animation = *picked;
        ui.frame.changed();
    }
}

bool isPlayer(std::string const& mob) { return plainId(mob) == "player"; }

bool canPat(Config const& config, std::string const& mob) {
    if (isPlayer(mob)) {
        return config.patPlayers;
    }
    return std::ranges::find(config.ignoredMobs, plainId(mob), plainId) == config.ignoredMobs.end();
}

void setCanPat(Config& config, std::string const& mob, bool allowed) {
    if (isPlayer(mob)) {
        config.patPlayers = allowed;
        return;
    }
    std::erase_if(config.ignoredMobs, [&](auto const& each) { return plainId(each) == plainId(mob); });
    if (!allowed) {
        config.ignoredMobs.push_back(mob);
    }
}

void setOwnAnimation(Config& config, std::string const& mob, std::optional<std::string> const& animation) {
    config.mobAnimations.erase(plainId(mob));
    if (animation) {
        config.mobAnimations[mob] = *animation;
    } else {
        config.mobAnimations.erase(mob);
    }
}

// Players, the game's mobs, and the add-on mobs PatPat has met or has settings for.
std::vector<std::string> knownMobs(Config const& config) {
    std::vector<std::string> mobs{"minecraft:player"};
    for (auto id : kVanillaMobs) {
        mobs.push_back(std::string{"minecraft:"} + id);
    }
    auto add = [&](std::string const& id) {
        if (!isVanilla(plainId(id)) && !isPlayer(id) && std::ranges::find(mobs, id) == mobs.end()) {
            mobs.push_back(id);
        }
    };
    std::ranges::for_each(config.ignoredMobs, add);
    for (auto const& [id, animation] : config.mobAnimations) {
        add(id);
    }
    for (auto const& [id, count] : Stats::getInstance().perEntity()) {
        add(id);
    }
    return mobs;
}

// One mob: whether it can be patted and what with.
void mobPage(Ui& ui, float x, float w) {
    auto&       config = ui.config;
    auto const  mob    = gState.mob;
    auto const* own    = ownAnimation(config, mob);

    Rect hero{x, ui.y, w, 88};
    ui.y += hero.h + kGap;
    if (ui.visible(hero)) {
        ui.canvas.round(hero, palette::card, 1, 3);
        float stage = std::min(112.F, std::floor(w * .42F));
        preview(ui, {hero.x + 4, hero.y + 4, stage, hero.h - 8}, mob, animationOf(config, mob), 32);

        float left = hero.x + stage + 14, room = hero.x + hero.w - left - 6;
        ui.canvas.text(left, hero.y + 8, tr("Patting with", "Чем гладим"), palette::dim, 1, 1, room);
        ui.canvas.text(left, hero.y + 19, presetName(animationOf(config, mob)), own ? palette::accent : palette::text, 1, 1, room);

        uint64_t patted = 0;
        for (auto const& [type, count] : Stats::getInstance().perEntity()) {
            patted += plainId(type) == plainId(mob) ? count : 0;
        }
        ui.canvas.icon(kPaw, left, hero.y + 37, palette::accent);
        ui.canvas.text(left + 13, hero.y + 36, tr("Patted: ", "Поглажено: ") + grouped(patted), palette::dim, 1, 1, room - 13);

        Rect allow{left - 6, hero.y + hero.h - 31, hero.x + hero.w - left, 25};
        bool on  = canPat(config, mob);
        float lit = ease("mobAllow", ui.hovers(allow) ? 1.F : 0.F);
        ui.canvas.round(allow, mix(palette::cardHover, palette::off, lit * .7F), 1, 3);
        ui.canvas.text(allow.x + 6, allow.y + 8, tr("Can be patted", "Можно гладить"), on ? palette::text : palette::dim, 1, 1,
                       allow.w - kSwitchW - 16);
        if (ui.clicked(allow)) {
            on = !on;
            setCanPat(config, mob, on);
            ui.frame.changed();
        }
        drawSwitch(ui, "mobAllow", allow.x + allow.w - kSwitchW - 6, allow.y + 7, on);
    }

    sectionTitle(ui, x + 2, tr("What to pat with", "Чем гладить"));
    std::optional<std::string> picked;
    if (own) {
        picked = *own;
    }
    if (presetGrid(ui, x, w, picked, &config.animation)) {
        setOwnAnimation(config, mob, picked);
        gState.patAt = ui.frame.now; // show it right away
        ui.frame.changed();
    }
}

void mobsPage(Ui& ui, float x, float w) {
    if (!gState.mob.empty()) {
        mobPage(ui, x, w);
        return;
    }
    auto& config = ui.config;
    auto  mobs   = knownMobs(config);
    auto allowed = std::ranges::count_if(mobs, [&](auto const& id) { return canPat(config, id); });

    Rect bar{x, ui.y, w, 24};
    ui.y += bar.h + kGap;
    if (ui.visible(bar)) {
        ui.canvas.round(bar, palette::card, 1, 3);
        auto  all = tr("All", "Все"), none = tr("None", "Никого");
        float noneW = ui.canvas.width(none) + 14, allW = ui.canvas.width(all) + 14;
        Rect  noneArea{bar.x + bar.w - noneW - 4, bar.y + 4, noneW, 16}, allArea{noneArea.x - allW - 3, bar.y + 4, allW, 16};
        float room = allArea.x - bar.x - 14;
        ui.canvas.text(bar.x + 8, bar.y + 5, std::to_string(allowed) + tr(" of ", " из ") + std::to_string(mobs.size()) + tr(" can be patted", " можно гладить"),
                       palette::text, 1, 1, room);
        Rect track{bar.x + 8, bar.y + 16, room - 4, 3};
        ui.canvas.round(track, palette::off, 1, 1);
        float share = ease("mobs/share", static_cast<float>(allowed) / static_cast<float>(mobs.size()), 10);
        ui.canvas.round({track.x, track.y, track.w * share, track.h}, palette::accent, 1, 1);
        if (button(ui, "mobs/all", allArea, all)) {
            config.ignoredMobs.clear();
            config.patPlayers = true;
            ui.frame.changed();
        }
        if (button(ui, "mobs/none", noneArea, none)) {
            config.ignoredMobs.assign(mobs.begin() + 1, mobs.end()); // the first are players, with their own switch
            config.patPlayers = false;
            ui.frame.changed();
        }
    }

    int   columns = std::max(2, static_cast<int>((w + kGap) / 92));
    float cell    = std::floor((w - kGap * static_cast<float>(columns - 1)) / static_cast<float>(columns));
    constexpr float kTall = 28;
    for (size_t i = 0; i < mobs.size(); ++i) {
        auto  column = static_cast<float>(i % static_cast<size_t>(columns));
        Rect  area{x + column * (cell + kGap), ui.y, cell, kTall};
        if ((i + 1) % static_cast<size_t>(columns) == 0 || i + 1 == mobs.size()) {
            ui.y += kTall + kGap;
        }
        if (!ui.visible(area)) {
            continue;
        }
        auto const& id  = mobs[i];
        auto const* own = ownAnimation(config, id);
        bool        on  = canPat(config, id);
        // The picture switches patting on and off, the rest opens the mob.
        Rect picture{area.x, area.y, 26, area.h};
        bool onPicture = ui.hovers(picture);
        if (ui.clicked(picture)) {
            on = !on;
            setCanPat(config, id, on);
            ui.frame.changed();
        } else if (ui.clicked(area)) {
            openMob(id, ui.frame.now);
        }
        card(ui, "mob/" + id, area);
        float shown = ease("mobOn/" + id, on ? 1.F : 0.F);
        float size  = 20 + 2 * ease("mobPicture/" + id, onPicture ? 1.F : 0.F);
        mobImage(ui, id, {area.x + 13 - size / 2, area.y + area.h / 2 - size / 2, size, size}, .3F + .7F * shown);

        auto lines = ui.canvas.wrap(mobName(id), area.w - 29 - (own ? 12 : 0), 2);
        bool named = own && lines.size() == 1; // room for the animation's name
        float line = area.y + (area.h - kLine * static_cast<float>(lines.size() + named) + 1) / 2;
        for (auto& each : lines) {
            ui.canvas.text(area.x + 27, line, std::move(each), mix(palette::faint, palette::text, shown));
            line += kLine;
        }
        if (named) {
            ui.canvas.text(area.x + 27, line, presetName(*own), palette::accent, .4F + .6F * shown, 1, area.w - 29);
        }
        if (own) {
            presetSprite(ui, {area.x + area.w - 15, area.y + 2, 13, 13}, AnimationRegistry::getInstance().preview(*own), false);
        }
        if (onPicture) {
            ui.tip = on ? tr("Click: don't pat ", "Нажмите, чтобы не гладить: ") + mobName(id)
                        : tr("Click: pat again: ", "Нажмите, чтобы снова гладить: ") + mobName(id);
        } else if (ui.hovers(area)) {
            ui.tip = tr("Choose an animation: ", "Выбрать анимацию: ") + mobName(id);
        }
    }
}

struct StatRow {
    std::string mob; // its picture
    std::string name;
    uint64_t    count = 0;
    std::string face; // a player's face, drawn instead of the mob's picture
};

std::string playerFace(Ui& ui, std::string const& name) { return ui.frame.playerFace ? ui.frame.playerFace(name) : ""; }

void rowPicture(Ui& ui, std::string const& mob, std::string const& face, Rect const& area, float bob = 0) {
    Rect head = area.inset(std::round(area.w / 9));
    head.y += bob;
    if (face.empty() || !ui.canvas.image(face, head)) {
        mobImage(ui, mob, {area.x, area.y + bob, area.w, area.h});
    }
}

struct StatRows {
    std::vector<StatRow> mobs, players;
    StatRow              unnamed; // player pats from before names were kept
};

StatRows statRows(Ui& ui, Stats const& stats) {
    StatRows rows;
    uint64_t playerPats = 0, named = 0;
    for (auto const& [type, count] : stats.perEntity()) {
        if (isPlayer(type)) {
            playerPats += count;
        } else {
            rows.mobs.push_back({type, mobName(type), count});
        }
    }
    for (auto const& [name, count] : stats.perPlayer()) {
        rows.players.push_back({"minecraft:player", name, count, playerFace(ui, name)});
        named += count;
    }
    if (playerPats > named) {
        rows.unnamed = {"minecraft:player", tr("Before names were kept", "Раньше, без имён"), playerPats - named};
    }
    return rows;
}

// One row per mob or player, with a bar against the first one.
void statList(Ui& ui, float x, float w, std::vector<StatRow> const& rows) {
    float top = 1;
    for (auto const& row : rows) {
        top = std::max(top, static_cast<float>(row.count));
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        auto const& row = rows[i];
        Rect        area{x, ui.y, w, 24};
        ui.y += area.h + 3;
        if (!ui.visible(area)) {
            continue;
        }
        card(ui, "stat/" + row.mob + "/" + row.name, area);
        rowPicture(ui, row.mob, row.face, {area.x + 5, area.y + 3, 18, 18});
        auto number = grouped(row.count);
        ui.canvas.text(area.x + 29, area.y + 5, row.name, palette::text, 1, 1, area.w - 46 - ui.canvas.width(number));
        ui.canvas.textRight(area.x + area.w - 8, area.y + 5, number, palette::accent);
        float grow = easeOut(static_cast<float>(ui.frame.now - gState.pageSince - .04 * static_cast<double>(std::min<size_t>(i, 8))) / .5F);
        Rect  track{area.x + 29, area.y + 17, area.w - 37, 2};
        ui.canvas.rect(track, palette::off);
        ui.canvas.rect({track.x, track.y, std::max(1.F, track.w * static_cast<float>(row.count) / top * grow), track.h},
                       palette::accent);
    }
}

void statsPage(Ui& ui, float x, float w) {
    auto& stats = Stats::getInstance();
    auto  rows  = statRows(ui, stats);
    // The favourite is one mob type or one player.
    StatRow favourite = rows.unnamed;
    for (auto const* list : {&rows.mobs, &rows.players}) {
        if (!list->empty() && list->front().count > favourite.count) {
            favourite = list->front();
        }
    }
    if (favourite.count > 0 && favourite.name == rows.unnamed.name) {
        favourite.name = mobName(favourite.mob);
    }

    float half = std::floor((w - kGap) / 2);
    Rect  total{x, ui.y, half, 56}, best{x + half + kGap, ui.y, w - half - kGap, 56};
    ui.y += 56 + kGap;
    if (ui.visible(total)) {
        ui.canvas.round(total, palette::accentDeep, 1, 3);
        ui.canvas.icon(kPaw, total.x + total.w - 34, total.y + 23, palette::accent, .45F, 3);
        ui.canvas.text(total.x + 9, total.y + 8, tr("Pats in total", "Всего поглаживаний"), palette::white, .8F, 1, total.w - 14);
        // Counts up when the page opens.
        float t     = easeOut(static_cast<float>(ui.frame.now - gState.pageSince) / .7F);
        auto  shown = static_cast<uint64_t>(std::llround(static_cast<double>(stats.total()) * t));
        auto  text  = grouped(shown);
        float scale = ui.canvas.width(text, 3) <= total.w - 16 ? 3.F : 2.F;
        ui.canvas.text(total.x + 9, total.y + 22, text, palette::white, 1, scale);

        ui.canvas.round(best, palette::card, 1, 3);
        if (favourite.count == 0) {
            ui.canvas.textCenter(best.x + best.w / 2, best.y + 24, tr("Nobody yet", "Пока никого"), palette::dim);
        } else {
            float bob = std::sin(static_cast<float>(ui.frame.now) * 2.4F) * 1.2F;
            rowPicture(ui, favourite.mob, favourite.face, {best.x + 7, best.y + 10, 36, 36}, bob);
            float left = best.x + 50, room = best.x + best.w - left - 4;
            ui.canvas.text(left, best.y + 8, tr("Favourite", "Любимчик"), palette::dim, 1, 1, room);
            float line = best.y + 19;
            for (auto& each : ui.canvas.wrap(favourite.name, room, 2)) {
                ui.canvas.text(left, line, std::move(each), palette::text);
                line += kLine;
            }
            ui.canvas.text(left, line + 2, "x" + grouped(favourite.count), palette::accent);
        }
    }

    if (favourite.count == 0) {
        ui.y += 10;
        ui.canvas.textCenter(x + w / 2, ui.y, tr("Pat someone and come back.", "Погладьте кого-нибудь и возвращайтесь."), palette::dim);
        ui.y += 14;
        return;
    }
    if (auto const series = stats.bestSeries(); series.count > 0) {
        Rect area{x, ui.y, w, 24};
        ui.y += area.h + kGap;
        if (ui.visible(area)) {
            ui.canvas.round(area, palette::card, 1, 3);
            rowPicture(ui, series.entity, series.player.empty() ? "" : playerFace(ui, series.player),
                       {area.x + 5, area.y + 3, 18, 18});
            auto number = "x" + grouped(series.count);
            auto name   = series.player.empty() ? mobName(series.entity) : series.player;
            auto title  = tr("Best series", "Лучшая серия");
            ui.canvas.text(area.x + 29, area.y + 8, title, palette::text);
            float after = area.x + 29 + ui.canvas.width(title) + 6;
            ui.canvas.text(after, area.y + 8, name, palette::dim, 1, 1, area.x + area.w - after - ui.canvas.width(number) - 14);
            ui.canvas.textRight(area.x + area.w - 8, area.y + 8, number, palette::accent);
        }
    }
    if (!rows.mobs.empty()) {
        sectionTitle(ui, x + 2, tr("By mob", "По мобам"));
        statList(ui, x, w, rows.mobs);
    }
    if (rows.unnamed.count > 0) {
        rows.players.push_back(rows.unnamed);
    }
    if (!rows.players.empty()) {
        sectionTitle(ui, x + 2, tr("Players", "Игроки"));
        statList(ui, x, w, rows.players);
    }
}

void otherPage(Ui& ui, float x, float w) {
    auto& config = ui.config;
    toggle(ui, "sync", x, w, config.syncWithServer, tr("Share pats with the server", "Паты на сервере"),
           tr("On servers with the PatPat plugin, players with the mod see each other's pats.",
              "На серверах с плагином PatPat игроки с модом видят поглаживания друг друга."));
    toggle(ui, "pack", x, w, config.autoInstallResourcePack, tr("Install the resource pack", "Ставить ресурс-пак"),
           tr("Hands and sounds are installed when the game starts.", "Руки и звуки ставятся сами при запуске игры."));
    toggle(ui, "debug", x, w, config.debugLogEnabled, tr("Debug log", "Отладочный лог"),
           tr("Writes every pat to the game log.", "Пишет каждое поглаживание в лог игры."));

    sectionTitle(ui, x + 2, tr("Start over", "Начать заново"));
    Rect area{x, ui.y, w, 31};
    ui.y += area.h + kGap;
    if (ui.visible(area)) {
        ui.canvas.round(area, palette::card, 1, 3);
        auto  text = tr("Reset", "Сбросить");
        float wide = ui.canvas.width(text) + 18;
        ui.canvas.text(area.x + 8, area.y + 6, tr("All settings to default", "Все настройки по умолчанию"), palette::text, 1, 1,
                       w - wide - 20);
        ui.canvas.text(area.x + 8, area.y + 17, tr("Your stats stay.", "Статистика останется."), palette::dim, .85F, 1,
                       w - wide - 20);
        if (confirmButton(ui, "reset", {area.x + area.w - wide - 6, area.y + (area.h - 16) / 2, wide, 16}, text)) {
            bool keepPack                  = config.autoInstallResourcePack;
            config                         = Config{};
            config.autoInstallResourcePack = keepPack;
            ui.frame.changed();
        }
    }
    ui.y += 6;
    ui.canvas.textCenter(x + w / 2, ui.y, tr("PatPat by LopyMine, Bedrock port", "PatPat от LopyMine, порт на Bedrock"), palette::faint);
    ui.y += 12;
}

struct PageInfo {
    Icon const* icon;
    std::string name;
    std::string tip;
    void (*draw)(Ui&, float x, float w);
};

PageInfo pageInfo(Page page) {
    switch (page) {
    case Page::Home:
        return {&kPaw, tr("Home", "Главная"), tr("Click the mob to pat it", "Нажмите на моба, чтобы погладить"), homePage};
    case Page::Look:
        return {&kEye, tr("Look", "Вид"), tr("The preview shows your settings", "Превью показывает ваши настройки"), lookPage};
    case Page::Animations:
        return {&kSpark, tr("Animations", "Анимации"), tr("One mob: see Mobs", "Одному мобу: раздел «Мобы»"), animationsPage};
    case Page::Mobs:
        return {&kFace, tr("Mobs", "Мобы"), tr("Whom to pat and what with", "Кого и чем гладить"), mobsPage};
    case Page::Stats:
        return {&kBars, tr("Stats", "Счёт"), tr("Only your own pats count", "Считаются только ваши поглаживания"), statsPage};
    default:
        return {&kGear, tr("Other", "Прочее"), "", otherPage};
    }
}

// ---------------------------------------------------------------------------------------------------------
// The window

constexpr float kSidebar = 92, kHeader = 26, kFooter = 18, kTab = 19;

void sidebar(Ui& ui, Rect const& area) {
    auto& canvas = ui.canvas;
    canvas.round(area, palette::sidebar, 1, 4);
    canvas.rect({area.x + area.w - 4, area.y, 4, area.h}, palette::sidebar); // flat against the page

    canvas.round({area.x + 7, area.y + 7, 22, 22}, palette::accentDeep, 1, 3);
    canvas.image("textures/patpat/hand", {area.x + 7, area.y + 10, 21, 18}, 1, {0, 0, .2F, .86F});
    canvas.text(area.x + 35, area.y + 9, "PatPat", palette::white);
    canvas.text(area.x + 35, area.y + 19, ui.frame.version, palette::faint, 1, 1, area.w - 38);

    float top      = area.y + 38;
    float selected = ease("tab", static_cast<float>(gState.page), 18);
    Rect  pill{area.x + 5, top + selected * kTab, area.w - 10, kTab - 2};
    canvas.round(pill, palette::accent, .18F, 3);
    canvas.rect({pill.x, pill.y + 4, 2, pill.h - 8}, palette::accent);
    for (int i = 0; i < kPages; ++i) {
        auto  page = static_cast<Page>(i);
        auto  info = pageInfo(page);
        Rect  tab{area.x + 5, top + static_cast<float>(i) * kTab, area.w - 10, kTab - 2};
        float lit    = ease("tab/" + std::to_string(i), ui.hovers(tab) ? 1.F : 0.F);
        bool  active = page == gState.page;
        if (!active) {
            canvas.round(tab, palette::white, .05F * lit, 3);
        }
        canvas.icon(*info.icon, tab.x + 8, tab.y + 4, active ? palette::accent : mix(palette::faint, palette::dim, lit));
        canvas.text(tab.x + 23, tab.y + 4, info.name, active ? palette::white : mix(palette::dim, palette::text, lit), 1, 1,
                    tab.w - 25);
        if (ui.clicked(tab)) {
            goTo(page, ui.frame.now);
        }
    }

    // The master switch is always at hand.
    Rect master{area.x + 5, area.y + area.h - 27, area.w - 10, 21};
    bool& enabled = ui.config.modEnabled;
    float lit     = ease("master", ui.hovers(master) ? 1.F : 0.F);
    canvas.round(master, mix(palette::card, palette::cardHover, lit), 1, 3);
    canvas.text(master.x + 7, master.y + 6, enabled ? tr("Enabled", "Включён") : tr("Disabled", "Выключен"),
                enabled ? palette::text : palette::faint, 1, 1, master.w - kSwitchW - 12);
    if (ui.clicked(master)) {
        enabled = !enabled;
        ui.frame.changed();
        if (!enabled) {
            ui.frame.turnedOff();
        }
    }
    drawSwitch(ui, "master", master.x + master.w - kSwitchW - 5, master.y + 5, enabled);
}

} // namespace

void resetMenuView() {
    gState.openedAt  = -1;
    gState.lastFrame = -1;
    gState.pageSince = -1;
    gState.patAt = gState.seriesAt = -10; // time starts over with every opening
    gState.series                  = 0;
    gState.previewHeld             = false;
    gState.dragging.clear();
    gState.confirming.clear();
    gState.eased.clear();
    gState.mob.clear();
    gState.scroll = gState.scrollTarget = 0;
}

bool menuViewBack() {
    if (gState.mob.empty()) {
        return false;
    }
    openMob({}, gState.lastFrame);
    return true;
}

void drawMenuView(MenuFrame& frame) {
    auto& state = gState;
    if (state.openedAt < 0) {
        state.openedAt = state.pageSince = frame.now;
    }
    state.dt        = state.lastFrame < 0 ? 0 : std::clamp(static_cast<float>(frame.now - state.lastFrame), 0.F, .1F);
    state.lastFrame = frame.now;
    if (!frame.held) {
        state.dragging.clear();
    }
    if (frame.tab != 0) {
        int next = ((static_cast<int>(state.page) + frame.tab) % kPages + kPages) % kPages;
        goTo(static_cast<Page>(next), frame.now);
        frame.clickSound();
    }

    Ui    ui{.frame = frame, .canvas = Canvas{frame.context}, .config = frame.config};
    auto& canvas = ui.canvas;

    float opening  = easeOut(static_cast<float>(frame.now - state.openedAt) / .18F);
    canvas.opacity = opening;
    canvas.rect({0, 0, frame.width, frame.height}, {.02F, .01F, .03F}, .55F);

    float w = std::floor(std::min(frame.width - 12, 430.F)), h = std::floor(std::min(frame.height - 12, 262.F));
    Rect  window{std::floor((frame.width - w) / 2), std::floor((frame.height - h) / 2 + 6 * (1 - opening)), w, h};
    canvas.round({window.x - 2, window.y - 1, window.w + 4, window.h + 5}, {0, 0, 0}, .35F, 4);
    canvas.round(window, palette::window, 1, 4);
    sidebar(ui, {window.x, window.y, kSidebar, window.h});

    // Header.
    float x    = window.x + kSidebar + 8, room = window.w - kSidebar - 16;
    auto  info = pageInfo(state.page);
    float title = x + 1;
    if (!state.mob.empty()) { // a mob opened from the list
        Rect  back{x, window.y + 6, 15, 15};
        float lit = ease("back", ui.hovers(back) ? 1.F : 0.F);
        canvas.round(back, mix(palette::card, palette::accentDeep, lit), 1, 2);
        canvas.icon(kBack, back.x + 5, back.y + 4, mix(palette::dim, palette::white, lit));
        title += 20;
        if (ui.clicked(back)) {
            openMob({}, frame.now);
        }
    }
    canvas.text(title, window.y + 7, state.mob.empty() ? info.name : mobName(state.mob), palette::white, 1, 1.5F,
                window.x + window.w - 28 - title);
    Rect  cross{window.x + window.w - 22, window.y + 6, 15, 15};
    float lit = ease("close", ui.hovers(cross) ? 1.F : 0.F);
    canvas.round(cross, mix(palette::card, palette::danger, lit), 1, 2);
    canvas.icon(kCross, cross.x + 4, cross.y + 4, mix(palette::dim, palette::white, lit));
    bool closing = ui.clicked(cross);

    // The page, sliding in when it changes.
    ui.page = {x, window.y + kHeader, room, window.h - kHeader - kFooter};
    if (frame.wheel != 0) {
        state.scrollTarget -= static_cast<float>(frame.wheel) * 36;
    }
    float limit        = std::max(0.F, state.pageHeight - ui.page.h);
    state.scrollTarget = std::clamp(state.scrollTarget, 0.F, limit);
    state.scroll      += (state.scrollTarget - state.scroll) * (1 - std::exp(-18 * state.dt));
    if (std::abs(state.scrollTarget - state.scroll) < .1F) {
        state.scroll = state.scrollTarget;
    }
    float entering = easeOut(static_cast<float>(frame.now - state.pageSince) / .2F);
    canvas.opacity = opening * entering;
    canvas.clip    = ui.page;
    ui.inPage      = true;
    float start    = ui.page.y - state.scroll + 8 * (1 - entering);
    ui.y           = start;
    bool scrolls   = limit > 0;
    info.draw(ui, x, room - (scrolls ? 6.F : 0.F));
    state.pageHeight = ui.y - start;
    ui.inPage        = false;
    canvas.clip.reset();
    canvas.opacity = opening;

    if (scrolls) {
        Rect  track{window.x + window.w - 9, ui.page.y, 3, ui.page.h - 2};
        float thumb = std::max(16.F, track.h * ui.page.h / (limit + ui.page.h));
        float at    = track.y + (track.h - thumb) * state.scroll / limit;
        Rect  grab{track.x - 3, track.y, track.w + 6, track.h};
        if (ui.clicked(grab)) {
            state.dragging = "scroll";
        }
        bool active = state.dragging == "scroll";
        if (active) {
            state.scrollTarget = std::clamp((frame.pointer.y - track.y - thumb / 2) / (track.h - thumb), 0.F, 1.F) * limit;
        }
        canvas.round(track, palette::card, 1, 1);
        canvas.round({track.x, at, track.w, thumb}, active || ui.hovers(grab) ? palette::accent : palette::off, 1, 1);
    }

    // Footer: what the mouse is over, and how to leave.
    float foot  = window.y + window.h - 12;
    auto  leave = state.mob.empty() ? tr("Esc: close", "Esc: закрыть") : tr("Esc: back", "Esc: назад");
    canvas.text(x + 1, foot, ui.tip.empty() ? info.tip : ui.tip, ui.tip.empty() ? palette::faint : palette::dim, 1, 1,
                room - canvas.width(leave) - 12);
    canvas.textRight(x + room - 1, foot, leave, palette::faint);

    if (closing) {
        frame.close();
    }
}

} // namespace patpat::ui
