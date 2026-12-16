#pragma once

// The rows of a Barraquito format that reads a whole file into a Document: text formats take a
// std::string, binary formats bytes.

#include "rows.hpp"

#include <format>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace bq::benchmark {

template <class Format>
using read_options_of = typename std::remove_cvref_t<Format>::read_options;

template <class Format>
using write_options_of = typename std::remove_cvref_t<Format>::write_options;

// Throws with the error code and offset when `result` holds an error.
template <class Result>
void check(Result const& result, std::string_view what) {
    if (!result) {
        throw std::runtime_error(std::format("{}: {} at offset {}", what,
                                             result.error().code.message(),
                                             result.error().offset));
    }
}

template <class Input>
Input as_input(bytes file) {
    if constexpr (std::is_same_v<Input, bytes>) {
        return file;
    } else {
        return Input(reinterpret_cast<char const*>(file.data()), file.size());
    }
}

template <class Input>
bytes as_bytes(Input content) {
    if constexpr (std::is_same_v<Input, bytes>) {
        return content;
    } else {
        auto const raw = std::as_bytes(std::span(content));
        return bytes(raw.begin(), raw.end());
    }
}

template <class Input>
auto view_of(Input const& input) {
    if constexpr (std::is_same_v<Input, bytes>) {
        return std::span<std::byte const>(input);
    } else {
        return std::string_view(input);
    }
}

template <class Input, class Format>
bq::doc read_document(Format const& format, Input const& input) {
    auto result = format.read(view_of(input), unlimited<read_options_of<Format>>());
    check(result, "read");
    return std::move(*result);
}

template <class Input, class Format>
Input write_document(Format const& format, bq::doc const& document) {
    Input out;
    check(format.write(document, sink(out)), "write");
    return out;
}

// `<name>:bq` and `<name>:bq-arena` loads of the input's file, `<name>:bq` save of its Document.
// Returns the file.
template <auto const& Format, class Input>
std::shared_ptr<Input const> add_bq_rows(std::string_view name, stem const& s, groups& out) {
    using options = read_options_of<decltype(Format)>;
    auto const file = std::make_shared<Input const>(
        as_input<Input>(read_file(s.in.files.at(std::string(name)))));
    auto const label = std::string(name);
    out.load.rows.push_back({label + ":bq", [file] {
                                 auto const result = Format.read(view_of(*file), unlimited<options>());
                                 do_not_optimize(&result);
                                 return result.has_value();
                             }});
    out.load.rows.push_back({label + ":bq-arena", [file] {
                                 return arena_read([&](auto allocator) {
                                     return Format.template read<bq::pmr::doc>(
                                         view_of(*file), unlimited<options>(), allocator);
                                 });
                             }});
    out.save.rows.push_back({label + ":bq", [document = s.document] {
                                 Input written;
                                 auto const end = Format.write(*document, sink(written));
                                 do_not_optimize(written.data());
                                 return end.has_value();
                             }});
    return file;
}

// The `<name>:bq-arena-reuse` load of `file`, with --diagnostics only.
template <auto const& Format, class Input>
void add_arena_reuse_row(std::string_view name, std::shared_ptr<Input const> const& file,
                         stem const& s, groups& out) {
    if (!s.options.diagnostics) {
        return;
    }
    using options = read_options_of<decltype(Format)>;
    out.load.rows.push_back(
        arena_reuse_row(std::string(name) + ":bq-arena-reuse", [file](auto allocator) {
            return Format.template read<bq::pmr::doc>(view_of(*file), unlimited<options>(),
                                                      allocator);
        }));
}

// The read and write of a measured_format: `Format` is the format object, such as bq::json.
template <auto const& Format, class Input>
bq::doc read_as(bytes const& file) {
    return read_document(Format, as_input<Input>(file));
}

template <auto const& Format, class Input>
bytes write_as(bq::doc const& document) {
    return as_bytes(write_document<Input>(Format, document));
}

// The measured_format of a Barraquito format with only the add_bq_rows rows.
template <auto const& Format, class Input>
measured_format plain_format(std::string_view name) {
    return {name, read_as<Format, Input>, write_as<Format, Input>,
            [](std::string_view name, stem const& s, groups& out) {
                add_bq_rows<Format, Input>(name, s, out);
            }};
}

} // namespace bq::benchmark
