# Base Encodings: `bq::base_encode` and `bq::base_decode`

`#include <bq/base_encoding.hpp>`

A **Base Encoding** spells bytes as text in a fixed alphabet of 2^k characters, for example base64
or hex. The Formats use it for binary Payloads. The functions are `constexpr` and work on any byte
range.

```cpp
using namespace std::string_view_literals;

std::string text;
std::ranges::copy("foobar"sv | bq::views::base_encode<bq::base64>, std::back_inserter(text));
// text == "Zm9vYmFy"

std::vector<std::byte> bytes;
auto const result = bq::base_decode<bq::base64>(
    "Zm9vYmE="sv, std::ranges::subrange(std::back_inserter(bytes), std::unreachable_sentinel));
// result.has_value(), bytes holds "fooba"

auto const size = bq::base_decoded_size<bq::base64>("Zm9vYmE="sv);   // 5
```

## Alphabets

```cpp
struct base_alphabet {
    consteval base_alphabet(std::string_view characters,
                            std::optional<char> pad = {},
                            std::string_view alias_pairs = {});
};

inline constexpr base_alphabet base64{"A…Za…z0…9+/", '='};                  // RFC 4648
inline constexpr base_alphabet base16{"0123456789ABCDEF", std::nullopt, "aAbBcCdDeEfF"};
```

- `characters` has 2, 4, 8, 16, 32 or 64 characters. Character `i` encodes the value `i`.
- `pad` is the padding character, if the alphabet has one.
- `alias_pairs` holds pairs of an alias and a character of the alphabet. The decoder reads the
  alias as that character. `base16` reads lowercase digits.
- Space, tab, CR and LF cannot be in an alphabet. The decoder ignores them.
- A repeated character, an alphabet size that is not a power of two from 2 to 64, or a bad alias
  pair does not compile.

An alphabet is a template argument: `bq::base_encode<bq::base64>`. You can define your own:

```cpp
inline constexpr bq::base_alphabet base32{"ABCDEFGHIJKLMNOPQRSTUVWXYZ234567", '='};
```

## Encoding

```cpp
struct base_encode_options {
    bool pad = false;                         // write padding characters, if the alphabet has one
    std::size_t line_length = 0;              // characters per line; 0 = one line
    base_line_break line_break = base_line_break::lf;   // lf or crlf
};

template <base_alphabet A>
std::expected<borrowed_iterator_t<R>, base_encode_error>
base_encode(I&& bytes, R&& out, base_encode_options options = {});

template <base_alphabet A>
std::size_t base_encoded_size(std::size_t bytes, base_encode_options options = {}) noexcept;

namespace views {
template <base_alphabet A> inline constexpr /*adaptor*/ base_encode;   // | base_encode<A>
}                                                                       // | base_encode<A>(options)
```

- `bytes` is an input range of `std::byte`, `char`, `unsigned char` or `signed char`. `out` is an
  output range of `char`.
- `base_encode` returns the end of the written characters. When `out` is full, it returns
  `base_encode_error{base_encode_errc::sink_full, offset}`; `offset` is the number of input bytes
  encoded.
- `base_encoded_size` gives the exact number of characters, line breaks included. No line break
  follows the last character.
- `views::base_encode<A>` is a lazy range adaptor. Its element type is `char`. It is a forward range
  and a sized range when the input is a forward range and a sized range, and a borrowed range
  when the input is.

## Decoding

```cpp
template <base_alphabet A>
std::expected<borrowed_iterator_t<R>, base_decode_error> base_decode(I&& text, R&& out);

template <base_alphabet A>
std::expected<std::size_t, base_decode_error> base_decoded_size(I&& text);

namespace views {
template <base_alphabet A> inline constexpr /*adaptor*/ base_decode;   // | base_decode<A>
}
```

- `text` is an input range of `char`. `out` is an output range of `std::byte`.
- `base_decoded_size` runs the decoder without output. It gives the same error as `base_decode`.
- `views::base_decode<A>` is a lazy range adaptor of `std::byte`. It throws
  `bq::base_decode_exception` (a `std::runtime_error`, with `error()`) when the iteration reaches
  an error.
- The decoder ignores space, tab, CR and LF anywhere. Padding is optional. When present, it must be
  complete.

| `base_decode_errc` | Meaning |
|---|---|
| `invalid_character` | a character that is not in the alphabet, not an alias and not white space |
| `incomplete_group` | the last group has too few characters to hold a byte |
| `nonzero_pad_bits` | the unused bits of the last character are not zero |
| `invalid_padding` | padding in the wrong place, or too much or too little padding |
| `data_after_padding` | a character of the alphabet after the padding |
| `sink_full` | `out` is full |

`base_decode_error` holds `errc` and `offset`, the position in `text`.
