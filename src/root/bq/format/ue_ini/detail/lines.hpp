#pragma once

#include <bq/format/ue_ini/detail/text.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace bq::format::ue_ini::detail {

struct logical_line {
    std::string text;
    std::size_t offset = 0;
    std::size_t line = 1;
};

// The engine's ParseLineExtended with SwallowDoubleSlashComments, AllowBracketedMultiline,
// AllowEscapedEOLMultiline and SwallowExtraEOLs.
class line_splitter {
public:
    explicit line_splitter(std::string_view input) noexcept : input_(input) {}

    bool next(logical_line& out) {
        skip_line_breaks();
        if (at_ == input_.size()) {
            return false;
        }
        out.text.clear();
        out.offset = at_;
        out.line = line_;
        bool quoted = false;
        bool ignored = false;
        std::size_t brace_depth = 0;
        while (at_ < input_.size()) {
            auto const line_break = line_break_size(at_);
            if (line_break != 0 && brace_depth == 0) {
                break;
            }
            char const c = input_[at_];
            if (!quoted && starts_comment(at_)) {
                ignored = true;
            }
            if (line_break != 0) {
                join(line_break, out);
            } else if (auto const escaped_break = c == '\\' ? line_break_size(at_ + 1) : 0;
                       escaped_break != 0) {
                join(1 + escaped_break, out);
            } else if (!quoted && c == '{') {
                ++brace_depth;
                ++at_;
            } else if (!quoted && c == '}' && brace_depth > 0) {
                --brace_depth;
                ++at_;
            } else if (quoted && !ignored && is_escaped_pair(at_)) {
                out.text.append(input_.substr(at_, 2));
                at_ += 2;
            } else {
                quoted = quoted != (c == '"');
                if (!ignored) {
                    out.text += c;
                }
                ++at_;
            }
        }
        return true;
    }

private:
    std::size_t line_break_size(std::size_t at) const noexcept {
        if (at >= input_.size() || (input_[at] != '\n' && input_[at] != '\r')) {
            return 0;
        }
        if (at + 1 < input_.size() && (input_[at + 1] == '\n' || input_[at + 1] == '\r') &&
            input_[at + 1] != input_[at]) {
            return 2;
        }
        return 1;
    }

    bool starts_comment(std::size_t at) const noexcept {
        return input_[at] == '/' && at + 1 < input_.size() && input_[at + 1] == '/';
    }

    bool is_escaped_pair(std::size_t at) const noexcept {
        return input_[at] == '\\' && at + 1 < input_.size() &&
               (input_[at + 1] == '"' || input_[at + 1] == '\\');
    }

    void join(std::size_t size, logical_line& out) {
        out.text += ' ';
        at_ += size;
        ++line_;
    }

    void skip_line_breaks() noexcept {
        while (auto const size = line_break_size(at_)) {
            at_ += size;
            ++line_;
        }
    }

    std::string_view input_;
    std::size_t at_ = 0;
    std::size_t line_ = 1;
};

enum class line_kind { skipped, header, entry };

struct classified_line {
    line_kind kind = line_kind::skipped;
    std::string_view section_name;
    std::string_view key;
    std::string_view value;
};

inline classified_line classify(std::string_view text) noexcept {
    text = trim_trailing_ascii_space(text);
    if (text.size() >= 2 && text.front() == '[' && text.back() == ']') {
        return {.kind = line_kind::header,
                .section_name = text.substr(1, text.size() - 2),
                .key = {},
                .value = {}};
    }
    if (text.empty() || text.front() == ';') {
        return {};
    }
    auto const equals = text.find('=');
    if (equals == std::string_view::npos) {
        return {};
    }
    return {.kind = line_kind::entry,
            .section_name = {},
            .key = trim_ascii_space(text.substr(0, equals)),
            .value = trim_ascii_space(text.substr(equals + 1))};
}

} // namespace bq::format::ue_ini::detail
