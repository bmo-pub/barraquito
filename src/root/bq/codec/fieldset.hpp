#pragma once

#include <bq/codec.hpp>
#include <bq/codec/scalar.hpp>
#include <bq/codec/text.hpp>
#include <bq/detail/codec.hpp>

#include <expected>
#include <string_view>
#include <tuple>
#include <utility>

namespace bq {

template <class... Pairs>
class fieldset {
public:
    constexpr fieldset(Pairs... pairs) : pairs_(std::move(pairs)...) {}

    [[nodiscard]] constexpr bool contains(std::string_view key) const noexcept {
        return std::apply(
            [key](auto const&... pair) { return ((std::string_view(pair.first) == key) || ...); },
            pairs_);
    }

    template <class Struct, class Tree>
    std::expected<bool, conversion_failure> decode(std::string_view key, Tree const& value,
                                                   Struct& target) const {
        std::expected<bool, conversion_failure> result = false;
        std::apply(
            [&](auto const&... pair) {
                (void)((std::string_view(pair.first) == key &&
                        (result = decode_member(value, target, pair.second), true)) ||
                       ...);
            },
            pairs_);
        return result;
    }

private:
    template <class Tree, class Struct, class Member>
    static std::expected<bool, conversion_failure> decode_member(Tree const& value, Struct& target,
                                                                 Member Struct::* member) {
        return detail::decode<Member>(value).transform([&](auto&& decoded) {
            target.*member = std::forward<decltype(decoded)>(decoded);
            return true;
        });
    }

    std::tuple<Pairs...> pairs_;
};

template <class... Pairs>
fieldset(Pairs...) -> fieldset<Pairs...>;

template <class Struct, class Tree, class... Pairs>
std::expected<Struct, conversion_failure>
decode_fieldset(Tree const& tree, fieldset<Pairs...> const& fields, Struct defaults = {}) {
    for (auto const& [key, value] : tree.children()) {
        auto const decoded = fields.decode(key, value, defaults);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        if (!*decoded) {
            return std::unexpected(conversion_failure{conversion_reason::invalid_structure});
        }
    }
    return defaults;
}

} // namespace bq
