#include "Settings.h"

#include "Animations.h"
#include "Files.h"
#include "MobNames.h"
#include "Stats.h"
#include "Status.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>
#include <variant>

#include <pl/ModMenu.hpp>
#include <pl/ModMenuConfig.hpp>

namespace patpat {

Settings& settings() {
    static Settings instance;
    return instance;
}

namespace menu {
namespace {

struct Text {
    char const* english;
    char const* russian;
    char const* in(bool isRussian) const { return isRussian ? russian : english; }
};

struct Setting {
    char const*                                          key;
    std::variant<std::atomic<bool>*, std::atomic<int>*> value;
    char const*                                          category;
    Text                                                 title;
    Text                                                 description;
    int                                                  usual;
    int                                                  min = 0, max = 0, step = 1;
    Text                                                 unit{"", ""};
    char const*                                          onlyWith = nullptr; // shown while this one is on
};

std::vector<Setting> const& all() {
    auto& s = settings();
    static std::vector<Setting> const list{
        {"hand", &s.hand, "look", {"Animation", "Показывать анимацию"},
         {"The hand, or what you picked instead, over the mob.", "Рука или то, что выбрано вместо неё, над мобом."}, 1},
        {"hand_size", &s.handSize, "look", {"Size", "Размер"}, {"Usually 100%.", "Обычно 100%."},
         100, 50, 250, 5, {"%", "%"}, "hand"},
        {"hand_height", &s.handHeight, "look", {"Height", "Высота"},
         {"Higher or lower over the mob. Usually 0.", "Выше или ниже над мобом. Обычно 0."},
         0, -100, 100, 5, {"cm", "см"}, "hand"},
        {"hide_behind_walls", &s.hideBehindWalls, "look", {"Hide behind walls", "Прятать за стенами"},
         {"When off, the animation is seen through walls.", "Если выключить, анимацию видно и сквозь стены."},
         1, 0, 0, 1, {"", ""}, "hand"},
        {"squash", &s.squash, "look", {"Squash", "Сплющивание"},
         {"The mob sinks a little with every pat.", "Моб чуть приседает от каждого касания."}, 1},
        {"squash_depth", &s.squashDepth, "look", {"Squash depth", "Сила прижатия"},
         {"How low it sinks. Usually 42 cm.", "Насколько низко он приседает. Обычно 42 см."},
         42, 5, 100, 1, {"cm", "см"}, "squash"},
        {"length", &s.length, "look", {"Pat length", "Длительность"},
         {"How long one pat takes. Usually 100%, more is slower.",
          "Сколько длится одно поглаживание. Обычно 100%, больше значит медленнее."},
         100, 50, 300, 10, {"%", "%"}},
        {"swing", &s.swing, "look", {"Swing your arm", "Взмах рукой"},
         {"Your arm moves when you pat, others see it too.", "Твоя рука двигается, когда гладишь. Это видят и другие."}, 1},

        {"series", &s.series, "look", {"Pat series", "Серии поглаживаний"},
         {"Pat one mob without a break: the animation gets faster and the sound higher.",
          "Гладь одного моба без перерыва: анимация ускоряется, а звук становится выше."}, 0},
        {"series_counter", &s.seriesCounter, "look", {"Counter next to the hand", "Счётчик рядом с рукой"},
         {"x10, x20... It starts with the third pat.", "x10, x20... Появляется с третьего раза."},
         1, 0, 0, 1, {"", ""}, "series"},

        {"sound", &s.sound, "sound", {"Pat sound", "Звук поглаживания"}, {"", ""}, 1},
        {"volume", &s.volume, "sound", {"Volume", "Громкость"},
         {"On top of your phone's volume; the game's own sliders don't change it.",
          "Вместе с громкостью телефона. Ползунки громкости в игре на неё не влияют."},
         100, 0, 200, 5, {"%", "%"}, "sound"},

        {"require_sneak", &s.requireSneak, "control", {"Only while sneaking", "Только присев"},
         {"When off, a tap that interacts with the mob pats it while you stand too. Hits stay hits.",
          "Если выключить, стоя моба будет гладить нажатие «взаимодействовать». Удары останутся ударами."}, 1},
        {"require_empty_hand", &s.requireEmptyHand, "control", {"Only with an empty hand", "Только пустой рукой"},
         {"When off, you can pat while holding something.", "Если выключить, гладить можно и с предметом в руке."}, 1},
        {"pat_players", &s.patPlayers, "control", {"Pat players", "Гладить игроков"},
         {"When off, taps on players are left to the game.", "Если выключить, нажатия на игроков достаются игре."}, 1},

        {"sync", &s.sync, "other", {"Share pats with the server", "Паты на сервере"},
         {"On servers with the PatPat plugin, players with the mod see each other's pats.",
          "На серверах с плагином PatPat игроки с модом видят поглаживания друг друга."}, 1},
        {"status", &s.status, "other", {"Status text", "Текст состояния"},
         {"Lines on the screen that say what works. For bug reports.",
          "Строки на экране о том, что работает, а что нет. Нужны для сообщений об ошибках."}, 0},
    };
    return list;
}

std::mutex            gFileMutex;
std::filesystem::path gFile;
bool                  gRussian = false;

constexpr std::string_view kAnimation = "animation";
constexpr std::string_view kMob       = "mob:"; // followed by the kind
constexpr std::string_view kLikeAll   = "like_all";
constexpr std::string_view kNever     = "never";
constexpr int              kNoOwn     = -1;
constexpr int              kNoPats    = -2;

std::atomic<int>           gAnimation{0};
std::mutex                 gMobMutex;
std::map<std::string, int> gMobs; // the kinds met so far and their own animations

bool isChoice(std::string_view key) { return key == kAnimation || key.starts_with(kMob); }

bool applyChoice(std::string_view key, std::string_view value) {
    int const preset = animations::find(value);
    if (key == kAnimation) {
        if (preset < 0) {
            return false;
        }
        gAnimation = preset;
        return true;
    }
    key.remove_prefix(kMob.size());
    int const own = preset >= 0 ? preset : value == kNever ? kNoPats : kNoOwn;
    if (key.empty() || (own == kNoOwn && value != kLikeAll)) {
        return false;
    }
    std::scoped_lock lock(gMobMutex);
    gMobs[std::string(key)] = own;
    return true;
}

std::string_view choiceId(int preset) { return preset == kNoOwn ? kLikeAll : preset == kNoPats ? kNever : animations::presets()[preset].id; }

std::map<std::string, int> mobs() {
    std::scoped_lock lock(gMobMutex);
    return gMobs;
}

pl::modmenu::ConfigOptionV2 option(std::string_view value, std::string label) {
    pl::modmenu::ConfigOptionV2 result;
    result.value = value;
    result.label = std::move(label);
    return result;
}

void publish() {
    static std::mutex mutex; // so that an older page never replaces a newer one
    std::scoped_lock  lock(mutex);
    pl::modmenu::setConfigSchemaJson(kModule, schema(gRussian));
}

// Saves and shows what has changed when the player hasn't patted for a while, away from the game's threads: the page is
// long. Never destroyed, its thread may outlive everything else.
class Later {
public:
    static Later& get() {
        static auto& instance = *new Later;
        return instance;
    }

    void changed() {
        {
            std::scoped_lock lock(mMutex);
            mLast = Clock::now();
            if (!mWaiting) {
                mWaiting = true;
                mFirst   = mLast;
            }
        }
        mWake.notify_one();
    }

private:
    using Clock = std::chrono::steady_clock;

    Later() { std::thread([this] { work(); }).detach(); }

    void work() {
        std::unique_lock lock(mMutex);
        for (;;) {
            mWake.wait(lock, [&] { return mWaiting; });
            for (;;) {
                auto const due = std::min(mLast + std::chrono::milliseconds(1500), mFirst + std::chrono::seconds(6));
                if (Clock::now() >= due) {
                    break;
                }
                mWake.wait_until(lock, due);
            }
            mWaiting = false;
            lock.unlock();
            stats::save();
            save();
            publish();
            lock.lock();
        }
    }

    std::mutex              mMutex;
    std::condition_variable mWake;
    Clock::time_point       mFirst{}, mLast{};
    bool                    mWaiting = false;
};

// 12345 -> "12 345"
std::string grouped(std::uint64_t number) {
    std::string text = std::to_string(number);
    for (auto at = static_cast<int>(text.size()) - 3; at > 0; at -= 3) {
        text.insert(static_cast<std::size_t>(at), " ");
    }
    return text;
}

void addStats(pl::modmenu::ConfigSchemaBuilder& builder, bool russian) {
    int        number = 0;
    auto const card   = [&](std::string title, std::string description) {
        pl::modmenu::ConfigNodeV2 node;
        node.id          = "stats_" + std::to_string(number++);
        node.category    = "stats";
        node.type        = pl::modmenu::ConfigControlTypeV2::Info;
        node.title       = std::move(title);
        node.description = std::move(description);
        builder.node(std::move(node));
    };
    auto const kinds = stats::perKind();
    if (stats::total() == 0) {
        return card(
            Text{"Nobody yet", "Пока никого"}.in(russian),
            Text{"Pat someone and come back.", "Погладь кого-нибудь и возвращайся."}.in(russian)
        );
    }
    card(Text{"Pats in total", "Всего поглаживаний"}.in(russian), grouped(stats::total()));
    if (!kinds.empty()) {
        card(
            Text{"Favourite", "Любимчик"}.in(russian),
            mobName(kinds.front().first, russian) + " · " + grouped(kinds.front().second)
        );
    }
    if (auto const best = stats::best(); best.count > 0) {
        card(Text{"Best series", "Лучшая серия"}.in(russian), mobName(best.kind, russian) + " · x" + grouped(best.count));
    }
    // The launcher takes up to 1024 bytes in one card.
    std::string text;
    int         place = 0, first = 1;
    auto const  flush = [&] {
        if (!text.empty()) {
            card(std::string(Text{"By mob, ", "По мобам, "}.in(russian)) + std::to_string(first) + "–" + std::to_string(place), text);
            text.clear();
            first = place + 1;
        }
    };
    for (auto const& [kind, count] : kinds) {
        auto line = std::to_string(place + 1) + ". " + mobName(kind, russian) + " · " + grouped(count);
        if (text.size() + line.size() > 900) {
            flush();
        }
        ++place;
        text += (text.empty() ? "" : "\n") + line;
        if (place == 200) {
            break;
        }
    }
    flush();
}

bool isToggle(Setting const& setting) { return setting.value.index() == 0; }

int read(Setting const& setting) {
    return std::visit([](auto* value) { return static_cast<int>(value->load()); }, setting.value);
}

std::string toText(Setting const& setting, int value) {
    return isToggle(setting) ? (value != 0 ? "true" : "false") : std::to_string(value);
}

} // namespace

bool apply(std::string_view key, std::string_view text) {
    if (isChoice(key)) {
        return applyChoice(key, text);
    }
    auto const& list = all();
    auto const  it   = std::find_if(list.begin(), list.end(), [&](Setting const& setting) { return key == setting.key; });
    if (it == list.end()) {
        return false;
    }
    if (auto* const* toggle = std::get_if<std::atomic<bool>*>(&it->value)) {
        if (text != "true" && text != "false") {
            return false;
        }
        **toggle = text == "true";
        return true;
    }
    int        number = 0;
    auto const result = std::from_chars(text.data(), text.data() + text.size(), number);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return false;
    }
    *std::get<std::atomic<int>*>(it->value) = std::clamp(number, it->min, it->max);
    return true;
}

void load(std::filesystem::path const& path) {
    std::scoped_lock lock(gFileMutex);
    gFile = path;
    files::read(path, apply);
}

void save() {
    std::scoped_lock lock(gFileMutex);
    if (gFile.empty()) {
        return;
    }
    std::string text;
    auto const  add = [&](std::string_view key, std::string_view value) {
        text.append(key).append("=").append(value).append("\n");
    };
    for (auto const& setting : all()) {
        add(setting.key, toText(setting, read(setting)));
    }
    add(kAnimation, choiceId(gAnimation));
    for (auto const& [kind, preset] : mobs()) {
        add(std::string(kMob) + kind, choiceId(preset));
    }
    files::write(gFile, text);
}

int animationFor(std::string const& kind) {
    std::scoped_lock lock(gMobMutex);
    auto const       it = gMobs.find(kind);
    return it == gMobs.end() || it->second < 0 ? gAnimation.load() : it->second;
}

bool isNeverPatted(std::string const& kind) {
    std::scoped_lock lock(gMobMutex);
    auto const       it = gMobs.find(kind);
    return it != gMobs.end() && it->second == kNoPats;
}

void patted(std::string const& kind) {
    if (files::isKey(kind)) {
        std::scoped_lock lock(gMobMutex);
        // The launcher refuses a page with more than 2048 choices, that is about 145 mobs.
        auto const known = knownKinds();
        auto const own   = [&](std::string const& each) { return std::ranges::find(known, each) != known.end(); };
        if (own(kind) || std::ranges::count_if(gMobs, [&](auto const& each) { return !own(each.first); }) < 50) {
            gMobs.try_emplace(kind, kNoOwn);
        }
    }
    Later::get().changed();
}

std::string schema(bool russian) {
    using namespace pl::modmenu;
    ConfigSchemaBuilder builder;
    builder.defaultCategory("look")
        .category("look", Text{"Look", "Вид"}.in(russian))
        .category(std::string(kAnimation), Text{"Animation", "Анимация"}.in(russian))
        .category("mobs", Text{"Mobs", "Мобы"}.in(russian))
        .category("stats", Text{"Statistics", "Статистика"}.in(russian))
        .category("sound", Text{"Sound", "Звук"}.in(russian))
        .category("control", Text{"Controls", "Управление"}.in(russian))
        .category("other", Text{"Other", "Прочее"}.in(russian));
    for (auto const& setting : all()) {
        ConfigNodeV2 node;
        node.id           = setting.key;
        node.key          = setting.key;
        node.category     = setting.category;
        node.title        = setting.title.in(russian);
        node.description  = setting.description.in(russian);
        node.defaultValue = toText(setting, setting.usual);
        node.type         = isToggle(setting) ? ConfigControlTypeV2::Toggle : ConfigControlTypeV2::SliderInt;
        if (!isToggle(setting)) {
            node.minValue = std::to_string(setting.min);
            node.maxValue = std::to_string(setting.max);
            node.step     = std::to_string(setting.step);
            node.unit     = setting.unit.in(russian);
        }
        if (setting.onlyWith != nullptr) {
            node.visibleWhen = {{setting.onlyWith, ConfigConditionOpV2::Truthy, {}}};
        }
        builder.node(std::move(node));
    }

    std::vector<ConfigOptionV2> options;
    for (auto const& preset : animations::presets()) {
        std::string label(russian ? preset.russian : preset.english);
        if (preset.id == "mwah") {
            label += Text{" (players and cats)", " (игроки и кошки)"}.in(russian);
        }
        options.push_back(option(preset.id, label + " · " + std::string(preset.author)));
    }
    ConfigNodeV2 everyone;
    everyone.id = everyone.key = everyone.category = kAnimation;
    everyone.title       = Text{"What to pat with", "Чем гладить"}.in(russian);
    everyone.description = Text{"Each one has its own sound. After the dot is who made it.",
                                "У каждой анимации свой звук. После точки указан автор."}
                               .in(russian);
    everyone.type            = ConfigControlTypeV2::Choice;
    everyone.choiceStyle     = ConfigChoiceStyleV2::Radio;
    everyone.options         = options;
    everyone.defaultValue    = options[0].value;
    everyone.currentValue    = choiceId(gAnimation);
    everyone.hasCurrentValue = true;
    builder.node(std::move(everyone));

    ConfigNodeV2 hint;
    hint.id          = "mobs_hint";
    hint.category    = "mobs";
    hint.type        = ConfigControlTypeV2::Info;
    hint.title       = Text{"Settings for each mob", "Настройки для каждого моба"}.in(russian);
    hint.description = Text{"Pick what to pat each kind of mob with, or not to pat it at all. Mobs of add-ons show up once you pat them.",
                            "Выбери, чем гладить каждый вид мобов, или запрети его гладить. Мобы из аддонов появятся, когда их погладишь."}
                           .in(russian);
    builder.node(std::move(hint));

    options.insert(options.begin(), option(kLikeAll, Text{"Like everyone", "Как у всех"}.in(russian)));
    options.insert(options.begin() + 1, option(kNever, Text{"Don't pat", "Не гладить"}.in(russian)));
    auto const section = [&](char const* id, Text title, std::map<std::string, int> const& kinds) {
        if (kinds.empty()) {
            return;
        }
        ConfigNodeV2 header;
        header.id          = id;
        header.category    = "mobs";
        header.type        = ConfigControlTypeV2::Section;
        header.title       = title.in(russian);
        header.collapsible = true;
        builder.node(std::move(header));

        std::vector<ConfigNodeV2> nodes;
        for (auto const& [kind, preset] : kinds) {
            ConfigNodeV2 node;
            node.id = node.key   = std::string(kMob) + kind;
            node.category        = "mobs";
            node.section         = id;
            node.title           = mobName(kind, russian);
            node.type            = ConfigControlTypeV2::Choice;
            node.choiceStyle     = ConfigChoiceStyleV2::Dropdown;
            node.options         = options;
            node.defaultValue    = kLikeAll;
            node.currentValue    = choiceId(preset);
            node.hasCurrentValue = true;
            nodes.push_back(std::move(node));
        }
        std::ranges::sort(nodes, {}, &ConfigNodeV2::title);
        for (auto& node : nodes) {
            builder.node(std::move(node));
        }
    };
    auto const                 patted = mobs();
    std::map<std::string, int> others;
    for (auto& kind : knownKinds()) {
        if (!patted.contains(kind)) {
            others.emplace(std::move(kind), kNoOwn);
        }
    }
    section("mobs_patted", {"Patted or set up", "Гладил или настроил"}, patted);
    section("mobs_others", {"The others", "Остальные"}, others);
    addStats(builder, russian);
    return builder.toJson();
}

void create(std::filesystem::path const& directory, std::string const& modId, bool russian) {
    gRussian = russian;
    load(directory / "settings.txt");
    stats::load(directory / "stats.txt");

    pl::modmenu::ModuleBuilder builder(std::string(kModule), "PatPat");
    builder
        .description(Text{"Sneak and tap a mob with an empty hand to pat it.",
                          "Присядь и нажми на моба пустой рукой, чтобы погладить его."}
                         .in(russian))
        .modId(modId)
        .defaultEnabled(true)
        .hideInHudEditor()
        .onToggle([](std::string_view, bool enabled) { settings().enabled = enabled; })
        .onConfigChanged([](std::string_view, std::string_view key, std::string_view value) {
            if (apply(key, value)) {
                save();
                status::refresh();
                if (isChoice(key)) {
                    publish(); // the menu takes the picked ones from the schema
                }
            }
        });
    // The page is made from the schema, but takes the values in use from this list.
    for (auto const& setting : all()) {
        builder.config(
            setting.key,
            setting.title.in(russian),
            isToggle(setting) ? pl::modmenu::ConfigType::Toggle : pl::modmenu::ConfigType::SliderInt,
            toText(setting, read(setting)),
            isToggle(setting) ? "" : std::to_string(setting.min),
            isToggle(setting) ? "" : std::to_string(setting.max)
        );
    }
    if (builder.registerModule()) {
        publish();
    }
}

} // namespace menu

} // namespace patpat
