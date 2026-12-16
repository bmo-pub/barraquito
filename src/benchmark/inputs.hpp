#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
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

// All files of one stem in one folder of the data folder.
struct input {
    // The path of the stem relative to the data folder, with '/' separators.
    std::string name;
    // The source format, or empty when the stem has no source file.
    std::string source;
    std::map<std::string, std::filesystem::path, std::less<>> files;
};

struct inventory {
    std::vector<input> inputs;
    // Files of unknown extensions, relative to the data folder; not .md or license files.
    std::vector<std::string> ignored;
};

// Scans the folder recursively and applies the input rule.
inventory scan(std::filesystem::path const& folder);

// A file of a stem that does not exist yet: made from the source of the stem.
struct missing_file {
    std::string_view format;
    std::filesystem::path path;
};

// The files of `buildable` formats that the stem does not have, in the order of `formats`, each
// next to the source file. Nothing when the stem has no source.
std::vector<missing_file> missing_files(input const& stem,
                                        std::span<std::string_view const> buildable);

// The data folder: `option` (--data) when given, else `data/` next to the program, else
// `built_in` (dep/benchmark-data of the build). Nothing when none of them is a folder.
std::optional<std::filesystem::path> find_data_folder(
    std::optional<std::filesystem::path> const& option, std::filesystem::path const& program,
    std::filesystem::path const& built_in);

} // namespace bq::benchmark
