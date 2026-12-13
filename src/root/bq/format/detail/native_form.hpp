#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/detail/markers.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <ranges>
#include <string_view>

namespace bq::format::detail::native {

// The Children rules of `doc/reference/formats/profiles.md`, "Native Markers and Forms".
enum class form { payload, sequence, mapping, items, pairs };

// `key` views a Key of the Tree.
struct form_elements {
    form kind = form::payload;
    bool payload_member = false;
    bool key_member = false;
    std::string_view key;
};

template <class Children>
bool has_duplicate_keys(Children const& children) {
    if constexpr (requires { children.has_duplicate_keys(); }) {
        return children.has_duplicate_keys();
    } else {
        return std::ranges::any_of(
            children, [&](auto const& entry) { return children.count(entry.first) > 1; });
    }
}

template <source_document Tree>
form_elements container_form(Tree const& tree) {
    auto const& children = tree.children();
    bool const payload_member = !tree.payload().empty();
    std::string_view const first_key = std::ranges::begin(children)->first;
    if (std::ranges::all_of(children,
                            [&](auto const& entry) { return entry.first == first_key; })) {
        if (first_key.empty() && !payload_member) {
            return {form::sequence, false, false, {}};
        }
        if (std::ranges::next(std::ranges::begin(children)) != std::ranges::end(children)) {
            return {form::items, payload_member, !first_key.empty(), first_key};
        }
    } else if (has_duplicate_keys(children)) {
        return {form::pairs, payload_member, false, {}};
    }
    return {form::mapping, payload_member, false, {}};
}

template <source_document Tree>
form_elements native_form(Tree const& tree) {
    return tree.children().empty() ? form_elements{} : container_form(tree);
}

struct element_counts {
    std::size_t container_count = 0;
    std::size_t marker_array_count = 0;
};

constexpr element_counts element_counts_of(form_elements const& elements,
                                           std::size_t children) noexcept {
    std::size_t const payload = elements.payload_member ? 1 : 0;
    switch (elements.kind) {
    case form::payload:
        break;
    case form::sequence:
        return {children, 0};
    case form::mapping:
        return {children + payload, 0};
    case form::items:
        return {payload + (elements.key_member ? 1 : 0) + 1, children};
    case form::pairs:
        return {payload + 1, children};
    }
    return {};
}

enum class payload_kind { empty, text, bytes };

template <class TextCheck>
payload_kind payload_decision(std::string_view payload, TextCheck const& is_text,
                              std::size_t max_text_size) {
    if (payload.empty()) {
        return payload_kind::empty;
    }
    return payload.size() <= max_text_size && is_text(payload) ? payload_kind::text
                                                               : payload_kind::bytes;
}

enum class key_spelling { text, escaped, binary };

template <class TextCheck>
key_spelling spell_key(std::string_view key, TextCheck const& is_text) {
    if (!is_text(key)) {
        return key_spelling::binary;
    }
    return key.starts_with(markers::prefix) ? key_spelling::escaped : key_spelling::text;
}

inline auto escaped_key(std::string_view key) {
    return std::views::join(std::array{std::string_view(&markers::prefix, 1), key});
}

} // namespace bq::format::detail::native
