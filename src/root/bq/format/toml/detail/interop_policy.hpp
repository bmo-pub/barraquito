#pragma once

#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/annotation_write.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/marker_fitter.hpp>
#include <bq/format/detail/node_kind.hpp>
#include <bq/format/toml/detail/lexer.hpp>
#include <bq/format/toml/detail/names.hpp>
#include <bq/format/toml/detail/table_state.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace bq::format::toml::detail {

// ADR 0022: types become `$bq:t` Attributes; Keys and strings get the `$bq:` escape.
template <format::detail::document Tree>
class interop_policy {
public:
    static constexpr std::size_t token_attributes = 1;

    format::detail::native::mapped_key map_key(std::string_view name) {
        return {format::detail::interop::escaped(name, key_buffer_)};
    }

    void member_added(Tree&, std::size_t, format::detail::native::mapped_key const&, std::size_t) {}

    void string(Tree& leaf, std::string_view text) {
        format::detail::interop::assign_text(leaf,
                                             format::detail::interop::escaped(text, text_buffer_));
    }

    void token(Tree& leaf, scalar_token const& token) {
        format::detail::interop::assign_text(leaf, token.text);
        format::detail::interop::add_attribute(leaf, format::detail::interop::type_key,
                                               names::type_name(token.type));
    }

    // ADR 0022: the table style becomes the container's Descriptor.
    void finish(node_states<Tree> const& states) {
        states.each([this](Tree& node, node_state const& state) {
            if (auto const qualifier = style_qualifier(state)) {
                auto const kind = is_array(state.kind) ? bq::format::annotation::node_kind::sequence
                                                       : bq::format::annotation::node_kind::mapping;
                format::detail::interop::assign_descriptor(node, kind, *qualifier, {},
                                                           descriptor_buffer_);
            }
        });
    }

private:
    static std::optional<std::string_view> style_qualifier(node_state const& state) noexcept {
        switch (state.kind) {
        case node_kind::header_table:
            if (state.has_pairs) {
                return std::nullopt;
            }
            return names::qualifiers::header_table;
        case node_kind::inline_table:
            return names::qualifiers::inline_table;
        case node_kind::dotted_table:
            return names::qualifiers::dotted_table;
        case node_kind::array:
            return names::qualifiers::array;
        case node_kind::array_of_tables:
            return names::qualifiers::array_of_tables;
        case node_kind::root:
        case node_kind::implicit_table:
            break;
        }
        return std::nullopt;
    }

    std::string descriptor_buffer_;
    std::string key_buffer_;
    std::string text_buffer_;
};

} // namespace bq::format::toml::detail
