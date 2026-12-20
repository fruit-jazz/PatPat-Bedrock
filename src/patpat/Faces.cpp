#include "patpat/Faces.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <vector>

#include "mc/client/game/IClientInstance.h"
#include "mc/client/renderer/TextureGroup.h"
#include "mc/deps/core/container/Blob.h"
#include "mc/deps/core/file/PathView.h"
#include "mc/deps/core/image/Image.h"
#include "mc/deps/core/image/ImageFormat.h"
#include "mc/deps/core/image/ImageUsage.h"
#include "mc/deps/core/math/AlphaUsage.h"
#include "mc/deps/core/resource/ResourceLocation.h"
#include "mc/deps/core_graphics/ImageBuffer.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/actor/player/SerializedSkinImpl.h"
#include "mc/world/actor/player/SerializedSkinRef.h"
#include "mc/world/actor/player/SkinImage.h"
#include "mc/world/actor/player/AnimatedImageData.h"
#include "mc/world/actor/player/persona/AnimatedTextureType.h"
#include "mc/deps/json/Value.h"

#include "nlohmann/json.hpp"

#include "patpat/PatPat.h"

namespace patpat::faces {

namespace {

constexpr int kSize = 8; // the face is 8 by 8 pixels in a 64 wide skin

using Face = std::array<uint8_t, kSize * kSize * 4>; // RGBA

struct Known {
    std::optional<Face> face;             // empty: none saved
    bool                uploaded = false; // to the game's texture group
    bool                changed  = false; // since it was uploaded
};

std::mutex                   gMutex;
std::map<std::string, Known> gFaces;  // by player name, as far as looked up
std::set<std::string>        gUnread; // players whose skin could not be read, told once
std::set<std::string>        gDumped; // players whose skin was saved to faces/skins

std::filesystem::path folder() { return PatPat::getInstance().getSelf().getConfigDir() / "faces"; }

// A file name that works for any player name.
std::string fileName(std::string const& name) {
    uint64_t hash = 14695981039346656037ULL; // FNV-1a
    for (unsigned char each : name) {
        hash = (hash ^ each) * 1099511628211ULL;
    }
    char text[17];
    std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(hash));
    return text;
}

// ---- Where the face is in a skin. Skins with their own model (and character-creator ones) don't keep it at the
// classic place, so the head in the skin's geometry says where it is, the way Lamium's radar faces read it
// (https://github.com/amatouhake/Lamium, LGPL-3.0).

struct Box {
    double x0, y0, x1, y1; // the front of the cube, model units, y up
    double u, v, w, h;     // its front face in the texture, texture units
    double z     = 0;      // how near the front is: smaller is nearer, the model facing -z
    bool   whole = false;  // the face itself: drawn even where clear, as the game draws it
};

struct Head {
    std::vector<Box> boxes; // far to near
    Box              area{}; // the face: the largest front of the head bone
    double           textureWidth = 64;
    bool             animatedFace = false; // painted on the skin's animated face image
};

double number(nlohmann::json const& array, size_t i) {
    return array.is_array() && i < array.size() && array[i].is_number() ? array[i].get<double>() : 0;
}

std::string lower(std::string text) {
    for (auto& each : text) {
        each = static_cast<char>(std::tolower(static_cast<unsigned char>(each)));
    }
    return text;
}

// The front (north) face of a cube in the texture, from box or per-face UVs.
bool frontOf(nlohmann::json const& cube, double w, double h, double d, Box& box) {
    auto const& uv = cube.contains("uv") ? cube["uv"] : nlohmann::json();
    if (uv.is_array()) {
        box.u = number(uv, 0) + d, box.v = number(uv, 1) + d, box.w = w, box.h = h;
        return true;
    }
    if (!uv.is_object() || !uv.contains("north") || !uv["north"].is_object() || !uv["north"].contains("uv")) {
        return false;
    }
    auto const& north = uv["north"];
    bool        sized = north.contains("uv_size");
    box.u = number(north["uv"], 0), box.v = number(north["uv"], 1);
    box.w = sized ? number(north["uv_size"], 0) : w;
    box.h = sized ? number(north["uv_size"], 1) : h;
    return true;
}

// Front-facing polygons of a character-creator mesh; its UVs are fractions, v from the bottom.
void meshFronts(nlohmann::json const& mesh, double textureWidth, std::vector<Box>& boxes) {
    if (!mesh.is_object() || !mesh.value("normalized_uvs", false)) {
        return;
    }
    for (auto key : {"positions", "uvs", "normals", "polys"}) {
        if (!mesh.contains(key) || !mesh[key].is_array()) {
            return;
        }
    }
    auto const &positions = mesh["positions"], &uvs = mesh["uvs"], &normals = mesh["normals"];
    for (auto const& poly : mesh["polys"]) {
        if (!poly.is_array() || poly.size() < 3) {
            continue;
        }
        double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9, u0 = 1e9, v0 = 1e9, u1 = -1e9, v1 = -1e9, z = 0;
        bool   front = true;
        for (auto const& corner : poly) {
            if (!corner.is_array() || corner.size() < 3 || !corner[0].is_number_unsigned() || !corner[1].is_number_unsigned()
                || !corner[2].is_number_unsigned()) {
                front = false;
                break;
            }
            auto at = corner[0].get<size_t>(), normal = corner[1].get<size_t>(), uv = corner[2].get<size_t>();
            if (at >= positions.size() || normal >= normals.size() || uv >= uvs.size() || number(normals[normal], 2) > -.99) {
                front = false;
                break;
            }
            double x = number(positions[at], 0), y = number(positions[at], 1);
            double u = number(uvs[uv], 0), v = number(uvs[uv], 1);
            z        = number(positions[at], 2);
            x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
            u0 = std::min(u0, u), u1 = std::max(u1, u), v0 = std::min(v0, v), v1 = std::max(v1, v);
        }
        if (front && x1 > x0 && y1 > y0 && u1 > u0 && v1 > v0) {
            boxes.push_back({x0, y0, x1, y1, u0 * textureWidth, (1 - v1) * textureWidth, (u1 - u0) * textureWidth,
                             (v1 - v0) * textureWidth, z});
        }
    }
}

// The "head" bone and the bones hanging from it (the hat layer), armour left out.
std::optional<Head> headOf(nlohmann::json const& bones, double textureWidth) {
    if (!bones.is_array()) {
        return std::nullopt;
    }
    std::map<std::string, std::string>                    parents;
    std::vector<std::pair<std::string, nlohmann::json const*>> list;
    for (auto const& bone : bones) {
        if (!bone.is_object() || !bone.contains("name") || !bone["name"].is_string() || bone.value("neverRender", false)) {
            continue;
        }
        auto name     = lower(bone["name"].get<std::string>());
        parents[name] = bone.contains("parent") && bone["parent"].is_string() ? lower(bone["parent"].get<std::string>()) : "";
        list.emplace_back(name, &bone);
    }
    auto underHead = [&](std::string name) {
        for (int depth = 0; depth < 8 && !name.empty(); ++depth) {
            if (name == "head") {
                return true;
            }
            auto it = parents.find(name);
            name    = it == parents.end() ? "" : it->second;
        }
        return false;
    };
    Head   head{{}, {}, textureWidth > 0 ? textureWidth : 64};
    size_t ofHead = 0; // boxes of the head bone itself
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 1) {
            ofHead = head.boxes.size();
        }
        for (auto const& [name, bone] : list) {
            if ((name == "head") != (pass == 0) || name.find("helmet") != std::string::npos
                || name.find("armor") != std::string::npos || !underHead(name)) {
                continue;
            }
            if (bone->contains("poly_mesh")) {
                meshFronts((*bone)["poly_mesh"], head.textureWidth, head.boxes);
            }
            if (!bone->contains("cubes") || !(*bone)["cubes"].is_array()) {
                continue;
            }
            for (auto const& cube : (*bone)["cubes"]) {
                if (!cube.is_object() || !cube.contains("origin") || !cube.contains("size")) {
                    continue;
                }
                double x = number(cube["origin"], 0), y = number(cube["origin"], 1), z = number(cube["origin"], 2);
                double w = number(cube["size"], 0), h = number(cube["size"], 1), d = number(cube["size"], 2);
                Box    box{x, y, x + w, y + h};
                box.z = z;
                if (w > 0 && h > 0 && frontOf(cube, w, h, d, box)) {
                    head.boxes.push_back(box);
                }
            }
        }
    }
    if (ofHead == 0) {
        return std::nullopt;
    }
    // The face is the head's largest front, not an eye or a horn on it. Layers come later in the list, so a
    // layer at the same place as what it covers counts as a little nearer.
    auto size    = [](Box const& box) { return (box.x1 - box.x0) * (box.y1 - box.y0); };
    auto largest = std::max_element(head.boxes.begin(), head.boxes.begin() + static_cast<std::ptrdiff_t>(ofHead),
                                    [&](Box const& a, Box const& b) { return size(a) < size(b); });
    largest->whole = true;
    head.area      = *largest;
    for (size_t i = 0; i < head.boxes.size(); ++i) {
        head.boxes[i].z -= .001 * static_cast<double>(i);
    }
    std::ranges::stable_sort(head.boxes, [](Box const& a, Box const& b) { return a.z > b.z; });
    return head;
}

// The head in a skin's geometry: the one its resource patch names, else its animated face, else any.
std::optional<Head> headInGeometry(std::string const& text, std::string const& resourcePatch) {
    auto root = nlohmann::json::parse(text, nullptr, false);
    if (root.is_string()) {
        root = nlohmann::json::parse(root.get<std::string>(), nullptr, false);
    }
    if (root.is_discarded() || !root.is_object()) {
        return std::nullopt;
    }
    std::string wanted, animated;
    if (auto patch = nlohmann::json::parse(resourcePatch, nullptr, false); patch.is_object() && patch.contains("geometry")
                                                                            && patch["geometry"].is_object()) {
        wanted   = patch["geometry"].value("default", "");
        animated = patch["geometry"].value("animated_face", "");
    }
    struct Geometry {
        std::string           id;
        nlohmann::json const* bones;
        double                width;
    };
    std::vector<Geometry> found;
    if (root.contains("minecraft:geometry") && root["minecraft:geometry"].is_array()) {
        for (auto const& each : root["minecraft:geometry"]) {
            if (!each.is_object() || !each.contains("bones")) {
                continue;
            }
            auto const& about = each.contains("description") && each["description"].is_object() ? each["description"]
                                                                                                  : nlohmann::json::object();
            found.push_back({about.value("identifier", ""), &each["bones"], about.value("texture_width", 64.0)});
        }
    }
    for (auto const& [key, each] : root.items()) {
        if (key.starts_with("geometry.") && each.is_object() && each.contains("bones")) {
            found.push_back({key.substr(0, key.find(':')), &each["bones"], each.value("texturewidth", 64.0)});
        }
    }
    auto from = [&](Geometry const& geometry) {
        auto head = headOf(*geometry.bones, geometry.width);
        if (head) {
            head->animatedFace = !animated.empty() && geometry.id == animated;
        }
        return head;
    };
    for (auto const* id : {&wanted, &animated}) {
        for (auto const& geometry : found) {
            if (!id->empty() && geometry.id == *id) {
                if (auto head = from(geometry)) {
                    return head;
                }
            }
        }
    }
    for (auto const& geometry : found) {
        if (auto head = from(geometry)) {
            return head;
        }
    }
    return std::nullopt;
}

bool usable(mce::Image const& image) {
    return image.imageFormat == mce::ImageFormat::RGBA8Unorm && image.mWidth > 0 && image.mHeight > 0
        && image.mImageBytes.size() >= static_cast<size_t>(image.mWidth) * image.mHeight * 4;
}

// The face, 8 by 8, as the head's boxes show it from the front over the face's area, nearer ones (the hat, the
// eyes) covering farther ones where they are not clear.
bool paint(mce::Image const& image, Head const& head, Face& face) {
    double      scale = image.mWidth / head.textureWidth;
    auto const& area  = head.area;
    uint8_t const* pixels = image.mImageBytes.data();
    bool  seen = false;
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            // Seen from the front the model's +x is on the right.
            double px = area.x0 + (x + .5) / kSize * (area.x1 - area.x0);
            double py = area.y1 - (y + .5) / kSize * (area.y1 - area.y0);
            uint8_t const* shown = nullptr;
            for (auto const& box : head.boxes) {
                if (px < box.x0 || px >= box.x1 || py < box.y0 || py >= box.y1) {
                    continue;
                }
                double fx = (px - box.x0) / (box.x1 - box.x0), fy = (box.y1 - py) / (box.y1 - box.y0);
                auto   sx = static_cast<int64_t>(std::floor((box.u + fx * box.w) * scale));
                auto   sy = static_cast<int64_t>(std::floor((box.v + fy * box.h) * scale));
                if (sx < 0 || sy < 0 || sx >= image.mWidth || sy >= image.mHeight) {
                    continue;
                }
                uint8_t const* texel = pixels + (sy * image.mWidth + sx) * 4;
                if (texel[3] != 0 || box.whole) {
                    shown = texel;
                }
            }
            uint8_t* to = face.data() + (y * kSize + x) * 4;
            if (shown) {
                to[0] = shown[0], to[1] = shown[1], to[2] = shown[2];
                seen |= (shown[0] | shown[1] | shown[2]) != 0;
            } else {
                to[0] = to[1] = to[2] = 0;
            }
            to[3] = 255;
        }
    }
    return seen;
}

// The classic layout: the face at (8, 8) and the hat at (40, 8) per 64 pixels of width.
bool classicFace(mce::Image const& image, Face& face) {
    if (image.mWidth < 64 || image.mWidth % 64 != 0 || image.mHeight < image.mWidth / 2) {
        return false;
    }
    Box  base{-4, 24, 4, 32, 8, 8, 8, 8, 0, true}, hat{-4, 24, 4, 32, 40, 8, 8, 8, -1, false};
    Head head{{base, hat}, base, 64};
    return paint(image, head, face);
}

// What a face was read from, saved in faces/skins with the debug log on, to check a face that came out wrong.
struct Source {
    mce::Image const* image = nullptr;
    std::string       geometry, patch;
};

bool readFace(Actor const& actor, Face& face, Source& source) {
    if (!actor.isPlayer()) {
        return false;
    }
    auto const& ref = static_cast<Player const&>(actor).mSkin.get(); // the skin, or null
    if (!ref || !ref->mSkinImpl.get()) {
        return false;
    }
    auto const&       skin  = ref->mSkinImpl.get()->mObject;
    mce::Image const& image = skin.mSkinImage.get();
    source.image            = &image;
    source.patch            = skin.mResourcePatch.get();
    try {
        for (auto const* geometry : {&skin.mGeometryData.get(), &skin.mGeometryDataMutable.get()}) {
            auto text = geometry->toStyledString();
            if (source.geometry.size() < 8) {
                source.geometry = text;
            }
            auto head = headInGeometry(text, skin.mResourcePatch.get());
            if (!head) {
                continue;
            }
            mce::Image const* texture = &image;
            if (head->animatedFace) {
                texture = nullptr;
                for (auto const& animated : skin.mSkinAnimatedImages.get()) {
                    if (static_cast<persona::AnimatedTextureType>(animated.mType) == persona::AnimatedTextureType::Face) {
                        texture = &static_cast<mce::Image const&>(*animated.mImage);
                        break;
                    }
                }
            }
            if (texture && usable(*texture) && paint(*texture, *head, face)) {
                return true;
            }
        }
    } catch (...) {
    }
    return usable(image) && classicFace(image, face);
}

// ---- A tiny PNG writer: uncompressed, which is fine for faces and skins.

uint32_t crc32(std::string const& data) {
    uint32_t crc = 0xFFFFFFFF;
    for (unsigned char each : data) {
        crc ^= each;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1) != 0 ? 0xEDB88320 ^ (crc >> 1) : crc >> 1;
        }
    }
    return ~crc;
}

void put32(std::string& out, uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out += static_cast<char>((value >> shift) & 0xFF);
    }
}

void chunk(std::string& out, char const* type, std::string const& data) {
    put32(out, static_cast<uint32_t>(data.size()));
    std::string body = type + data;
    out += body;
    put32(out, crc32(body));
}

std::string png(uint8_t const* rgba, uint32_t width, uint32_t height) {
    std::string rows;
    for (uint32_t y = 0; y < height; ++y) {
        rows += '\0'; // no filter
        rows.append(reinterpret_cast<char const*>(rgba) + static_cast<size_t>(y) * width * 4, static_cast<size_t>(width) * 4);
    }
    std::string zlib{"\x78\x01", 2};
    for (size_t at = 0; at < rows.size() || at == 0; at += 65535) { // stored blocks
        auto length = static_cast<uint16_t>(std::min<size_t>(rows.size() - at, 65535));
        zlib += static_cast<char>(at + length >= rows.size() ? 1 : 0); // the last one
        zlib += static_cast<char>(length & 0xFF);
        zlib += static_cast<char>(length >> 8);
        zlib += static_cast<char>(~length & 0xFF);
        zlib += static_cast<char>((~length >> 8) & 0xFF);
        zlib.append(rows, at, length);
    }
    uint32_t a = 1, b = 0;
    for (unsigned char each : rows) {
        a = (a + each) % 65521;
        b = (b + a) % 65521;
    }
    put32(zlib, (b << 16) | a);

    std::string header;
    put32(header, width);
    put32(header, height);
    header += std::string{"\x08\x06\x00\x00\x00", 5}; // 8 bits, RGBA

    std::string out{"\x89PNG\r\n\x1a\n", 8};
    chunk(out, "IHDR", header);
    chunk(out, "IDAT", zlib);
    chunk(out, "IEND", {});
    return out;
}

// Reads back what png() wrote.
std::optional<Face> readPng(std::filesystem::path const& path) {
    std::ifstream file(path, std::ios::binary);
    std::string   data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    constexpr size_t kRows = 48; // signature, IHDR, IDAT's length and type, zlib and block headers; then
                                 // Adler-32, IDAT's CRC and IEND
    if (data.size() != kRows + kSize * (1 + kSize * 4) + 4 + 4 + 12 || data.compare(1, 3, "PNG") != 0) {
        return std::nullopt;
    }
    Face face{};
    for (int y = 0; y < kSize; ++y) {
        std::memcpy(face.data() + y * kSize * 4, data.data() + kRows + y * (1 + kSize * 4) + 1, kSize * 4);
    }
    return face;
}

std::string location(std::string const& name) { return "patpat/faces/" + fileName(name); }

bool upload(IClientInstance& client, std::string const& name, Face const& face, bool again) {
    auto group = client.getTextureGroup();
    if (!group) {
        return false;
    }
    mce::Image image(kSize, kSize, mce::ImageFormat::RGBA8Unorm, mce::ImageUsage::SRGB);
    image.mAlphaUsage = mce::AlphaUsage::Data;
    image.setRawImage(mce::Blob(face.data(), face.size()));
    cg::ImageBuffer  buffer(std::move(image));
    ResourceLocation where(Core::PathView(location(name)), ResourceFileSystem::Raw);
    if (again) {
        return group->updateTextureInPlace(where, std::move(buffer));
    }
    group->uploadTexture(where, std::move(buffer));
    return true;
}

bool write(std::filesystem::path const& path, std::string const& data) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(file);
}

} // namespace

void remember(Actor const& player, std::string const& name) {
    if (name.empty()) {
        return;
    }
    Face             face{};
    Source           source;
    bool             read = readFace(player, face, source);
    std::scoped_lock lock(gMutex);
    if (source.image && PatPat::getInstance().getConfig().debugLogEnabled && gDumped.insert(name).second) {
        std::error_code error;
        auto            skins = folder() / "skins";
        std::filesystem::create_directories(skins, error);
        auto const& image = *source.image;
        if (image.imageFormat == mce::ImageFormat::RGBA8Unorm
            && image.mImageBytes.size() >= static_cast<size_t>(image.mWidth) * image.mHeight * 4) {
            write(skins / (fileName(name) + ".png"), png(image.mImageBytes.data(), image.mWidth, image.mHeight));
        }
        write(skins / (fileName(name) + ".txt"), name + "\n" + source.patch + "\n" + source.geometry);
    }
    if (!read) {
        if (gUnread.insert(name).second) {
            PatPat::getInstance().getSelf().getLogger().info("No face for {}: the skin is not a usual one", name);
        }
        return;
    }
    auto& known = gFaces[name];
    if (known.face == face) {
        return;
    }
    std::error_code error;
    std::filesystem::create_directories(folder(), error);
    if (!write(folder() / (fileName(name) + ".png"), png(face.data(), kSize, kSize))) {
        PatPat::getInstance().getSelf().getLogger().warn("Could not save the face of {}", name);
    } else if (!known.face) {
        PatPat::getInstance().getSelf().getLogger().info("Saved the face of {}", name);
    }
    known.face    = face;
    known.changed = known.uploaded;
}

std::string texture(IClientInstance& client, std::string const& name) {
    std::scoped_lock lock(gMutex);
    auto [it, added] = gFaces.try_emplace(name);
    auto& known      = it->second;
    if (added) {
        known.face = readPng(folder() / (fileName(name) + ".png"));
    }
    if (!known.face) {
        return {};
    }
    if (!known.uploaded || known.changed) {
        bool done = false;
        try {
            done = upload(client, name, *known.face, known.uploaded);
        } catch (...) {
        }
        if (!done) {
            PatPat::getInstance().getSelf().getLogger().warn("Could not show the face of {}", name);
            known.face.reset(); // the paw then
            return {};
        }
        known.uploaded = true;
        known.changed  = false;
    }
    return "raw:" + location(name);
}

std::string cleanName(std::string_view name) {
    std::string clean;
    for (size_t i = 0; i < name.size() && name[i] != '\n'; ++i) {
        auto byte = static_cast<unsigned char>(name[i]);
        if (byte == 0xC2 && i + 1 < name.size() && static_cast<unsigned char>(name[i + 1]) == 0xA7) {
            i += 2; // a section sign and its colour code
            continue;
        }
        if (byte == 0xEE || (byte == 0xEF && i + 1 < name.size() && static_cast<unsigned char>(name[i + 1]) < 0xA4)) {
            i += 2; // U+E000..U+F8FF: icons servers draw with their own fonts
            continue;
        }
        clean += name[i];
    }
    auto first = clean.find_first_not_of(' ');
    return first == std::string::npos ? std::string{} : clean.substr(first, clean.find_last_not_of(' ') - first + 1);
}

} // namespace patpat::faces
