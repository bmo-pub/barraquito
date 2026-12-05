#include <bq/doc.hpp>
#include <bq/doc_view.hpp>
#include <bq/format.hpp>
#include <bq/format/bqd.hpp>
#include <bq/format/bson.hpp>
#include <bq/format/cbor.hpp>
#include <bq/format/json.hpp>
#include <bq/format/msgpack.hpp>
#include <bq/format/ubjson.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <expected>
#include <functional>
#include <iterator>
#include <memory>
#include <memory_resource>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

#if BQ_BENCH_FLEXBUFFERS
#include <flatbuffers/flexbuffers.h>
#endif
#if BQ_BENCH_ZPP_BITS
#include <zpp_bits.h>
#endif

namespace {

using bytes = std::vector<std::byte>;
using payload = bq::doc::payload_type;

struct sampling {
    int samples = 3;
    double sample_seconds = 0.1;
    double warmup_seconds = 0.5;
    bool trace = false;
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

// Median seconds per call over `samples` runs of at least `sample_seconds` each, after running
// for `warmup_seconds` untimed.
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
        if (timing.trace) {
            std::fprintf(stderr, "sample %d %zu %.0f\n", sample, runs, times.back() * 1e9);
        }
    }
    std::ranges::sort(times);
    return times[times.size() / 2];
}

std::uint64_t next_random(std::uint64_t& state) {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

payload random_payload(std::size_t size, std::uint64_t seed) {
    payload result(size);
    std::uint64_t state = seed * 0x9E3779B97F4A7C15u + 1;
    auto* const data = result.data();
    for (std::size_t i = 0; i < size; i += 8) {
        auto const word = next_random(state);
        std::memcpy(data + i, &word, std::min<std::size_t>(8, size - i));
    }
    return result;
}

payload text_payload(std::string_view text) {
    return payload(std::from_range, std::as_bytes(std::span(text)));
}

struct shape {
    std::string name;
    std::string family;
    bq::doc doc;
    std::vector<std::span<std::byte const>> payloads;
    std::size_t entries = 0;
    std::size_t payload_bytes = 0;
};

void survey(bq::doc const& node, shape& into) {
    if (auto const& bytes = node.payload(); bytes.size() != 0) {
        into.payloads.emplace_back(bytes.data(), bytes.size());
        into.payload_bytes += bytes.size();
    }
    for (auto const& [key, child] : node.children()) {
        ++into.entries;
        survey(child, into);
    }
}

shape make_shape(std::string name, std::string family, bq::doc doc) {
    shape result{std::move(name), std::move(family), std::move(doc), {}, 0, 0};
    survey(result.doc, result);
    return result;
}

bq::doc blobs(std::size_t count, std::size_t size) {
    bq::doc root;
    for (std::size_t i = 0; i < count; ++i) {
        root.children().emplace_back("blob" + std::to_string(i), random_payload(size, i));
    }
    return root;
}

bq::doc tiny() {
    bq::doc root;
    root.children().emplace_back("id", text_payload("42"));
    return root;
}

bq::doc small() {
    bq::doc root;
    root.children().emplace_back("name", text_payload("barraquito"));
    root.children().emplace_back("version", text_payload("1.4.2"));
    auto& server = root.children().emplace_back("server", payload()).second;
    server.children().emplace_back("host", text_payload("localhost"));
    server.children().emplace_back("port", text_payload("8080"));
    root.children().emplace_back("tag", text_payload("fast"));
    root.children().emplace_back("tag", text_payload("small"));
    return root;
}

bq::doc wide(std::size_t count) {
    bq::doc root;
    for (std::size_t i = 0; i < count; ++i) {
        root.children().emplace_back("", text_payload(std::to_string(i * 7919 % 100000)));
    }
    return root;
}

bq::doc records(std::size_t count) {
    static constexpr std::array<std::string_view, 8> fields = {"id",   "name",  "email",  "age",
                                                               "city", "score", "active", "joined"};
    bq::doc root;
    for (std::size_t i = 0; i < count; ++i) {
        auto& record = root.children().emplace_back("", payload()).second;
        for (std::size_t f = 0; f < fields.size(); ++f) {
            record.children().emplace_back(std::string(fields[f]),
                                           text_payload(std::to_string(i * 31 + f)));
        }
    }
    return root;
}

void fill_tree(bq::doc& node, std::size_t fanout, std::size_t depth, std::size_t& counter) {
    for (std::size_t i = 0; i < fanout; ++i) {
        std::string key(1, static_cast<char>('a' + i));
        if (depth == 1) {
            node.children().emplace_back(std::move(key), text_payload(std::to_string(counter++)));
        } else {
            auto& child = node.children().emplace_back(std::move(key), payload()).second;
            fill_tree(child, fanout, depth - 1, counter);
        }
    }
}

bq::doc tree_of(std::size_t fanout, std::size_t depth) {
    bq::doc root;
    std::size_t counter = 0;
    fill_tree(root, fanout, depth, counter);
    return root;
}

bq::doc chain(std::size_t depth) {
    bq::doc root;
    bq::doc* node = &root;
    for (std::size_t level = 0; level < depth; ++level) {
        node->children().emplace_back("next", text_payload(std::to_string(level)));
        node = &node->children().back().second;
    }
    return root;
}

constexpr std::size_t KiB = 1024;
constexpr std::size_t MiB = 1024 * KiB;

// A shape outside the default set runs only when named in `--shape` (or with `--shape=all`).
struct shape_spec {
    std::string_view name;
    std::string_view family;
    bool in_default;
    std::function<bq::doc()> build;
};

std::vector<shape_spec> make_shapes() {
    return {
        {"blob-1KiB", "large", true, [] { return blobs(1, 1 * KiB); }},
        {"blob-64KiB", "large", true, [] { return blobs(1, 64 * KiB); }},
        {"blob-1MiB", "large", false, [] { return blobs(1, 1 * MiB); }},
        {"blob-16MiB", "large", true, [] { return blobs(1, 16 * MiB); }},
        {"blob-64MiB", "large", false, [] { return blobs(1, 64 * MiB); }},
        {"blobs-8x1MiB", "large", true, [] { return blobs(8, 1 * MiB); }},
        {"tiny", "small", true, tiny},
        {"small", "small", true, small},
        {"wide-64Ki", "many", true, [] { return wide(64 * 1024); }},
        {"records-16Ki", "many", true, [] { return records(16 * 1024); }},
        {"tree-8^6", "many", true, [] { return tree_of(8, 6); }},
        {"chain-60", "many", true, [] { return chain(60); }},
    };
}

// One row of the report. `save` writes the shape's Document into memory it owns and frees,
// keeping a copy of the output in `kept` when that is not null. `load` reads the output back
// and destroys the result; `round_trip` reads it into a Document for the equality check, or is
// empty for rows that do not produce a `bq::doc`. A row with `times_save` false shares its save
// with the row before it and reports only its load. Add bqd and the prototypes as rows here.
struct row {
    std::string_view name;
    std::function<bool(shape const&, bytes* kept)> save;
    std::function<bool(std::span<std::byte const>)> load;
    std::function<std::optional<bq::doc>(std::span<std::byte const>)> round_trip;
    bool times_save = true;
};

template <class Format>
auto unlimited() {
    typename Format::read_options options;
    options.max_depth = 0;
    options.max_entries = 0;
    return options;
}

template <auto const& format>
row binary_row() {
    using format_type = std::remove_cvref_t<decltype(format)>;
    auto read = [](std::span<std::byte const> input) -> std::optional<bq::doc> {
        auto result = format.read(input, unlimited<format_type>());
        return result ? std::optional<bq::doc>(std::move(*result)) : std::nullopt;
    };
    return {
        format_type::name,
        [](shape const& shape, bytes* kept) {
            bytes out;
            auto const end =
                format.write(shape.doc, std::ranges::subrange(std::back_inserter(out),
                                                              std::unreachable_sentinel));
            if (kept != nullptr) {
                *kept = out;
            }
            return end.has_value() && !out.empty();
        },
        [](std::span<std::byte const> input) {
            return format.read(input, unlimited<format_type>()).has_value();
        },
        read,
    };
}

std::string_view as_text(std::span<std::byte const> input) {
    return {reinterpret_cast<char const*>(input.data()), input.size()};
}

row json_row() {
    using format_type = std::remove_cvref_t<decltype(bq::json)>;
    return {
        "json",
        [](shape const& shape, bytes* kept) {
            std::string out;
            auto const end =
                bq::json.write(shape.doc, std::ranges::subrange(std::back_inserter(out),
                                                                std::unreachable_sentinel));
            if (kept != nullptr) {
                auto const view = std::as_bytes(std::span(out));
                kept->assign(view.begin(), view.end());
            }
            return end.has_value() && !out.empty();
        },
        [](std::span<std::byte const> input) {
            return bq::json.read(as_text(input), unlimited<format_type>()).has_value();
        },
        [](std::span<std::byte const> input) -> std::optional<bq::doc> {
            auto result = bq::json.read(as_text(input), unlimited<format_type>());
            return result ? std::optional<bq::doc>(std::move(*result)) : std::nullopt;
        },
    };
}

bq::doc to_doc(bq::pmr::doc const& tree) {
    bq::doc result;
    result.payload().assign_range(std::span(tree.payload().data(), tree.payload().size()));
    for (auto const& [key, child] : tree.children()) {
        result.children().emplace_back(std::string_view(key)).second = to_doc(child);
    }
    return result;
}

bq::pmr::doc const* document(bq::pmr::doc const& result) {
    return &result;
}

template <class Error>
bq::pmr::doc const* document(std::expected<bq::pmr::doc, Error> const& result) {
    return result ? &*result : nullptr;
}

// `read(input, resource)` gets the default resource, or a new monotonic arena per load that
// outlives the Document. The rows share the save of `saved_by` and report only the load.
template <bool Arena, class Read>
row pmr_row(std::string_view name, row const& saved_by, Read read) {
    auto with_resource = [read](std::span<std::byte const> input, auto use) {
        try {
            if constexpr (Arena) {
                std::pmr::monotonic_buffer_resource arena;
                return use(document(read(input, &arena)));
            } else {
                return use(document(read(input, std::pmr::get_default_resource())));
            }
        } catch (bq::format::exception const&) {
            return use(nullptr);
        }
    };
    return {
        name,
        saved_by.save,
        [with_resource](std::span<std::byte const> input) {
            return with_resource(input,
                                 [](bq::pmr::doc const* loaded) { return loaded != nullptr; });
        },
        [with_resource](std::span<std::byte const> input) {
            return with_resource(input, [](bq::pmr::doc const* loaded) {
                return loaded ? std::optional<bq::doc>(to_doc(*loaded)) : std::nullopt;
            });
        },
        false,
    };
}

bq::doc unlimited_settings(std::string_view format) {
    return bq::make_doc({{format, {{"max_depth", "0"}, {"max_entries", "0"}}}});
}

// `pmr-new`, `pmr-mono` and `mux-pmr-mono` (the pmr Document spec): `bq::pmr::doc` loads after
// the row that saves with the same Format.
void add_pmr_rows(std::vector<row>& rows, bq::format::format_id format, auto read) {
    static std::deque<std::string> names;
    auto const name = [format](std::string_view suffix) -> std::string_view {
        return names.emplace_back(std::string(format.name) + std::string(suffix));
    };
    auto const saved_by = rows.back();
    auto mux_read = [format,
                     settings = std::make_shared<bq::doc const>(unlimited_settings(format.name))](
                        std::span<std::byte const> input, std::pmr::memory_resource* resource) {
        return bq::pmr::mux.read(input, format, {}, *settings, resource);
    };
    rows.push_back(pmr_row<false>(name("-pmr-new"), saved_by, read));
    rows.push_back(pmr_row<true>(name("-pmr-mono"), saved_by, read));
    rows.push_back(pmr_row<true>(name("-mux-pmr-mono"), saved_by, mux_read));
}

// The floor: the shape's Payload bytes copied with no structure into new owned memory.
row memcpy_row() {
    return {
        "memcpy",
        [](shape const& shape, bytes* kept) {
            auto out = std::make_unique_for_overwrite<std::byte[]>(shape.payload_bytes);
            std::size_t offset = 0;
            for (auto const part : shape.payloads) {
                std::memcpy(out.get() + offset, part.data(), part.size());
                offset += part.size();
            }
            escape(out.get());
            if (kept != nullptr) {
                kept->assign(out.get(), out.get() + offset);
            }
            return true;
        },
        [](std::span<std::byte const> input) {
            auto out = std::make_unique_for_overwrite<std::byte[]>(input.size());
            std::memcpy(out.get(), input.data(), input.size());
            escape(out.get());
            return true;
        },
        {},
    };
}

std::span<std::byte const> key_bytes(std::string const& key) {
    return std::as_bytes(std::span(key));
}

std::string_view as_key(std::span<std::byte const> bytes) {
    return {reinterpret_cast<char const*>(bytes.data()), bytes.size()};
}

// External baselines (benchmark-only dependencies, doc/bench.md). Each library stores a node as
// (Key bytes, Payload bytes, children). Save walks the shape's `bq::doc`; the owned load builds a
// `bq::doc`, so it is compared with the library Formats on the same target. The view load reads
// in place and touches every Key and Payload size. Every load checks bounds (untrusted input).

#if BQ_BENCH_ZPP_BITS
// zpp_bits layout: Key and Payload as 32-bit size + bytes, then a 32-bit child count.
struct zpp_view {
    std::span<std::byte const> key;
    std::span<std::byte const> payload;
    std::vector<zpp_view> children;

    constexpr static auto serialize(auto& archive, auto& self) {
        return archive(self.key, self.payload, self.children);
    }
};

using zpp_out = zpp::bits::out<bytes, zpp::bits::options::no_fit_size>;

bool zpp_write(zpp_out& out, std::string const& key, bq::doc const& node) {
    auto const& payload = node.payload();
    std::span<std::byte const> const payload_bytes(payload.data(), payload.size());
    if (zpp::bits::failure(out(key_bytes(key), payload_bytes,
                               static_cast<std::uint32_t>(node.children().size())))) {
        return false;
    }
    for (auto const& [child_key, child] : node.children()) {
        if (!zpp_write(out, child_key, child)) {
            return false;
        }
    }
    return true;
}

bool zpp_read(zpp::bits::in<std::span<std::byte const>>& in, bq::doc& node) {
    std::span<std::byte const> payload_bytes;
    std::uint32_t count = 0;
    if (zpp::bits::failure(in(payload_bytes, count))) {
        return false;
    }
    node.payload().assign_range(payload_bytes);
    node.children().reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        std::span<std::byte const> key;
        if (zpp::bits::failure(in(key))) {
            return false;
        }
        if (!zpp_read(in, node.children().emplace_back(as_key(key)).second)) {
            return false;
        }
    }
    return true;
}

std::optional<bq::doc> zpp_load(std::span<std::byte const> input) {
    zpp::bits::in in(input);
    std::span<std::byte const> root_key;
    bq::doc root;
    if (zpp::bits::failure(in(root_key)) || !zpp_read(in, root)) {
        return std::nullopt;
    }
    return root;
}

std::size_t zpp_touch(zpp_view const& node) {
    std::size_t sum = node.key.size() + node.payload.size();
    for (auto const& child : node.children) {
        sum += zpp_touch(child);
    }
    return sum;
}

bq::doc zpp_to_doc(zpp_view const& node) {
    bq::doc result;
    result.payload().assign_range(node.payload);
    for (auto const& child : node.children) {
        result.children().emplace_back(as_key(child.key)).second = zpp_to_doc(child);
    }
    return result;
}

std::optional<zpp_view> zpp_view_load(std::span<std::byte const> input) {
    zpp_view view;
    zpp::bits::in in(input);
    if (zpp::bits::failure(in(view))) {
        return std::nullopt;
    }
    return view;
}

bool zpp_save(shape const& shape, bytes* kept) {
    bytes out;
    // By default each call shrinks `out` to fit, which makes a save of many Entries quadratic.
    zpp_out archive(out, zpp::bits::options::no_fit_size{});
    if (!zpp_write(archive, {}, shape.doc)) {
        return false;
    }
    out.resize(archive.position());
    escape(out.data());
    if (kept != nullptr) {
        *kept = out;
    }
    return true;
}

void add_zpp_bits_rows(std::vector<row>& rows) {
    rows.push_back({"zpp_bits", zpp_save,
                    [](std::span<std::byte const> input) { return zpp_load(input).has_value(); },
                    zpp_load});
    rows.push_back({
        "zpp_bits-view",
        zpp_save,
        [](std::span<std::byte const> input) {
            auto const view = zpp_view_load(input);
            if (!view) {
                return false;
            }
            auto const touched = zpp_touch(*view);
            escape(&touched);
            return true;
        },
        [](std::span<std::byte const> input) -> std::optional<bq::doc> {
            auto const view = zpp_view_load(input);
            return view ? std::optional<bq::doc>(zpp_to_doc(*view)) : std::nullopt;
        },
        false,
    });
}
#endif

#if BQ_BENCH_FLEXBUFFERS
// FlexBuffers layout: each node is an untyped vector [Key blob, Payload blob, children vector].
void flex_write(flexbuffers::Builder& builder, std::string const& key, bq::doc const& node) {
    builder.Vector([&] {
        builder.Blob(key.data(), key.size());
        builder.Blob(node.payload().data(), node.payload().size());
        builder.Vector([&] {
            for (auto const& [child_key, child] : node.children()) {
                flex_write(builder, child_key, child);
            }
        });
    });
}

std::span<std::byte const> flex_bytes(flexbuffers::Blob blob) {
    return {reinterpret_cast<std::byte const*>(blob.data()), blob.size()};
}

void flex_read(flexbuffers::Vector const& fields, bq::doc& node) {
    node.payload().assign_range(flex_bytes(fields[1].AsBlob()));
    auto const children = fields[2].AsVector();
    node.children().reserve(children.size());
    for (std::size_t i = 0; i < children.size(); ++i) {
        auto const child = children[i].AsVector();
        flex_read(child,
                  node.children().emplace_back(as_key(flex_bytes(child[0].AsBlob()))).second);
    }
}

std::size_t flex_touch(flexbuffers::Vector const& fields) {
    std::size_t sum = fields[0].AsBlob().size() + fields[1].AsBlob().size();
    auto const children = fields[2].AsVector();
    for (std::size_t i = 0; i < children.size(); ++i) {
        sum += flex_touch(children[i].AsVector());
    }
    return sum;
}

// Two vector levels per node; the default limit of 64 rejects `chain-60`.
constexpr std::size_t flex_max_depth = 1024;

bool flex_verify(std::span<std::byte const> input) {
    flexbuffers::Verifier verifier(reinterpret_cast<std::uint8_t const*>(input.data()),
                                   input.size(), nullptr, true, flex_max_depth);
    return verifier.VerifyBuffer();
}

flexbuffers::Vector flex_root(std::span<std::byte const> input) {
    return flexbuffers::GetRoot(reinterpret_cast<std::uint8_t const*>(input.data()), input.size())
        .AsVector();
}

std::optional<bq::doc> flex_load(std::span<std::byte const> input) {
    if (!flex_verify(input)) {
        return std::nullopt;
    }
    bq::doc root;
    flex_read(flex_root(input), root);
    return root;
}

bool flex_save(shape const& shape, bytes* kept) {
    flexbuffers::Builder builder;
    flex_write(builder, {}, shape.doc);
    builder.Finish();
    auto const& out = builder.GetBuffer();
    escape(out.data());
    if (kept != nullptr) {
        auto const view = std::as_bytes(std::span(out));
        kept->assign(view.begin(), view.end());
    }
    return true;
}

bool flex_touch_load(std::span<std::byte const> input, bool verify) {
    if (verify && !flex_verify(input)) {
        return false;
    }
    auto const touched = flex_touch(flex_root(input));
    escape(&touched);
    return true;
}

void add_flexbuffers_rows(std::vector<row>& rows) {
    rows.push_back({"flexbuf", flex_save,
                    [](std::span<std::byte const> input) { return flex_load(input).has_value(); },
                    flex_load});
    rows.push_back({"flexbuf-view", flex_save,
                    [](std::span<std::byte const> input) { return flex_touch_load(input, true); },
                    flex_load, false});
    // Trusted input: no Verifier pass, so a malformed buffer is undefined behaviour.
    rows.push_back({"flexbuf-trust", flex_save,
                    [](std::span<std::byte const> input) { return flex_touch_load(input, false); },
                    flex_load, false});
}
#endif

using bqd_type = std::remove_cvref_t<decltype(bq::bqd)>;

std::optional<bq::doc_view> bqd_view(std::span<std::byte const> input) {
    auto view = bq::bqd.view(input, unlimited<bqd_type>());
    return view ? std::optional<bq::doc_view>(std::move(*view)) : std::nullopt;
}

// Document View rows (spec "Document View" 10): `bqd-view` builds a view over the borrowed save
// output; `bqd-view-doc` builds it, then converts it into a `bq::doc`.
void add_view_rows(std::vector<row>& rows, row const& saved_by) {
    auto const round_trip = [](std::span<std::byte const> input) -> std::optional<bq::doc> {
        auto const view = bqd_view(input);
        return view ? std::optional<bq::doc>(bq::doc(*view)) : std::nullopt;
    };
    rows.push_back({
        "bqd-view",
        saved_by.save,
        [](std::span<std::byte const> input) {
            auto const view = bqd_view(input);
            escape(&view);
            return view.has_value();
        },
        round_trip,
        false,
    });
    rows.push_back({
        "bqd-view-doc",
        saved_by.save,
        [](std::span<std::byte const> input) {
            auto const view = bqd_view(input);
            if (!view) {
                return false;
            }
            bq::doc const converted(*view);
            escape(&converted);
            return true;
        },
        round_trip,
        false,
    });
}

std::vector<row> make_rows() {
    std::vector<row> rows;
    rows.push_back(memcpy_row());
    rows.push_back(binary_row<bq::bqd>());
    auto const bqd_saved_by = rows.back();
    add_pmr_rows(rows, bq::format::id::bqd,
                 [](std::span<std::byte const> input, std::pmr::memory_resource* resource) {
                     return bq::bqd.read<bq::pmr::doc>(input, unlimited<bqd_type>(),
                                                       std::pmr::polymorphic_allocator<>(resource));
                 });
    add_view_rows(rows, bqd_saved_by);
    rows.push_back(json_row());
    add_pmr_rows(rows, bq::format::id::json,
                 [](std::span<std::byte const> input, std::pmr::memory_resource* resource) {
                     return bq::json.read<bq::pmr::doc>(
                         as_text(input), unlimited<std::remove_cvref_t<decltype(bq::json)>>(),
                         std::pmr::polymorphic_allocator<>(resource));
                 });
    rows.push_back(binary_row<bq::cbor>());
    add_pmr_rows(rows, bq::format::id::cbor,
                 [](std::span<std::byte const> input, std::pmr::memory_resource* resource) {
                     return bq::cbor.read<bq::pmr::doc>(
                         input, unlimited<std::remove_cvref_t<decltype(bq::cbor)>>(),
                         std::pmr::polymorphic_allocator<>(resource));
                 });
    rows.push_back(binary_row<bq::msgpack>());
    rows.push_back(binary_row<bq::ubjson>());
    rows.push_back(binary_row<bq::bson>());
#if BQ_BENCH_ZPP_BITS
    add_zpp_bits_rows(rows);
#endif
#if BQ_BENCH_FLEXBUFFERS
    add_flexbuffers_rows(rows);
#endif
    return rows;
}

struct arguments {
    sampling timing;
    std::vector<std::string_view> shapes;
    std::vector<std::string_view> rows;
    bool floor = true;
    bool list = false;
};

std::vector<std::string_view> split(std::string_view list) {
    std::vector<std::string_view> parts;
    for (auto const part : std::views::split(list, ',')) {
        parts.emplace_back(part.begin(), part.end());
    }
    return parts;
}

std::optional<double> parse_number(std::string_view text) {
    try {
        std::size_t used = 0;
        double const value = std::stod(std::string(text), &used);
        if (used == text.size() && value > 0) {
            return value;
        }
    } catch (...) {
    }
    return std::nullopt;
}

std::optional<arguments> parse_arguments(int argc, char** argv) {
    arguments parsed;
    for (int i = 1; i < argc; ++i) {
        std::string_view const flag = argv[i];
        bool valid = true;
        if (flag == "--quick") {
            parsed.timing.samples = 3;
            parsed.timing.sample_seconds = 0.05;
            parsed.timing.warmup_seconds = 0;
        } else if (flag.starts_with("--samples=")) {
            auto const value = parse_number(flag.substr(10));
            valid = value && *value == static_cast<int>(*value);
            parsed.timing.samples = valid ? static_cast<int>(*value) : 0;
        } else if (flag.starts_with("--seconds=")) {
            auto const value = parse_number(flag.substr(10));
            valid = value.has_value();
            parsed.timing.sample_seconds = value.value_or(0);
        } else if (flag.starts_with("--shape=")) {
            parsed.shapes = split(flag.substr(8));
        } else if (flag.starts_with("--format=")) {
            parsed.rows = split(flag.substr(9));
        } else if (flag.starts_with("--warmup=")) {
            auto const value = parse_number(flag.substr(9));
            valid = value.has_value() || flag.substr(9) == "0";
            parsed.timing.warmup_seconds = value.value_or(0);
        } else if (flag == "--trace") {
            parsed.timing.trace = true;
        } else if (flag == "--no-floor") {
            parsed.floor = false;
        } else if (flag == "--list") {
            parsed.list = true;
        } else {
            valid = false;
        }
        if (!valid) {
            std::fprintf(
                stderr,
                "usage: bqd_bench [--quick] [--samples=N] [--seconds=S] [--warmup=S] [--trace] "
                "[--shape=name|family|all,...] [--format=name,...] [--no-floor] [--list]\n");
            return std::nullopt;
        }
    }
    return parsed;
}

bool chosen(std::vector<std::string_view> const& filter, std::string_view name) {
    return filter.empty() || std::ranges::contains(filter, name);
}

bool chosen(std::vector<std::string_view> const& filter, shape_spec const& spec) {
    if (std::ranges::contains(filter, spec.name) || std::ranges::contains(filter, "all")) {
        return true;
    }
    return spec.in_default && (filter.empty() || std::ranges::contains(filter, spec.family));
}

void report(shape const& shape, std::string_view format, std::string_view op, std::size_t size,
            std::optional<double> seconds, std::optional<double> floor, std::string_view note) {
    std::printf("%-13s %-6s %-17s %-4s %10zu", shape.name.c_str(), shape.family.c_str(),
                std::string(format).c_str(), std::string(op).c_str(), size);
    if (!seconds) {
        std::printf("  %14s  %s\n", "failed", std::string(note).c_str());
        std::fflush(stdout);
        return;
    }
    double const ns = *seconds * 1e9;
    double const per_entry = shape.entries == 0 ? 0 : ns / static_cast<double>(shape.entries);
    double const gib_per_second =
        static_cast<double>(shape.payload_bytes) / *seconds / (1024.0 * 1024.0 * 1024.0);
    std::printf("  %14.0f %10.2f %9.2f", ns, per_entry, gib_per_second);
    if (floor) {
        std::printf(" %9.1f", *seconds / *floor);
    } else {
        std::printf(" %9s", "-");
    }
    std::printf("  %s\n", std::string(note).c_str());
    std::fflush(stdout);
}

} // namespace

int main(int argc, char** argv) {
    auto const parsed = parse_arguments(argc, argv);
    if (!parsed) {
        return 2;
    }
    auto const rows = make_rows();
    auto const& floor_row = rows.front();

    if (parsed->list) {
        for (auto const& spec : make_shapes()) {
            std::printf("shape %s %s %s\n", std::string(spec.name).c_str(),
                        std::string(spec.family).c_str(), spec.in_default ? "default" : "extra");
        }
        for (auto const& row : rows) {
            std::printf("row %s\n", std::string(row.name).c_str());
        }
        return 0;
    }

    std::printf("%-13s %-6s %-17s %-4s %10s  %14s %10s %9s %9s\n", "shape", "family", "format",
                "op", "bytes", "ns/doc", "ns/entry", "GiB/s", "x memcpy");
    std::fflush(stdout);
    for (auto const& spec : make_shapes()) {
        if (!chosen(parsed->shapes, spec)) {
            continue;
        }
        auto const shape =
            make_shape(std::string(spec.name), std::string(spec.family), spec.build());
        std::printf("# %s: %zu Entries, %zu Payload bytes\n", shape.name.c_str(), shape.entries,
                    shape.payload_bytes);
        bool const time_floor = parsed->floor || chosen(parsed->rows, floor_row.name);
        bytes floor_bytes;
        floor_row.save(shape, &floor_bytes);
        std::optional<double> floor_save;
        std::optional<double> floor_load;
        if (time_floor) {
            floor_save =
                seconds_per_call(parsed->timing, [&] { return floor_row.save(shape, nullptr); });
            floor_load =
                seconds_per_call(parsed->timing, [&] { return floor_row.load(floor_bytes); });
        }

        for (auto const& row : rows) {
            if (!chosen(parsed->rows, row.name)) {
                continue;
            }
            if (&row == &floor_row) {
                report(shape, row.name, "save", floor_bytes.size(), floor_save, floor_save, "");
                report(shape, row.name, "load", floor_bytes.size(), floor_load, floor_load, "");
                continue;
            }
            bytes encoded;
            if (!row.save(shape, &encoded)) {
                report(shape, row.name, "save", 0, std::nullopt, floor_save, "cannot write");
                continue;
            }
            auto const loaded = row.round_trip(encoded);
            std::string_view const note =
                !loaded ? "cannot read" : (*loaded == shape.doc ? "" : "round trip differs");
            if (row.times_save) {
                report(shape, row.name, "save", encoded.size(),
                       seconds_per_call(parsed->timing, [&] { return row.save(shape, nullptr); }),
                       floor_save, note);
            }
            report(shape, row.name, "load", encoded.size(),
                   seconds_per_call(parsed->timing, [&] { return row.load(encoded); }), floor_load,
                   note);
        }
    }
}
