#include <bq/doc.hpp>
#include <bq/doc_view.hpp>
#include <bq/format.hpp>
#include <bq/format/bqd.hpp>
#include <bq/mapped_file.hpp>

#if BQ_FORMAT_BQZ
#include <bq/executor.hpp>
#include <bq/format/bqz.hpp>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

namespace {

using bytes = std::vector<std::byte>;
using payload = bq::doc::payload_type;

constexpr std::size_t KiB = 1024;
constexpr std::size_t MiB = 1024 * KiB;
constexpr std::size_t GiB = 1024 * MiB;
constexpr std::uint32_t index_limit = 1'000'000;

struct sampling {
    int samples = 3;
    double sample_seconds = 0.1;
    double warmup_seconds = 0.5;
};

void escape(void const* pointer) {
#if defined(_MSC_VER) && !defined(__clang__)
    static void const* volatile sink;
    sink = pointer;
    _ReadWriteBarrier();
#else
    asm volatile("" : : "r"(pointer) : "memory");
#endif
}

template <class Run>
std::optional<double> seconds_per_call(sampling const& timing, Run run) {
    using clock = std::chrono::steady_clock;
    if (!run()) {
        return std::nullopt;
    }
    auto const warmup_end =
        clock::now() + std::chrono::duration_cast<clock::duration>(
                           std::chrono::duration<double>(timing.warmup_seconds));
    while (clock::now() < warmup_end) {
        run();
    }
    std::vector<double> times;
    for (int sample = 0; sample < timing.samples; ++sample) {
        std::size_t runs = 0;
        auto const start = clock::now();
        double elapsed;
        do {
            run();
            ++runs;
            elapsed = std::chrono::duration<double>(clock::now() - start).count();
        } while (elapsed < timing.sample_seconds);
        times.push_back(elapsed / static_cast<double>(runs));
    }
    std::ranges::sort(times);
    return times[times.size() / 2];
}

class random_source {
public:
    explicit random_source(std::uint64_t seed) : state_(seed * 0x9E3779B97F4A7C15u + 1) {}

    std::uint64_t next() {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 7;
        state_ ^= state_ << 17;
        return state_;
    }

    std::uint32_t below(std::uint32_t limit) {
        return static_cast<std::uint32_t>((next() >> 32) * limit >> 32);
    }

    double unit() { return static_cast<double>(next() >> 11) * 0x1.0p-53; }

private:
    std::uint64_t state_;
};

template <class T>
payload as_payload(std::vector<T> const& values) {
    return payload(std::from_range, std::as_bytes(std::span(values)));
}

payload text_payload(std::string_view text) {
    return payload(std::from_range, std::as_bytes(std::span(text)));
}

// Element shapes. Each returns `count` elements; the stored bytes are little-endian on the
// machines this bench runs on.

std::vector<float> sparse_floats(std::size_t count, double zero_ratio, random_source& random) {
    std::vector<float> values(count);
    for (auto& value : values) {
        if (random.unit() >= zero_ratio) {
            value = static_cast<float>(random.unit());
        }
    }
    return values;
}

std::vector<std::uint32_t> random_indices(std::size_t count, random_source& random) {
    std::vector<std::uint32_t> values(count);
    for (auto& value : values) {
        value = random.below(index_limit);
    }
    return values;
}

// Mesh-like triangle indices: each index is near a base that walks through the vertex range.
std::vector<std::uint32_t> local_indices(std::size_t count, std::uint32_t vertices,
                                         random_source& random) {
    std::vector<std::uint32_t> values(count);
    std::uint32_t const span = std::max<std::uint32_t>(vertices, 1);
    std::uint32_t const offset = random.below(index_limit - std::min(span, index_limit - 1));
    for (std::size_t i = 0; i < count; ++i) {
        auto const base = static_cast<std::uint32_t>(i / 6 * span / std::max<std::size_t>(count / 6, 1));
        auto const jitter = random.below(32);
        values[i] = offset + std::min(base + jitter, span - 1);
    }
    return values;
}

// RGBA8: smooth gradients with a little noise, opaque alpha with rare translucent texels.
std::vector<std::array<std::uint8_t, 4>> colors(std::size_t count, random_source& random) {
    std::vector<std::array<std::uint8_t, 4>> values(count);
    double const period = 64 + random.below(4096);
    for (std::size_t i = 0; i < count; ++i) {
        auto const t = static_cast<double>(i) / period;
        auto channel = [&](double phase) {
            auto const smooth = 127.5 + 120 * std::sin(t + phase);
            auto const noise = static_cast<int>(random.below(9)) - 4;
            return static_cast<std::uint8_t>(std::clamp(static_cast<int>(smooth) + noise, 0, 255));
        };
        values[i] = {channel(0), channel(2.1), channel(4.2),
                     static_cast<std::uint8_t>(random.below(64) == 0 ? random.below(256) : 255)};
    }
    return values;
}

// RGBA8 from a palette of 16 colors, in runs of 1 to 64 texels.
std::vector<std::array<std::uint8_t, 4>> flat_colors(std::size_t count, random_source& random) {
    std::array<std::array<std::uint8_t, 4>, 16> palette;
    for (auto& color : palette) {
        color = {static_cast<std::uint8_t>(random.below(256)), static_cast<std::uint8_t>(random.below(256)),
                 static_cast<std::uint8_t>(random.below(256)), 255};
    }
    std::vector<std::array<std::uint8_t, 4>> values(count);
    for (std::size_t i = 0; i < count;) {
        auto const run = std::min<std::size_t>(1 + random.below(64), count - i);
        std::fill_n(values.begin() + static_cast<std::ptrdiff_t>(i), run, palette[random.below(16)]);
        i += run;
    }
    return values;
}

constexpr std::array<std::string_view, 12> attribute_keys = {
    "position", "normal",    "tangent",  "uv0",       "uv1",      "color",
    "weights",  "joints",    "material", "visible",   "lod_bias", "cast_shadows"};

// One mesh-like object: the Keys repeat across objects, the names are similar.
void add_object(bq::doc& parent, std::size_t serial, std::size_t vertices, random_source& random) {
    char name[32];
    std::snprintf(name, sizeof name, "mesh_%06zu", serial);
    auto& object = parent.children().emplace_back(name, payload()).second;
    object.children().emplace_back("name", text_payload(name));
    object.children().emplace_back(
        "indices", as_payload(local_indices(vertices * 6, static_cast<std::uint32_t>(vertices),
                                            random)));
    object.children().emplace_back("color", as_payload(colors(vertices, random)));
    object.children().emplace_back("weights", as_payload(sparse_floats(vertices, 0.99, random)));
    std::vector<float> transform(16);
    for (std::size_t i = 0; i < 16; ++i) {
        transform[i] = i % 5 == 0 ? 1.0f : 0.0f;
    }
    transform[12] = static_cast<float>(random.unit() * 100);
    transform[13] = static_cast<float>(random.unit() * 100);
    object.children().emplace_back("transform", as_payload(transform));
    auto& attributes = object.children().emplace_back("attributes", payload()).second;
    for (std::size_t i = 0; i < 4 + random.below(8); ++i) {
        attributes.children().emplace_back(std::string(attribute_keys[i]),
                                           text_payload(std::to_string(random.below(1000))));
    }
}

constexpr std::size_t bytes_per_vertex = 6 * 4 + 4 + 4;

bq::doc scene(std::size_t target, std::uint64_t seed) {
    random_source random(seed);
    bq::doc root;
    root.children().emplace_back("format", text_payload("scene"));
    root.children().emplace_back("version", text_payload("3"));
    auto& objects = root.children().emplace_back("objects", payload()).second;
    std::size_t const largest = std::clamp<std::size_t>(target / bytes_per_vertex / 8, 8, 65536);
    std::size_t total = 0;
    for (std::size_t serial = 0; total < target; ++serial) {
        auto const vertices = 4 + random.below(static_cast<std::uint32_t>(largest));
        add_object(objects, serial, vertices, random);
        total += vertices * bytes_per_vertex + 160;
    }
    return root;
}

// A family Document: one array per Entry, chunks of up to 1 MiB under similar Keys.
template <class Make>
bq::doc chunked(std::size_t target, std::size_t element_size, Make make) {
    bq::doc root;
    std::size_t const chunk = std::min(target, MiB);
    for (std::size_t offset = 0, serial = 0; offset < target; offset += chunk, ++serial) {
        char key[32];
        std::snprintf(key, sizeof key, "chunk_%05zu", serial);
        root.children().emplace_back(key, make(std::min(chunk, target - offset) / element_size));
    }
    return root;
}

bq::doc keys(std::size_t target, std::uint64_t seed) {
    random_source random(seed);
    static constexpr std::array<std::string_view, 6> groups = {"node", "bone", "light",
                                                               "camera", "socket", "probe"};
    bq::doc root;
    std::size_t total = 0;
    for (std::size_t serial = 0; total < target; ++serial) {
        char name[48];
        std::snprintf(name, sizeof name, "%s_%s_%05zu", groups[serial % groups.size()].data(),
                      serial % 3 == 0 ? "left" : "right", serial);
        auto& node = root.children().emplace_back(name, payload()).second;
        for (std::size_t i = 0; i < 3 + random.below(6); ++i) {
            auto value = std::to_string(random.below(100000));
            total += attribute_keys[i].size() + value.size() + 4;
            node.children().emplace_back(std::string(attribute_keys[i]), text_payload(value));
        }
        total += std::strlen(name) + 4;
    }
    return root;
}

struct shape_spec {
    std::string name;
    bool in_default;
    std::function<bq::doc()> build;
};

std::string size_name(std::size_t size) {
    if (size >= GiB) {
        return std::to_string(size / GiB) + "GiB";
    }
    if (size >= MiB) {
        return std::to_string(size / MiB) + "MiB";
    }
    return std::to_string(size / KiB) + "KiB";
}

std::vector<shape_spec> make_shapes() {
    std::vector<shape_spec> shapes;
    for (auto const size : {4 * KiB, 64 * KiB, 1 * MiB, 16 * MiB, 256 * MiB, 1 * GiB}) {
        shapes.push_back({"scene-" + size_name(size), size < GiB,
                          [size] { return scene(size, 1); }});
    }
    constexpr std::size_t family = 16 * MiB;
    for (auto const& [label, ratio] : std::array<std::pair<std::string_view, double>, 3>{
             {{"90", 0.90}, {"99", 0.99}, {"999", 0.999}}}) {
        shapes.push_back({"sparse" + std::string(label) + "-16MiB", true, [ratio] {
                              random_source random(2);
                              return chunked(family, 4, [&](std::size_t count) {
                                  return as_payload(sparse_floats(count, ratio, random));
                              });
                          }});
    }
    shapes.push_back({"index-random-16MiB", true, [] {
                          random_source random(3);
                          return chunked(family, 4, [&](std::size_t count) {
                              return as_payload(random_indices(count, random));
                          });
                      }});
    shapes.push_back({"index-local-16MiB", true, [] {
                          random_source random(4);
                          return chunked(family, 4, [&](std::size_t count) {
                              return as_payload(local_indices(
                                  count, static_cast<std::uint32_t>(count / 2), random));
                          });
                      }});
    shapes.push_back({"color-16MiB", true, [] {
                          random_source random(5);
                          return chunked(family, 4, [&](std::size_t count) {
                              return as_payload(colors(count, random));
                          });
                      }});
    shapes.push_back({"color-flat-16MiB", true, [] {
                          random_source random(7);
                          return chunked(family, 4, [&](std::size_t count) {
                              return as_payload(flat_colors(count, random));
                          });
                      }});
    shapes.push_back({"keys-1MiB", true, [] { return keys(MiB, 6); }});
    shapes.push_back({"keys-16MiB", true, [] { return keys(16 * MiB, 6); }});
    return shapes;
}

std::vector<std::string_view> split(std::string_view list) {
    std::vector<std::string_view> parts;
    for (auto const part : std::views::split(list, ',')) {
        parts.emplace_back(part.begin(), part.end());
    }
    return parts;
}

bool chosen(std::vector<std::string_view> const& filter, shape_spec const& spec) {
    if (filter.empty()) {
        return spec.in_default;
    }
    return std::ranges::any_of(filter, [&](std::string_view name) {
        return name == "all" || name == spec.name;
    });
}

std::optional<bytes> read_file(std::filesystem::path const& file) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in) {
        return std::nullopt;
    }
    bytes content(static_cast<std::size_t>(in.tellg()));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(content.data()), static_cast<std::streamsize>(content.size()));
    return in ? std::optional<bytes>(std::move(content)) : std::nullopt;
}

std::size_t count_entries(bq::doc const& node) {
    std::size_t count = 0;
    for (auto const& [key, child] : node.children()) {
        count += 1 + count_entries(child);
    }
    return count;
}

int generate(std::filesystem::path const& folder, std::vector<std::string_view> const& filter) {
    std::filesystem::create_directories(folder);
    for (auto const& spec : make_shapes()) {
        if (!chosen(filter, spec)) {
            continue;
        }
        auto const doc = spec.build();
        bytes out;
        auto const end = bq::bqd.write(
            doc, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel));
        if (!end) {
            std::fprintf(stderr, "compress_bench: cannot write %s\n", spec.name.c_str());
            return 1;
        }
        auto const file = folder / (spec.name + ".bqd");
        std::ofstream(file, std::ios::binary)
            .write(reinterpret_cast<char const*>(out.data()), static_cast<std::streamsize>(out.size()));
        std::printf("generated %s %zu entries %zu\n", file.string().c_str(), out.size(),
                    count_entries(doc));
    }
    return 0;
}

using bqd_type = std::remove_cvref_t<decltype(bq::bqd)>;

bqd_type::read_options unlimited() {
    bqd_type::read_options options;
    options.max_depth = 0;
    options.max_entries = 0;
    return options;
}

using timed_run = std::pair<std::string, std::function<bool()>>;

void report(std::string const& name, std::vector<timed_run> const& runs, sampling const& timing) {
    for (auto const& [op, run] : runs) {
        auto const kind = op.ends_with("save") || op.contains("save/") ? "save" : "load";
        auto const seconds = seconds_per_call(timing, run);
        if (seconds) {
            std::printf("%s %s %s %.0f\n", kind, name.c_str(), op.c_str(), *seconds * 1e9);
        } else {
            std::printf("%s %s %s failed\n", kind, name.c_str(), op.c_str());
        }
        std::fflush(stdout);
    }
}

// The largest output of a write: the raw bytes plus the LZ4 bound per block and the frame fields.
std::size_t output_capacity(std::size_t raw_size) {
    return raw_size + raw_size / 255 + (raw_size / (64 * KiB) + 2) * 32 + 64;
}

// bqd-save uses a back_inserter, the bqd writer's fast sink (it reserves the exact size); a sized
// span is about 8x slower on Payload-heavy Documents (the generic sink copies byte by byte).
std::vector<timed_run> bqd_runs(std::filesystem::path const& file, std::span<std::byte const> input,
                                bq::doc const& loaded) {
    auto const settings = bq::make_doc({{"bqd", {{"max_depth", "0"}, {"max_entries", "0"}}}});
    return {
        {"doc-buffer",
         [input] {
             auto const result = bq::bqd.read(input, unlimited());
             escape(&result);
             return result.has_value();
         }},
        {"doc-path",
         [file, settings] {
             auto const result = bq::mux.read(file, bq::format::id::bqd, {}, settings);
             escape(&result);
             return true;
         }},
        {"view-buffer",
         [input] {
             auto const result = bq::bqd.view(input, unlimited());
             escape(&result);
             return result.has_value();
         }},
        {"view-path",
         [file] {
             auto const result = bq::bqd.view(bq::mapped_file(file), unlimited());
             escape(&result);
             return result.has_value();
         }},
        {"bqd-save",
         [&loaded] {
             bytes out;
             auto const end = bq::bqd.write(
                 loaded, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel));
             escape(out.data());
             return end.has_value();
         }},
    };
}

#if BQ_FORMAT_BQZ

using bqz_type = std::remove_cvref_t<decltype(bq::bqz)>;

bqz_type::read_options bqz_unlimited(std::size_t threads) {
    bqz_type::read_options options;
    options.max_depth = 0;
    options.max_entries = 0;
    options.max_size = 0;
    options.threads = threads;
    return options;
}

bq::doc bqz_settings(std::size_t threads) {
    return bq::make_doc({{"bqz",
                          {{"max_depth", "0"},
                           {"max_entries", "0"},
                           {"max_size", "0"},
                           {"threads", std::to_string(threads)}}}});
}

std::optional<bytes> bqz_written(bq::doc const& loaded, std::size_t raw_size, std::size_t threads) {
    bytes output(output_capacity(raw_size));
    auto const end = bq::bqz.write(loaded, std::span(output), {.threads = threads});
    if (!end) {
        return std::nullopt;
    }
    output.resize(static_cast<std::size_t>(*end - std::span(output).begin()));
    return output;
}

bool write_file(std::filesystem::path const& file, std::span<std::byte const> content) {
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<char const*>(content.data()),
              static_cast<std::streamsize>(content.size()));
    return static_cast<bool>(out);
}

// Each load must give the bqd Document before it is timed.
bool same_loads(std::filesystem::path const& frame_file, std::span<std::byte const> frame,
                bq::doc const& expected) {
    for (std::size_t const threads : {1, 4}) {
        auto const from_buffer = bq::bqz.read(frame, bqz_unlimited(threads));
        if (!from_buffer || *from_buffer != expected) {
            return false;
        }
        if (bq::mux.read(frame_file, bq::format::id::detect, {}, bqz_settings(threads)) != expected) {
            return false;
        }
    }
    for (std::size_t const threads : {1, 8}) {
        auto const from_buffer = bq::bqz.view(frame, bqz_unlimited(threads));
        auto const from_path = bq::bqz.view(bq::mapped_file(frame_file), bqz_unlimited(threads));
        if (!from_buffer || !from_path || bq::doc(*from_buffer) != expected ||
            bq::doc(*from_path) != expected) {
            return false;
        }
    }
    return true;
}

std::vector<timed_run> bqz_runs(std::filesystem::path const& frame_file,
                                std::span<std::byte const> frame, bq::doc const& loaded,
                                bytes& output) {
    std::vector<timed_run> runs;
    for (std::size_t const threads : {1, 4}) {
        auto const suffix = "/" + std::to_string(threads);
        runs.emplace_back("bqz-doc-buffer" + suffix, [frame, threads] {
            auto const result = bq::bqz.read(frame, bqz_unlimited(threads));
            escape(&result);
            return result.has_value();
        });
        runs.emplace_back("bqz-doc-path" + suffix,
                          [frame_file, settings = bqz_settings(threads)] {
                              auto const result =
                                  bq::mux.read(frame_file, bq::format::id::detect, {}, settings);
                              escape(&result);
                              return true;
                          });
    }
    for (std::size_t const threads : {1, 8}) {
        auto const suffix = "/" + std::to_string(threads);
        runs.emplace_back("bqz-view-buffer" + suffix, [frame, threads] {
            auto const result = bq::bqz.view(frame, bqz_unlimited(threads));
            escape(&result);
            return result.has_value();
        });
        runs.emplace_back("bqz-view-path" + suffix, [frame_file, threads] {
            auto const result = bq::bqz.view(bq::mapped_file(frame_file), bqz_unlimited(threads));
            escape(&result);
            return result.has_value();
        });
    }
    for (std::size_t const threads : {1, 4}) {
        runs.emplace_back("bqz-save/" + std::to_string(threads), [&loaded, &output, threads] {
            auto const end = bq::bqz.write(loaded, std::span(output), {.threads = threads});
            escape(output.data());
            return end.has_value();
        });
    }
    return runs;
}

int measure_bqz(std::filesystem::path const& file, std::span<std::byte const> input,
                bq::doc const& loaded, sampling const& timing) {
    auto const name = file.filename().string();
    auto const frame = bqz_written(loaded, input.size(), 1);
    if (!frame || bqz_written(loaded, input.size(), 4) != frame) {
        std::fprintf(stderr, "compress_bench: cannot write %s as bqz\n", name.c_str());
        return 1;
    }
    auto const frame_file = std::filesystem::path(file).replace_extension(".bqz");
    if (!write_file(frame_file, *frame)) {
        std::fprintf(stderr, "compress_bench: cannot write %s\n", frame_file.string().c_str());
        return 1;
    }
    std::printf("bqz %s bytes %zu file %s\n", name.c_str(), frame->size(),
                frame_file.string().c_str());
    if (!same_loads(frame_file, *frame, loaded)) {
        std::fprintf(stderr, "compress_bench: a bqz load of %s differs\n", name.c_str());
        return 1;
    }
    bytes output(output_capacity(input.size()));
    report(name, bqz_runs(frame_file, *frame, loaded, output), timing);
    return 0;
}

// `lz4` CLI frames must load as the bqd file they came from.
int check(std::filesystem::path const& frame_file, std::filesystem::path const& file) {
    auto const content = read_file(file);
    auto const frame = read_file(frame_file);
    if (!content || !frame) {
        std::fprintf(stderr, "compress_bench: cannot read %s or %s\n", file.string().c_str(),
                     frame_file.string().c_str());
        return 1;
    }
    auto const expected = bq::bqd.read(std::span<std::byte const>(*content), unlimited());
    if (!expected) {
        std::fprintf(stderr, "compress_bench: %s is not valid bqd\n", file.string().c_str());
        return 1;
    }
    if (!same_loads(frame_file, *frame, *expected)) {
        std::printf("check %s differs\n", frame_file.string().c_str());
        return 1;
    }
    std::printf("check %s ok\n", frame_file.string().c_str());
    return 0;
}

#endif

enum class row_set { all, bqd, bqz };

int measure(std::filesystem::path const& file, row_set rows, sampling const& timing) {
    auto const content = read_file(file);
    if (!content) {
        std::fprintf(stderr, "compress_bench: cannot read %s\n", file.string().c_str());
        return 1;
    }
    std::span<std::byte const> const input(*content);
    auto const loaded = bq::bqd.read(input, unlimited());
    if (!loaded) {
        std::fprintf(stderr, "compress_bench: %s is not valid bqd\n", file.string().c_str());
        return 1;
    }
    auto const name = file.filename().string();
    std::printf("file %s bytes %zu entries %zu\n", name.c_str(), content->size(),
                count_entries(*loaded));
    if (rows != row_set::bqz) {
        report(name, bqd_runs(file, input, *loaded), timing);
    }
    if (rows != row_set::bqd) {
#if BQ_FORMAT_BQZ
        return measure_bqz(file, input, *loaded, timing);
#else
        std::fprintf(stderr, "compress_bench: built without bqz\n");
        return 1;
#endif
    }
    return 0;
}

std::optional<double> parse_number(std::string_view text) {
    try {
        return std::stod(std::string(text));
    } catch (...) {
        return std::nullopt;
    }
}

int usage() {
    std::fprintf(stderr,
                 "usage: compress_bench --list\n"
                 "       compress_bench --generate=FOLDER [--shape=name|all,...]\n"
                 "       compress_bench --check=FRAME.lz4 FILE.bqd\n"
                 "       compress_bench [--rows=all|bqd|bqz] [--executor=pool|none] [--samples=N]\n"
                 "                      [--seconds=S] [--warmup=S] FILE.bqd...\n");
    return 2;
}

} // namespace

int main(int argc, char** argv) {
    sampling timing;
    std::optional<std::filesystem::path> generate_into;
    std::optional<std::filesystem::path> check_frame;
    std::vector<std::string_view> shapes;
    std::vector<std::filesystem::path> files;
    row_set rows = row_set::all;
    bool pool = true;
    for (int i = 1; i < argc; ++i) {
        std::string_view const flag = argv[i];
        auto const value = [&](std::string_view prefix) -> std::optional<std::string_view> {
            if (flag.starts_with(prefix)) {
                return flag.substr(prefix.size());
            }
            return std::nullopt;
        };
        if (flag == "--list") {
            for (auto const& spec : make_shapes()) {
                std::printf("shape %s %s\n", spec.name.c_str(), spec.in_default ? "default" : "extra");
            }
            return 0;
        } else if (auto const folder = value("--generate=")) {
            generate_into = std::filesystem::path(*folder);
        } else if (auto const frame = value("--check=")) {
            check_frame = std::filesystem::path(*frame);
        } else if (auto const list = value("--shape=")) {
            shapes = split(*list);
        } else if (auto const samples = value("--samples=")) {
            timing.samples = static_cast<int>(parse_number(*samples).value_or(3));
        } else if (auto const seconds = value("--seconds=")) {
            timing.sample_seconds = parse_number(*seconds).value_or(0.1);
        } else if (auto const warmup = value("--warmup=")) {
            timing.warmup_seconds = parse_number(*warmup).value_or(0.5);
        } else if (auto const set = value("--rows=")) {
            if (*set == "all" || *set == "bqd" || *set == "bqz") {
                rows = *set == "all" ? row_set::all : *set == "bqd" ? row_set::bqd : row_set::bqz;
            } else {
                return usage();
            }
        } else if (auto const kind = value("--executor=")) {
            if (*kind != "pool" && *kind != "none") {
                return usage();
            }
            pool = *kind == "pool";
        } else if (flag.starts_with("--")) {
            return usage();
        } else {
            files.emplace_back(flag);
        }
    }
    if (generate_into) {
        return generate(*generate_into, shapes);
    }
    if (files.empty()) {
        return usage();
    }
#if BQ_FORMAT_BQZ
    if (pool) {
        bq::set_default_executor(std::make_shared<bq::thread_pool>());
    }
    if (check_frame) {
        return files.size() == 1 ? check(*check_frame, files.front()) : usage();
    }
#else
    if (check_frame || rows == row_set::bqz) {
        std::fprintf(stderr, "compress_bench: built without bqz\n");
        return 1;
    }
#endif
    for (auto const& file : files) {
        if (auto const status = measure(file, rows, timing); status != 0) {
            return status;
        }
    }
#if BQ_FORMAT_BQZ
    bq::set_default_executor(nullptr);
#endif
    return 0;
}
