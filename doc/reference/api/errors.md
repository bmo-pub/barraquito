# Errors

An index of the errors that Barraquito reports. Each row links to the page with the full rules.

## Exceptions

| Type | Base | Thrown by | Details |
|---|---|---|---|
| `bq::resolution_error` | `std::out_of_range` | `at`, `t[p]`, required `as<T>(path)` and `put(path, …)` when a Path does not resolve | `reason()` (`bq::resolution_errc`), `depth()`; see [Paths](path.md#bqresolution_error) |
| `bq::locator_syntax_error` | `std::invalid_argument` | every operation that uses a malformed Locator, also `find` and `erase` | `offset()`; see [Locators](path.md#locators-segments-from-text) |
| `bq::conversion_error` | `std::runtime_error` | required `as<T>()` and `put()` when a Codec fails | `reason()` (`bq::conversion_reason`); see [Payload conversion](payload_conversion.md#errors) |
| `bq::merge_error` | `std::runtime_error` | `merge` | `reason()` (`bq::merge_errc`), `depth()`; see [`bq::tree`](tree.md#merge-a-tree) |
| `bq::flexarray_cast_error` | `std::runtime_error` | `bq::flexarray_cast` | `reason()` (`bq::flexarray_cast_errc`); see [Flexarray](flexarray.md#checks-and-failures) |
| `bq::format::exception` | `std::system_error` | every call of `bq::mux` and `bq::pmr::mux` | `error()` (`bq::format::mux::error`); see [Multiplexer](../formats/mux.md#errors) |
| `bq::base_decode_exception` | `std::runtime_error` | iteration of `bq::views::base_decode` | `error()` (`bq::base_decode_error`); see [Base Encodings](base_encoding.md#decoding) |
| `std::filesystem::filesystem_error` | | the `bq::mapped_file` constructors without `std::error_code&` | see [`bq::mapped_file`](mapped_file.md#errors) |
| `std::length_error` | | a Flexarray count above `max_size()` | see [Flexarray](flexarray.md#owner) |
| `std::bad_alloc`, or what the memory resource throws | | any allocation | passes through every API, also the `std::expected` APIs |

## Returned errors

| Type | Returned by | Details |
|---|---|---|
| `bq::conversion_failure` (holds a `bq::conversion_reason`) | Codecs: `decode_tree`, `encode_tree` | see [Codecs](codecs.md#codec-contract) |
| `<format>::read_error`, `<format>::write_error` | `read` and `write` of the static Format objects (`bq::json`, `bq::bqd`, …) | see [Formats: common rules](../formats/common.md#errors) |
| `bq::format::yaml::dereference_errc` | `bq::format::yaml::dereference` | see [YAML](../formats/yaml.md#dereferencing) |
| `bq::base_encode_error`, `bq::base_decode_error` | `bq::base_encode`, `bq::base_decode`, `bq::base_decoded_size` | see [Base Encodings](base_encoding.md) |
| `std::error_code` | the `bq::mapped_file` constructors with `std::error_code&` | see [`bq::mapped_file`](mapped_file.md#error-codes) |
| `nullptr`, `std::nullopt`, a fallback, `false` | `find`, optional and fallback `as`, `erase` | see [Paths](path.md) and [Payload conversion](payload_conversion.md#tree-api) |

## Codes

| Enum | Values |
|---|---|
| `bq::resolution_errc` | `missing`, `ambiguous`, `out_of_range`, `exists`, `creation_not_allowed` |
| `bq::conversion_reason` | `incompatible_size`, `insufficient_alignment`, `invalid_text`, `out_of_range`, `missing_field`, `invalid_structure` |
| `bq::merge_errc` | `repeated_source_key`, `ambiguous_destination` |
| `bq::flexarray_cast_errc` | `incompatible_size`, `insufficient_alignment` |
| `bq::format::errc` (conditions) | `syntax`, `depth_limit`, `entry_limit`, `size_limit`, `invalid_text`, `unsupported`, `invalid_value`, `sink_full` |
| `bq::format::mux::errc` | `unknown_format`, `unknown_profile`, `profile_mismatch`, `undetected_format`, `unknown_setting`, `invalid_setting`, `unsupported_tree` |
| `bq::base_decode_errc` | `invalid_character`, `incomplete_group`, `nonzero_pad_bits`, `invalid_padding`, `data_after_padding`, `sink_full` |
| `bq::base_encode_errc` | `sink_full` |

Format error codes (`bq::format::<name>::read_errc` and `write_errc`) are on each Format's page.
Compare a Format code with a condition through `std::error_code`:
`error.code == bq::format::errc::depth_limit`.

## Error names

Every Format code (`read_errc`, `write_errc`, `bq::format::yaml::dereference_errc`), every
`bq::format::mux::errc` code and every `bq::format::errc` condition has a stable name: the
spelling of its enumerator. The category name and the error name together identify the error, for example
`"bq.json.read"` and `"unexpected_end"`. Use them where an error must be identified by text, for
example in a language binding.

| Declaration | Details |
|---|---|
| `std::string_view bq::format::error_name(std::error_code code) noexcept` | the name of `code`; an empty string for an unknown value or a category that is not Barraquito's |
| `class bq::format::error_category : public std::error_category` | the base of every Barraquito error category; `virtual std::string_view error_name(int value) const noexcept` returns the name, or an empty string for an unknown value |

```cpp
std::string_view const name = bq::format::error_name(error.code); // "unexpected_end"
bool const barraquito_error =
    dynamic_cast<bq::format::error_category const*>(&error.code.category()) != nullptr;
```

Names are API: a renamed enumerator is a breaking change.

## Error policies

- **Tree operations** throw for required operations and return a null, empty or fallback result
  for the `find`, optional and fallback forms. The optional and fallback forms do not catch
  Locator syntax errors, allocation failures or exceptions from user code.
- **Static Format objects** return `std::expected` and never throw, except for allocation
  failures.
- **The Multiplexer** always throws `bq::format::exception`.
- **Partial changes stay.** `t[p]`, `put(path, …)` and `merge` are not transactional. When they
  fail, the changes made before the failure stay in the Tree.
