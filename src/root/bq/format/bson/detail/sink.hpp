#pragma once

#include <bq/format/bson/detail/parser.hpp>
#include <bq/format/detail/binary/endian.hpp>

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::bson::detail {

inline constexpr std::uint64_t max_size = 0x7FFF'FFFF;

class counting_sink {
public:
    bool put(std::uint8_t) noexcept {
        ++written_;
        return true;
    }

    bool put_bytes(std::string_view bytes) noexcept {
        written_ += bytes.size();
        return true;
    }

    std::size_t written() const noexcept { return written_; }

private:
    std::size_t written_ = 0;
};

enum class pass { measure, write };

// ADR 0037: the measure pass fills one size slot per document or array, in pre-order; the write
// pass writes them as the size prefixes. The measure pass fails only on a size above `max_size`,
// which the writer reports as `invalid_value` on the node; the write pass fails only when the sink
// is full.
template <class Sink, pass Pass>
class element_sink {
public:
    element_sink(Sink& sink, std::vector<std::uint32_t>& sizes) : sink_(sink), sizes_(sizes) {}

    static constexpr bool measuring = Pass == pass::measure;

    bool begin_document() {
        if constexpr (measuring) {
            open_.push_back({sizes_.size(), sink_.written()});
            sizes_.push_back(0);
            return sink_.put_bytes(std::string_view("\0\0\0\0", 4));
        } else {
            return format::detail::binary::store_little(sink_, 4, sizes_[next_++]);
        }
    }

    bool end_document() {
        if (!sink_.put(0)) {
            return false;
        }
        if constexpr (measuring) {
            auto const [slot, start] = open_.back();
            open_.pop_back();
            auto const size = sink_.written() - start;
            if (size > max_size) {
                return false;
            }
            sizes_[slot] = static_cast<std::uint32_t>(size);
        }
        return true;
    }

    // Type byte, then the key cstring: `prefix` and `key` (without 0x00).
    bool element(element_type type, std::string_view prefix, std::string_view key) {
        return sink_.put(static_cast<std::uint8_t>(type)) && sink_.put_bytes(prefix) &&
               sink_.put_bytes(key) && sink_.put(0);
    }

    bool element(element_type type, std::size_t index) {
        char digits[20];
        auto const end = std::to_chars(digits, digits + sizeof digits, index).ptr;
        return element(type, {}, std::string_view(digits, static_cast<std::size_t>(end - digits)));
    }

    bool string(std::string_view text) {
        if (text.size() + 1 > max_size) {
            return false;
        }
        return format::detail::binary::store_little(sink_, 4, text.size() + 1) &&
               sink_.put_bytes(text) && sink_.put(0);
    }

    // Binary: int32 size, the subtype byte, the bytes; subtype 2 has the inner size first.
    bool binary(std::uint8_t subtype, std::string_view bytes) {
        std::size_t const inner = subtype == old_binary_subtype ? 4 : 0;
        if (bytes.size() + inner > max_size) {
            return false;
        }
        return format::detail::binary::store_little(sink_, 4, bytes.size() + inner) &&
               sink_.put(subtype) &&
               (inner == 0 || format::detail::binary::store_little(sink_, 4, bytes.size())) &&
               sink_.put_bytes(bytes);
    }

    bool put(std::uint8_t byte) { return sink_.put(byte); }

    bool put_bytes(std::string_view bytes) { return sink_.put_bytes(bytes); }

private:
    struct open_document {
        std::size_t slot;
        std::size_t start;
    };

    Sink& sink_;
    std::vector<std::uint32_t>& sizes_;
    std::vector<open_document> open_;
    std::size_t next_ = 0;
};

} // namespace bq::format::bson::detail
