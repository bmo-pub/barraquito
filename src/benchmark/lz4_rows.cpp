// json+lz4 and msgpack+lz4: the format's file in an LZ4 frame (lz4_frames.hpp). Never a source.

#include "bq_rows.hpp"
#include "libraries.hpp"
#include "lz4_frames.hpp"

#if BQ_FORMAT_JSON
#include <bq/format/json.hpp>
#endif
#if BQ_FORMAT_MSGPACK
#include <bq/format/msgpack.hpp>
#endif

#include <memory>
#include <span>
#include <string>

namespace bq::benchmark {

namespace {

template <auto const& Format, class Input>
bytes write_compressed(bq::doc const& document) {
    auto const plain = write_document<Input>(Format, document);
    return lz4_compress(std::as_bytes(std::span(plain)));
}

// `<name>:<library>` load (decompress, then parse) and save (write the library's DOM, parsed
// once, then compress).
template <class Plain, class Input>
void add_compressed_library_rows(std::vector<library<Input>> const& libraries,
                                 std::string_view name, std::shared_ptr<bytes const> const& file,
                                 groups& out) {
    std::shared_ptr<Plain const> plain;
    for (auto const& one : libraries) {
        auto const label = std::string(name) + ":" + one.name;
        out.load.rows.push_back({label, [file, read = one.read] {
                                     Plain text;
                                     return lz4_decompress(*file, text) &&
                                            read(Input(text.data(), text.size()));
                                 }});
        if (!one.bind_write) {
            continue;
        }
        if (!plain) {
            auto decompressed = std::make_shared<Plain>();
            if (!lz4_decompress(*file, *decompressed)) {
                decompressed->clear();
            }
            plain = std::move(decompressed);
        }
        out.save.rows.push_back(
            {label, [plain, write = one.bind_write(Input(plain->data(), plain->size()))] {
                 return write && write([](std::span<std::byte const> data) {
                            auto const compressed = lz4_compress(data);
                            do_not_optimize(compressed.data());
                        });
             }});
    }
}

// `<name>:bq` load (decompress, then read) and save (write, then compress). Returns the file.
template <auto const& Format, class Input>
std::shared_ptr<bytes const> add_compressed_rows(std::string_view name, stem const& s,
                                                 groups& out) {
    auto const file = std::make_shared<bytes const>(read_file(s.in.files.at(std::string(name))));
    auto const label = std::string(name) + ":bq";
    out.load.rows.push_back({label, [file] {
                                 Input plain;
                                 if (!lz4_decompress(*file, plain)) {
                                     return false;
                                 }
                                 auto const result = Format.read(
                                     view_of(plain), unlimited<read_options_of<decltype(Format)>>());
                                 do_not_optimize(&result);
                                 return result.has_value();
                             }});
    out.save.rows.push_back({label, [document = s.document] {
                                 Input plain;
                                 if (!Format.write(*document, sink(plain))) {
                                     return false;
                                 }
                                 auto const written = lz4_compress(std::as_bytes(std::span(plain)));
                                 do_not_optimize(written.data());
                                 return true;
                             }});
    return file;
}

} // namespace

#if BQ_FORMAT_JSON
measured_format json_lz4_format() {
    return {"json+lz4", nullptr, write_compressed<bq::json, std::string>,
            [](std::string_view name, stem const& s, groups& out) {
                auto const file = add_compressed_rows<bq::json, std::string>(name, s, out);
                add_compressed_library_rows<std::string>(json_libraries(), name, file, out);
            }};
}
#endif

#if BQ_FORMAT_MSGPACK
measured_format msgpack_lz4_format() {
    return {"msgpack+lz4", nullptr, write_compressed<bq::msgpack, bytes>,
            [](std::string_view name, stem const& s, groups& out) {
                auto const file = add_compressed_rows<bq::msgpack, bytes>(name, s, out);
                add_compressed_library_rows<bytes>(msgpack_libraries(), name, file, out);
            }};
}
#endif

} // namespace bq::benchmark
