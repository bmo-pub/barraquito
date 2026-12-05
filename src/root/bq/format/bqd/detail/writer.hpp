#pragma once

#include <bq/format/bqd/detail/parser.hpp>
#include <bq/format/bqd/options.hpp>
#include <bq/format/detail/document.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string_view>

namespace bq::format::bqd::detail {

struct prefixed_leads {
    std::uint8_t u8;
    std::uint8_t u32;
    std::uint8_t u64;
};

inline constexpr prefixed_leads key_leads{0x01, 0x02, 0x03};
inline constexpr prefixed_leads payload_leads{'`', 0x04, 0x05};
inline constexpr prefixed_leads count_leads{'^', 0x06, 0x07};

constexpr std::size_t width_of(std::uint64_t value) noexcept {
    return value <= 0xFF ? 1 : value <= 0xFFFF'FFFF ? 4 : 8;
}

template <class Unsigned>
void store_little(std::uint8_t* at, Unsigned value) noexcept {
    if constexpr (std::endian::native == std::endian::big) {
        value = std::byteswap(value);
    }
    std::memcpy(at, &value, sizeof(value));
}

inline constexpr std::size_t max_alignment = 4096;

inline constexpr std::array<char, max_alignment> fillers{};

template <class Sink>
class writer {
public:
    writer(Sink& sink, write_options const& options) noexcept : sink_(sink), options_(options) {}

    template <format::detail::source_document Tree>
    bool root(Tree const& tree) {
        auto const payload = format::detail::payload_text(tree.payload());
        return (payload.empty() || payload_part(payload)) && children(tree, step::key).has_value();
    }

private:
    // Returns the step of the last part of the last finished Entry: `last` if there are no
    // Children, else that of the deepest last Descendant; empty if the Sink is full.
    template <class Tree>
    std::optional<step> children(Tree const& tree, step last) {
        auto const& entries = tree.children();
        if (entries.size() == 0) {
            return last;
        }
        if (!number(count_leads, entries.size())) {
            return std::nullopt;
        }
        bool first = true;
        for (auto const& [key, child] : entries) {
            auto const finished = entry(key, child, first, last);
            if (!finished) {
                return std::nullopt;
            }
            last = *finished;
            first = false;
        }
        return last;
    }

    template <class Tree>
    std::optional<step> entry(std::string_view key, Tree const& tree, bool first, step previous) {
        auto const payload = format::detail::payload_text(tree.payload());
        step const first_step = !payload.empty()              ? step::payload
                                : tree.children().size() != 0 ? step::container
                                                              : step::key;
        bool const implicit =
            key.empty() && first_step != step::key && (first || previous >= first_step);
        if (!implicit && !key_part(key)) {
            return std::nullopt;
        }
        if (!payload.empty() && !payload_part(payload)) {
            return std::nullopt;
        }
        return children(tree, payload.empty() ? step::key : step::payload);
    }

    bool key_part(std::string_view key) {
        if (is_run(key)) {
            return (!last_is_class_ || sink_.put(0x00)) && emit(key);
        }
        return number(key_leads, key.size()) && emit(key);
    }

    bool payload_part(std::string_view payload) {
        if (is_run(payload)) {
            return sink_.put('~') && emit(payload);
        }
        return pad_before(payload.size()) && number(payload_leads, payload.size()) && emit(payload);
    }

    bool emit(std::string_view bytes) {
        if (!bytes.empty()) {
            last_is_class_ = is_class(static_cast<std::uint8_t>(bytes.back()));
        }
        return sink_.put_bytes(bytes);
    }

    bool pad_before(std::size_t size) {
        std::size_t const alignment = std::min(options_.max_alignment, std::bit_floor(size));
        std::size_t const start = sink_.written() + 1 + width_of(size);
        std::size_t const padding = (alignment - start % alignment) % alignment;
        return padding == 0 || emit(std::string_view(fillers.data(), padding));
    }

    bool is_run(std::string_view bytes) const noexcept {
        return !bytes.empty() && bytes.size() <= options_.max_run &&
               std::ranges::all_of(bytes,
                                   [](char c) { return is_class(static_cast<std::uint8_t>(c)); });
    }

    bool number(prefixed_leads const& width_leads, std::uint64_t value) {
        std::uint8_t bytes[9];
        std::size_t const width = width_of(value);
        switch (width) {
        case 1:
            bytes[0] = width_leads.u8;
            bytes[1] = static_cast<std::uint8_t>(value);
            break;
        case 4:
            bytes[0] = width_leads.u32;
            store_little(bytes + 1, static_cast<std::uint32_t>(value));
            break;
        default:
            bytes[0] = width_leads.u64;
            store_little(bytes + 1, value);
            break;
        }
        return emit(std::string_view(reinterpret_cast<char const*>(bytes), 1 + width));
    }

    Sink& sink_;
    write_options const& options_;
    bool last_is_class_ = false;
};

} // namespace bq::format::bqd::detail
