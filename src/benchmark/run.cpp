#include "run.hpp"

#include "convert.hpp"
#include "harness.hpp"
#include "inputs.hpp"
#include "libraries.hpp"
#include "machine.hpp"
#include "rows.hpp"
#include "run_options.hpp"

#include <bq/executor.hpp>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <exception>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string_view>
#include <ostream>
#include <system_error>
#include <vector>

namespace bq::benchmark {

namespace {

namespace fs = std::filesystem;
using clock = std::chrono::steady_clock;

std::string now_text() {
    auto const now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char text[32];
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", &local);
    return text;
}

std::string minutes(double seconds) {
    auto const whole = static_cast<long>(seconds);
    return std::format("{}:{:02}", whole / 60, whole % 60);
}

std::string joined(std::vector<std::string> const& items) {
    std::string result;
    for (auto const& item : items) {
        result += (result.empty() ? "" : ", ") + item;
    }
    return result;
}

struct plan {
    std::vector<input const*> measured;
    // "<name> (<source format>)" of inputs without a source this build measures.
    std::vector<std::string> skipped;
};

constexpr std::string_view load_reference = "bqd:bq-arena";
constexpr std::string_view save_reference = "bqd:bq";

std::vector<std::string> format_names() {
    std::vector<std::string> result;
    for (auto const& f : measured_formats()) {
        result.emplace_back(f.name);
    }
    return result;
}

std::vector<std::string> input_names(inventory const& found) {
    std::vector<std::string> result;
    for (auto const& in : found.inputs) {
        result.push_back(in.name);
    }
    return result;
}

// A message for the first glob of a filter that matches none of `names`.
std::optional<std::string> unmatched(filter const& f, std::vector<std::string> const& names,
                                     std::string_view what) {
    auto const message = f.unmatched(names);
    if (!message) {
        return std::nullopt;
    }
    return std::format("{}; {}: {}", *message, what, joined(names));
}

void keep_selected_inputs(inventory& found, filter const& inputs) {
    std::erase_if(found.inputs, [&](input const& in) { return !inputs.matches(in.name); });
}

void keep_selected_rows(group& g, std::string_view reference, run_options const& options) {
    std::erase_if(g.rows, [&](row const& r) {
        return r.name != reference && !row_selected(r.name, options.formats, options.libraries);
    });
}

std::string selection_text(run_options const& options) {
    std::vector<std::string> parts;
    for (auto const* f : {&options.inputs, &options.formats, &options.libraries}) {
        if (!f->globs.empty()) {
            std::string globs;
            for (auto const& glob : f->globs) {
                globs += (globs.empty() ? "" : ",") + glob;
            }
            parts.push_back(std::format("--{}={}", f->option, globs));
        }
    }
    if (!options.load) {
        parts.emplace_back("--no-load");
    }
    if (!options.save) {
        parts.emplace_back("--no-save");
    }
    return joined(parts);
}

plan plan_of(inventory const& found) {
    plan result;
    for (auto const& in : found.inputs) {
        if (!in.source.empty() && find_measured_format(in.source)) {
            result.measured.push_back(&in);
        } else {
            result.skipped.push_back(
                std::format("{} ({})", in.name, in.source.empty() ? "no source" : in.source));
        }
    }
    return result;
}

std::string folder_list(std::vector<fs::path> const& folders) {
    std::vector<std::string> names;
    for (auto const& folder : folders) {
        names.push_back(folder.string());
    }
    return joined(names);
}

void write_header(std::ostream& result, run_options const& options,
                  std::vector<fs::path> const& data,
                  inventory const& found, conversion const& made, plan const& work,
                  bool pinned) {
    result << std::format("# benchmark, {}\n", now_text());
    result << std::format("# host: {}\n", host_name());
    for (auto const& line : machine_lines()) {
        result << "# " << line << '\n';
    }
    result << std::format("# libraries: {}\n", joined(library_versions()));
    result << std::format("# formats: {}\n", joined(format_names()));
    std::vector<std::string> not_built;
    for (auto const& f : formats) {
        if (!find_measured_format(f.name)) {
            not_built.emplace_back(f.name);
        }
    }
    result << std::format("# timing: {} rounds of at least {:.2f} s per row, {:.2f} s warm-up{}\n",
                          options.timing.rounds, options.timing.min_seconds,
                          options.timing.warmup_seconds, options.quick ? " (--quick)" : "");
    result << std::format("# threads: {}\n", options.threads);
    result << std::format("# pinned cpu: {}\n",
                          pinned ? std::to_string(*options.cpu) : std::string("none"));
    if (auto const selection = selection_text(options); !selection.empty()) {
        result << std::format("# selection: {} (reference rows always run)\n", selection);
    }
    if (options.diagnostics) {
        result << "# diagnostics: bq-arena-reuse rows (bq-arena loads into one buffer kept "
                  "between calls)\n";
    }
    result << std::format("# data: {}\n", folder_list(data));
    result << std::format("# conversion: {} files made in {:.1f} s\n", made.files, made.seconds);
    for (auto const* in : work.measured) {
        result << std::format("# input {}: source {}\n", in->name,
                              name_in_data(*in, in->files.at(in->source)));
    }
    if (!not_built.empty()) {
        result << std::format("# note: formats not in this build, no rows and no files: {}\n",
                              joined(not_built));
    }
    if (auto const missing = missing_baselines(); !missing.empty()) {
        result << std::format("# note: libraries not in this build, no rows: {}\n",
                              joined(missing));
    }
    for (auto const& failure : made.failures) {
        result << std::format("# note: conversion failed: {}\n", failure);
    }
    if (!found.ignored.empty()) {
        result << std::format("# note: ignored files: {}\n", joined(found.ignored));
    }
    if (!work.skipped.empty()) {
        result << std::format("# note: skipped inputs, their source format is not measured by "
                              "this build: {}\n",
                              joined(work.skipped));
    }
    result << "# rel_time: time of the row / time of the first row of its group (bqd:bq-arena "
              "for loads, bqd:bq for saves); above 1 is slower\n";
    result << std::flush;
}

// The size that the MiB/s column of every row of the input refers to: the bqd file.
std::size_t reference_bytes(input const& in) {
    auto const found = in.files.find("bqd");
    auto const& file = found != in.files.end() ? found->second : in.files.at(in.source);
    return static_cast<std::size_t>(fs::file_size(file));
}

groups prepare(input const& in, run_options const& options) {
    auto const document = std::make_shared<bq::doc const>(
        find_measured_format(in.source)->read(read_file(in.files.at(in.source))));
    auto const size = reference_bytes(in);
    groups result{{in.name, "load", size, {}}, {in.name, "save", size, {}}};
    stem const s{in, document, options};
    for (auto const& f : measured_formats()) {
        if (in.files.contains(f.name) && (f.name == "bqd" || options.formats.matches(f.name))) {
            f.add_rows(f.name, s, result);
        }
    }
    keep_selected_rows(result.load, load_reference, options);
    keep_selected_rows(result.save, save_reference, options);
    make_reference(result.load, load_reference);
    make_reference(result.save, save_reference);
    if (!options.load) {
        result.load.rows.clear();
    }
    if (!options.save) {
        result.save.rows.clear();
    }
    return result;
}

void measure_all(std::ostream& result, std::ostream& err, plan const& work,
                 run_options const& options) {
    print_columns(result);
    auto const start = clock::now();
    auto const count = work.measured.size();
    for (std::size_t i = 0; i < count; ++i) {
        auto const& in = *work.measured[i];
        auto const elapsed = std::chrono::duration<double>(clock::now() - start).count();
        err << std::format("[{}/{}] {}  elapsed {}\n", i + 1, count, in.name, minutes(elapsed))
            << std::flush;
        try {
            auto const g = prepare(in, options);
            for (auto const* one : {&g.load, &g.save}) {
                if (!one->rows.empty()) {
                    measure(*one, options.timing, result);
                }
            }
        } catch (std::exception const& error) {
            result << std::format("# failed: {}: {}\n", in.name, error.what()) << std::flush;
        }
    }
    auto const elapsed = std::chrono::duration<double>(clock::now() - start).count();
    result << std::format("# total time {} (min:s)\n", minutes(elapsed)) << std::flush;
}

} // namespace

int run_benchmark(std::span<std::string const> arguments, fs::path const& program,
                  std::span<fs::path const> built_in_data, std::ostream& out,
                  std::ostream& err) {
    auto const parsed = parse_command_line(arguments);
    if (!parsed) {
        err << "benchmark: " << parsed.error() << '\n' << usage();
        return 2;
    }
    auto const& options = *parsed;
    if (options.help) {
        out << usage();
        return 0;
    }
    for (auto const& problem :
         {unmatched(options.formats, format_names(), "formats of this build"),
          unmatched(options.libraries, library_row_names(options), "libraries of this build")}) {
        if (problem) {
            err << "benchmark: " << *problem << '\n';
            return 2;
        }
    }
    auto const data = find_data_folders(options.data, program, built_in_data);
    std::error_code error;
    if (data.empty()) {
        err << "benchmark: no data folder: use --data=DIR, or put data/ next to the program ("
            << program.string() << ")\n";
        return 1;
    }
    for (auto const& folder : data) {
        if (!fs::is_directory(folder, error)) {
            err << "benchmark: no data folder: " << folder.string() << '\n';
            return 1;
        }
    }
    inventory found;
    try {
        found = scan(data);
    } catch (fs::filesystem_error const& failure) {
        err << "benchmark: cannot scan the data folders: " << failure.what() << '\n';
        return 1;
    }
    if (auto const problem = unmatched(options.inputs, input_names(found), "inputs")) {
        err << "benchmark: " << *problem << '\n';
        return 2;
    }
    keep_selected_inputs(found, options.inputs);
    auto const made = convert(found, err);
    if (!made) {
        err << "benchmark: " << made.error() << '\n';
        return 1;
    }
    if (made->files > 0) {
        // The source stays the file that the new files were made from.
        auto const before = std::move(found);
        found = scan(data);
        keep_selected_inputs(found, options.inputs);
        for (auto& in : found.inputs) {
            auto const old = std::ranges::find(before.inputs, in.name, &input::name);
            if (old != before.inputs.end() && !old->source.empty()) {
                in.source = old->source;
            }
        }
    }
    auto const work = plan_of(found);
    if (work.measured.empty()) {
        err << "benchmark: no input in the data folders " << folder_list(data) << '\n';
        return 1;
    }

    std::ofstream file;
    auto const result_path = options.out.value_or("result-" + host_name() + ".txt");
    bool const to_out = result_path == "-";
    if (!to_out) {
        file.open(result_path, std::ios::binary | std::ios::trunc);
        if (!file) {
            err << "benchmark: cannot write " << result_path.string() << '\n';
            return 1;
        }
        err << "benchmark: result in " << fs::absolute(result_path, error).string() << '\n';
    }
    std::ostream& result = to_out ? out : file;
    // Before any pinning: helper threads inherit the affinity of the thread that starts them.
    if (options.threads > 1) {
        bq::set_default_executor(std::make_shared<bq::thread_pool>(options.threads));
    }
    bool const pinned = options.cpu && pin_to_cpu(*options.cpu);
    if (options.cpu && !pinned) {
        err << "benchmark: note: cannot pin to cpu " << *options.cpu << ", not pinned\n";
    }
    write_header(result, options, data, found, *made, work, pinned);
    measure_all(result, err, work, options);
    bq::set_default_executor(nullptr);
    return result ? 0 : 1;
}

} // namespace bq::benchmark
