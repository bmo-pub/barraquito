#include "bq_rows.hpp"

#include <bq/doc_view.hpp>
#include <bq/format/bqd.hpp>
#include <bq/format/bqz.hpp>

#include <lz4.h>

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace bq::benchmark {

namespace {

using bqz_options = read_options_of<decltype(bq::bqz)>;

bqz_options unlimited_with(std::size_t threads) {
    auto options = unlimited<bqz_options>();
    options.max_size = 0;
    options.threads = threads;
    return options;
}

// LZ4F_compressFrameBound of the bqd file: LZ4_COMPRESSBOUND per block, a size and a checksum
// field per block, and a frame header, end mark and content checksum.
std::size_t frame_bound(bq::doc const& document) {
    bytes plain;
    check(bq::bqd.write(document, sink(plain)), "write bqd");
    constexpr std::size_t block_size = write_options_of<decltype(bq::bqz)>{}.block_size;
    constexpr std::size_t block_fields = 4 + 4;
    constexpr std::size_t frame_fields = 19 + 4 + 4;
    auto const raw = plain.size();
    auto const full_blocks = raw / block_size;
    auto const rest = raw % block_size;
    return full_blocks * (LZ4_COMPRESSBOUND(block_size) + block_fields) +
           LZ4_COMPRESSBOUND(rest) + block_fields + frame_fields;
}

// Into a buffer of the worst-case size, trimmed afterwards.
bool write_into(bq::doc const& document, std::size_t capacity, std::size_t threads, bytes& out) {
    out.resize(capacity);
    auto const end = bq::bqz.write(document, std::span(out), {.threads = threads});
    if (!end) {
        return false;
    }
    out.resize(static_cast<std::size_t>(*end - std::span(out).begin()));
    return true;
}

bq::doc read(bytes const& file) {
    auto result = bq::bqz.read(std::span<std::byte const>(file), unlimited_with(1));
    check(result, "read");
    return std::move(*result);
}

void add_rows(std::string_view name, stem const& s, groups& out) {
    auto const file = std::make_shared<bytes const>(read_file(s.in.files.at(std::string(name))));
    std::span<std::byte const> const frame(*file);
    std::vector<std::size_t> thread_counts{1};
    if (s.options.threads > 1) {
        thread_counts.push_back(s.options.threads);
    }
    auto const capacity = frame_bound(*s.document);
    for (auto const n : thread_counts) {
        auto const bq = std::string(name) + ":bq";
        auto const label = "/" + std::to_string(n);
        out.load.rows.push_back({bq + label, [file, frame, n] {
                                     auto const result = bq::bqz.read(frame, unlimited_with(n));
                                     do_not_optimize(&result);
                                     return result.has_value();
                                 }});
        out.load.rows.push_back({bq + "-view" + label, [file, frame, n] {
                                     auto const result = bq::bqz.view(frame, unlimited_with(n));
                                     do_not_optimize(&result);
                                     return result.has_value();
                                 }});
        out.save.rows.push_back({bq + label, [document = s.document, capacity, n] {
                                     bytes written;
                                     bool const ok = write_into(*document, capacity, n, written);
                                     do_not_optimize(written.data());
                                     return ok;
                                 }});
    }
}

} // namespace

measured_format bqz_format() {
    return {"bqz", read, write_as<bq::bqz, bytes>, add_rows};
}

} // namespace bq::benchmark
