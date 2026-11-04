#pragma once

#include <bq/detail/config.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <limits>
#include <numeric>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

namespace bq {

namespace detail {

inline void base_alphabet_size_must_be_a_power_of_two_from_2_to_64() {
}
inline void base_alphabet_must_not_use_whitespace() {
}
inline void base_alphabet_character_is_repeated() {
}
inline void base_alphabet_aliases_must_be_pairs_of_alias_and_character() {
}

inline constexpr std::string_view base_whitespace = " \t\r\n";

constexpr bool is_base_whitespace(char c) noexcept {
    return base_whitespace.contains(c);
}

} // namespace detail

struct base_alphabet {
    static constexpr std::int8_t invalid = -1;
    static constexpr std::int8_t ignored = -2;
    static constexpr std::int8_t padding = -3;

    char characters[64]{};
    int bits{};
    bool has_pad{};
    char pad{};
    std::int8_t values[256]{};

    consteval base_alphabet(std::string_view encode_characters,
                            std::optional<char> pad_character = {},
                            std::string_view alias_pairs = {}) {
        auto const size = encode_characters.size();
        if (size < 2 || size > 64 || (size & (size - 1)) != 0) {
            detail::base_alphabet_size_must_be_a_power_of_two_from_2_to_64();
        }
        for (auto& value : values) {
            value = invalid;
        }
        while ((std::size_t{1} << bits) < size) {
            ++bits;
        }
        for (std::size_t i = 0; i < size; ++i) {
            characters[i] = encode_characters[i];
            claim(encode_characters[i], static_cast<std::int8_t>(i));
        }
        if (pad_character) {
            has_pad = true;
            pad = *pad_character;
            claim(pad, padding);
        }
        if (alias_pairs.size() % 2 != 0) {
            detail::base_alphabet_aliases_must_be_pairs_of_alias_and_character();
        }
        for (std::size_t i = 0; i < alias_pairs.size(); i += 2) {
            auto const target = values[index(alias_pairs[i + 1])];
            if (target < 0) {
                detail::base_alphabet_aliases_must_be_pairs_of_alias_and_character();
            }
            claim(alias_pairs[i], target);
        }
        for (char c : detail::base_whitespace) {
            values[index(c)] = ignored;
        }
    }

    constexpr int group_characters() const noexcept { return 8 / std::gcd(bits, 8); }

    constexpr int group_bytes() const noexcept { return group_characters() * bits / 8; }

    static constexpr std::size_t index(char c) noexcept { return static_cast<unsigned char>(c); }

private:
    consteval void claim(char c, std::int8_t value) {
        if (detail::is_base_whitespace(c)) {
            detail::base_alphabet_must_not_use_whitespace();
        }
        if (values[index(c)] != invalid) {
            detail::base_alphabet_character_is_repeated();
        }
        values[index(c)] = value;
    }
};

inline constexpr base_alphabet base64{
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/", '='};

inline constexpr base_alphabet base16{"0123456789ABCDEF", std::nullopt, "aAbBcCdDeEfF"};

namespace detail {

// MSVC calls member functions of a class-type template argument at run time (JSON ticket 12).
template <base_alphabet A>
inline constexpr int base_group_characters = A.group_characters();

template <base_alphabet A>
inline constexpr int base_group_bytes = A.group_bytes();

} // namespace detail

namespace detail {

template <class T>
concept base_byte = std::same_as<T, std::byte> || std::same_as<T, char> ||
                    std::same_as<T, unsigned char> || std::same_as<T, signed char>;

template <class R>
concept base_byte_range = std::ranges::input_range<R> && base_byte<std::ranges::range_value_t<R>>;

} // namespace detail

enum class base_line_break { lf, crlf };

struct base_encode_options {
    bool pad = false;
    std::size_t line_length = 0;
    base_line_break line_break = base_line_break::lf;
};

namespace detail {

constexpr int base_line_break_size(base_line_break line_break) noexcept {
    return line_break == base_line_break::crlf ? 2 : 1;
}

} // namespace detail

template <base_alphabet A>
constexpr std::size_t base_encoded_size(std::size_t bytes,
                                        base_encode_options options = {}) noexcept {
    auto const group_bytes = static_cast<std::size_t>(detail::base_group_bytes<A>);
    auto const group_characters = static_cast<std::size_t>(detail::base_group_characters<A>);
    auto const bits = static_cast<std::size_t>(A.bits);
    auto const tail_characters = (bytes % group_bytes * 8 + bits - 1) / bits;
    auto const padded_tail = options.pad && A.has_pad && tail_characters > 0;
    auto const characters =
        bytes / group_bytes * group_characters + (padded_tail ? group_characters : tail_characters);
    if (options.line_length == 0 || characters == 0) {
        return characters;
    }
    auto const break_size =
        static_cast<std::size_t>(detail::base_line_break_size(options.line_break));
    return characters + (characters - 1) / options.line_length * break_size;
}

template <std::ranges::view V, base_alphabet A>
    requires detail::base_byte_range<V>
class base_encode_view : public std::ranges::view_interface<base_encode_view<V, A>> {
    class iterator {
        using base_iterator = std::ranges::iterator_t<V>;
        using base_sentinel = std::ranges::sentinel_t<V>;

    public:
        using iterator_concept =
            std::conditional_t<std::ranges::forward_range<V>, std::forward_iterator_tag,
                               std::input_iterator_tag>;
        using value_type = char;
        using difference_type = std::ptrdiff_t;

        iterator() = default;

        constexpr iterator(base_iterator current, base_sentinel end, base_encode_options options)
            : current_(std::move(current)), end_(std::move(end)), options_(options) {
            advance();
        }

        constexpr char operator*() const noexcept { return character_; }

        constexpr iterator& operator++() {
            advance();
            return *this;
        }

        constexpr void operator++(int)
            requires(!std::ranges::forward_range<V>)
        {
            advance();
        }

        constexpr iterator operator++(int)
            requires std::ranges::forward_range<V>
        {
            auto previous = *this;
            advance();
            return previous;
        }

        friend constexpr bool operator==(iterator const& a, iterator const& b)
            requires std::ranges::forward_range<V>
        {
            return a.position_ == b.position_;
        }

        friend constexpr bool operator==(iterator const& i, std::default_sentinel_t) noexcept {
            return i.done_;
        }

    private:
        constexpr void advance() {
            ++position_;
            if (break_left_ == 0 && !held_) {
                auto const next = next_content();
                if (!next) {
                    done_ = true;
                    return;
                }
                if (options_.line_length == 0 || column_ < options_.line_length) {
                    character_ = *next;
                    ++column_;
                    return;
                }
                held_character_ = *next;
                held_ = true;
                break_left_ = detail::base_line_break_size(options_.line_break);
            }
            if (break_left_ > 0) {
                character_ = break_left_-- == 2 ? '\r' : '\n';
                return;
            }
            character_ = held_character_;
            held_ = false;
            column_ = 1;
        }

        constexpr std::optional<char> next_content() {
            while (pending_bits_ < A.bits && current_ != end_) {
                pending_ = (pending_ << 8) | static_cast<unsigned char>(*current_);
                pending_bits_ += 8;
                ++current_;
            }
            if (pending_bits_ == 0) {
                if (options_.pad && A.has_pad && group_position_ != 0) {
                    group_position_ = (group_position_ + 1) % detail::base_group_characters<A>;
                    return A.pad;
                }
                return std::nullopt;
            }
            auto const shift = pending_bits_ - A.bits;
            auto const value = shift >= 0 ? pending_ >> shift : pending_ << -shift;
            pending_bits_ = shift > 0 ? shift : 0;
            pending_ &= (1u << pending_bits_) - 1;
            group_position_ = (group_position_ + 1) % detail::base_group_characters<A>;
            return A.characters[value & ((1u << A.bits) - 1)];
        }

        BQ_NO_UNIQUE_ADDRESS base_iterator current_{};
        BQ_NO_UNIQUE_ADDRESS base_sentinel end_{};
        base_encode_options options_{};
        std::size_t position_{};
        std::size_t column_{};
        std::uint32_t pending_{};
        int pending_bits_{};
        int group_position_{};
        int break_left_{};
        char character_{};
        char held_character_{};
        bool held_{};
        bool done_{};
    };

public:
    base_encode_view()
        requires std::default_initializable<V>
    = default;

    constexpr explicit base_encode_view(V base, base_encode_options options = {})
        : base_(std::move(base)), options_(options) {}

    constexpr V base() const&
        requires std::copy_constructible<V>
    {
        return base_;
    }

    constexpr V base() && { return std::move(base_); }

    constexpr base_encode_options options() const noexcept { return options_; }

    constexpr iterator begin() {
        return iterator(std::ranges::begin(base_), std::ranges::end(base_), options_);
    }

    constexpr iterator begin() const
        requires std::ranges::forward_range<V const> &&
                 std::same_as<std::ranges::iterator_t<V const>, std::ranges::iterator_t<V>>
    {
        return iterator(std::ranges::begin(base_), std::ranges::end(base_), options_);
    }

    constexpr std::default_sentinel_t end() const noexcept { return std::default_sentinel; }

    constexpr std::size_t size()
        requires std::ranges::sized_range<V>
    {
        return base_encoded_size<A>(static_cast<std::size_t>(std::ranges::size(base_)), options_);
    }

    constexpr std::size_t size() const
        requires std::ranges::sized_range<V const>
    {
        return base_encoded_size<A>(static_cast<std::size_t>(std::ranges::size(base_)), options_);
    }

private:
    V base_;
    base_encode_options options_;
};

namespace detail {

template <base_alphabet A>
struct base_encode_closure : std::ranges::range_adaptor_closure<base_encode_closure<A>> {
    base_encode_options options;

    template <std::ranges::viewable_range R>
        requires base_byte_range<R>
    constexpr auto operator()(R&& bytes) const {
        return base_encode_view<std::views::all_t<R>, A>(std::views::all(std::forward<R>(bytes)),
                                                         options);
    }
};

template <base_alphabet A>
struct base_encode_fn : std::ranges::range_adaptor_closure<base_encode_fn<A>> {
    template <std::ranges::viewable_range R>
        requires base_byte_range<R>
    constexpr auto operator()(R&& bytes) const {
        return base_encode_closure<A>{{}, {}}(std::forward<R>(bytes));
    }

    constexpr base_encode_closure<A> operator()(base_encode_options options) const noexcept {
        return {{}, options};
    }
};

} // namespace detail

enum class base_encode_errc { sink_full };

struct base_encode_error {
    base_encode_errc errc;
    std::size_t offset;

    friend constexpr bool operator==(base_encode_error const&,
                                     base_encode_error const&) noexcept = default;
};

namespace detail {

template <base_alphabet A>
constexpr char base_group_character(std::uint64_t block, int index) noexcept {
    constexpr std::uint64_t mask = (std::uint64_t{1} << A.bits) - 1;
    return A.characters[(block >> ((base_group_characters<A> - 1 - index) * A.bits)) & mask];
}

template <base_alphabet A>
constexpr int base_encode_group(std::uint64_t block, int bytes, bool pad,
                                char* characters) noexcept {
    constexpr int group_characters = base_group_characters<A>;
    block <<= (base_group_bytes<A> - bytes) * 8;
    int const data_characters = (bytes * 8 + A.bits - 1) / A.bits;
    for (int i = 0; i < data_characters; ++i) {
        characters[i] = base_group_character<A>(block, i);
    }
    if (!pad || !A.has_pad) {
        return data_characters;
    }
    for (int i = data_characters; i < group_characters; ++i) {
        characters[i] = A.pad;
    }
    return group_characters;
}

template <base_alphabet A, class InputIt, class OutputIt>
constexpr std::pair<InputIt, OutputIt> base_encode_groups(InputIt in, OutputIt out,
                                                          std::size_t groups) {
    constexpr auto group_bytes = std::make_index_sequence<base_group_bytes<A>>();
    constexpr auto group_characters = std::make_index_sequence<base_group_characters<A>>();
    for (std::size_t group = 0; group < groups; ++group) {
        std::uint64_t block = 0;
        [&]<std::size_t... B>(std::index_sequence<B...>) {
            ((block = (block << 8) | static_cast<unsigned char>(*in), ++in, void(B)), ...);
        }(group_bytes);
        [&]<std::size_t... C>(std::index_sequence<C...>) {
            ((*out = base_group_character<A>(block, static_cast<int>(C)), ++out), ...);
        }(group_characters);
    }
    return {std::move(in), std::move(out)};
}

template <class It, class S>
constexpr std::size_t base_known_remaining(It const& it, S const& end) noexcept {
    if constexpr (std::same_as<S, std::unreachable_sentinel_t>) {
        return std::numeric_limits<std::size_t>::max();
    } else if constexpr (std::sized_sentinel_for<S, It>) {
        return static_cast<std::size_t>(end - it);
    } else {
        return 0;
    }
}

} // namespace detail

template <base_alphabet A, std::ranges::input_range I, std::ranges::output_range<char> R>
    requires detail::base_byte_range<I>
constexpr std::expected<std::ranges::borrowed_iterator_t<R>, base_encode_error>
base_encode(I&& input, R&& out, base_encode_options options = {}) {
    constexpr auto group_bytes = static_cast<std::size_t>(detail::base_group_bytes<A>);
    constexpr auto group_characters = static_cast<std::size_t>(detail::base_group_characters<A>);
    auto it = std::ranges::begin(out);
    auto const end = std::ranges::end(out);
    auto in = std::ranges::begin(input);
    auto const last = std::ranges::end(input);
    std::size_t offset = 0;
    std::size_t column = 0;
    auto const put = [&](char c) {
        if (it == end) {
            return false;
        }
        *it = c;
        ++it;
        return true;
    };
    auto const sink_full = [&] {
        return std::unexpected(base_encode_error{base_encode_errc::sink_full, offset});
    };
    while (in != last) {
        auto const line_groups = options.line_length == 0
                                     ? std::numeric_limits<std::size_t>::max()
                                     : (options.line_length - column) / group_characters;
        auto const run =
            std::min({detail::base_known_remaining(in, last) / group_bytes,
                      detail::base_known_remaining(it, end) / group_characters, line_groups});
        std::tie(in, it) = detail::base_encode_groups<A>(std::move(in), std::move(it), run);
        offset += run * group_bytes;
        column += run * group_characters;
        if (in == last) {
            break;
        }
        std::uint64_t block = 0;
        int bytes = 0;
        for (; bytes < detail::base_group_bytes<A> && in != last; ++bytes, ++in) {
            block = (block << 8) | static_cast<unsigned char>(*in);
        }
        char characters[detail::base_group_characters<A>]{};
        auto const count = detail::base_encode_group<A>(block, bytes, options.pad, characters);
        for (int i = 0; i < count; ++i) {
            if (options.line_length != 0 && column == options.line_length) {
                if ((options.line_break == base_line_break::crlf && !put('\r')) || !put('\n')) {
                    return sink_full();
                }
                column = 0;
            }
            if (!put(characters[i])) {
                return sink_full();
            }
            ++column;
        }
        offset += static_cast<std::size_t>(bytes);
    }
    return it;
}

enum class base_decode_errc {
    invalid_character,
    incomplete_group,
    nonzero_pad_bits,
    invalid_padding,
    data_after_padding,
    sink_full
};

struct base_decode_error {
    base_decode_errc errc;
    std::size_t offset;

    friend constexpr bool operator==(base_decode_error const&,
                                     base_decode_error const&) noexcept = default;
};

namespace detail {

constexpr char const* base_decode_errc_name(base_decode_errc errc) noexcept {
    switch (errc) {
    case base_decode_errc::invalid_character:
        return "invalid_character";
    case base_decode_errc::incomplete_group:
        return "incomplete_group";
    case base_decode_errc::nonzero_pad_bits:
        return "nonzero_pad_bits";
    case base_decode_errc::invalid_padding:
        return "invalid_padding";
    case base_decode_errc::data_after_padding:
        return "data_after_padding";
    case base_decode_errc::sink_full:
        return "sink_full";
    }
    return "unknown";
}

} // namespace detail

class base_decode_exception : public std::runtime_error {
public:
    explicit base_decode_exception(base_decode_error error)
        : std::runtime_error(std::string("bq::base_decode_exception: ") +
                             detail::base_decode_errc_name(error.errc) + " at offset " +
                             std::to_string(error.offset)),
          error_(error) {}

    base_decode_error const& error() const noexcept { return error_; }

private:
    base_decode_error error_;
};

namespace detail {

template <class R>
concept base_text_range =
    std::ranges::input_range<R> && std::same_as<std::ranges::range_value_t<R>, char>;

template <base_alphabet A>
class base_decoder {
public:
    using step = std::expected<std::optional<std::byte>, base_decode_error>;

    constexpr step feed(char c, std::size_t offset) {
        auto const value = A.values[base_alphabet::index(c)];
        if (value == base_alphabet::ignored) {
            return std::nullopt;
        }
        switch (phase_) {
        case phase::data:
            if (value >= 0) {
                return take(static_cast<std::uint32_t>(value), offset);
            }
            if (value == base_alphabet::padding) {
                if (data_characters_ == 0) {
                    return fail(base_decode_errc::invalid_padding, offset);
                }
                phase_ = phase::padding;
                return pad();
            }
            return fail(base_decode_errc::invalid_character, offset);
        case phase::padding:
            if (value == base_alphabet::padding) {
                return pad();
            }
            return fail(base_decode_errc::invalid_padding, offset);
        case phase::done:
            return fail(value == base_alphabet::padding ? base_decode_errc::invalid_padding
                                                        : base_decode_errc::data_after_padding,
                        offset);
        }
        return std::nullopt;
    }

    constexpr std::expected<void, base_decode_error> finish(std::size_t offset) const {
        if (phase_ == phase::padding) {
            return std::unexpected(base_decode_error{base_decode_errc::invalid_padding, offset});
        }
        if (phase_ == phase::data) {
            return check_final_group();
        }
        return {};
    }

    constexpr bool at_group_start() const noexcept {
        return phase_ == phase::data && data_characters_ == 0;
    }

private:
    enum class phase { data, padding, done };

    static constexpr step fail(base_decode_errc errc, std::size_t offset) {
        return std::unexpected(base_decode_error{errc, offset});
    }

    constexpr step take(std::uint32_t value, std::size_t offset) {
        pending_ = (pending_ << A.bits) | value;
        pending_bits_ += A.bits;
        data_characters_ = (data_characters_ + 1) % detail::base_group_characters<A>;
        last_data_offset_ = offset;
        if (pending_bits_ < 8) {
            return std::nullopt;
        }
        pending_bits_ -= 8;
        auto const byte = static_cast<std::byte>(pending_ >> pending_bits_);
        pending_ &= (1u << pending_bits_) - 1;
        return byte;
    }

    constexpr step pad() {
        if (++pads_ < detail::base_group_characters<A> - data_characters_) {
            return std::nullopt;
        }
        phase_ = phase::done;
        if (auto const checked = check_final_group(); !checked) {
            return std::unexpected(checked.error());
        }
        return std::nullopt;
    }

    constexpr std::expected<void, base_decode_error> check_final_group() const {
        if (pending_bits_ >= A.bits) {
            return std::unexpected(
                base_decode_error{base_decode_errc::incomplete_group, last_data_offset_});
        }
        if (pending_ != 0) {
            return std::unexpected(
                base_decode_error{base_decode_errc::nonzero_pad_bits, last_data_offset_});
        }
        return {};
    }

    std::uint32_t pending_{};
    int pending_bits_{};
    int data_characters_{};
    int pads_{};
    std::size_t last_data_offset_{};
    phase phase_{phase::data};
};

template <base_alphabet A, class InputIt, class OutputIt>
constexpr std::size_t base_decode_groups(InputIt& in, OutputIt& out, std::size_t groups) {
    constexpr auto group_bytes = base_group_bytes<A>;
    constexpr auto group_characters = std::make_index_sequence<base_group_characters<A>>();
    constexpr auto byte_indices = std::make_index_sequence<group_bytes>();
    for (std::size_t group = 0; group < groups; ++group) {
        auto next = in;
        std::uint64_t block = 0;
        bool data = true;
        auto const take = [&] {
            auto const value = A.values[base_alphabet::index(*next)];
            data = data && value >= 0;
            block = (block << A.bits) | static_cast<std::uint8_t>(value);
            ++next;
        };
        [&]<std::size_t... C>(std::index_sequence<C...>) {
            ((take(), void(C)), ...);
        }(group_characters);
        if (!data) {
            return group;
        }
        [&]<std::size_t... B>(std::index_sequence<B...>) {
            ((*out = static_cast<std::byte>(block >> ((group_bytes - 1 - B) * 8)), ++out), ...);
        }(byte_indices);
        in = std::move(next);
    }
    return groups;
}

struct base_byte_counter {
    using difference_type = std::ptrdiff_t;

    std::size_t count = 0;

    constexpr base_byte_counter& operator*() noexcept { return *this; }
    constexpr base_byte_counter& operator=(std::byte) noexcept { return *this; }
    constexpr base_byte_counter& operator++() noexcept {
        ++count;
        return *this;
    }
    constexpr base_byte_counter operator++(int) noexcept {
        auto const previous = *this;
        ++count;
        return previous;
    }
};

template <base_alphabet A, class I, class OutputIt, class OutputEnd>
constexpr std::expected<OutputIt, base_decode_error> base_decode_into(I&& input, OutputIt out,
                                                                      OutputEnd const out_end) {
    using input_iterator = std::ranges::iterator_t<I>;
    using input_sentinel = std::ranges::sentinel_t<I>;
    constexpr bool decodes_groups = std::forward_iterator<input_iterator> &&
                                    std::sized_sentinel_for<input_sentinel, input_iterator> &&
                                    (std::sized_sentinel_for<OutputEnd, OutputIt> ||
                                     std::same_as<OutputEnd, std::unreachable_sentinel_t>);
    constexpr auto group_bytes = static_cast<std::size_t>(base_group_bytes<A>);
    constexpr auto group_characters = static_cast<std::size_t>(base_group_characters<A>);
    base_decoder<A> decoder;
    std::size_t offset = 0;
    auto in = std::ranges::begin(input);
    auto const last = std::ranges::end(input);
    while (in != last) {
        if constexpr (decodes_groups) {
            if (decoder.at_group_start()) {
                auto const groups = std::min(base_known_remaining(in, last) / group_characters,
                                             base_known_remaining(out, out_end) / group_bytes);
                offset += base_decode_groups<A>(in, out, groups) * group_characters;
                if (in == last) {
                    break;
                }
            }
        }
        auto const step = decoder.feed(*in, offset);
        if (!step) {
            return std::unexpected(step.error());
        }
        if (*step) {
            if (out == out_end) {
                return std::unexpected(base_decode_error{base_decode_errc::sink_full, offset});
            }
            *out = **step;
            ++out;
        }
        ++in;
        ++offset;
    }
    if (auto const finished = decoder.finish(offset); !finished) {
        return std::unexpected(finished.error());
    }
    return out;
}

} // namespace detail

template <base_alphabet A, std::ranges::input_range I, std::ranges::output_range<std::byte> R>
    requires detail::base_text_range<I>
constexpr std::expected<std::ranges::borrowed_iterator_t<R>, base_decode_error>
base_decode(I&& input, R&& out) {
    return detail::base_decode_into<A>(std::forward<I>(input), std::ranges::begin(out),
                                       std::ranges::end(out));
}

template <base_alphabet A, std::ranges::input_range I>
    requires detail::base_text_range<I>
constexpr std::expected<std::size_t, base_decode_error> base_decoded_size(I&& input) {
    return detail::base_decode_into<A>(std::forward<I>(input), detail::base_byte_counter{},
                                       std::unreachable_sentinel)
        .transform([](detail::base_byte_counter const& counter) { return counter.count; });
}

template <std::ranges::view V, base_alphabet A>
    requires detail::base_text_range<V>
class base_decode_view : public std::ranges::view_interface<base_decode_view<V, A>> {
    class iterator {
        using base_iterator = std::ranges::iterator_t<V>;
        using base_sentinel = std::ranges::sentinel_t<V>;

    public:
        using iterator_concept =
            std::conditional_t<std::ranges::forward_range<V>, std::forward_iterator_tag,
                               std::input_iterator_tag>;
        using value_type = std::byte;
        using difference_type = std::ptrdiff_t;

        iterator() = default;

        constexpr iterator(base_iterator current, base_sentinel end)
            : current_(std::move(current)), end_(std::move(end)) {
            advance();
        }

        constexpr std::byte operator*() const noexcept { return byte_; }

        constexpr iterator& operator++() {
            advance();
            return *this;
        }

        constexpr void operator++(int)
            requires(!std::ranges::forward_range<V>)
        {
            advance();
        }

        constexpr iterator operator++(int)
            requires std::ranges::forward_range<V>
        {
            auto previous = *this;
            advance();
            return previous;
        }

        friend constexpr bool operator==(iterator const& a, iterator const& b)
            requires std::ranges::forward_range<V>
        {
            return a.offset_ == b.offset_ && a.done_ == b.done_;
        }

        friend constexpr bool operator==(iterator const& i, std::default_sentinel_t) noexcept {
            return i.done_;
        }

    private:
        constexpr void advance() {
            for (; current_ != end_; ++current_, ++offset_) {
                auto const step = decoder_.feed(*current_, offset_);
                if (!step) {
                    throw base_decode_exception(step.error());
                }
                if (*step) {
                    byte_ = **step;
                    ++current_;
                    ++offset_;
                    return;
                }
            }
            if (auto const finished = decoder_.finish(offset_); !finished) {
                throw base_decode_exception(finished.error());
            }
            done_ = true;
        }

        BQ_NO_UNIQUE_ADDRESS base_iterator current_{};
        BQ_NO_UNIQUE_ADDRESS base_sentinel end_{};
        detail::base_decoder<A> decoder_{};
        std::size_t offset_{};
        std::byte byte_{};
        bool done_{};
    };

public:
    base_decode_view()
        requires std::default_initializable<V>
    = default;

    constexpr explicit base_decode_view(V base) : base_(std::move(base)) {}

    constexpr V base() const&
        requires std::copy_constructible<V>
    {
        return base_;
    }

    constexpr V base() && { return std::move(base_); }

    constexpr iterator begin() {
        return iterator(std::ranges::begin(base_), std::ranges::end(base_));
    }

    constexpr iterator begin() const
        requires std::ranges::forward_range<V const> &&
                 std::same_as<std::ranges::iterator_t<V const>, std::ranges::iterator_t<V>>
    {
        return iterator(std::ranges::begin(base_), std::ranges::end(base_));
    }

    constexpr std::default_sentinel_t end() const noexcept { return std::default_sentinel; }

private:
    V base_;
};

namespace detail {

template <base_alphabet A>
struct base_decode_fn : std::ranges::range_adaptor_closure<base_decode_fn<A>> {
    template <std::ranges::viewable_range R>
        requires base_text_range<R>
    constexpr auto operator()(R&& text) const {
        return base_decode_view<std::views::all_t<R>, A>(std::views::all(std::forward<R>(text)));
    }
};

} // namespace detail

namespace views {

template <base_alphabet A>
inline constexpr detail::base_decode_fn<A> base_decode{};

template <base_alphabet A>
inline constexpr detail::base_encode_fn<A> base_encode{};

} // namespace views

} // namespace bq

template <class V, bq::base_alphabet A>
inline constexpr bool std::ranges::enable_borrowed_range<bq::base_encode_view<V, A>> =
    std::ranges::enable_borrowed_range<V>;

template <class V, bq::base_alphabet A>
inline constexpr bool std::ranges::enable_borrowed_range<bq::base_decode_view<V, A>> =
    std::ranges::enable_borrowed_range<V>;
