#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string_view>

namespace bq::format::toml::detail {

enum class scalar_type {
    integer,
    floating,
    boolean,
    offset_date_time,
    local_date_time,
    local_date,
    local_time,
};

constexpr bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

constexpr int hex_digit_value(char c) noexcept {
    if (is_digit(c)) {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

constexpr bool is_hex_digit(char c) noexcept {
    return hex_digit_value(c) >= 0;
}

constexpr bool digits_at(std::string_view text, std::size_t at, std::size_t count) noexcept {
    return text.size() >= at + count &&
           std::ranges::all_of(text.substr(at, count), [](char c) { return is_digit(c); });
}

constexpr bool is_full_date(std::string_view text) noexcept {
    return text.size() == 10 && digits_at(text, 0, 4) && text[4] == '-' && digits_at(text, 5, 2) &&
           text[7] == '-' && digits_at(text, 8, 2);
}

struct scalar_scan {
    std::optional<scalar_type> type;
    std::size_t error_offset = 0;
};

class scalar_scanner {
public:
    explicit scalar_scanner(std::string_view text) noexcept : text_(text) {}

    scalar_scan scan() noexcept {
        auto const type = scalar();
        if (!type || at_ != text_.size()) {
            return {std::nullopt, at_};
        }
        return {type, 0};
    }

private:
    static constexpr bool is_octal_digit(char c) noexcept { return c >= '0' && c <= '7'; }

    static constexpr bool is_binary_digit(char c) noexcept { return c == '0' || c == '1'; }

    bool at_end() const noexcept { return at_ == text_.size(); }

    bool next_is(char c) const noexcept { return !at_end() && text_[at_] == c; }

    template <class Predicate>
    bool next_is(Predicate predicate) const noexcept {
        return !at_end() && predicate(text_[at_]);
    }

    bool consume(char c) noexcept {
        if (!next_is(c)) {
            return false;
        }
        ++at_;
        return true;
    }

    bool word(std::string_view expected) noexcept {
        for (auto const c : expected) {
            if (!consume(c)) {
                return false;
            }
        }
        return true;
    }

    std::optional<scalar_type> scalar() noexcept {
        if (next_is('t')) {
            return word("true") ? std::optional(scalar_type::boolean) : std::nullopt;
        }
        if (next_is('f')) {
            return word("false") ? std::optional(scalar_type::boolean) : std::nullopt;
        }
        if (is_date_start()) {
            return date_time();
        }
        if (is_time_start()) {
            return local_time();
        }
        if (text_.starts_with("0x") || text_.starts_with("0o") || text_.starts_with("0b")) {
            return radix_integer();
        }
        (void)(consume('+') || consume('-'));
        if (next_is('i')) {
            return word("inf") ? std::optional(scalar_type::floating) : std::nullopt;
        }
        if (next_is('n')) {
            return word("nan") ? std::optional(scalar_type::floating) : std::nullopt;
        }
        if (!decimal_integer()) {
            return std::nullopt;
        }
        bool const fraction = consume('.');
        if (fraction && !separated_digits(is_digit)) {
            return std::nullopt;
        }
        if (consume('e') || consume('E')) {
            (void)(consume('+') || consume('-'));
            return separated_digits(is_digit) ? std::optional(scalar_type::floating) : std::nullopt;
        }
        return fraction ? scalar_type::floating : scalar_type::integer;
    }

    bool is_date_start() const noexcept {
        return digits_at(text_, 0, 4) && text_.size() > 4 && text_[4] == '-';
    }

    bool is_time_start() const noexcept {
        return digits_at(text_, 0, 2) && text_.size() > 2 && text_[2] == ':';
    }

    static constexpr int days_in_month(int year, int month) noexcept {
        if (month == 2) {
            bool const leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
            return leap ? 29 : 28;
        }
        return month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31;
    }

    std::optional<int> field(std::size_t count, int min, int max) noexcept {
        auto const start = at_;
        int value = 0;
        for (std::size_t i = 0; i < count; ++i) {
            if (!next_is(is_digit)) {
                return std::nullopt;
            }
            value = value * 10 + (text_[at_] - '0');
            ++at_;
        }
        if (value < min || value > max) {
            at_ = start;
            return std::nullopt;
        }
        return value;
    }

    std::optional<scalar_type> date_time() noexcept {
        auto const year = field(4, 0, 9999);
        if (!year || !consume('-')) {
            return std::nullopt;
        }
        auto const month = field(2, 1, 12);
        if (!month || !consume('-') || !field(2, 1, days_in_month(*year, *month))) {
            return std::nullopt;
        }
        if (!(consume('T') || consume('t') || consume(' '))) {
            return scalar_type::local_date;
        }
        if (!time()) {
            return std::nullopt;
        }
        if (consume('Z') || consume('z')) {
            return scalar_type::offset_date_time;
        }
        if (!(consume('+') || consume('-'))) {
            return scalar_type::local_date_time;
        }
        if (!hour_and_minute()) {
            return std::nullopt;
        }
        return scalar_type::offset_date_time;
    }

    std::optional<scalar_type> local_time() noexcept {
        return time() ? std::optional(scalar_type::local_time) : std::nullopt;
    }

    bool hour_and_minute() noexcept { return field(2, 0, 23) && consume(':') && field(2, 0, 59); }

    // TOML 1.1: the seconds are optional.
    bool time() noexcept {
        if (!hour_and_minute()) {
            return false;
        }
        if (!consume(':')) {
            return true;
        }
        if (!field(2, 0, 60)) {
            return false;
        }
        if (!consume('.')) {
            return true;
        }
        if (!next_is(is_digit)) {
            return false;
        }
        while (next_is(is_digit)) {
            ++at_;
        }
        return true;
    }

    std::optional<scalar_type> radix_integer() noexcept {
        auto const radix = text_[1];
        at_ = 2;
        bool const digits = radix == 'x'   ? separated_digits(is_hex_digit)
                            : radix == 'o' ? separated_digits(is_octal_digit)
                                           : separated_digits(is_binary_digit);
        if (!digits) {
            return std::nullopt;
        }
        return scalar_type::integer;
    }

    bool decimal_integer() noexcept {
        if (consume('0')) {
            return true;
        }
        return separated_digits(is_digit);
    }

    template <class Predicate>
    bool separated_digits(Predicate is_allowed) noexcept {
        if (!next_is(is_allowed)) {
            return false;
        }
        ++at_;
        while (true) {
            if (consume('_') && !next_is(is_allowed)) {
                return false;
            }
            if (!next_is(is_allowed)) {
                return true;
            }
            ++at_;
        }
    }

    std::string_view text_;
    std::size_t at_ = 0;
};

inline scalar_scan scan_scalar(std::string_view text) noexcept {
    return scalar_scanner(text).scan();
}

} // namespace bq::format::toml::detail
