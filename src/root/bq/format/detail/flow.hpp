#pragma once

#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/document.hpp>

#include <cstddef>
#include <optional>
#include <ranges>
#include <string_view>

namespace bq::format::detail {

inline constexpr std::size_t flow_brackets_size = 2;
inline constexpr std::size_t flow_separator_size = 2;

// Whether `[a, b]` fits in the emitter's flow width. `element_text` must not scan the Payload;
// `written_size` does, so it runs only on elements that can still fit.
template <class Emitter, class Children, class ElementText, class WrittenSize>
bool fits_flow(Emitter const& emitter, Children const& children, ElementText const& element_text,
               WrittenSize const& written_size) {
    std::size_t const width = emitter.flow_width();
    if (width == 0 || std::ranges::empty(children)) {
        return false;
    }
    auto const max_count = static_cast<std::ptrdiff_t>(width / Emitter::min_flow_element_size);
    if (std::ranges::distance(children | std::views::take(max_count + 1)) > max_count) {
        return false;
    }
    std::size_t size = flow_brackets_size;
    std::size_t separator = 0;
    for (auto const& [key, child] : children) {
        if (!std::ranges::empty(child.children())) {
            return false;
        }
        std::optional<std::string_view> const text = element_text(std::string_view(key), child);
        if (!text || size + separator + text->size() > width) {
            return false;
        }
        std::optional<std::size_t> const written = written_size(*text);
        if (!written || size + separator + *written > width) {
            return false;
        }
        size += separator + *written;
        separator = flow_separator_size;
    }
    return true;
}

// An Interop element written as plain text: an empty Key and no reserved Payload.
inline constexpr auto interop_flow_text =
    []<source_document Tree>(std::string_view key,
                             Tree const& child) -> std::optional<std::string_view> {
    auto const payload = payload_text(child.payload());
    if (!key.empty() || interop::reserved_dollars(payload) == 1) {
        return std::nullopt;
    }
    return interop::unescaped(payload);
};

inline constexpr auto native_flow_text =
    []<source_document Tree>(std::string_view,
                             Tree const& child) -> std::optional<std::string_view> {
    return payload_text(child.payload());
};

template <class Children, class ElementText>
auto flow_texts(Children const& children, ElementText const& element_text) {
    return children | std::views::transform([&element_text](auto const& entry) {
               auto const& [key, child] = entry;
               return *element_text(std::string_view(key), child);
           });
}

} // namespace bq::format::detail
