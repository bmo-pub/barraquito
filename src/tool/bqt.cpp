#include <bq/format.hpp>
#include <bq/path.hpp>
#include <bq/traversal.hpp>
#include <bq/tree.hpp>

#include "bqt.hpp"

#include <boost/program_options.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <exception>
#include <expected>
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
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace bq::tool {
namespace {

namespace po = boost::program_options;
namespace fs = std::filesystem;
namespace mux = bq::format::mux;

constexpr std::string_view usage_line =
    "Usage: bqt [OPTION]... [[ENDPOINT-OPTION]... SOURCE | [STEP-OPTION]... STEP]... "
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
constexpr option_name deref{"deref"};
constexpr option_name settings_file{"settings-file", 'S'};
constexpr option_name erase{"erase", 'e'};
constexpr option_name copy{"copy"};
constexpr option_name move{"move"};
constexpr option_name ref{"ref"};
constexpr option_name help{"help", 'h'};
} // namespace option

enum class endpoint_kind { file, standard_stream, text };

struct output_scope {
    std::optional<std::string> from;
    std::optional<std::string> into;
    bool replace = false;
};

struct endpoint_options {
    std::optional<std::string> format;
    std::optional<std::string> profile;
    std::vector<std::string> settings;
    output_scope scope;
    bool payload = false;
    bool deref = false;

    bool empty() const noexcept {
        return !format && !profile && settings.empty() && !scope.from && !scope.into &&
               !scope.replace && !payload && !deref;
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

template <option_name const& Flag, bool TakesInto>
struct scoped_step {
    static constexpr option_name const& flag = Flag;
    static constexpr bool takes_into = TakesInto;

    output_scope scope;

    std::string name() const { return flag.long_flag(); }
};

using erase_step = scoped_step<option::erase, false>;
using copy_step = scoped_step<option::copy, true>;
using move_step = scoped_step<option::move, true>;

struct ref_step : scoped_step<option::ref, false> {
    std::size_t max_kept_bytes = 0;
};

using output_step = std::variant<erase_step, copy_step, move_step, ref_step>;

using step = std::variant<endpoint, output_step>;
using resolved_step = std::variant<resolved_endpoint, output_step>;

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
            "the tree to take from the next Source, or the tree of the output the next STEP "
            "works on; default: the root")
        (option::into.spec().c_str(), po::value<std::string>()->value_name("PATH"),
            "where the next Source or STEP merges in the output; created when missing; "
            "default: root")
        (option::replace.spec().c_str(), po::bool_switch(),
            "erase the tree at '--into' of the next Source or STEP before the merge")
        (option::payload.spec().c_str(), po::bool_switch(),
            "the next Source's bytes become the Payload of its Document; on the Sink: write "
            "the Payload bytes of the output")
        (option::deref.spec().c_str(), po::bool_switch(),
            "replace each Payload Reference of the next Source with the Payload it names in "
            "the output built so far; implies '-r'")
        (option::settings_file.spec().c_str(), po::value<std::string>()->value_name("FILE"),
            "common Settings of all endpoints, anywhere on the command line; Format from the "
            "file extension")
        (option::erase.spec().c_str(), po::bool_switch(),
            "STEP: erase the tree at '--from' in the output, no-op when it is missing; "
            "without '--from': clear the output")
        (option::copy.spec().c_str(), po::bool_switch(),
            "STEP: merge a copy of the tree at '--from' of the output at '--into'; "
            "without '--from': a copy of the whole output")
        (option::move.spec().c_str(), po::bool_switch(),
            "STEP: take the tree at '--from' out of the output and merge it at '--into'; "
            "without '--from': the whole output")
        (option::ref.spec().c_str(), po::value<std::string>()->value_name("N"),
            "STEP: replace each Payload under '--from' of the output that is larger than N "
            "bytes with a Payload Reference '$ref#<size>@<Locator>'")
        (option::help.spec().c_str(), po::bool_switch(), "print this usage and exit");
    // clang-format on
    return description;
}

void print_usage(std::ostream& out) {
    out << usage_line << "\n\n"
        << "Reads each SOURCE ('-' or none: stdin), merges it into one Document and writes that\n"
        << "Document to the Sink. ENDPOINT-OPTIONs apply to the next SOURCE, or to the Sink.\n"
        << "A STEP works on the output built so far; STEP-OPTIONs are '--from', '--into' and\n"
        << "'-r'.\n\n"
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
    if (options.payload && options.scope.from) {
        throw usage_error("'" + option::from.long_flag() + "' does not apply to a '" +
                          option::payload.long_flag() + "' Source; it has no Children");
    }
    if (options.payload && options.deref) {
        throw usage_error("'" + option::deref.long_flag() + "' does not apply to a '" +
                          option::payload.long_flag() + "' Source");
    }
    return options;
}

endpoint_options sink_options(endpoint_options options) {
    std::pair<bool, option_name> const source_only[] = {
        {options.scope.from.has_value(), option::from},
        {options.scope.into.has_value(), option::into},
        {options.scope.replace, option::replace},
        {options.deref, option::deref}};
    for (auto const& [given, name] : source_only) {
        if (given) {
            throw usage_error("'" + name.long_flag() +
                              "' applies to a Source only, not to the Sink");
        }
    }
    return options;
}

template <class Step>
output_scope output_step_scope(endpoint_options options) {
    std::pair<bool, option_name> const endpoint_only[] = {
        {options.format.has_value(), option::format},
        {options.profile.has_value(), option::profile},
        {!options.settings.empty(), option::settings},
        {options.payload, option::payload},
        {options.deref, option::deref},
        {!Step::takes_into && options.scope.into.has_value(), option::into},
        {!Step::takes_into && options.scope.replace, option::replace}};
    for (auto const& [given, name] : endpoint_only) {
        if (given) {
            throw usage_error("'" + name.long_flag() + "' does not apply to '" +
                              Step::flag.long_flag() + "'");
        }
    }
    return std::move(options.scope);
}

std::expected<std::size_t, std::errc> parse_decimal(std::string_view text) {
    std::size_t number = 0;
    auto const end = text.data() + text.size();
    auto const [stop, error] = std::from_chars(text.data(), end, number);
    if (text.empty() || stop != end) {
        return std::unexpected(std::errc::invalid_argument);
    }
    if (error != std::errc()) {
        return std::unexpected(error);
    }
    return number;
}

std::size_t byte_count(std::string const& text) {
    auto const count = parse_decimal(text);
    if (!count) {
        throw usage_error("'" + option::ref.long_flag() +
                          "' needs a non-negative integer of bytes, not '" + text + "'");
    }
    return *count;
}

template <class Step>
bool bind_output_step(po::option const& token, endpoint_options& pending,
                      std::vector<step>& steps) {
    if (token.string_key != Step::flag.key) {
        return false;
    }
    auto scope = output_step_scope<Step>(std::exchange(pending, {}));
    if constexpr (std::is_same_v<Step, ref_step>) {
        steps.emplace_back(
            output_step{ref_step{{std::move(scope)}, byte_count(token.value.front())}});
    } else {
        steps.emplace_back(output_step{Step{std::move(scope)}});
    }
    return true;
}

template <class... Steps>
bool bind_any_output_step(po::option const& token, endpoint_options& pending,
                          std::vector<step>& steps, std::type_identity<std::variant<Steps...>>) {
    return (bind_output_step<Steps>(token, pending, steps) || ...);
}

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
            pending.scope.from = value;
        } else if (key == option::into.key) {
            pending.scope.into = value;
        } else if (key == option::replace.key) {
            pending.scope.replace = true;
        } else if (key == option::payload.key) {
            pending.payload = true;
        } else if (key == option::deref.key) {
            pending.deref = true;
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
        } else if (key == option::output.key) {
            if (has_sink) {
                throw usage_error("'" + option::output.short_flag() + "' can appear only once");
            }
            has_sink = true;
            result.sink = sink_endpoint(value);
            result.sink.options = sink_options(std::exchange(pending, {}));
        } else {
            bind_any_output_step(token, pending, result.steps, std::type_identity<output_step>{});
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

// `-f`, else the file extension, else bqd.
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

// The first Profile of a Format is its default.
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

void merge_at(bq::doc& output, bq::doc tree, output_scope const& scope) {
    auto& destination = scope.into ? output[bq::locator(std::string_view(*scope.into))] : output;
    if (scope.replace) {
        destination = bq::doc();
    }
    destination.merge(std::move(tree));
}

constexpr std::string_view payload_reference_prefix = "$ref#";

struct payload_reference_target {
    std::optional<std::size_t> size;
    std::optional<std::string_view> locator;
};

std::optional<payload_reference_target> parse_payload_reference(std::string_view text) {
    if (!text.starts_with(payload_reference_prefix)) {
        return std::nullopt;
    }
    text.remove_prefix(payload_reference_prefix.size());
    auto const at = text.find('@');
    auto const size = parse_decimal(text.substr(0, at));
    if (!size && size.error() != std::errc::result_out_of_range) {
        return std::nullopt;
    }
    return payload_reference_target{
        size ? std::optional(*size) : std::nullopt,
        at == std::string_view::npos ? std::nullopt : std::optional(text.substr(at + 1))};
}

bq::doc const& referenced_tree(bq::doc const& store, payload_reference_target const& target) {
    return target.locator ? store.at(bq::locator(*target.locator)) : store;
}

void dereference(bq::doc& tree, bq::doc const& store) {
    bq::traversal::pre(tree, [&](auto const& node) {
        auto& payload = node.tree().payload();
        std::string_view const text(reinterpret_cast<char const*>(payload.data()), payload.size());
        auto const target = parse_payload_reference(text);
        if (!target) {
            return;
        }
        std::string const reference(text);
        try {
            auto const& stored = referenced_tree(store, *target).payload();
            if (target->size != stored.size()) {
                throw step_error("the store Payload has " + std::to_string(stored.size()) +
                                 " bytes");
            }
            payload.assign_range(std::span(stored.data(), stored.size()));
        } catch (std::exception const& failure) {
            throw step_error("Payload Reference '" + reference + "': " + failure.what());
        }
    });
}

void merge_source(bq::doc& output, bq::doc tree, endpoint_options const& options) {
    if (options.deref) {
        dereference(tree, output);
    }
    auto scope = options.scope;
    scope.replace = scope.replace || options.deref;
    merge_at(output, std::move(tree), scope);
}

void apply(erase_step const& step, bq::doc& output) {
    if (!step.scope.from) {
        output = bq::doc();
        return;
    }
    auto const where = bq::locator(std::string_view(*step.scope.from));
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

void apply(copy_step const& step, bq::doc& output) {
    auto copy =
        step.scope.from ? output.at(bq::locator(std::string_view(*step.scope.from))) : output;
    merge_at(output, std::move(copy), step.scope);
}

bool into_is_inside_from(bq::doc& output, std::string_view into, bq::doc const& from) {
    for (auto end = into.find('/'); end != std::string_view::npos; end = into.find('/', end + 1)) {
        if (output.find(bq::locator(into.substr(0, end))) == &from) {
            return true;
        }
    }
    return false;
}

void apply(move_step const& step, bq::doc& output) {
    if (!step.scope.from) {
        merge_at(output, std::exchange(output, bq::doc()), step.scope);
        return;
    }
    auto const from = bq::locator(std::string_view(*step.scope.from));
    auto& moved = output.at(from);
    if (step.scope.into && into_is_inside_from(output, *step.scope.into, moved)) {
        throw step_error("'" + option::into.long_flag() + "' is inside '" +
                         option::from.long_flag() + "'");
    }
    auto tree = std::move(moved);
    output.erase(from);
    merge_at(output, std::move(tree), step.scope);
}

std::string payload_reference(bq::traversal::context<bq::doc> const& node) {
    auto text =
        std::string(payload_reference_prefix) + std::to_string(node.tree().payload().size());
    if (node.parent()) {
        text += '@' + node.to_locator(true);
    }
    return text;
}

void apply(ref_step const& step, bq::doc& output) {
    auto const* scope =
        step.scope.from ? &output.at(bq::locator(std::string_view(*step.scope.from))) : &output;
    bool inside = false;
    auto const enter = [&](auto const& node) {
        inside = inside || &node.tree() == scope;
        auto& payload = node.tree().payload();
        if (inside && payload.size() > step.max_kept_bytes) {
            auto const reference = payload_reference(node);
            payload.assign_range(std::as_bytes(std::span(reference)));
        }
    };
    auto const leave = [&](auto const& node) { inside = inside && &node.tree() != scope; };
    bq::traversal::pre_post(output, enter, leave);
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
            steps.emplace_back(std::get<output_step>(plan.steps[index]));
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
        if (auto const* step = std::get_if<output_step>(&plan.steps[index])) {
            std::visit(
                [&](auto const& kind) { run_step(position, kind, [&] { apply(kind, output); }); },
                *step);
            continue;
        }
        auto const& source = std::get<resolved_endpoint>(plan.steps[index]);
        auto const& options = source.parsed.options;
        run_step(position, source, [&] {
            merge_source(output, take_tree(read_source(source, in), options.scope.from), options);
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
