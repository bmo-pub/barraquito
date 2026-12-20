#include "inputs.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <utility>

namespace bq::benchmark {

namespace {

namespace fs = std::filesystem;

struct stem_and_format {
    std::string stem;
    format const* kind;
};

// The longest known extension wins, so `x.json.lz4` is json+lz4 and not an unknown `.lz4`.
std::optional<stem_and_format> split(std::string const& file_name) {
    format const* best = nullptr;
    for (auto const& candidate : formats) {
        auto const suffix = "." + std::string(candidate.extension);
        if (file_name.size() > suffix.size() && file_name.ends_with(suffix) &&
            (!best || candidate.extension.size() > best->extension.size())) {
            best = &candidate;
        }
    }
    if (!best) {
        return std::nullopt;
    }
    return stem_and_format{file_name.substr(0, file_name.size() - best->extension.size() - 1),
                           best};
}

std::string lowercase(std::string text) {
    std::ranges::transform(text, text.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// Not benchmark data: documentation, licences and hidden files such as the `.tinydep` marker.
bool is_documentation_or_hidden(std::string const& file_name) {
    auto const name = lowercase(file_name);
    return name.starts_with('.') || name.ends_with(".md") || name.starts_with("license") ||
           name.starts_with("licence") || name.starts_with("copying") ||
           name.starts_with("notice");
}

std::string source_of(input const& stem) {
    for (auto const& candidate : formats) {
        if (candidate.source && stem.files.contains(candidate.name)) {
            return std::string(candidate.name);
        }
    }
    return {};
}

// The last folder name of `folder`, also for `.` or a trailing separator.
fs::path root_name(fs::path const& folder) {
    std::error_code error;
    auto absolute = fs::absolute(folder, error).lexically_normal();
    if (!absolute.has_filename()) {
        absolute = absolute.parent_path();
    }
    return absolute.filename();
}

// `<root folder name>/<path of file relative to folder>`.
fs::path name_under(fs::path const& folder, fs::path const& file) {
    return root_name(folder) / file.lexically_relative(folder);
}

} // namespace

inventory scan(std::span<fs::path const> folders) {
    std::map<std::string, input> stems;
    inventory result;
    for (auto const& folder : folders) {
        for (auto const& entry : fs::recursive_directory_iterator(folder)) {
            if (!entry.is_regular_file()) {
                continue;
            }
            auto const file_name = entry.path().filename().string();
            if (is_documentation_or_hidden(file_name)) {
                continue;
            }
            auto const relative = name_under(folder, entry.path());
            auto const split_name = split(file_name);
            if (!split_name) {
                result.ignored.push_back(relative.generic_string());
                continue;
            }
            auto const name = (relative.parent_path() / split_name->stem).generic_string();
            auto& stem = stems[name];
            stem.name = name;
            stem.root = folder;
            stem.files.emplace(std::string(split_name->kind->name), entry.path());
        }
    }
    for (auto& [name, stem] : stems) {
        stem.source = source_of(stem);
        result.inputs.push_back(std::move(stem));
    }
    std::ranges::sort(result.ignored);
    return result;
}

std::string name_in_data(input const& stem, fs::path const& file) {
    return name_under(stem.root, file).generic_string();
}

std::vector<missing_file> missing_files(input const& stem,
                                        std::span<std::string_view const> buildable) {
    std::vector<missing_file> result;
    if (stem.source.empty()) {
        return result;
    }
    auto const folder = stem.files.at(stem.source).parent_path();
    auto const leaf = fs::path(stem.name).filename().string();
    for (auto const& candidate : formats) {
        if (!stem.files.contains(candidate.name) && std::ranges::contains(buildable, candidate.name)) {
            result.push_back(
                {candidate.name, folder / (leaf + "." + std::string(candidate.extension))});
        }
    }
    return result;
}

std::vector<fs::path> find_data_folders(std::span<fs::path const> options,
                                        fs::path const& program,
                                        std::span<fs::path const> built_in) {
    if (!options.empty()) {
        return {options.begin(), options.end()};
    }
    std::error_code error;
    if (auto const next_to_program = program.parent_path() / "data";
        fs::is_directory(next_to_program, error)) {
        return {next_to_program};
    }
    std::vector<fs::path> result;
    for (auto const& folder : built_in) {
        if (!folder.empty() && fs::is_directory(folder, error)) {
            result.push_back(folder);
        }
    }
    return result;
}

} // namespace bq::benchmark
