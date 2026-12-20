#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"

#include "ll/api/io/FileUtils.h"
#include "ll/api/utils/StringUtils.h"
#include "ll/api/utils/SystemUtils.h"

#include "patpat/Animations.h"
#include "patpat/PatPat.h"

// Installs the bundled resource pack (hand textures, sounds, animations) into the game and activates it
// as a global resource pack, so players don't have to import and enable PatPat.mcpack by hand.
// Runs while the mod loads, before the game reads its pack list, so it applies on the same launch.

namespace patpat {

namespace fs = std::filesystem;
using json   = nlohmann::ordered_json;

namespace {

struct PackInfo {
    std::string uuid;
    json        version;
};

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

std::optional<PackInfo> readPackInfo(fs::path const& packDir) {
    auto manifest = readJson(packDir / "manifest.json");
    if (!manifest || !manifest->contains("header")) {
        return std::nullopt;
    }
    auto const& header = (*manifest)["header"];
    if (!header.contains("uuid") || !header.contains("version")) {
        return std::nullopt;
    }
    return PackInfo{header["uuid"].get<std::string>(), header["version"]};
}

// LeviLauncher can isolate a version's data next to its Minecraft.Windows.exe;
// otherwise the game uses %APPDATA%\Minecraft Bedrock.
std::optional<fs::path> findGameDataDir() {
    if (auto exe = ll::sys_utils::getModulePath(nullptr)) {
        auto isolated = exe->parent_path() / "Minecraft Bedrock";
        if (fs::is_directory(isolated / "Users")) {
            return isolated;
        }
    }
    auto appData = ll::sys_utils::getEnvironmentVariable("APPDATA");
    if (!appData.empty()) {
        auto shared = fs::path(ll::string_utils::str2u8str(appData)) / "Minecraft Bedrock";
        if (fs::is_directory(shared / "Users")) {
            return shared;
        }
    }
    return std::nullopt;
}

// An installed copy of our pack (same uuid), e.g. one the player imported from PatPat.mcpack.
std::optional<fs::path> findInstalledPack(fs::path const& packsDir, std::string const& uuid) {
    std::error_code ec;
    for (auto const& entry : fs::directory_iterator(packsDir, ec)) {
        if (!entry.is_directory()) {
            continue;
        }
        if (auto info = readPackInfo(entry.path()); info && info->uuid == uuid) {
            return entry.path();
        }
    }
    return std::nullopt;
}

// Copies files that are missing or differ; returns true if anything changed.
bool syncDirectory(fs::path const& from, fs::path const& to) {
    bool changed = false;
    for (auto const& entry : fs::recursive_directory_iterator(from)) {
        auto target = to / fs::relative(entry.path(), from);
        if (entry.is_directory()) {
            fs::create_directories(target);
            continue;
        }
        auto source = ll::file_utils::readFile(entry.path(), true);
        auto current = fs::exists(target) ? ll::file_utils::readFile(target, true) : std::nullopt;
        if (source && source != current) {
            fs::create_directories(target.parent_path());
            fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing);
            changed = true;
        }
    }

    // Drop files removed from the mod's pack (e.g. an animation taken out of the collection, or the
    // particles older versions generated).
    std::vector<fs::path> stale;
    for (auto const& entry : fs::recursive_directory_iterator(to)) {
        auto relative = fs::relative(entry.path(), to);
        if (entry.is_regular_file() && !fs::exists(from / relative)) {
            stale.push_back(entry.path());
        }
    }
    for (auto const& file : stale) {
        fs::remove(file);
        changed = true;
    }
    return changed;
}

// Puts the pack on top of minecraftpe/global_resource_packs.json; returns true if the file changed.
bool activateGlobally(fs::path const& globalPacksFile, PackInfo const& pack) {
    json packs = json::array();
    if (fs::exists(globalPacksFile)) {
        auto existing = readJson(globalPacksFile);
        if (!existing || !existing->is_array()) {
            return false; // don't overwrite a file we can't read
        }
        packs = *existing;
    }

    auto it = std::ranges::find_if(packs, [&](json const& entry) {
        return entry.is_object() && entry.value("pack_id", "") == pack.uuid;
    });
    if (it != packs.end()) {
        if ((*it)["version"] == pack.version) {
            return false;
        }
        (*it)["version"] = pack.version;
    } else {
        packs.insert(packs.begin(), json{{"pack_id", pack.uuid}, {"version", pack.version}});
    }
    return ll::file_utils::writeFile(globalPacksFile, packs.dump(4));
}

} // namespace

void installResourcePack() {
    auto& mod    = PatPat::getInstance();
    auto& logger = mod.getSelf().getLogger();

    try {
        auto bundled = mod.getSelf().getModDir() / "resource_pack";
        auto pack    = readPackInfo(bundled);
        if (!pack) {
            logger.warn("Bundled resource pack not found in {}", bundled);
            return;
        }

        auto dataDir = findGameDataDir();
        if (!dataDir) {
            logger.warn("Minecraft data folder not found, import PatPat.mcpack manually");
            return;
        }

        auto usersDir  = *dataDir / "Users";
        auto packsDir  = usersDir / "Shared" / "games" / "com.mojang" / "resource_packs";
        auto installed = findInstalledPack(packsDir, pack->uuid);

        if (mod.getConfig().autoInstallResourcePack) {
            fs::create_directories(packsDir);
            if (!installed) {
                installed = packsDir / "PatPat";
            }
            if (syncDirectory(bundled, *installed)) {
                logger.info("Resource pack installed to {}", *installed);
            }

            int activated = 0;
            for (auto const& user : fs::directory_iterator(usersDir)) {
                auto minecraftpe = user.path() / "games" / "com.mojang" / "minecraftpe";
                if (user.path().filename() == "Shared" || !fs::is_directory(minecraftpe)) {
                    continue;
                }
                if (activateGlobally(minecraftpe / "global_resource_packs.json", *pack)) {
                    ++activated;
                }
            }
            if (activated > 0) {
                logger.info("Resource pack activated as a global resource pack");
            }
        }

        AnimationRegistry::getInstance().load(bundled, *dataDir);
    } catch (std::exception const& e) {
        logger.error("Failed to install the resource pack: {}", e.what());
    }
}

} // namespace patpat
