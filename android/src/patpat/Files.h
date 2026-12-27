#pragma once
// The mod's own files: lines of "key=value".

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace patpat::files {

inline bool isKey(std::string_view key) { return !key.empty() && key.find_first_of("=\n") == std::string_view::npos; }

template <class Fn>
void read(std::filesystem::path const& path, Fn&& line) {
    std::ifstream file(path);
    for (std::string text; std::getline(file, text);) {
        if (auto const equals = text.find('='); equals != std::string::npos) {
            line(std::string_view(text).substr(0, equals), std::string_view(text).substr(equals + 1));
        }
    }
}

// Into another file first: a half-written one would lose everything.
inline bool write(std::filesystem::path const& path, std::string_view text) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    auto next = path;
    next     += ".new";
    {
        std::ofstream file(next, std::ios::trunc);
        file << text;
        if (!file.flush()) {
            return false;
        }
    }
    std::filesystem::rename(next, path, error);
    return !error;
}

} // namespace patpat::files
