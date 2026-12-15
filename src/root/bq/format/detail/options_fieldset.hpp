#pragma once

#include <bq/codec.hpp>
#include <bq/codec/fieldset.hpp>
#include <bq/detail/flexarray_codec.hpp>
#include <bq/format/line_ending.hpp>

#include <array>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace bq::format::detail {

template <class Enum>
using enumerator_text = std::pair<std::string_view, Enum>;

template <class Enum>
concept enumerated_setting = requires {
    { enumerators(type_tag<Enum>()) };
};

template <class Enum, class Tree>
std::expected<Enum, conversion_failure>
decode_enumerator(Tree const& source, std::span<enumerator_text<Enum> const> texts) {
    auto const& payload = source.payload();
    auto const text =
        std::string_view(reinterpret_cast<char const*>(payload.data()), payload.size());
    for (auto const& [known, value] : texts) {
        if (known == text) {
            return value;
        }
    }
    return std::unexpected(conversion_failure{conversion_reason::invalid_text});
}

// An enum setting is its enumerator name, matched exactly.
template <bq::detail::flexarray_codec::byte_tree Tree, enumerated_setting Enum>
auto decode_tree(Tree&& source, type_tag<Enum>) -> std::expected<Enum, conversion_failure> {
    static constexpr auto texts = enumerators(type_tag<Enum>());
    return decode_enumerator<Enum>(source, std::span(texts));
}

template <class Options>
constexpr auto limits_fieldset() {
    return fieldset{std::pair{"max_depth", &Options::max_depth},
                    std::pair{"max_entries", &Options::max_entries}};
}

} // namespace bq::format::detail

namespace bq::format {

constexpr std::array<detail::enumerator_text<line_ending>, 2> enumerators(type_tag<line_ending>) {
    return {{{"lf", line_ending::lf}, {"crlf", line_ending::crlf}}};
}

template <bq::detail::flexarray_codec::byte_tree Tree>
auto decode_tree(Tree&& source, type_tag<line_ending> tag)
    -> std::expected<line_ending, conversion_failure> {
    return detail::decode_tree(std::forward<Tree>(source), tag);
}

} // namespace bq::format
