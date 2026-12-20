#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bq::benchmark {

struct format {
    std::string_view name;
    std::string_view extension;
    bool source;
};

// The measured formats. The source formats come first, in source priority order.
inline constexpr std::array<format, 9> formats{{
    {"bqd", "bqd", true},
    {"bqz", "bqz", true},
    {"msgpack", "msgpack", true},
    {"cbor", "cbor", true},
    {"bson", "bson", true},
    {"json", "json", true},
    {"xml", "xml", true},
    {"json+lz4", "json.lz4", false},
    {"msgpack+lz4", "msgpack.lz4", false},
}};

// All files of one stem in one folder of a data folder.
struct input {
    // `<root folder name>/<path of the stem relative to the data folder>`, with '/' separators.
    std::string name;
    // The data folder that holds the stem.
    std::filesystem::path root;
    // The source format, or empty when the stem has no source file.
    std::string source;
    std::map<std::string, std::filesystem::path, std::less<>> files;
};

struct inventory {
    std::vector<input> inputs;
    // Files of unknown extensions, named like stems; not .md, license or hidden files.
    std::vector<std::string> ignored;
};

// Scans each data folder recursively and applies the input rule.
inventory scan(std::span<std::filesystem::path const> folders);

// `file` of the stem, named like the stem: `<root folder name>/<relative path>`.
std::string name_in_data(input const& stem, std::filesystem::path const& file);

// A file of a stem that does not exist yet: made from the source of the stem.
struct missing_file {
    std::string_view format;
    std::filesystem::path path;
};

// The files of `buildable` formats that the stem does not have, in the order of `formats`, each
// next to the source file. Nothing when the stem has no source.
std::vector<missing_file> missing_files(input const& stem,
                                        std::span<std::string_view const> buildable);

// The data folders: the `options` (--data) when given, else `data/` next to the program, else the
// present folders of `built_in` (the benchmark data packages of the build). Empty when none is
// found. The options are returned also when they are not folders.
std::vector<std::filesystem::path> find_data_folders(
    std::span<std::filesystem::path const> options, std::filesystem::path const& program,
    std::span<std::filesystem::path const> built_in);

} // namespace bq::benchmark
