#include "patpat/Animations.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <optional>
#include <unordered_map>

#include "nlohmann/json.hpp"

#include "ll/api/io/FileUtils.h"

#include "mc/platform/UUID.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/player/Player.h"

#include "patpat/PatPat.h"

namespace patpat {

namespace fs = std::filesystem;
using json   = nlohmann::ordered_json;

namespace {

constexpr auto kAnimationsDir = "patpat/animations";

std::string lower(std::string text) {
    std::ranges::transform(text, text.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return text;
}

std::string normalizeEntityId(std::string id) {
    id = lower(std::move(id));
    if (id != "all" && id.find(':') == std::string::npos) {
        id = "minecraft:" + id;
    }
    // Packs made for the Java mod use Java ids.
    static std::unordered_map<std::string, std::string> const javaToBedrock{
        {"minecraft:evoker", "minecraft:evocation_illager"},
        {"minecraft:villager", "minecraft:villager_v2"},
        {"minecraft:zombie_villager", "minecraft:zombie_villager_v2"},
        {"minecraft:zombified_piglin", "minecraft:zombie_pigman"},
        {"minecraft:tropical_fish", "minecraft:tropicalfish"},
        {"minecraft:snow_golem", "minecraft:snow_golem"},
        {"minecraft:mooshroom", "minecraft:mooshroom"},
    };
    if (auto it = javaToBedrock.find(id); it != javaToBedrock.end()) {
        return it->second;
    }
    return id;
}

// Java ids ("patpat:textures/x.png", "patpat:lopi") to Bedrock paths and sound names.
std::string texturePath(std::string path) {
    if (auto colon = path.find(':'); colon != std::string::npos) {
        path = path.substr(colon + 1);
    }
    for (auto ext : {".png", ".tga"}) {
        if (path.ends_with(ext)) {
            path.resize(path.size() - 4);
        }
    }
    return path;
}

std::string soundName(std::string id) {
    std::ranges::replace(id, ':', '.');
    return id;
}

std::optional<json> readJson(fs::path const& path) {
    auto content = ll::file_utils::readFile(path);
    if (!content) {
        return std::nullopt;
    }
    auto data = json::parse(*content, nullptr, false, true);
    if (data.is_discarded()) {
        return std::nullopt;
    }
    return data;
}

// Width and height from a PNG's IHDR chunk.
std::optional<std::pair<int, int>> pngSize(fs::path const& file) {
    std::ifstream in(file, std::ios::binary);
    std::array<unsigned char, 24> head{};
    if (!in.read(reinterpret_cast<char*>(head.data()), head.size())) {
        return std::nullopt;
    }
    auto be32 = [&](size_t at) {
        return static_cast<int>((head[at] << 24) | (head[at + 1] << 16) | (head[at + 2] << 8) | head[at + 3]);
    };
    if (head[1] != 'P' || head[2] != 'N' || head[3] != 'G') {
        return std::nullopt;
    }
    return std::pair{be32(16), be32(20)};
}

float number(json const& object, std::initializer_list<char const*> keys, float fallback) {
    for (auto key : keys) {
        if (object.contains(key) && object[key].is_number()) {
            return object[key].get<float>();
        }
    }
    return fallback;
}

std::string text(json const& object, char const* key) {
    return object.contains(key) && object[key].is_string() ? object[key].get<std::string>() : std::string{};
}

struct PackDir {
    fs::path    dir;
    std::string name;
};

// Active global resource packs, top priority first.
std::vector<PackDir> activePacks(fs::path const& dataDir, std::string const& ownUuid) {
    std::vector<std::string> order;
    std::error_code          ec;
    auto                     users = dataDir / "Users";
    for (auto const& user : fs::directory_iterator(users, ec)) {
        auto list = readJson(user.path() / "games" / "com.mojang" / "minecraftpe" / "global_resource_packs.json");
        if (!list || !list->is_array()) {
            continue;
        }
        for (auto const& entry : *list) {
            auto id = entry.is_object() ? entry.value("pack_id", "") : "";
            if (!id.empty() && id != ownUuid && std::ranges::find(order, id) == order.end()) {
                order.push_back(id);
            }
        }
    }

    std::unordered_map<std::string, fs::path> byUuid;
    for (auto const& user : fs::directory_iterator(users, ec)) {
        for (auto folder : {"resource_packs", "development_resource_packs"}) {
            for (auto const& pack : fs::directory_iterator(user.path() / "games" / "com.mojang" / folder, ec)) {
                if (auto manifest = readJson(pack.path() / "manifest.json")) {
                    auto uuid = manifest->value("/header/uuid"_json_pointer, std::string{});
                    if (!uuid.empty()) {
                        byUuid.emplace(uuid, pack.path());
                    }
                }
            }
        }
    }

    std::vector<PackDir> packs;
    for (auto const& uuid : order) {
        if (auto it = byUuid.find(uuid); it != byUuid.end()) {
            packs.push_back({it->second, it->second.filename().string()});
        }
    }
    return packs;
}

} // namespace

AnimationRegistry& AnimationRegistry::getInstance() {
    static AnimationRegistry instance;
    return instance;
}

std::vector<AnimationRegistry::Entry> AnimationRegistry::loadFolder(
    fs::path const&    folder,
    fs::path const&    packRoot,
    std::string const& packName) {
    auto&              logger = PatPat::getInstance().getSelf().getLogger();
    std::vector<Entry> entries;
    std::error_code    ec;
    if (!fs::is_directory(folder)) {
        return entries;
    }
    std::vector<fs::path> files;
    for (auto const& file : fs::recursive_directory_iterator(folder, ec)) {
        auto ext = file.path().extension().string();
        if (file.is_regular_file() && (ext == ".json" || ext == ".json5")) {
            files.push_back(file.path());
        }
    }
    std::ranges::sort(files);

    for (auto const& file : files) {
        auto source = packName + "/" + fs::relative(file, packRoot).generic_string();
        auto data   = readJson(file);
        if (!data || !data->is_object() || !data->contains("animation") || !data->contains("entities")) {
            logger.warn("Custom animation {}: not a valid animation file, skipped", source);
            continue;
        }
        auto const& anim  = (*data)["animation"];
        auto const  frame = anim.contains("frame") && anim["frame"].is_object() ? anim["frame"] : json::object();

        Entry entry;
        entry.source    = source;
        entry.blacklist = data->value("blacklist", false);
        entry.priority  = static_cast<int>(number(*data, {"priority"}, 0));

        auto texture = texturePath(text(anim, "texture"));
        auto png     = pngSize(packRoot / (texture + ".png"));
        if (texture.empty() || !png) {
            logger.warn("Custom animation {}: texture '{}' not found in the pack, skipped", source, texture);
            continue;
        }
        int frames           = std::max(1, static_cast<int>(number(frame, {"totalFrames"}, 5)));
        auto [width, height] = *png;

        // Same aspect handling as PatPatClientRenderer: the longer side of a frame is one unit.
        float frameWidth = static_cast<float>(width) / static_cast<float>(frames);
        float aspectX = 1, aspectY = 1;
        if (static_cast<float>(height) > frameWidth) {
            aspectX = frameWidth / static_cast<float>(height);
        } else if (static_cast<float>(height) < frameWidth) {
            aspectY = static_cast<float>(height) / frameWidth;
        }
        float scaleX = aspectX * number(frame, {"scaleX"}, 1);
        float scaleY = aspectY * number(frame, {"scaleY"}, 1);

        auto& animation      = entry.animation;
        animation.durationMs = std::clamp(number(anim, {"duration"}, 240), 50.0F, 5000.0F);
        animation.id         = source;
        animation.offsetY    = -number(frame, {"offsetY"}, 0);
        animation.texture    = texture;
        animation.frames     = frames;
        animation.scaleX     = scaleX;
        animation.scaleY     = scaleY;
        animation.offsetX    = .85F * number(frame, {"offsetX"}, 0);
        animation.offsetZ    = .85F * number(frame, {"offsetZ"}, 0);

        if (anim.contains("sound")) {
            auto const& sound = anim["sound"];
            if (sound.is_string()) {
                animation.sound = soundName(sound.get<std::string>());
            } else if (sound.is_object()) {
                animation.sound    = soundName(text(sound, "id"));
                animation.volume   = number(sound, {"volume"}, 1);
                animation.minPitch = number(sound, {"min_pitch", "minPitch"}, 1);
                animation.maxPitch = number(sound, {"max_pitch", "maxPitch"}, 1);
            }
        }

        // "entities": "all" | "id" | {id, name, uuid, from} | [...]
        auto entities = (*data)["entities"];
        if (!entities.is_array()) {
            entities = json::array({entities});
        }
        for (auto const& item : entities) {
            EntityMatch match;
            if (item.is_string()) {
                match.id = normalizeEntityId(item.get<std::string>());
            } else if (item.is_object()) {
                match.id   = normalizeEntityId(text(item, "id"));
                match.name = text(item, "name");
                match.uuid = lower(text(item, "uuid"));
                if (item.contains("from") && item["from"].is_array()) {
                    for (auto const& player : item["from"]) {
                        match.from.push_back({text(player, "name"), lower(text(player, "uuid"))});
                    }
                }
            } else {
                continue;
            }
            entry.useForAll |= match.id == "all";
            entry.entities.push_back(std::move(match));
        }
        entries.push_back(std::move(entry));
    }

    // Higher priority first; equal priority: later file first (the Java mod sorts and reverses).
    std::ranges::stable_sort(entries, [](Entry const& a, Entry const& b) {
        if (a.priority != b.priority) {
            return a.priority > b.priority;
        }
        return a.source > b.source;
    });
    return entries;
}

void AnimationRegistry::reload() {
    if (!mBundledPack.empty()) {
        load(mBundledPack, mDataDir);
    }
}

void AnimationRegistry::load(fs::path const& bundledPack, fs::path const& dataDir) {
    auto& logger = PatPat::getInstance().getSelf().getLogger();
    mBundledPack = bundledPack;
    mDataDir     = dataDir;
    mEntries.clear();
    mPresets.clear();
    mPresetEntries.clear();

    std::string ownUuid;
    if (auto manifest = readJson(bundledPack / "manifest.json")) {
        ownUuid = manifest->value("/header/uuid"_json_pointer, std::string{});
    }

    std::error_code ec;

    // The player's packs first (in their priority order), PatPat's own animations last, as in the Java mod.
    for (auto const& pack : activePacks(dataDir, ownUuid)) {
        auto entries = loadFolder(pack.dir / kAnimationsDir, pack.dir, pack.name);
        std::ranges::move(entries, std::back_inserter(mEntries));
    }
    auto builtIn = loadFolder(bundledPack / kAnimationsDir, bundledPack, "PatPat");
    std::ranges::move(builtIn, std::back_inserter(mEntries));

    // The collection: every preset is read now, so switching presets needs no restart.
    std::vector<fs::path> collection;
    for (auto const& dir : fs::directory_iterator(bundledPack / "patpat" / "collection", ec)) {
        if (dir.is_directory()) {
            collection.push_back(dir.path());
        }
    }
    std::ranges::sort(collection);
    for (auto const& dir : collection) {
        auto meta = readJson(dir / "pack.json").value_or(json::object());
        AnimationPreset preset{
            .id      = dir.filename().string(),
            .nameEn  = meta.value("/name/en"_json_pointer, dir.filename().string()),
            .nameRu  = meta.value("/name/ru"_json_pointer, dir.filename().string()),
            .author  = meta.value("author", ""),
            .license = meta.value("license", ""),
            .url     = meta.value("url", ""),
        };
        auto entries = loadFolder(dir / "animations", bundledPack, "PatPat/" + preset.id);
        if (entries.empty()) {
            continue;
        }
        mPresets.push_back(std::move(preset));
        mPresetEntries.push_back(std::move(entries));
    }

    logger.info("Custom animations loaded: {}, collection presets: {}", mEntries.size(), mPresets.size());
    for (auto const& entry : mEntries) {
        debugLog("animation {} -> {} ({} ms, sound {})", entry.source, entry.animation.id,
                 entry.animation.durationMs, entry.animation.sound);
    }
}

Animation const* AnimationRegistry::match(std::vector<Entry> const& entries, Actor const& target,
                                          Player const* whoPats) const {
    if (entries.empty()) {
        return nullptr;
    }
    auto type = lower(target.getTypeName());
    auto name = target.getNameTag();

    auto targetUuid = [&]() -> std::string {
        if (!target.isPlayer()) {
            return {};
        }
        return lower(static_cast<Player const&>(target).getUuid().asString());
    };
    auto patterMatches = [&](PlayerMatch const& player) {
        if (whoPats == nullptr) {
            return false;
        }
        if (!player.name.empty() && player.name != whoPats->getNameTag()) {
            return false;
        }
        return player.uuid.empty() || player.uuid == lower(whoPats->getUuid().asString());
    };

    for (auto const& entry : entries) {
        if (entry.useForAll) {
            if (!entry.blacklist) {
                return &entry.animation;
            }
            continue;
        }
        bool matched = false;
        for (auto const& m : entry.entities) {
            if (m.id != type) {
                continue;
            }
            if (!m.name.empty() && m.name != name) {
                continue;
            }
            if (!m.uuid.empty() && m.uuid != targetUuid()) {
                continue;
            }
            if (!m.from.empty() && std::ranges::none_of(m.from, patterMatches)) {
                continue;
            }
            matched = true;
            break;
        }
        if (matched != entry.blacklist) {
            return &entry.animation;
        }
    }
    return nullptr;
}

std::vector<AnimationRegistry::Entry> const* AnimationRegistry::presetEntries(std::string const& id) const {
    auto it = std::ranges::find(mPresets, id, &AnimationPreset::id);
    return it == mPresets.end() ? nullptr : &mPresetEntries[static_cast<size_t>(it - mPresets.begin())];
}

Animation const& AnimationRegistry::preview(std::string const& presetId) const {
    auto const* entries = presetEntries(presetId);
    return entries ? entries->front().animation : mDefault; // presets without animations aren't loaded
}

Animation const& AnimationRegistry::choose(Actor const& target, Player const* whoPats) const {
    auto const& config = PatPat::getInstance().getConfig();
    if (auto const* own = ownAnimation(config, target.getTypeName())) {
        if (own->empty()) {
            return mDefault;
        }
        if (auto const* entries = presetEntries(*own)) {
            auto const* found = match(*entries, target, whoPats);
            return found ? *found : entries->front().animation;
        }
    }
    if (auto const* found = match(mEntries, target, whoPats)) {
        return *found;
    }
    if (auto const* entries = presetEntries(config.animation)) {
        if (auto const* found = match(*entries, target, whoPats)) {
            return *found;
        }
    }
    return mDefault;
}

} // namespace patpat
