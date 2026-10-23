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
void decode_payload(...) = delete;

template <class = void>
void encode_payload(...) = delete;

using encode_result = std::expected<void, conversion_failure>;

template <class T>
inline constexpr bool is_decode_result = false;

template <class Result>
inline constexpr bool is_decode_result<std::expected<Result, conversion_failure>> = true;

template <class Payload, class Request>
concept decodable = requires(Payload&& payload) {
    requires is_decode_result<decltype(decode_payload(std::forward<Payload>(payload),
                                                      type_tag<Request>{}))>;
};

template <class Payload, class Request>
struct decode_result {};

template <class Payload, class Request>
    requires decodable<Payload, Request>
struct decode_result<Payload, Request> {
    using type = decltype(decode_payload(std::declval<Payload>(), type_tag<Request>{}));
};

template <class Request, class Payload>
constexpr auto decode(Payload&& payload) {
    return decode_payload(std::forward<Payload>(payload), type_tag<Request>{});
}

template <class Payload, class Value>
concept tagged_encodable = requires(Payload& payload, Value&& value) {
    {
        encode_payload(payload, std::forward<Value>(value), encode_tag{})
    } -> std::same_as<encode_result>;
};

template <class Payload, class Value>
concept untagged_encodable = requires(Payload& payload, Value&& value) {
    { encode_payload(payload, std::forward<Value>(value)) } -> std::same_as<encode_result>;
};

template <class Payload, class Value>
concept encodable = tagged_encodable<Payload, Value> || untagged_encodable<Payload, Value>;

template <class Payload, class Value>
constexpr encode_result encode(Payload& payload, Value&& value) {
    if constexpr (tagged_encodable<Payload, Value>) {
        return encode_payload(payload, std::forward<Value>(value), encode_tag{});
    } else {
        return encode_payload(payload, std::forward<Value>(value));
    }
}

} // namespace codec_lookup

using codec_lookup::decodable;
using codec_lookup::decode;
using codec_lookup::encodable;
using codec_lookup::encode;

template <class Payload, class Request>
using decoded_t = typename codec_lookup::decode_result<Payload, Request>::type::value_type;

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

template <class Payload, class Request>
using read_result_t = decltype(unwrap(std::declval<decoded_t<Payload, Request>>()));

template <class Fallback, class Result>
concept fallback_for =
    !std::same_as<std::remove_cvref_t<Fallback>, std::nullptr_t> &&
    !std::same_as<std::remove_cvref_t<Fallback>, std::nullopt_t> &&
    !path_like<std::remove_cvref_t<Fallback>> &&
    ((!std::is_reference_v<Result> && std::convertible_to<Fallback, Result>) ||
     (std::is_lvalue_reference_v<Result> && std::is_lvalue_reference_v<Fallback> &&
      std::convertible_to<std::remove_reference_t<Fallback>*, std::remove_reference_t<Result>*>));

} // namespace bq::detail
