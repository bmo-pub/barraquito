#pragma once

#include <bq/format/bqd/error.hpp>
#include <bq/format/bqd/options.hpp>
#include <bq/format/detail/limits.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <span>
#include <string_view>
#include <type_traits>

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

// Spec "Parser input policy": the parser reads the window `[at, end)`. `refill` makes `need`
// bytes from `at` on contiguous; when the input ends first it returns false with every byte left
// in the window.
template <class Input>
concept parser_input = requires(Input& input, std::uint8_t const*& at, std::uint8_t const*& end,
                                std::uint8_t const* position, std::size_t need) {
    { input.refill(at, end, need) } -> std::same_as<bool>;
    { input.remaining(position, end) } -> std::same_as<std::size_t>;
    { input.offset(position) } -> std::same_as<std::size_t>;
};

// A long Payload: `payload_fill` copies `length` bytes from `at` on into `to`, across refills.
template <class Input>
concept payload_filling_input =
    requires(Input& input, std::byte* to, std::uint8_t const*& at, std::uint8_t const*& end) {
        { input.payload_fill(to, std::size_t{}, at, end) } -> std::same_as<bool>;
    };

// A stateful input policy gives its first window.
template <class Input>
concept windowed_input = parser_input<Input> && requires(Input& input) {
    { input.first() } -> std::same_as<std::uint8_t const*>;
    { input.last() } -> std::same_as<std::uint8_t const*>;
};

// The whole input is the window. The parser holds it by value: one pointer, for offsets.
class span_input {
public:
    explicit span_input(std::uint8_t const* first) noexcept : first_(first) {}

    static constexpr bool refill(std::uint8_t const*&, std::uint8_t const*&, std::size_t) noexcept {
        return false;
    }

    static constexpr std::size_t remaining(std::uint8_t const* at,
                                           std::uint8_t const* end) noexcept {
        return static_cast<std::size_t>(end - at);
    }

    std::size_t offset(std::uint8_t const* at) const noexcept {
        return static_cast<std::size_t>(at - first_);
    }

private:
    std::uint8_t const* first_;
};

// `Input` is a policy held by value (`span_input`) or a reference to a stateful one.
template <class Builder, class Input = span_input>
    requires parser_input<std::remove_reference_t<Input>>
class parser {
public:
    parser(Input input, std::uint8_t const* first, std::uint8_t const* last,
           read_options const& options, Builder& builder) noexcept
        : input_(input), at_(first), end_(last), depth_(options.max_depth),
          entries_(options.max_entries), builder_(builder) {}

    std::expected<void, read_error> parse() {
        if (!root()) {
            return std::unexpected(read_error{errc_, offset_});
        }
        return {};
    }

private:
    // The span policy never refills: its paths compile to the plain loops.
    static constexpr bool refills = !std::is_same_v<Input, span_input>;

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
            ++at_;
            auto const* const start = run(at_);
            if (at_ == start) {
                return fail(at_ == end_ ? read_errc::unexpected_end : read_errc::syntax);
            }
            builder_.payload(bytes(start, at_));
            return true;
        }
        if constexpr (payload_filling_input<std::remove_reference_t<Input>> &&
                      requires(std::size_t size) { builder_.payload_alloc(size); }) {
            std::uint64_t length;
            if (!length_of(length)) {
                return false;
            }
            if (length > window()) {
                auto const size = static_cast<std::size_t>(length);
                if (!input_.payload_fill(builder_.payload_alloc(size), size, at_, end_)) {
                    return fail_at_end();
                }
                return true;
            }
            std::uint8_t const* start;
            if (!take(length, start)) {
                return false;
            }
            builder_.payload(bytes(start, at_));
            return true;
        } else {
            std::uint8_t const* start;
            if (!prefixed(start)) {
                return false;
            }
            builder_.payload(bytes(start, at_));
            return true;
        }
    }

    bool counted() {
        // A raw offset, not a pointer: a refill in `number` may move the lead byte.
        auto const head = position();
        std::uint64_t count;
        if (!number(count)) {
            return false;
        }
        if (count > remaining()) {
            return fail_at_end();
        }
        if (!depth_.enter()) {
            return fail(read_errc::depth_limit, head);
        }
        builder_.open(static_cast<std::size_t>(std::min<std::uint64_t>(count, entries_.left())));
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
            auto const* const start = run(at_);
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

    // Skips fillers; `0x00` runs a word at a time. Fillers may cross refills.
    lead peek() {
        for (;;) {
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
            if constexpr (refills) {
                if (!input_.refill(at_, end_, 1)) {
                    return lead::other;
                }
            } else {
                return lead::other;
            }
        }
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

    // Moves `at_` past the class bytes from `start` on and returns the run's start, which a
    // refill may move.
    std::uint8_t const* run(std::uint8_t const* start) {
        skip_run();
        if constexpr (refills) {
            while (at_ == end_) {
                auto const scanned = static_cast<std::size_t>(at_ - start);
                auto const more = input_.refill(start, end_, scanned + 1);
                at_ = start + scanned;
                if (!more) {
                    break;
                }
                skip_run();
            }
        }
        return start;
    }

    void skip_run() noexcept {
        while (at_ != end_ && is_class(*at_)) {
            ++at_;
        }
    }

    bool number(std::uint64_t& value) {
        auto const width = leads.width[*at_++];
        if (window() < width) {
            if constexpr (refills) {
                auto const* lead = at_ - 1;
                auto const more = input_.refill(lead, end_, 1u + width);
                at_ = lead + 1;
                if (!more) {
                    return fail_at_end();
                }
            } else {
                return fail_at_end();
            }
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

    bool length_of(std::uint64_t& length) {
        if (!number(length)) {
            return false;
        }
        if (length > remaining()) {
            return fail_at_end();
        }
        return true;
    }

    // Makes `length` bytes contiguous at `at_` (it is at most `remaining()`) and passes them.
    bool take(std::uint64_t length, std::uint8_t const*& start) {
        if constexpr (refills) {
            if (length > window() &&
                !input_.refill(at_, end_, static_cast<std::size_t>(length))) {
                return fail_at_end();
            }
        }
        start = at_;
        at_ += length;
        return true;
    }

    bool prefixed(std::uint8_t const*& start) {
        std::uint64_t length;
        return length_of(length) && take(length, start);
    }

    std::size_t window() const noexcept { return static_cast<std::size_t>(end_ - at_); }

    std::size_t remaining() const noexcept { return input_.remaining(at_, end_); }

    static std::span<std::byte const> bytes(std::uint8_t const* from, std::uint8_t const* to) {
        return {reinterpret_cast<std::byte const*>(from), static_cast<std::size_t>(to - from)};
    }

    static std::string_view text(std::uint8_t const* from, std::uint8_t const* to) {
        return {reinterpret_cast<char const*>(from), static_cast<std::size_t>(to - from)};
    }

    // Where `at_` is, for an error found later: a pointer for the span policy, else an offset.
    auto position() const noexcept {
        if constexpr (refills) {
            return input_.offset(at_);
        } else {
            return at_;
        }
    }

    bool fail(read_errc errc) { return fail(errc, at_); }

    bool fail(read_errc errc, std::uint8_t const* at) {
        errc_ = errc;
        offset_ = input_.offset(at);
        return false;
    }

    bool fail(read_errc errc, std::size_t offset) {
        errc_ = errc;
        offset_ = offset;
        return false;
    }

    // The input's end, which a refilling input may not have reached yet.
    bool fail_at_end() {
        if constexpr (!refills) {
            return fail(read_errc::unexpected_end, end_);
        } else {
            errc_ = read_errc::unexpected_end;
            offset_ = input_.offset(at_) + remaining();
            return false;
        }
    }

    Input input_;
    std::uint8_t const* at_;
    std::uint8_t const* end_;
    format::detail::depth_limit depth_;
    format::detail::entry_limit entries_;
    Builder& builder_;
    read_errc errc_{};
    std::size_t offset_ = 0;
};

template <class Builder, windowed_input Input>
std::expected<void, read_error> parse(Input& input, read_options const& options,
                                      Builder& builder) {
    return parser<Builder, Input&>(input, input.first(), input.last(), options, builder).parse();
}

template <class Builder>
std::expected<void, read_error> parse(std::span<std::byte const> input, read_options const& options,
                                      Builder& builder) {
    auto const* const first = reinterpret_cast<std::uint8_t const*>(input.data());
    return parser<Builder>(span_input(first), first, first + input.size(), options, builder)
        .parse();
}

} // namespace bq::format::bqd::detail
