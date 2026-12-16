#pragma once

// The third-party libraries (baselines). Each adapter builds only with its format and, for the
// optional ones, its dependency in dep/ (group benchmark of build/deps.py).

#include "rows.hpp"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bq::benchmark {

// Gets the written file while it is alive.
using written = std::function<void(std::span<std::byte const>)>;

// A writer bound to a DOM that was parsed before timing; each call writes into new memory.
using bound_write = std::function<bool(written const& then)>;

template <class Input>
struct library {
    std::string name;
    std::string version;
    // Parse into the library's DOM and destroy it. The JSON and XML parsers also decode the
    // base64 binary values, as the bq readers do.
    std::function<bool(Input)> read;
    // Empty when the library has no save row.
    std::function<bound_write(Input)> bind_write;
};

using text_library = library<std::string_view>;
using binary_library = library<std::span<std::byte const>>;

std::vector<text_library> json_libraries();
std::vector<binary_library> msgpack_libraries();
std::vector<text_library> xml_libraries();

// "<name> <version>" of the libraries in this build.
std::vector<std::string> baseline_versions();
// "<name> (<what is missing>)" of the libraries not in this build.
std::vector<std::string> missing_baselines();

bool decode_base64(std::string_view text, bytes& out);

// Decodes each base64 binary value under `root` into new memory, as the bq readers do.
// `b64_text(node)` is the base64 text of a binary value, or nothing for another node;
// `for_each_child(node, visit)` calls `visit` on each child of `node`.
template <class Node, class B64Text, class ForEachChild>
void decode_payloads(Node const& root, B64Text const& b64_text,
                     ForEachChild const& for_each_child) {
    std::vector<bytes> payloads;
    auto const visit = [&](this auto const& self, Node const& node) -> void {
        if (std::optional<std::string_view> const text = b64_text(node)) {
            decode_base64(*text, payloads.emplace_back());
            return;
        }
        for_each_child(node, self);
    };
    visit(root);
    do_not_optimize(payloads.data());
}

// `<format>:<library>` load and save rows for `file`, the input's file of that format.
template <class Input, class File>
void add_library_rows(std::vector<library<Input>> const& libraries, std::string_view format,
                      std::shared_ptr<File const> const& file, groups& out) {
    auto const input = Input(file->data(), file->size());
    for (auto const& one : libraries) {
        auto const label = std::string(format) + ":" + one.name;
        out.load.rows.push_back({label, [file, input, read = one.read] { return read(input); }});
        if (!one.bind_write) {
            continue;
        }
        out.save.rows.push_back({label, [file, write = one.bind_write(input)] {
                                     return write && write([](std::span<std::byte const> data) {
                                                do_not_optimize(data.data());
                                            });
                                 }});
    }
}

} // namespace bq::benchmark
