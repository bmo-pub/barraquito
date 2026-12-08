#pragma once

#include <bq/format/bqz/detail/lz4.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bq::test::bqz {

inline void put_little(std::string& out, std::uint64_t value, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
        out.push_back(static_cast<char>((value >> (8 * i)) & 0xFF));
    }
}

inline std::uint32_t xxh32(std::string_view bytes) {
    return bq::format::bqz::detail::xxh32(std::as_bytes(std::span(bytes)));
}

struct frame_flags {
    std::uint8_t bd = 0x40; // block maximum 64 KiB
    bool content_size = true;
    bool block_checksums = false;
    bool content_checksum = false;
    bool linked = false;
    std::optional<std::uint32_t> dictionary_id{};
};

// Hand-made LZ4 frames (lz4's doc/lz4_Frame_format.md) with valid header, block and content
// checksums, unless a test breaks them afterwards.
class frame_builder {
public:
    explicit frame_builder(frame_flags flags = {}) : flags_(flags) {}

    // A block stored uncompressed.
    frame_builder& stored(std::string_view raw) {
        return block(raw, raw, true);
    }

    // A compressed block: `data` is an LZ4 block that decodes to `raw`.
    frame_builder& compressed(std::string_view data, std::string_view raw) {
        return block(data, raw, false);
    }

    // `raw` in stored blocks of `sizes` bytes; the last size repeats.
    frame_builder& split(std::string_view raw, std::vector<std::size_t> const& sizes) {
        std::size_t at = 0;
        for (std::size_t n = 0; at < raw.size(); ++n) {
            auto const size = sizes[std::min(n, sizes.size() - 1)];
            stored(raw.substr(at, size));
            at += size;
        }
        return *this;
    }

    std::uint8_t flg() const {
        return static_cast<std::uint8_t>(0x40 | (flags_.linked ? 0 : 0x20) |
                                         (flags_.block_checksums ? 0x10 : 0) |
                                         (flags_.content_size ? 0x08 : 0) |
                                         (flags_.content_checksum ? 0x04 : 0) |
                                         (flags_.dictionary_id ? 0x01 : 0));
    }

    std::string header(std::optional<std::uint64_t> content_size = std::nullopt) const {
        std::string descriptor;
        descriptor.push_back(static_cast<char>(flg()));
        descriptor.push_back(static_cast<char>(flags_.bd));
        if (flags_.content_size) {
            put_little(descriptor, content_size.value_or(raw_.size()), 8);
        }
        if (flags_.dictionary_id) {
            put_little(descriptor, *flags_.dictionary_id, 4);
        }
        std::string out;
        put_little(out, 0x184D2204u, 4);
        out += descriptor;
        out.push_back(static_cast<char>((xxh32(descriptor) >> 8) & 0xFF));
        return out;
    }

    // The frame; `content_size` overrides the size written in the header.
    std::string build(std::optional<std::uint64_t> content_size = std::nullopt) const {
        auto out = header(content_size) + blocks_;
        put_little(out, 0, 4);
        if (flags_.content_checksum) {
            put_little(out, xxh32(raw_), 4);
        }
        return out;
    }

private:
    frame_builder& block(std::string_view data, std::string_view raw, bool stored) {
        put_little(blocks_, data.size() | (stored ? 0x8000'0000u : 0u), 4);
        blocks_ += data;
        if (flags_.block_checksums) {
            put_little(blocks_, xxh32(data), 4);
        }
        raw_ += raw;
        return *this;
    }

    frame_flags flags_;
    std::string blocks_;
    std::string raw_;
};

// A skippable frame with `data` (magic 0x184D2A50 + `nibble`).
inline std::string skippable(std::string_view data, unsigned nibble = 0) {
    std::string out;
    put_little(out, 0x184D2A50u + nibble, 4);
    put_little(out, data.size(), 4);
    out += data;
    return out;
}

// `raw` as one frame of stored blocks of `sizes` bytes.
inline std::string stored_frame(std::string_view raw, std::vector<std::size_t> const& sizes,
                                frame_flags flags = {}) {
    return frame_builder(flags).split(raw, sizes).build();
}

// An LZ4 block of `raw` (lz4 level 1).
inline std::string compress(std::string_view raw) {
    std::string out(bq::format::bqz::detail::compress_bound(raw.size()), '\0');
    bq::format::bqz::detail::compressor compressor;
    auto const size = compressor.compress(std::as_bytes(std::span(raw)),
                                          reinterpret_cast<std::byte*>(out.data()), out.size(), 1);
    out.resize(size);
    return out;
}

} // namespace bq::test::bqz
