#pragma once

#include <bq/format/csv/error.hpp>
#include <bq/format/detail/text_check.hpp>

#include <concepts>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace bq::format::csv::detail {

inline bool starts_with_wide_bom(std::string_view input) noexcept {
    using namespace std::string_view_literals;
    return input.starts_with("\xFE\xFF"sv) || input.starts_with("\xFF\xFE"sv) ||
           input.starts_with("\x00\x00\xFE\xFF"sv);
}

struct position {
    std::size_t line;
    std::size_t column;
};

constexpr position position_of(std::string_view input, std::size_t offset) noexcept {
    std::size_t line = 1;
    std::size_t line_start = 0;
    for (std::size_t at = 0; at < offset; ++at) {
        if (input[at] == '\n' ||
            (input[at] == '\r' && (at + 1 == offset || input[at + 1] != '\n'))) {
            ++line;
            line_start = at + 1;
        }
    }
    return {line, offset - line_start + 1};
}

struct scan_failure {
    bq::format::csv::read_errc code;
    std::size_t offset;
};

template <class V>
concept scan_visitor = requires(V& visitor, std::string_view bytes) {
    { visitor.record() } -> std::same_as<bool>;
    { visitor.field(bytes) } -> std::same_as<bool>;
};

class scanner {
public:
    scanner(std::string_view input, char separator, char quote) noexcept
        : input_(input), separator_(separator), quote_(quote) {}

    template <scan_visitor Visitor>
    std::optional<scan_failure> scan(Visitor& visitor) {
        if (starts_with_wide_bom(input_)) {
            return scan_failure{bq::format::csv::read_errc::unsupported_encoding, 0};
        }
        at_ = input_.starts_with(bq::format::detail::utf8_byte_order_mark)
                  ? bq::format::detail::utf8_byte_order_mark.size()
                  : 0;
        while (at_ < input_.size()) {
            if (skip_line_end()) {
                continue;
            }
            if (!visitor.record()) {
                return scan_failure{bq::format::csv::read_errc::entry_limit, at_};
            }
            if (auto const failure = scan_record(visitor)) {
                return failure;
            }
        }
        return std::nullopt;
    }

private:
    template <class Visitor>
    std::optional<scan_failure> scan_record(Visitor& visitor) {
        while (true) {
            std::size_t const start = at_;
            std::string_view bytes;
            if (at_ < input_.size() && input_[at_] == quote_) {
                if (!scan_quoted()) {
                    return scan_failure{bq::format::csv::read_errc::unexpected_end, input_.size()};
                }
                bytes = quoted_;
            } else {
                bytes = unquoted_run();
            }
            if (!visitor.field(bytes)) {
                return scan_failure{bq::format::csv::read_errc::entry_limit, start};
            }
            if (at_ < input_.size() && input_[at_] == separator_) {
                ++at_;
                continue;
            }
            skip_line_end();
            return std::nullopt;
        }
    }

    bool scan_quoted() {
        quoted_.clear();
        ++at_;
        while (true) {
            auto const quote = input_.find(quote_, at_);
            if (quote == std::string_view::npos) {
                return false;
            }
            quoted_.append(input_.substr(at_, quote - at_));
            at_ = quote + 1;
            if (at_ < input_.size() && input_[at_] == quote_) {
                quoted_.push_back(quote_);
                ++at_;
                continue;
            }
            quoted_.append(unquoted_run());
            return true;
        }
    }

    std::string_view unquoted_run() noexcept {
        std::size_t const start = at_;
        while (at_ < input_.size() && input_[at_] != separator_ && input_[at_] != '\r' &&
               input_[at_] != '\n') {
            ++at_;
        }
        return input_.substr(start, at_ - start);
    }

    bool skip_line_end() noexcept {
        if (at_ < input_.size() && input_[at_] == '\r') {
            ++at_;
            if (at_ < input_.size() && input_[at_] == '\n') {
                ++at_;
            }
            return true;
        }
        if (at_ < input_.size() && input_[at_] == '\n') {
            ++at_;
            return true;
        }
        return false;
    }

    std::string_view input_;
    char separator_;
    char quote_;
    std::size_t at_ = 0;
    std::string quoted_;
};

} // namespace bq::format::csv::detail
