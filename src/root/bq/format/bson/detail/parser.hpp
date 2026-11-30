#pragma once

#include <bq/format/bson/error.hpp>
#include <bq/format/detail/binary/endian.hpp>
#include <bq/format/detail/binary/source.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/detail/text_check.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace bq::format::bson::detail {

enum class element_type : std::uint8_t {
    double_value = 0x01,
    string = 0x02,
    document = 0x03,
    array = 0x04,
    binary = 0x05,
    undefined = 0x06,
    object_id = 0x07,
    boolean = 0x08,
    utc_datetime = 0x09,
    null = 0x0A,
    regex = 0x0B,
    db_pointer = 0x0C,
    javascript = 0x0D,
    symbol = 0x0E,
    javascript_with_scope = 0x0F,
    int32 = 0x10,
    timestamp = 0x11,
    int64 = 0x12,
    decimal128 = 0x13,
    min_key = 0xFF,
    max_key = 0x7F,
};

constexpr bool is_element_type(std::uint8_t type) noexcept {
    return (type >= 0x01 && type <= 0x13) || type == 0xFF || type == 0x7F;
}

inline constexpr std::uint8_t old_binary_subtype = 2;

inline constexpr std::size_t object_id_size = 12;
inline constexpr std::size_t decimal128_size = 16;

inline std::uint64_t little_endian_value(std::string_view bytes) noexcept {
    format::detail::binary::contiguous_source source(bytes.data(), bytes.size());
    std::uint64_t value;
    (void)format::detail::binary::load_little(source, bytes.size(), value);
    return value;
}

inline void append_little_endian(std::string& bytes, std::size_t size, std::uint64_t value) {
    struct string_sink {
        std::string& bytes;
        bool put(std::uint8_t byte) {
            bytes.push_back(static_cast<char>(byte));
            return true;
        }
    } sink{bytes};
    (void)format::detail::binary::store_little(sink, size, value);
}

struct parse_failure {
    bq::format::bson::read_errc errc = bq::format::bson::read_errc::syntax;
    std::size_t offset = 0;
};

// Builder protocol. Each call returns false only when `max_entries` is exceeded.
//   begin_root(), begin_document(key, is_array), end_document() (also for the root),
//   string(key, type, text)        string, javascript, symbol
//   fixed(key, type, bytes)        double, ObjectId, bool, datetime, int32, timestamp, int64,
//                                  decimal128: the little-endian value bytes
//   binary(key, subtype, bytes)    subtype 2: the bytes after the inner size
//   empty(key, type)               undefined, null, min key, max key
//   regex(key, pattern, options)
//   raw(key, type, bytes)          DBPointer, code with scope: every value byte after the key
// Views are valid until the next call.
struct validating_builder {
    bool begin_root() noexcept { return true; }
    bool begin_document(std::string_view, bool) noexcept { return true; }
    bool end_document() noexcept { return true; }
    bool string(std::string_view, element_type, std::string_view) noexcept { return true; }
    bool fixed(std::string_view, element_type, std::string_view) noexcept { return true; }
    bool binary(std::string_view, std::uint8_t, std::string_view) noexcept { return true; }
    bool empty(std::string_view, element_type) noexcept { return true; }
    bool regex(std::string_view, std::string_view, std::string_view) noexcept { return true; }
    bool raw(std::string_view, element_type, std::string_view) noexcept { return true; }
};

// ADR 0033, 0037: the BSON element loop, over the binary sources.
template <class Source, class Builder>
class parser {
    using read_errc = bq::format::bson::read_errc;

public:
    // `limit`: the offset that values may not pass outside any document.
    parser(Source& source, Builder& builder, std::size_t max_depth,
           std::size_t limit = std::numeric_limits<std::size_t>::max())
        : source_(source), builder_(builder), depth_(max_depth), limit_(limit) {}

    bool parse() { return root_document() && elements() && at_end(); }

    // The content of a code with scope after its total size: a string, then a document.
    bool scope() {
        std::string_view code;
        return string_value(value_, code) && root_document() && elements() && at_end();
    }

    parse_failure const& failure() const noexcept { return failure_; }

private:
    struct frame {
        std::size_t end;
    };

    bool fail(read_errc errc, std::size_t offset) {
        failure_ = {errc, offset};
        return false;
    }

    bool built(bool ok, std::size_t element_at) {
        return ok || fail(read_errc::entry_limit, element_at);
    }

    std::size_t limit() const noexcept { return frames_.empty() ? limit_ : frames_.back().end; }

    bool within(std::uint64_t size, std::size_t at) {
        return size <= limit() - source_.offset() || fail(read_errc::syntax, at);
    }

    bool available(std::uint64_t size) {
        auto const remaining = source_.remaining();
        return !remaining || size <= *remaining ||
               fail(read_errc::unexpected_end, source_.offset() + *remaining);
    }

    bool take(std::uint8_t& byte) {
        return source_.take(byte) || fail(read_errc::unexpected_end, source_.offset());
    }

    bool int32_field(std::size_t at, std::int32_t& value) {
        std::uint64_t bits;
        if (!within(4, at)) {
            return false;
        }
        if (!format::detail::binary::load_little(source_, 4, bits)) {
            return fail(read_errc::unexpected_end, source_.offset());
        }
        value = static_cast<std::int32_t>(static_cast<std::uint32_t>(bits));
        return true;
    }

    bool read_bytes(std::size_t size, std::string& buffer, std::string_view& out) {
        if constexpr (Source::viewable) {
            if (!source_.view(size, out)) {
                return fail(read_errc::unexpected_end, source_.offset());
            }
        } else {
            buffer.clear();
            if (!source_.append(size, buffer)) {
                return fail(read_errc::unexpected_end, source_.offset());
            }
            out = buffer;
        }
        return true;
    }

    bool utf8(std::string_view text, std::size_t at) {
        auto const invalid = format::detail::first_invalid_utf8(text);
        return !invalid || fail(read_errc::syntax, at + *invalid);
    }

    bool cstring(std::string& buffer, std::string_view& out) {
        auto const at = source_.offset();
        auto const end = limit();
        buffer.clear();
        while (true) {
            if (source_.offset() >= end) {
                return fail(read_errc::syntax, at);
            }
            std::uint8_t byte;
            if (!take(byte)) {
                return false;
            }
            if (byte == 0) {
                break;
            }
            buffer.push_back(static_cast<char>(byte));
        }
        out = buffer;
        return utf8(out, at);
    }

    bool string_value(std::string& buffer, std::string_view& out) {
        auto const at = source_.offset();
        std::int32_t size;
        if (!int32_field(at, size)) {
            return false;
        }
        if (size < 1) {
            return fail(read_errc::syntax, at);
        }
        std::string_view bytes;
        if (!within(static_cast<std::uint64_t>(size), at) ||
            !read_bytes(static_cast<std::size_t>(size), buffer, bytes)) {
            return false;
        }
        auto const start = source_.offset() - bytes.size();
        if (bytes.back() != '\0') {
            return fail(read_errc::syntax, source_.offset() - 1);
        }
        out = bytes.substr(0, bytes.size() - 1);
        return utf8(out, start);
    }

    bool root_document() {
        std::int32_t size;
        auto const at = source_.offset();
        if (!document_size(size) || !available(static_cast<std::uint64_t>(size) - 4)) {
            return false;
        }
        if (!depth_.enter()) {
            return fail(read_errc::depth_limit, at);
        }
        frames_.push_back({at + static_cast<std::size_t>(size) - 1});
        return builder_.begin_root();
    }

    // The int32 size of a document: at least 5, its content within the enclosing limit.
    bool document_size(std::int32_t& size) {
        auto const at = source_.offset();
        if (!int32_field(at, size)) {
            return false;
        }
        if (size < 5) {
            return fail(read_errc::syntax, at);
        }
        return within(static_cast<std::uint64_t>(size) - 4, at);
    }

    bool elements() {
        while (!frames_.empty()) {
            auto const at = source_.offset();
            std::uint8_t type;
            if (!take(type)) {
                return false;
            }
            if (at == frames_.back().end) {
                if (type != 0) {
                    return fail(read_errc::syntax, at);
                }
                frames_.pop_back();
                depth_.leave();
                builder_.end_document();
                continue;
            }
            if (!is_element_type(type)) {
                return fail(read_errc::syntax, at);
            }
            std::string_view key;
            if (!cstring(key_, key) || !value(static_cast<element_type>(type), key, at)) {
                return false;
            }
        }
        return true;
    }

    bool at_end() { return source_.empty() || fail(read_errc::trailing_data, source_.offset()); }

    bool value(element_type type, std::string_view key, std::size_t element_at) {
        switch (type) {
        case element_type::double_value:
        case element_type::utc_datetime:
        case element_type::timestamp:
        case element_type::int64:
            return fixed(type, key, element_at, 8);
        case element_type::int32:
            return fixed(type, key, element_at, 4);
        case element_type::object_id:
            return fixed(type, key, element_at, object_id_size);
        case element_type::decimal128:
            return fixed(type, key, element_at, decimal128_size);
        case element_type::boolean:
            return boolean(key, element_at);
        case element_type::string:
        case element_type::javascript:
        case element_type::symbol: {
            std::string_view text;
            return string_value(value_, text) &&
                   built(builder_.string(key, type, text), element_at);
        }
        case element_type::document:
        case element_type::array:
            return nested(type == element_type::array, key, element_at);
        case element_type::binary:
            return binary(key, element_at);
        case element_type::undefined:
        case element_type::null:
        case element_type::min_key:
        case element_type::max_key:
            return built(builder_.empty(key, type), element_at);
        case element_type::regex: {
            std::string_view pattern;
            std::string_view options;
            return cstring(value_, pattern) && cstring(options_, options) &&
                   built(builder_.regex(key, pattern, options), element_at);
        }
        case element_type::db_pointer:
            return db_pointer(key, element_at);
        case element_type::javascript_with_scope:
            return code_with_scope(key, element_at);
        }
        return fail(read_errc::syntax, element_at);
    }

    bool fixed(element_type type, std::string_view key, std::size_t element_at, std::size_t size) {
        std::string_view bytes;
        return within(size, source_.offset()) && read_bytes(size, value_, bytes) &&
               built(builder_.fixed(key, type, bytes), element_at);
    }

    bool boolean(std::string_view key, std::size_t element_at) {
        auto const at = source_.offset();
        std::uint8_t byte;
        if (!within(1, at) || !take(byte)) {
            return false;
        }
        if (byte > 1) {
            return fail(read_errc::syntax, at);
        }
        char const value = static_cast<char>(byte);
        return built(builder_.fixed(key, element_type::boolean, {&value, 1}), element_at);
    }

    bool nested(bool array, std::string_view key, std::size_t element_at) {
        std::int32_t size;
        auto const at = source_.offset();
        if (!document_size(size)) {
            return false;
        }
        if (!depth_.enter()) {
            return fail(read_errc::depth_limit, at);
        }
        if (!builder_.begin_document(key, array)) {
            return fail(read_errc::entry_limit, element_at);
        }
        frames_.push_back({at + static_cast<std::size_t>(size) - 1});
        return true;
    }

    bool binary(std::string_view key, std::size_t element_at) {
        auto const at = source_.offset();
        std::int32_t size;
        if (!int32_field(at, size)) {
            return false;
        }
        if (size < 0) {
            return fail(read_errc::syntax, at);
        }
        std::uint8_t subtype;
        if (!within(1 + static_cast<std::uint64_t>(size), at) || !take(subtype)) {
            return false;
        }
        if (subtype == old_binary_subtype) {
            auto const inner_at = source_.offset();
            std::int32_t inner;
            if (size < 4) {
                return fail(read_errc::syntax, inner_at);
            }
            if (!int32_field(inner_at, inner)) {
                return false;
            }
            if (inner != size - 4) {
                return fail(read_errc::syntax, inner_at);
            }
            size = inner;
        }
        std::string_view bytes;
        return read_bytes(static_cast<std::size_t>(size), value_, bytes) &&
               built(builder_.binary(key, subtype, bytes), element_at);
    }

    bool db_pointer(std::string_view key, std::size_t element_at) {
        std::string_view text;
        if (!string_value(value_, text)) {
            return false;
        }
        raw_.clear();
        append_little_endian(raw_, 4, text.size() + 1);
        raw_.append(text);
        raw_.push_back('\0');
        std::string_view id;
        if (!within(object_id_size, source_.offset()) ||
            !read_bytes(object_id_size, object_id_, id)) {
            return false;
        }
        raw_.append(id);
        return built(builder_.raw(key, element_type::db_pointer, raw_), element_at);
    }

    // The string and the scope document are checked in full and must fill the total size.
    bool code_with_scope(std::string_view key, std::size_t element_at) {
        constexpr std::int32_t smallest = 4 + 5 + 5;
        auto const at = source_.offset();
        std::int32_t total;
        if (!int32_field(at, total)) {
            return false;
        }
        if (total < smallest) {
            return fail(read_errc::syntax, at);
        }
        auto const content = static_cast<std::size_t>(total) - 4;
        std::string_view body;
        if (!within(content, at) || !read_bytes(content, scope_, body)) {
            return false;
        }
        format::detail::binary::contiguous_source scope_source(body.data(), body.size());
        validating_builder validator;
        parser<format::detail::binary::contiguous_source, validating_builder> scope_parser(
            scope_source, validator, 0, body.size());
        if (!scope_parser.scope()) {
            auto const& inner = scope_parser.failure();
            return inner.errc == read_errc::syntax ? fail(read_errc::syntax, at + 4 + inner.offset)
                                                   : fail(read_errc::syntax, at);
        }
        raw_.clear();
        append_little_endian(raw_, 4, static_cast<std::uint32_t>(total));
        raw_.append(body);
        return built(builder_.raw(key, element_type::javascript_with_scope, raw_), element_at);
    }

    Source& source_;
    Builder& builder_;
    format::detail::depth_limit depth_;
    std::size_t limit_;
    std::vector<frame> frames_;
    std::string key_;
    std::string value_;
    std::string options_;
    std::string object_id_;
    std::string scope_;
    std::string raw_;
    parse_failure failure_;
};

} // namespace bq::format::bson::detail
