#pragma once

#include <bq/format/bqd/error.hpp>
#include <bq/format/bqd/options.hpp>
#include <bq/format/detail/limits.hpp>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <span>
#include <string_view>

namespace bq::format::bqd::detail {

enum class lead : std::uint8_t {
    other,
    filler,
    zero,
    run_key,
    key,
    run_payload,
    payload,
    size,
    counted,
    marked,
    close,
};

// Spec "Lead bytes": the part each byte starts, and the width of the number after it.
struct lead_table {
    std::array<lead, 256> kind{};
    std::array<std::uint8_t, 256> width{};

    constexpr lead_table() {
        for (unsigned b = 0x20; b < 0x100; ++b) {
            kind[b] = lead::run_key;
        }
        kind[0x7F] = lead::other;
        kind[0x00] = lead::zero;
        for (unsigned b : {0x09u, 0x0Au, 0x0Du}) {
            kind[b] = lead::filler;
        }
        set(0x01, lead::key, 1);
        set(0x02, lead::key, 4);
        set(0x03, lead::key, 8);
        set('~', lead::run_payload, 0);
        set('`', lead::payload, 1);
        set(0x04, lead::payload, 4);
        set(0x05, lead::payload, 8);
        set('^', lead::counted, 1);
        set(0x06, lead::counted, 4);
        set(0x07, lead::counted, 8);
        set('{', lead::marked, 0);
        set('}', lead::close, 0);
        set(0x11, lead::size, 1);
        set(0x12, lead::size, 4);
        set(0x13, lead::size, 8);
    }

private:
    constexpr void set(unsigned byte, lead part, std::uint8_t bytes) {
        kind[byte] = part;
        width[byte] = bytes;
    }
};

inline constexpr lead_table leads{};

constexpr bool is_class(std::uint8_t byte) noexcept {
    return leads.kind[byte] == lead::run_key;
}

// The order of the parts in an Entry (spec "Implicit empty Key").
enum class step : std::uint8_t { key, payload, size, container };

constexpr step step_of(lead part) noexcept {
    switch (part) {
    case lead::run_payload:
    case lead::payload:
        return step::payload;
    case lead::size:
        return step::size;
    case lead::counted:
    case lead::marked:
        return step::container;
    default:
        return step::key;
    }
}

// Spec "Reader checks and limits": every number goes through this one byte-swap helper.
template <class Unsigned>
Unsigned load_little(std::uint8_t const* at) noexcept {
    Unsigned value;
    std::memcpy(&value, at, sizeof(value));
    if constexpr (std::endian::native == std::endian::big) {
        value = std::byteswap(value);
    }
    return value;
}

template <class Builder>
class parser {
public:
    parser(std::span<std::byte const> input, read_options const& options, Builder& builder) noexcept
        : first_(reinterpret_cast<std::uint8_t const*>(input.data())), at_(first_),
          end_(first_ + input.size()), depth_(options.max_depth), entries_(options.max_entries),
          builder_(builder) {}

    std::expected<void, read_error> parse() {
        if (!root()) {
            return std::unexpected(read_error{errc_, offset_});
        }
        return {};
    }

private:
    bool root() {
        auto const part = peek();
        if (at_ == end_) {
            return true;
        }
        if (step_of(part) == step::key) {
            return fail(read_errc::syntax);
        }
        if (!parts(part)) {
            return false;
        }
        auto const after = peek();
        if (at_ == end_) {
            return true;
        }
        return fail(after == lead::other || after == lead::close ? read_errc::syntax
                                                                 : read_errc::trailing_data);
    }

    bool parts(lead part) {
        if (step_of(part) == step::payload) {
            if (!payload(part)) {
                return false;
            }
            part = peek();
        }
        if (part == lead::size) {
            std::uint64_t ignored;
            if (!number(ignored)) {
                return false;
            }
            part = peek();
        }
        if (part == lead::counted) {
            return counted();
        }
        if (part == lead::marked) {
            return marked();
        }
        return true;
    }

    bool payload(lead part) {
        if (part == lead::run_payload) {
            auto const* const start = ++at_;
            skip_run();
            if (at_ == start) {
                return fail(at_ == end_ ? read_errc::unexpected_end : read_errc::syntax);
            }
            builder_.payload(bytes(start, at_));
            return true;
        }
        std::uint8_t const* start;
        if (!prefixed(start)) {
            return false;
        }
        builder_.payload(bytes(start, at_));
        return true;
    }

    bool counted() {
        auto const* const head = at_;
        std::uint64_t count;
        if (!number(count)) {
            return false;
        }
        if (count > remaining()) {
            return fail(read_errc::unexpected_end, end_);
        }
        if (!depth_.enter()) {
            return fail(read_errc::depth_limit, head);
        }
        builder_.open(static_cast<std::size_t>(count));
        for (; count != 0; --count) {
            auto const part = peek();
            if (at_ == end_) {
                return fail(read_errc::unexpected_end);
            }
            if (!entries_.count()) {
                return fail(read_errc::entry_limit);
            }
            if (!entry(part)) {
                return false;
            }
        }
        builder_.close();
        depth_.leave();
        return true;
    }

    bool marked() {
        auto const* const head = at_++;
        if (!depth_.enter()) {
            return fail(read_errc::depth_limit, head);
        }
        builder_.open_marked();
        for (;;) {
            auto const part = peek();
            if (at_ == end_) {
                return fail(read_errc::unexpected_end);
            }
            if (part == lead::close) {
                ++at_;
                break;
            }
            if (!entries_.count()) {
                return fail(read_errc::entry_limit);
            }
            if (!entry(part)) {
                return false;
            }
        }
        builder_.close_marked();
        depth_.leave();
        return true;
    }

    bool entry(lead part) {
        if (part == lead::run_key) {
            auto const* const start = at_;
            skip_run();
            builder_.add(text(start, at_));
            return parts(peek());
        }
        if (part == lead::key) {
            std::uint8_t const* start;
            if (!prefixed(start)) {
                return false;
            }
            builder_.add(text(start, at_));
            return parts(peek());
        }
        if (step_of(part) == step::key) {
            return fail(read_errc::syntax);
        }
        builder_.add(std::string_view());
        return parts(part);
    }

    // Skips fillers; `0x00` runs a word at a time.
    lead peek() noexcept {
        while (at_ != end_) {
            auto const part = leads.kind[*at_];
            if (part == lead::zero) {
                skip_zeros();
            } else if (part == lead::filler) {
                ++at_;
            } else {
                return part;
            }
        }
        return lead::other;
    }

    void skip_zeros() noexcept {
        while (end_ - at_ >= 8) {
            auto const word = load_little<std::uint64_t>(at_);
            if (word != 0) {
                at_ += std::countr_zero(word) / 8;
                return;
            }
            at_ += 8;
        }
        while (at_ != end_ && *at_ == 0) {
            ++at_;
        }
    }

    void skip_run() noexcept {
        while (at_ != end_ && is_class(*at_)) {
            ++at_;
        }
    }

    bool number(std::uint64_t& value) {
        auto const width = leads.width[*at_++];
        if (remaining() < width) {
            return fail(read_errc::unexpected_end, end_);
        }
        switch (width) {
        case 1:
            value = *at_;
            break;
        case 4:
            value = load_little<std::uint32_t>(at_);
            break;
        default:
            value = load_little<std::uint64_t>(at_);
            break;
        }
        at_ += width;
        return true;
    }

    bool prefixed(std::uint8_t const*& start) {
        std::uint64_t length;
        if (!number(length)) {
            return false;
        }
        if (length > remaining()) {
            return fail(read_errc::unexpected_end, end_);
        }
        start = at_;
        at_ += length;
        return true;
    }

    std::size_t remaining() const noexcept { return static_cast<std::size_t>(end_ - at_); }

    static std::span<std::byte const> bytes(std::uint8_t const* from, std::uint8_t const* to) {
        return {reinterpret_cast<std::byte const*>(from), static_cast<std::size_t>(to - from)};
    }

    static std::string_view text(std::uint8_t const* from, std::uint8_t const* to) {
        return {reinterpret_cast<char const*>(from), static_cast<std::size_t>(to - from)};
    }

    bool fail(read_errc errc) { return fail(errc, at_); }

    bool fail(read_errc errc, std::uint8_t const* at) {
        errc_ = errc;
        offset_ = static_cast<std::size_t>(at - first_);
        return false;
    }

    std::uint8_t const* first_;
    std::uint8_t const* at_;
    std::uint8_t const* end_;
    format::detail::depth_limit depth_;
    format::detail::entry_limit entries_;
    Builder& builder_;
    read_errc errc_{};
    std::size_t offset_ = 0;
};

template <class Builder>
std::expected<void, read_error> parse(std::span<std::byte const> input, read_options const& options,
                                      Builder& builder) {
    return parser<Builder>(input, options, builder).parse();
}

} // namespace bq::format::bqd::detail
