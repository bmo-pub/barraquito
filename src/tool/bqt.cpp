#include <bq/format.hpp>
#include <bq/path.hpp>
#include <bq/tree.hpp>

#include "bqt.hpp"

#include <boost/program_options.hpp>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <istream>
#include <iterator>
#include <optional>
#include <ostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace bq::tool {
namespace {

namespace po = boost::program_options;
namespace fs = std::filesystem;
namespace mux = bq::format::mux;

constexpr std::string_view usage_line =
    "Usage: bqt [OPTION]... [[ENDPOINT-OPTION]... SOURCE | --erase PATH]... "
    "[[ENDPOINT-OPTION]... [-o FILE]]";

class usage_error : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

class step_error : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct option_name {
    char const* key;
    char letter = '\0';

    std::string spec() const { return letter ? key + std::string(",") + letter : key; }
    std::string long_flag() const { return "--" + std::string(key); }
    std::string short_flag() const { return {'-', letter}; }
};

namespace option {
constexpr option_name input{"input", 'i'};
constexpr option_name text{"text", 't'};
constexpr option_name output{"output", 'o'};
constexpr option_name format{"format", 'f'};
constexpr option_name profile{"profile", 'p'};
constexpr option_name settings{"settings", 's'};
constexpr option_name from{"from"};
constexpr option_name into{"into"};
constexpr option_name replace{"replace", 'r'};
constexpr option_name payload{"payload"};
constexpr option_name settings_file{"settings-file", 'S'};
constexpr option_name erase{"erase", 'e'};
constexpr option_name help{"help", 'h'};
} // namespace option

enum class endpoint_kind { file, standard_stream, text };

struct endpoint_options {
    std::optional<std::string> format;
    std::optional<std::string> profile;
    std::vector<std::string> settings;
    std::optional<std::string> from;
    std::optional<std::string> into;
    bool replace = false;
    bool payload = false;

    bool empty() const noexcept {
        return !format && !profile && settings.empty() && !from && !into && !replace && !payload;
    }
};

struct endpoint {
    endpoint_kind kind = endpoint_kind::standard_stream;
    std::string value;
    endpoint_options options;

    std::string name() const {
        switch (kind) {
        case endpoint_kind::file:
            return value;
        case endpoint_kind::text:
            return option::text.long_flag();
        default:
            return "-";
        }
    }
};

struct resolved_endpoint {
    endpoint const& parsed;
    mux::base const& format;
    mux::profile_base const& profile;
    bq::doc settings;

    std::string name() const { return parsed.name(); }
};

struct erase_step {
    std::string path;

    std::string name() const { return option::erase.long_flag() + " " + path; }
};

using step = std::variant<endpoint, erase_step>;
using resolved_step = std::variant<resolved_endpoint, erase_step>;

struct command {
    bool help = false;
    std::optional<std::string> settings_file;
    std::vector<step> steps;
    endpoint sink;
};

struct resolved_command {
    std::vector<resolved_step> steps;
    resolved_endpoint sink;
};

po::options_description options_description() {
    po::options_description description("Options");
    // clang-format off
    description.add_options()
        (option::input.spec().c_str(), po::value<std::string>()->value_name("FILE"),
            "a Source file, also for names that start with '-'")
        (option::text.spec().c_str(), po::value<std::string>()->value_name("TEXT"),
            "a Source given as Document text; default Format: bqd")
        (option::output.spec().c_str(), po::value<std::string>()->value_name("FILE"),
            "the Sink file; '-' or omitted: stdout")
        (option::format.spec().c_str(), po::value<std::string>()->value_name("NAME"),
            "Format name or extension of the next endpoint; default: from the file extension, "
            "else bqd")
        (option::profile.spec().c_str(), po::value<std::string>()->value_name("NAME"),
            "Profile of the next endpoint's Format; default: the Format's Native Profile, "
            "else its first Profile")
        (option::settings.spec().c_str(), po::value<std::string>()->value_name("TEXT"),
            "Settings of the next endpoint as bqd text, merged over '-S'; repeatable")
        (option::from.spec().c_str(), po::value<std::string>()->value_name("PATH"),
            "the tree to take from the next Source; default: its root")
        (option::into.spec().c_str(), po::value<std::string>()->value_name("PATH"),
            "where to merge the next Source in the output; created when missing; default: root")
        (option::replace.spec().c_str(), po::bool_switch(),
            "erase the tree at '--into' of the next Source before the merge")
        (option::payload.spec().c_str(), po::bool_switch(),
            "the next Source's bytes become the Payload of its Document; on the Sink: write "
            "the Payload bytes of the output")
        (option::settings_file.spec().c_str(), po::value<std::string>()->value_name("FILE"),
            "common Settings of all endpoints, anywhere on the command line; Format from the "
            "file extension")
        (option::erase.spec().c_str(), po::value<std::string>()->value_name("PATH"),
            "a step that erases the tree at PATH in the output; no-op when it is missing")
        (option::help.spec().c_str(), po::bool_switch(), "print this usage and exit");
    // clang-format on
    return description;
}

void print_usage(std::ostream& out) {
    out << usage_line << "\n\n"
        << "Reads each SOURCE ('-' or none: stdin), merges it into one Document and writes that\n"
        << "Document to the Sink. ENDPOINT-OPTIONs apply to the next SOURCE, or to the Sink.\n\n"
        << options_description();
}

bool asks_for_help(std::span<std::string const> arguments) {
    return std::ranges::any_of(arguments, [](std::string const& argument) {
        return argument == option::help.short_flag() || argument == option::help.long_flag();
    });
}

endpoint source_endpoint(po::option const& parsed) {
    auto const& value = parsed.value.front();
    if (parsed.string_key == option::text.key) {
        return {endpoint_kind::text, value, {}};
    }
    bool const is_positional = parsed.position_key >= 0;
    if (is_positional && value == "-") {
        return {endpoint_kind::standard_stream, {}, {}};
    }
    return {endpoint_kind::file, value, {}};
}

endpoint sink_endpoint(std::string const& value) {
    if (value == "-") {
        return {endpoint_kind::standard_stream, {}, {}};
    }
    return {endpoint_kind::file, value, {}};
}

endpoint_options source_options(endpoint_options options) {
    if (options.payload && options.from) {
        throw usage_error("'" + option::from.long_flag() + "' does not apply to a '" +
                          option::payload.long_flag() + "' Source; it has no Children");
    }
    return options;
}

endpoint_options sink_options(endpoint_options options) {
    std::pair<bool, option_name> const source_only[] = {{options.from.has_value(), option::from},
                                                        {options.into.has_value(), option::into},
                                                        {options.replace, option::replace}};
    for (auto const& [given, name] : source_only) {
        if (given) {
            throw usage_error("'" + name.long_flag() +
                              "' applies to a Source only, not to the Sink");
        }
    }
    return options;
}

// ADR 0070: endpoint options bind to the next Source, or to the Sink, then reset.
command parse(std::span<std::string const> arguments) {
    std::vector<std::string> const tokens(arguments.begin(), arguments.end());
    po::positional_options_description positional;
    positional.add(option::input.key, -1);
    po::parsed_options parsed(nullptr);
    try {
        parsed = po::command_line_parser(tokens)
                     .options(options_description())
                     .positional(positional)
                     .run();
    } catch (po::error const& failure) {
        throw usage_error(failure.what());
    }

    command result;
    endpoint_options pending;
    bool has_sink = false;
    bool has_stdin_source = false;
    for (po::option const& token : parsed.options) {
        auto const& key = token.string_key;
        auto const& value = token.value.empty() ? std::string() : token.value.front();
        if (key == option::help.key) {
            result.help = true;
        } else if (key == option::settings_file.key) {
            if (result.settings_file) {
                throw usage_error("'" + option::settings_file.short_flag() +
                                  "' can appear only once");
            }
            result.settings_file = value;
        } else if (key == option::format.key) {
            pending.format = value;
        } else if (key == option::profile.key) {
            pending.profile = value;
        } else if (key == option::settings.key) {
            pending.settings.push_back(value);
        } else if (key == option::from.key) {
            pending.from = value;
        } else if (key == option::into.key) {
            pending.into = value;
        } else if (key == option::replace.key) {
            pending.replace = true;
        } else if (key == option::payload.key) {
            pending.payload = true;
        } else if (key == option::input.key || key == option::text.key) {
            endpoint source = source_endpoint(token);
            if (source.kind == endpoint_kind::standard_stream) {
                if (has_stdin_source) {
                    throw usage_error("'-' can be a Source only once");
                }
                has_stdin_source = true;
            }
            source.options = source_options(std::exchange(pending, {}));
            result.steps.emplace_back(std::move(source));
        } else if (key == option::erase.key) {
            if (!pending.empty()) {
                throw usage_error("options in front of '" + option::erase.long_flag() +
                                  "' apply to no endpoint");
            }
            result.steps.emplace_back(erase_step{value});
        } else if (key == option::output.key) {
            if (has_sink) {
                throw usage_error("'" + option::output.short_flag() + "' can appear only once");
            }
            has_sink = true;
            result.sink = sink_endpoint(value);
            result.sink.options = sink_options(std::exchange(pending, {}));
        }
    }
    if (!pending.empty()) {
        if (has_sink) {
            throw usage_error("options after '" + option::output.short_flag() +
                              "' apply to no endpoint");
        }
        result.sink.options = sink_options(std::move(pending));
    }
    if (result.steps.empty()) {
        result.steps.emplace_back(endpoint{});
    }
    return result;
}

template <class Named>
std::string join_names(Named const& items) {
    std::string names;
    for (auto const* item : items) {
        names += names.empty() ? "" : ", ";
        names += item->name();
    }
    return names;
}

// `-f`, else the file extension (ADR 0053), else bqd (ADR 0070).
mux::base const& format_of(endpoint const& parsed) {
    auto const registry = bq::format::registry::get();
    if (auto const& name = parsed.options.format) {
        if (auto const* format = registry.find(bq::format::format_id(*name))) {
            return *format;
        }
        if (auto const* format = registry.detect(fs::path("x." + *name))) {
            return *format;
        }
        throw std::invalid_argument("unknown format '" + *name +
                                    "'; registered formats: " + join_names(registry));
    }
    if (parsed.kind == endpoint_kind::file) {
        if (auto const* format = registry.detect(fs::path(parsed.value))) {
            return *format;
        }
    }
    if (auto const* format = registry.find(bq::format::id::bqd)) {
        return *format;
    }
    throw std::invalid_argument("the bqd format is not registered");
}

// ADR 0046: the first Profile of a Format is its default.
mux::profile_base const& profile_of(endpoint const& parsed, mux::base const& format) {
    auto const& name = parsed.options.profile;
    for (mux::profile_base const* profile : format.profiles()) {
        if (!name || profile->name() == *name) {
            return *profile;
        }
    }
    throw std::invalid_argument("format '" + std::string(format.name()) + "' has no profile '" +
                                name.value_or("") +
                                "'; its profiles: " + join_names(format.profiles()));
}

bq::doc settings_of(endpoint const& parsed, bq::doc const& common) {
    bq::doc settings = common;
    for (auto const& text : parsed.options.settings) {
        try {
            settings.merge(
                bq::mux.read(std::string_view(text), bq::format::id::bqd, {}, bq::doc()));
        } catch (std::exception const& failure) {
            throw std::invalid_argument("settings '" + text + "': " + failure.what());
        }
    }
    return settings;
}

resolved_endpoint resolve_endpoint(endpoint const& parsed, bq::doc const& common) {
    auto const& format = format_of(parsed);
    return {parsed, format, profile_of(parsed, format), settings_of(parsed, common)};
}

std::string read_bytes(endpoint const& source, std::istream& in) {
    if (source.kind == endpoint_kind::text) {
        return source.value;
    }
    if (source.kind == endpoint_kind::standard_stream) {
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }
    std::ifstream file(fs::path(source.value), std::ios_base::binary);
    if (!file) {
        throw std::runtime_error("cannot open the file for reading");
    }
    std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (file.bad()) {
        throw std::runtime_error("cannot read the file");
    }
    return bytes;
}

bq::doc read_payload(endpoint const& source, std::istream& in) {
    auto const bytes = read_bytes(source, in);
    bq::doc document;
    document.payload().assign_range(std::as_bytes(std::span(bytes)));
    return document;
}

bq::doc read_source(resolved_endpoint const& source, std::istream& in) {
    auto const& parsed = source.parsed;
    if (parsed.options.payload) {
        return read_payload(parsed, in);
    }
    if (parsed.kind == endpoint_kind::file) {
        return bq::mux.read(fs::path(parsed.value), source.format, source.profile, source.settings);
    }
    if (parsed.kind == endpoint_kind::text) {
        return bq::mux.read(std::string_view(parsed.value), source.format, source.profile,
                            source.settings);
    }
    return bq::mux.read(in, source.format, source.profile, source.settings);
}

bq::doc take_tree(bq::doc document, std::optional<std::string> const& from) {
    if (!from) {
        return document;
    }
    return std::move(document.at(bq::locator(std::string_view(*from))));
}

void merge_source(bq::doc& output, bq::doc tree, endpoint_options const& options) {
    auto& destination =
        options.into ? output[bq::locator(std::string_view(*options.into))] : output;
    if (options.replace) {
        destination = bq::doc();
    }
    destination.merge(std::move(tree));
}

void erase_tree(bq::doc& output, std::string const& path) {
    auto const where = bq::locator(std::string_view(path));
    try {
        static_cast<void>(output.at(where));
    } catch (bq::resolution_error const& failure) {
        if (failure.reason() == bq::resolution_errc::ambiguous) {
            throw;
        }
        return;
    }
    output.erase(where);
}

std::string encode_sink(bq::doc const& output, resolved_endpoint const& sink) {
    if (sink.parsed.options.payload) {
        auto const& payload = output.payload();
        return {reinterpret_cast<char const*>(payload.data()), payload.size()};
    }
    return bq::mux.write(output, sink.format, sink.profile, sink.settings);
}

// A file Sink is overwritten in place: no temp file, no rename.
void write_sink(std::string const& bytes, endpoint const& sink, std::ostream& out) {
    if (sink.kind == endpoint_kind::standard_stream) {
        out.write(bytes.data(), std::streamsize(bytes.size()));
        out.flush();
        if (!out) {
            throw std::runtime_error("cannot write to stdout");
        }
        return;
    }
    std::ofstream file(fs::path(sink.value), std::ios_base::binary | std::ios_base::trunc);
    if (!file) {
        throw std::runtime_error("cannot open the file for writing");
    }
    file.write(bytes.data(), std::streamsize(bytes.size()));
    file.close();
    if (!file) {
        throw std::runtime_error("cannot write the file");
    }
}

template <class Subject, class Action>
auto run_step(std::string_view position, Subject const& subject, Action&& action) {
    try {
        return action();
    } catch (std::exception const& failure) {
        throw step_error(std::string(position) + " (" + subject.name() + "): " + failure.what());
    }
}

std::string step_position(std::size_t index) {
    return "step " + std::to_string(index + 1);
}

resolved_command resolve(command const& plan, bq::doc const& common) {
    std::vector<resolved_step> steps;
    steps.reserve(plan.steps.size());
    for (std::size_t index = 0; index != plan.steps.size(); ++index) {
        if (auto const* source = std::get_if<endpoint>(&plan.steps[index])) {
            steps.emplace_back(run_step(step_position(index), *source,
                                        [&] { return resolve_endpoint(*source, common); }));
        } else {
            steps.emplace_back(std::get<erase_step>(plan.steps[index]));
        }
    }
    auto sink = run_step("sink", plan.sink, [&] { return resolve_endpoint(plan.sink, common); });
    return {std::move(steps), std::move(sink)};
}

bq::doc read_common_settings(std::optional<std::string> const& file) {
    if (!file) {
        return {};
    }
    endpoint const settings_file{endpoint_kind::file, *file, {}};
    return run_step("settings file", settings_file, [&] {
        return bq::mux.read(fs::path(*file), format_of(settings_file), {}, bq::doc());
    });
}

void run_pipeline(command const& parsed, std::istream& in, std::ostream& out) {
    auto const plan = resolve(parsed, read_common_settings(parsed.settings_file));
    bq::doc output;
    for (std::size_t index = 0; index != plan.steps.size(); ++index) {
        auto const position = step_position(index);
        if (auto const* erase = std::get_if<erase_step>(&plan.steps[index])) {
            run_step(position, *erase, [&] { erase_tree(output, erase->path); });
            continue;
        }
        auto const& source = std::get<resolved_endpoint>(plan.steps[index]);
        auto const& options = source.parsed.options;
        run_step(position, source, [&] {
            merge_source(output, take_tree(read_source(source, in), options.from), options);
        });
    }
    auto const bytes = run_step("sink", plan.sink, [&] { return encode_sink(output, plan.sink); });
    run_step("sink", plan.sink, [&] { write_sink(bytes, plan.sink.parsed, out); });
}

} // namespace

int run_bqt(std::span<std::string const> arguments, std::istream& in, std::ostream& out,
            std::ostream& err) {
    try {
        auto const plan = parse(arguments);
        if (plan.help) {
            print_usage(out);
            return 0;
        }
        run_pipeline(plan, in, out);
        return 0;
    } catch (usage_error const& failure) {
        if (asks_for_help(arguments)) {
            print_usage(out);
            return 0;
        }
        err << "bqt: " << failure.what() << "\nTry 'bqt --help'.\n";
        return 2;
    } catch (std::exception const& failure) {
        err << "bqt: " << failure.what() << '\n';
        return 1;
    }
}

} // namespace bq::tool
