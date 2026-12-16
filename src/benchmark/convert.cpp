#include "convert.hpp"

#include "rows.hpp"

#include <chrono>
#include <exception>
#include <format>
#include <fstream>
#include <ostream>
#include <set>
#include <system_error>

namespace bq::benchmark {

namespace {

namespace fs = std::filesystem;

struct work {
    input const* in;
    measured_format const* source;
    std::vector<missing_file> files;
};

std::vector<work> plan_conversion(inventory const& found) {
    std::vector<std::string_view> buildable;
    for (auto const& f : measured_formats()) {
        buildable.push_back(f.name);
    }
    std::vector<work> result;
    for (auto const& in : found.inputs) {
        auto const* source = in.source.empty() ? nullptr : find_measured_format(in.source);
        if (!source) {
            continue;
        }
        auto files = missing_files(in, buildable);
        if (!files.empty()) {
            result.push_back({&in, source, std::move(files)});
        }
    }
    return result;
}

bool is_writable(fs::path const& folder) {
    auto const probe = folder / ".benchmark-write-probe";
    bool const created = static_cast<bool>(std::ofstream(probe, std::ios::binary));
    std::error_code ignored;
    fs::remove(probe, ignored);
    return created;
}

// Through a temporary name, so that a stopped run leaves no partial file that a later run uses.
bool write_file(fs::path const& file, bytes const& content) {
    auto temporary = file;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<char const*>(content.data()),
                  static_cast<std::streamsize>(content.size()));
        if (!out.flush()) {
            return false;
        }
    }
    std::error_code error;
    fs::rename(temporary, file, error);
    return !error;
}

std::string name_in_data(fs::path const& file, fs::path const& data) {
    return file.lexically_relative(data).generic_string();
}

} // namespace

std::expected<conversion, std::string> convert(inventory const& found, fs::path const& data,
                                               std::ostream& err) {
    auto const start = std::chrono::steady_clock::now();
    auto const plan = plan_conversion(found);
    std::set<fs::path> folders;
    for (auto const& w : plan) {
        folders.insert(w.files.front().path.parent_path());
    }
    for (auto const& folder : folders) {
        if (!is_writable(folder)) {
            return std::unexpected(std::format(
                "the data folder is not writable: cannot make files in {}", folder.string()));
        }
    }
    conversion result;
    for (auto const& w : plan) {
        err << std::format("converting {} ({} files)\n", w.in->name, w.files.size()) << std::flush;
        auto const& source_file = w.in->files.at(w.in->source);
        bq::doc document;
        try {
            document = w.source->read(read_file(source_file));
        } catch (std::exception const& failure) {
            result.failures.push_back(
                std::format("{}: {}", name_in_data(source_file, data), failure.what()));
            continue;
        }
        for (auto const& file : w.files) {
            bytes content;
            try {
                content = find_measured_format(file.format)->write(document);
            } catch (std::exception const& failure) {
                result.failures.push_back(
                    std::format("{}: {}", name_in_data(file.path, data), failure.what()));
                continue;
            }
            if (!write_file(file.path, content)) {
                return std::unexpected(std::format(
                    "the data folder is not writable: cannot write {}", file.path.string()));
            }
            ++result.files;
        }
    }
    result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return result;
}

} // namespace bq::benchmark
