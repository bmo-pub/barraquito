#include <bq/doc.hpp>
#include <bq/format/json.hpp>
#include <bq/format/json/detail/parser.hpp>
#include <bq/format/profile.hpp>

#include <boost/json/src.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <ranges>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace json = boost::json;

constexpr int samples = 5;
constexpr double sample_seconds = 0.3;

struct null_builder {
    std::size_t events = 0;
    std::size_t bytes = 0;

    bool begin_mapping() { return count(); }
    bool end_mapping() { return count(); }
    bool begin_sequence() { return count(); }
    bool end_sequence() { return count(); }
    bool member_name(std::string_view name) { return count(name); }
    bool end_of_input() { return true; }
    bool scalar(bq::format::json::detail::token_kind, std::string_view text) { return count(text); }

    bool count(std::string_view text = {}) {
        ++events;
        bytes += text.size();
        return true;
    }
};

struct null_handler {
    static constexpr std::size_t max_object_size = std::size_t(-1);
    static constexpr std::size_t max_array_size = std::size_t(-1);
    static constexpr std::size_t max_key_size = std::size_t(-1);
    static constexpr std::size_t max_string_size = std::size_t(-1);

    std::size_t events = 0;

    bool on_document_begin(boost::system::error_code&) { return true; }
    bool on_document_end(boost::system::error_code&) { return true; }
    bool on_object_begin(boost::system::error_code&) { return count(); }
    bool on_object_end(std::size_t, boost::system::error_code&) { return count(); }
    bool on_array_begin(boost::system::error_code&) { return count(); }
    bool on_array_end(std::size_t, boost::system::error_code&) { return count(); }
    bool on_key_part(json::string_view, std::size_t, boost::system::error_code&) { return true; }
    bool on_key(json::string_view, std::size_t, boost::system::error_code&) { return count(); }
    bool on_string_part(json::string_view, std::size_t, boost::system::error_code&) { return true; }
    bool on_string(json::string_view, std::size_t, boost::system::error_code&) { return count(); }
    bool on_number_part(json::string_view, boost::system::error_code&) { return true; }
    bool on_int64(std::int64_t, json::string_view, boost::system::error_code&) { return count(); }
    bool on_uint64(std::uint64_t, json::string_view, boost::system::error_code&) { return count(); }
    bool on_double(double, json::string_view, boost::system::error_code&) { return count(); }
    bool on_bool(bool, boost::system::error_code&) { return count(); }
    bool on_null(boost::system::error_code&) { return count(); }
    bool on_comment_part(json::string_view, boost::system::error_code&) { return true; }
    bool on_comment(json::string_view, boost::system::error_code&) { return true; }

    bool count() {
        ++events;
        return true;
    }
};

bool bq_front_end(std::string const& text) {
    null_builder builder;
    char const* const first = text.data();
    bq::format::json::detail::parser parser(first, first + text.size(), builder, 0);
    return parser.parse();
}

bool boost_front_end(std::string const& text) {
    json::parse_options options;
    options.numbers = json::number_precision::none;
    options.max_depth = std::size_t(-1);
    json::basic_parser<null_handler> parser(options);
    boost::system::error_code error;
    auto const consumed = parser.write_some(false, text.data(), text.size(), error);
    return !error && consumed == text.size();
}

bool bq_read(std::string const& text) {
    return bq::json.read(text).has_value();
}

bool boost_read(std::string const& text) {
    boost::system::error_code error;
    auto const value = json::parse(text, error);
    return !error && !value.is_null();
}

bool bq_interop_read(std::string const& text) {
    return bq::json.read(text, bq::profile::interop).has_value();
}

std::string bq_interop_written(bq::doc const& doc) {
    std::string out;
    (void)bq::json.write(doc,
                         std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel),
                         bq::profile::interop);
    return out;
}

std::string bq_written(bq::doc const& doc, std::size_t reserved = 0) {
    std::string out;
    out.reserve(reserved);
    (void)bq::json.write(doc,
                         std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel));
    return out;
}

bool bq_written_to_ostream(bq::doc const& doc) {
    std::ostringstream out;
    auto const end = bq::json.write(
        doc, std::ranges::subrange(std::ostreambuf_iterator<char>(out), std::unreachable_sentinel));
    return end.has_value() && out.tellp() > 0;
}

bool bq_written_to_span(bq::doc const& doc, std::span<char> out) {
    return bq::json.write(doc, out).has_value();
}

bool is_name(std::string_view name) {
    auto const start = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '$' || c == '_';
    };
    auto const part = [&](char c) { return start(c) || (c >= '0' && c <= '9'); };
    return !name.empty() && start(name.front()) && std::ranges::all_of(name.substr(1), part);
}

void json5_string(std::string_view text, std::string& out) {
    out += '\'';
    for (char c : text) {
        switch (c) {
        case '\'':
            out += "\\'";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        default:
            out += c;
        }
    }
    out += '\'';
}

void json5_text(json::value const& value, std::string& out, std::size_t depth) {
    auto const new_line = [&](std::size_t level) {
        out += '\n';
        out.append(level * 2, ' ');
    };
    switch (value.kind()) {
    case json::kind::object:
        out += '{';
        for (auto const& member : value.get_object()) {
            new_line(depth + 1);
            if (is_name(member.key())) {
                out += member.key();
            } else {
                json5_string(member.key(), out);
            }
            out += ": ";
            json5_text(member.value(), out, depth + 1);
            out += ',';
        }
        new_line(depth);
        out += '}';
        break;
    case json::kind::array:
        out += '[';
        for (auto const& element : value.get_array()) {
            new_line(depth + 1);
            json5_text(element, out, depth + 1);
            out += ',';
        }
        new_line(depth);
        out += ']';
        break;
    case json::kind::string:
        json5_string(value.get_string(), out);
        break;
    default:
        out += json::serialize(value);
    }
}

// JSON5 rendering of a JSON value: a comment, unquoted names where possible, single-quoted
// strings, trailing commas, 2-space indent.
std::string json5_of(json::value const& value) {
    std::string out = "// JSON5 rendering\n";
    json5_text(value, out, 0);
    out += '\n';
    return out;
}

template <class Run>
double mib_per_second(std::size_t bytes, Run run) {
    using clock = std::chrono::steady_clock;
    if (!run()) {
        return -1;
    }
    std::vector<double> rates;
    for (int sample = 0; sample < samples; ++sample) {
        std::size_t runs = 0;
        auto const start = clock::now();
        double elapsed;
        do {
            run();
            ++runs;
            elapsed = std::chrono::duration<double>(clock::now() - start).count();
        } while (elapsed < sample_seconds);
        rates.push_back(static_cast<double>(bytes * runs) / elapsed / (1024.0 * 1024.0));
    }
    std::ranges::sort(rates);
    return rates[samples / 2];
}

void report(std::string_view file, std::size_t bytes, std::string_view measure, double bq,
            double boost) {
    std::printf("%-22.*s %9zu  %-16.*s %8.0f %8.0f %6.2f\n", static_cast<int>(file.size()),
                file.data(), bytes, static_cast<int>(measure.size()), measure.data(), bq, boost,
                bq / boost);
    std::fflush(stdout);
}

std::optional<std::string> load(std::string const& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

constexpr std::array<std::string_view, 7> default_measures = {
    "front-end", "read", "write", "interop-read", "interop-write", "json5-front-end", "json5-read"};
constexpr std::array<std::string_view, 3> sink_measures = {"write-reserved", "write-span",
                                                           "write-ostream"};

bool is_measure(std::string_view name) {
    return std::ranges::contains(default_measures, name) ||
           std::ranges::contains(sink_measures, name);
}

struct arguments {
    std::vector<std::string_view> measures;
    std::vector<std::string> paths;
};

std::optional<std::vector<std::string>> default_paths() {
#ifdef BQ_CORPUS_JSON_BENCH_DATA
    std::vector<std::string> paths;
    for (auto const& entry : std::filesystem::directory_iterator(BQ_CORPUS_JSON_BENCH_DATA)) {
        if (entry.path().extension() == ".json") {
            paths.push_back(entry.path().string());
        }
    }
    std::ranges::sort(paths);
    return paths;
#else
    std::fprintf(stderr, "json_bench: no input files: pass paths, or get dep/json and rebuild "
                         "(see dep/README.md)\n");
    return std::nullopt;
#endif
}

std::optional<arguments> parse_arguments(int argc, char** argv) {
    arguments parsed;
    bool sinks = false;
    bool filtered = false;
    int i = 1;
    for (; i < argc && std::string_view(argv[i]).starts_with("--"); ++i) {
        std::string_view const flag = argv[i];
        constexpr std::string_view measure_flag = "--measure=";
        if (flag == "--sinks") {
            sinks = true;
        } else if (flag.starts_with(measure_flag)) {
            filtered = true;
            for (auto const part : std::views::split(flag.substr(measure_flag.size()), ',')) {
                std::string_view const name(part.begin(), part.end());
                if (!is_measure(name)) {
                    std::fprintf(stderr, "json_bench: unknown measure %.*s\n",
                                 static_cast<int>(name.size()), name.data());
                    return std::nullopt;
                }
                parsed.measures.push_back(name);
            }
        } else {
            std::fprintf(stderr, "json_bench: unknown flag %s\n", argv[i]);
            return std::nullopt;
        }
    }
    if (!filtered) {
        parsed.measures.assign(default_measures.begin(), default_measures.end());
    }
    if (sinks) {
        parsed.measures.insert(parsed.measures.end(), sink_measures.begin(), sink_measures.end());
    }
    if (i == argc) {
        auto paths = default_paths();
        if (!paths) {
            return std::nullopt;
        }
        parsed.paths = std::move(*paths);
    } else {
        parsed.paths.assign(argv + i, argv + argc);
    }
    return parsed;
}

template <class Measure>
class lazy {
public:
    explicit lazy(Measure measure) : measure_(std::move(measure)) {}

    double operator()() {
        if (!value_) {
            value_ = measure_();
        }
        return *value_;
    }

private:
    Measure measure_;
    std::optional<double> value_;
};

} // namespace

int main(int argc, char** argv) {
    auto const parsed = parse_arguments(argc, argv);
    if (!parsed) {
        return 2;
    }
    auto const selected = [&](std::string_view measure) {
        return std::ranges::contains(parsed->measures, measure);
    };
    bool const needs_doc = std::ranges::any_of(
        parsed->measures, [](std::string_view measure) { return measure.starts_with("write"); });
    bool const needs_json5 = selected("json5-front-end") || selected("json5-read");

    bool const needs_interop_doc = selected("interop-write");

    std::printf("%-22s %9s  %-16s %8s %8s %6s\n", "file", "bytes", "measure", "bq", "boost",
                "ratio");
    std::fflush(stdout);
    for (auto const& path : parsed->paths) {
        auto const loaded = load(path);
        if (!loaded) {
            std::fprintf(stderr, "json_bench: cannot read %s\n", path.c_str());
            return 1;
        }
        std::string const& text = *loaded;
        std::string const name = std::filesystem::path(path).filename().string();
        auto const value = json::parse(text);
        auto const doc = needs_doc ? bq::json.read(text).value() : bq::doc();
        auto const interop_doc =
            needs_interop_doc ? bq::json.read(text, bq::profile::interop).value() : bq::doc();
        std::string const json5 = needs_json5 ? json5_of(value) : std::string();
        auto const size = text.size();

        lazy boost_front(
            [&] { return mib_per_second(size, [&] { return boost_front_end(text); }); });
        lazy boost_value([&] { return mib_per_second(size, [&] { return boost_read(text); }); });
        lazy boost_write(
            [&] { return mib_per_second(size, [&] { return !json::serialize(value).empty(); }); });
        auto const written_size = needs_doc ? bq_written(doc).size() : 0;
        std::vector<char> span_sink(written_size);

        if (selected("front-end")) {
            report(name, size, "front end",
                   mib_per_second(size, [&] { return bq_front_end(text); }), boost_front());
        }
        if (selected("read")) {
            report(name, size, "read", mib_per_second(size, [&] { return bq_read(text); }),
                   boost_value());
        }
        if (selected("write")) {
            report(name, size, "write",
                   mib_per_second(size, [&] { return !bq_written(doc).empty(); }), boost_write());
        }
        if (selected("write-reserved")) {
            report(name, size, "write reserved",
                   mib_per_second(size, [&] { return !bq_written(doc, written_size).empty(); }),
                   boost_write());
        }
        if (selected("write-span")) {
            report(name, size, "write span",
                   mib_per_second(size, [&] { return bq_written_to_span(doc, span_sink); }),
                   boost_write());
        }
        if (selected("write-ostream")) {
            report(name, size, "write ostream",
                   mib_per_second(size, [&] { return bq_written_to_ostream(doc); }), boost_write());
        }
        if (selected("interop-read")) {
            report(name, size, "interop read",
                   mib_per_second(size, [&] { return bq_interop_read(text); }), boost_value());
        }
        if (selected("interop-write")) {
            report(name, size, "interop write",
                   mib_per_second(size, [&] { return !bq_interop_written(interop_doc).empty(); }),
                   boost_write());
        }
        if (selected("json5-front-end")) {
            report(name, json5.size(), "JSON5 front end",
                   mib_per_second(json5.size(), [&] { return bq_front_end(json5); }),
                   boost_front());
        }
        if (selected("json5-read")) {
            report(name, json5.size(), "JSON5 read",
                   mib_per_second(json5.size(), [&] { return bq_read(json5); }), boost_value());
        }
    }
}
