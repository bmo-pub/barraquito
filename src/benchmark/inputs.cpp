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

bool is_documentation(std::string const& file_name) {
    auto const name = lowercase(file_name);
    return name.ends_with(".md") || name.starts_with("license") || name.starts_with("licence") ||
           name.starts_with("copying") || name.starts_with("notice");
}

std::string source_of(input const& stem) {
    for (auto const& candidate : formats) {
        if (candidate.source && stem.files.contains(candidate.name)) {
            return std::string(candidate.name);
        }
    }
    return {};
}

} // namespace

inventory scan(fs::path const& folder) {
    std::map<std::string, input> stems;
    inventory result;
    for (auto const& entry : fs::recursive_directory_iterator(folder)) {
        if (!entry.is_regular_file()) {
            continue;
        }
        auto const file_name = entry.path().filename().string();
        auto const relative = entry.path().lexically_relative(folder);
        if (is_documentation(file_name)) {
            continue;
        }
        auto const split_name = split(file_name);
        if (!split_name) {
            result.ignored.push_back(relative.generic_string());
            continue;
        }
        auto const name = (relative.parent_path() / split_name->stem).generic_string();
        auto& stem = stems[name];
        stem.name = name;
        stem.files.emplace(std::string(split_name->kind->name), entry.path());
    }
    for (auto& [name, stem] : stems) {
        stem.source = source_of(stem);
        result.inputs.push_back(std::move(stem));
    }
    std::ranges::sort(result.ignored);
    return result;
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

std::optional<fs::path> find_data_folder(std::optional<fs::path> const& option,
                                         fs::path const& program, fs::path const& built_in) {
    if (option) {
        return option;
    }
    std::error_code error;
    for (auto const& candidate : {program.parent_path() / "data", built_in}) {
        if (!candidate.empty() && fs::is_directory(candidate, error)) {
            return candidate;
        }
    }
    return std::nullopt;
}

} // namespace bq::benchmark
