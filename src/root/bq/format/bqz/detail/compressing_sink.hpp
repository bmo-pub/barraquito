#pragma once

#include <bq/format/bqz/detail/lz4.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

namespace bq::format::bqz::detail {

inline constexpr std::uint32_t stored_block_bit = 0x8000'0000u;

// The compressed size of `raw` in `out`, or 0 when the block is to be stored.
inline std::size_t compress_block(compressor& compressor, std::span<std::byte const> raw,
                                  std::byte* out, std::size_t capacity, int acceleration) noexcept {
    auto const size = compressor.compress(raw, out, capacity, acceleration);
    return size < raw.size() ? size : 0;
}

template <class Sink>
bool put_u32_to(Sink& outer, std::uint32_t value) {
    char const bytes[4] = {static_cast<char>(value), static_cast<char>(value >> 8),
                           static_cast<char>(value >> 16), static_cast<char>(value >> 24)};
    return outer.put_bytes({bytes, sizeof(bytes)});
}

// One block with its header; stored when `compressed_size` is 0.
template <class Sink>
bool put_block_to(Sink& outer, std::span<std::byte const> raw, std::byte const* compressed,
                  std::size_t compressed_size) {
    auto const data = compressed_size > 0 ? std::span(compressed, compressed_size) : raw;
    auto const header =
        static_cast<std::uint32_t>(data.size()) | (compressed_size > 0 ? 0 : stored_block_bit);
    return put_u32_to(outer, header) &&
           outer.put_bytes({reinterpret_cast<char const*>(data.data()), data.size()});
}

// The end mark, then the XXH32 of the content when `content` is set.
template <class Sink>
bool put_end_to(Sink& outer, std::optional<xxh32_state> const& content) {
    return put_u32_to(outer, 0) && (!content || put_u32_to(outer, content->digest()));
}

// A Sink for bqd's writer: fills raw blocks of the block maximum and puts each as one LZ4 Frame
// block into the outer Sink. `written` counts raw bytes, so bqd's alignment padding is that of
// the raw stream.
template <class Sink>
class compressing_sink {
public:
    compressing_sink(Sink& outer, std::size_t block_size, int acceleration, bool content_checksum)
        : outer_(outer), block_size_(block_size), acceleration_(acceleration),
          raw_(std::make_unique_for_overwrite<std::byte[]>(block_size)),
          compressed_capacity_(compress_bound(block_size)),
          compressed_(std::make_unique_for_overwrite<std::byte[]>(compressed_capacity_)),
          compressor_(std::make_unique<compressor>()) {
        if (content_checksum) {
            content_.emplace();
        }
    }

    compressing_sink(compressing_sink const&) = delete;
    compressing_sink& operator=(compressing_sink const&) = delete;

    bool put(std::uint8_t byte) {
        if (used_ == block_size_ && !put_block()) {
            return false;
        }
        raw_[used_++] = static_cast<std::byte>(byte);
        ++written_;
        return true;
    }

    bool put_bytes(std::string_view bytes) {
        while (!bytes.empty()) {
            if (used_ == block_size_ && !put_block()) {
                return false;
            }
            auto const count = std::min(bytes.size(), block_size_ - used_);
            std::memcpy(raw_.get() + used_, bytes.data(), count);
            used_ += count;
            written_ += count;
            bytes.remove_prefix(count);
        }
        return true;
    }

    std::size_t written() const noexcept { return written_; }

    // Puts the last block, the end mark and the content checksum.
    bool finish() { return (used_ == 0 || put_block()) && put_end_to(outer_, content_); }

private:
    bool put_block() {
        std::span<std::byte const> const raw(raw_.get(), used_);
        used_ = 0;
        if (content_) {
            content_->update(raw);
        }
        auto const size = compress_block(*compressor_, raw, compressed_.get(), compressed_capacity_,
                                         acceleration_);
        return put_block_to(outer_, raw, compressed_.get(), size);
    }

    Sink& outer_;
    std::size_t block_size_;
    int acceleration_;
    std::unique_ptr<std::byte[]> raw_;
    std::size_t compressed_capacity_;
    std::unique_ptr<std::byte[]> compressed_;
    std::unique_ptr<compressor> compressor_;
    std::optional<xxh32_state> content_;
    std::size_t used_ = 0;
    std::size_t written_ = 0;
};

} // namespace bq::format::bqz::detail
