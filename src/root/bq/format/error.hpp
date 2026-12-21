#pragma once

#include <bq/detail/config.hpp>

#include <concepts>
#include <cstddef>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>

namespace bq::format {

enum class errc {
    syntax = 1,
    depth_limit,
    entry_limit,
    invalid_text,
    unsupported,
    invalid_value,
    sink_full,
    size_limit
};

// An empty message means an unknown value; `errc{}` means no shared condition. The name is the
// enumerator spelling.
struct error_info {
    std::string_view message;
    errc condition{};
    std::string_view name{};
};

class BQ_PUBLIC_API error_category : public std::error_category {
public:
    ~error_category() override;

    // The enumerator spelling of the value, or an empty string for an unknown value.
    virtual std::string_view error_name(int value) const noexcept = 0;
};

BQ_PUBLIC_API std::string_view error_name(std::error_code code) noexcept;

BQ_PUBLIC_API std::error_category const& category(errc) noexcept;

template <class E>
concept format_errc = std::is_enum_v<E> && !std::is_error_condition_enum_v<E> && requires(E e) {
    { category(e) } -> std::same_as<std::error_category const&>;
};

template <class E>
    requires format_errc<E> || std::same_as<E, errc>
std::error_category const& category() noexcept {
    return category(E{});
}

template <format_errc E>
std::error_code make_error_code(E code) noexcept {
    return {static_cast<int>(code), category(code)};
}

inline std::error_condition make_error_condition(errc condition) noexcept {
    return {static_cast<int>(condition), category(condition)};
}

namespace detail {

template <class E>
concept described = requires(E e) {
    { describe(e) } -> std::same_as<error_info>;
};

template <described E>
class BQ_PUBLIC_TEMPLATE described_category final : public format::error_category {
public:
    constexpr explicit described_category(char const* name) noexcept : name_(name) {}

    char const* name() const noexcept override { return name_; }

    std::string message(int value) const override {
        auto const info = describe(static_cast<E>(value));
        return info.message.empty() ? std::string("unknown error") : std::string(info.message);
    }

    std::error_condition default_error_condition(int value) const noexcept override {
        auto const info = describe(static_cast<E>(value));
        if (info.message.empty() || info.condition == errc{}) {
            return {value, *this};
        }
        return info.condition;
    }

    std::string_view error_name(int value) const noexcept override {
        auto const info = describe(static_cast<E>(value));
        return info.message.empty() ? std::string_view() : info.name;
    }

private:
    char const* name_;
};

} // namespace detail

struct error {
    std::error_code code;
    std::size_t offset;

    friend bool operator==(error const&, error const&) noexcept = default;
};

struct text_read_error : error {
    std::size_t line = 0;
    std::size_t column = 0;

    friend bool operator==(text_read_error const&, text_read_error const&) noexcept = default;
};

struct write_error : error {
    void const* tree = nullptr;

    friend bool operator==(write_error const&, write_error const&) noexcept = default;
};

} // namespace bq::format

template <>
struct std::is_error_condition_enum<bq::format::errc> : std::true_type {};

template <bq::format::format_errc E>
struct std::is_error_code_enum<E> : std::true_type {};
