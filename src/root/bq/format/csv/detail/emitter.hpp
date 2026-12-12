#pragma once

#include <bq/format/csv/detail/scanner.hpp>
#include <bq/format/csv/error.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/text_check.hpp>

#include <cstddef>
#include <ranges>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bq::format::csv::detail {

inline bool starts_with_any_bom(std::string_view bytes) noexcept {
    return bytes.starts_with(bq::format::detail::utf8_byte_order_mark) ||
           starts_with_wide_bom(bytes);
}

struct emit_style {
    char separator;
    char quote;
    std::string_view line_end;
    bool quote_all;
    bool header;
    bool bom;
};

template <class Sink>
class emitter {
public:
    using errc = bq::format::csv::write_errc;

    emitter(Sink& sink, emit_style style) noexcept : sink_(sink), style_(style) {}

    template <format::detail::source_document Tree>
    bool write(Tree const& root) {
        if (!check(root)) {
            return false;
        }
        if (style_.header) {
            collect_header(root);
        }
        if (style_.bom && !put(bq::format::detail::utf8_byte_order_mark)) {
            return false;
        }
        return emit(root);
    }

    errc error() const noexcept { return error_; }

    void const* failed_tree() const noexcept { return failed_tree_; }

private:
    template <class Tree>
    bool check(Tree const& root) noexcept {
        if (!root.payload().empty()) {
            return fail(errc::invalid_value, root);
        }
        for (auto const& [row_key, row] : root.children()) {
            if (!row_key.empty() || !row.payload().empty() || std::ranges::empty(row.children())) {
                return fail(errc::invalid_value, row);
            }
            for (auto const& [cell_key, cell] : row.children()) {
                if ((!style_.header && !cell_key.empty()) || !std::ranges::empty(cell.children())) {
                    return fail(errc::invalid_value, cell);
                }
            }
        }
        return true;
    }

    template <class Tree>
    void collect_header(Tree const& root) {
        for (auto const& [row_key, row] : root.children()) {
            key_counts_.clear();
            for (auto const& [cell_key, cell] : row.children()) {
                std::size_t const nth = key_counts_[cell_key]++;
                auto& columns = columns_of_key_[cell_key];
                if (nth == columns.size()) {
                    columns.push_back(header_.size());
                    header_.push_back(cell_key);
                }
            }
        }
    }

    template <class Tree>
    bool emit(Tree const& root) {
        if (!header_.empty() && !put_record(header_)) {
            return false;
        }
        for (auto const& [row_key, row] : root.children()) {
            if (!put_record(style_.header ? placed_fields(row) : fields_in_order(row))) {
                return false;
            }
        }
        return true;
    }

    template <class Tree>
    std::vector<std::string_view> const& fields_in_order(Tree const& row) {
        fields_.clear();
        for (auto const& [cell_key, cell] : row.children()) {
            fields_.push_back(bq::format::detail::payload_text(cell.payload()));
        }
        return fields_;
    }

    template <class Tree>
    std::vector<std::string_view> const& placed_fields(Tree const& row) {
        fields_.clear();
        key_counts_.clear();
        for (auto const& [cell_key, cell] : row.children()) {
            std::size_t const column =
                columns_of_key_.find(cell_key)->second[key_counts_[cell_key]++];
            if (column >= fields_.size()) {
                fields_.resize(column + 1);
            }
            fields_[column] = bq::format::detail::payload_text(cell.payload());
        }
        return fields_;
    }

    bool put_record(std::vector<std::string_view> const& fields) {
        bool const only_field = fields.size() == 1;
        bool first = true;
        for (auto const field : fields) {
            if (!first && !sink_.put(style_.separator)) {
                return false;
            }
            first = false;
            if (!put_field(field, only_field)) {
                return false;
            }
        }
        return put(style_.line_end);
    }

    bool needs_quotes(std::string_view bytes, bool only_field) const noexcept {
        return style_.quote_all || (only_field && bytes.empty()) ||
               (first_output_field_ && starts_with_any_bom(bytes)) ||
               bytes.find_first_of("\r\n") != std::string_view::npos ||
               bytes.contains(style_.quote) || bytes.contains(style_.separator);
    }

    bool put_field(std::string_view bytes, bool only_field) {
        bool const quoted = needs_quotes(bytes, only_field);
        first_output_field_ = false;
        if (!quoted) {
            return put(bytes);
        }
        if (!sink_.put(style_.quote)) {
            return false;
        }
        for (char const c : bytes) {
            if (!sink_.put(c) || (c == style_.quote && !sink_.put(style_.quote))) {
                return false;
            }
        }
        return sink_.put(style_.quote);
    }

    bool put(std::string_view text) { return sink_.put_run(text.begin(), text.end()); }

    template <class Tree>
    bool fail(errc error, Tree const& tree) noexcept {
        error_ = error;
        failed_tree_ = &tree;
        return false;
    }

    Sink& sink_;
    emit_style style_;
    bool first_output_field_ = true;
    std::vector<std::string_view> header_;
    std::unordered_map<std::string_view, std::vector<std::size_t>> columns_of_key_;
    std::unordered_map<std::string_view, std::size_t> key_counts_;
    std::vector<std::string_view> fields_;
    errc error_ = errc::sink_full;
    void const* failed_tree_ = nullptr;
};

} // namespace bq::format::csv::detail
