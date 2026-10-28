#pragma once

#include <bq/codec.hpp>
#include <bq/path.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <functional>
#include <optional>
#include <type_traits>
#include <utility>

namespace bq::detail {

namespace codec_lookup {

// Templates keep MSVC's lookup dependent, so it finds codecs declared after this header.
template <class = void>
void decode_tree(...) = delete;

template <class = void>
void encode_tree(...) = delete;

using encode_result = std::expected<void, conversion_failure>;

template <class T>
inline constexpr bool is_decode_result = false;

template <class Result>
inline constexpr bool is_decode_result<std::expected<Result, conversion_failure>> = true;

template <class Tree, class Request>
concept decodable = requires(Tree&& tree) {
    requires is_decode_result<decltype(decode_tree(std::forward<Tree>(tree), type_tag<Request>{}))>;
};

template <class Tree, class Request>
struct decode_result {};

template <class Tree, class Request>
    requires decodable<Tree, Request>
struct decode_result<Tree, Request> {
    using type = decltype(decode_tree(std::declval<Tree>(), type_tag<Request>{}));
};

template <class Request, class Tree>
constexpr auto decode(Tree&& tree) {
    return decode_tree(std::forward<Tree>(tree), type_tag<Request>{});
}

template <class Tree, class Value>
concept encodable = requires(Tree& tree, Value&& value) {
    { encode_tree(tree, std::forward<Value>(value)) } -> std::same_as<encode_result>;
};

template <class Tree, class Value>
constexpr encode_result encode(Tree& tree, Value&& value) {
    return encode_tree(tree, std::forward<Value>(value));
}

} // namespace codec_lookup

using codec_lookup::decodable;
using codec_lookup::decode;
using codec_lookup::encodable;
using codec_lookup::encode;

template <class Tree, class Request>
using decoded_t = typename codec_lookup::decode_result<Tree, Request>::type::value_type;

template <class T>
inline constexpr bool is_reference_wrapper = false;

template <class U>
inline constexpr bool is_reference_wrapper<std::reference_wrapper<U>> = true;

template <class Result>
constexpr decltype(auto) unwrap(Result&& result) {
    if constexpr (is_reference_wrapper<std::remove_cvref_t<Result>>) {
        return result.get();
    } else {
        return std::remove_cvref_t<Result>(std::forward<Result>(result));
    }
}

template <class Tree, class Request>
using read_result_t = decltype(unwrap(std::declval<decoded_t<Tree, Request>>()));

template <class Fallback, class Result>
concept fallback_for =
    !std::same_as<std::remove_cvref_t<Fallback>, std::nullptr_t> &&
    !std::same_as<std::remove_cvref_t<Fallback>, std::nullopt_t> &&
    !path_like<std::remove_cvref_t<Fallback>> &&
    ((!std::is_reference_v<Result> && std::convertible_to<Fallback, Result>) ||
     (std::is_lvalue_reference_v<Result> && std::is_lvalue_reference_v<Fallback> &&
      std::convertible_to<std::remove_reference_t<Fallback>*, std::remove_reference_t<Result>*>));

} // namespace bq::detail
