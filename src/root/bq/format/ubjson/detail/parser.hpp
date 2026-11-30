#pragma once

#include <bq/format/detail/binary/item_head.hpp>
#include <bq/format/detail/binary/parser.hpp>
#include <bq/format/detail/binary/source.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/ubjson/detail/codec.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::ubjson::detail {

// ADR 0033, 0036: the UBJSON item loop. It drives a shared reader through its protocol.
// `KeepPacked`: every fixed-width packed array is one value; else only `[$U#`.
template <class Source, class Reader, bool KeepPacked = false>
class parser {
    using item_head = binary::item_head;
    using item_kind = binary::item_kind;
    using item_position = binary::item_position;
    using parse_errc = binary::parse_errc;

public:
    parser(Source& source, Reader& reader, std::size_t max_depth)
        : source_(source), reader_(reader), depth_(max_depth) {}

    bool parse() {
        while (!done_) {
            if (!frames_.empty() && frames_.back().counted && frames_.back().remaining == 0) {
                if (!close_container()) {
                    return false;
                }
            } else if (!item()) {
                return false;
            }
        }
        std::uint8_t byte;
        while (true) {
            auto const at = source_.offset();
            if (!source_.take(byte)) {
                return true;
            }
            if (byte != markers::no_op) {
                return fail(parse_errc::trailing_data, at);
            }
        }
    }

    binary::parse_failure const& failure() const noexcept { return failure_; }

private:
    struct frame {
        std::uint64_t remaining;
        std::uint8_t type;
        bool counted;
        bool map;
        bool key_next;
    };

    struct marker_at {
        std::uint8_t marker;
        std::size_t offset;
    };

    bool item() {
        bool const typed = !frames_.empty() && frames_.back().type != untyped;
        if (!frames_.empty() && frames_.back().map && frames_.back().key_next) {
            return key(typed);
        }
        if (typed) {
            return value({frames_.back().type, source_.offset()});
        }
        auto const next = next_marker();
        return next && value(*next);
    }

    bool key(bool typed) {
        auto const next = typed ? take_marker() : next_marker();
        if (!next) {
            return false;
        }
        if (next->marker == markers::object_end && !frames_.back().counted) {
            return close_container();
        }
        if (!is_integer_marker(next->marker)) {
            return fail(parse_errc::syntax, next->offset);
        }
        std::uint64_t size = 0;
        if (!length_after(next->marker, size, next->offset)) {
            return false;
        }
        item_head head{item_kind::text_string, size};
        return string(head, item_position::key, next->offset);
    }

    bool value(marker_at const& at) {
        bool const has_length =
            at.marker == markers::string || at.marker == markers::high_precision;
        auto const syntax_at = has_length ? source_.offset() : at.offset;
        item_head head;
        if (!decoded(codec::decode_value(source_, at.marker, head), syntax_at)) {
            return false;
        }
        if (head.kind == item_kind::break_stop) {
            return end_marker(head, at.offset);
        }
        if (binary::is_container(head.kind)) {
            return container(head, at.offset);
        }
        if (head.kind == item_kind::text_string) {
            return string(head, item_position::value, at.offset);
        }
        return (reader_.scalar(item_position::value, head, {}) || reader_failed(at.offset)) &&
               item_done();
    }

    bool end_marker(item_head const& head, std::size_t at) {
        if (frames_.empty() || frames_.back().counted || frames_.back().map ||
            head.argument != binary::array_end) {
            return fail(parse_errc::syntax, at);
        }
        return close_container();
    }

    bool container(item_head head, std::size_t at) {
        bool const map = head.kind == item_kind::map;
        std::uint8_t type = untyped;
        auto style = take_marker();
        if (!style) {
            return false;
        }
        if (style->marker == markers::type) {
            auto const type_marker = take_marker();
            if (!type_marker) {
                return false;
            }
            if (!is_type_marker(type_marker->marker)) {
                return fail(parse_errc::syntax, type_marker->offset);
            }
            type = type_marker->marker;
            style = take_marker();
            if (!style) {
                return false;
            }
            if (style->marker != markers::count) {
                return fail(parse_errc::syntax, style->offset);
            }
        }
        if (style->marker == markers::count) {
            auto const count_at = source_.offset();
            if (!decoded(codec::decode_length(source_, head.argument), count_at)) {
                return false;
            }
            head.indefinite = false;
            if (!map && (type == markers::uint8 || (KeepPacked && is_packed_type(type)))) {
                return packed(type, head.argument, at);
            }
        } else {
            pending_ = style;
        }
        if (!depth_.enter()) {
            return fail(parse_errc::depth_limit, at);
        }
        if (!reader_.begin_container(head, {})) {
            return reader_failed(at);
        }
        std::size_t const minimum = type == untyped ? 1 : value_marker_of(type).width;
        if (!head.indefinite && minimum != 0 &&
            !binary::count_fits(source_, head.argument, minimum)) {
            return unexpected_end();
        }
        frames_.push_back({head.argument, type, !head.indefinite, map, true});
        return true;
    }

    bool packed(std::uint8_t type, std::uint64_t count, std::size_t at) {
        auto const width = value_marker_of(type).width;
        if (count > std::numeric_limits<std::uint64_t>::max() / width) {
            return unexpected_end();
        }
        auto const first = source_.offset();
        std::string_view bytes;
        if (!definite_bytes(count * width, bytes)) {
            return false;
        }
        if (type == markers::character && !is_ascii(bytes)) {
            return fail(parse_errc::syntax, first + first_non_ascii(bytes));
        }
        item_head head{item_kind::byte_string, count};
        head.subtype = type;
        return (reader_.string(item_position::value, head, {}, bytes) || reader_failed(at)) &&
               item_done();
    }

    bool close_container() {
        if (!reader_.end_container()) {
            return reader_failed(source_.offset());
        }
        depth_.leave();
        frames_.pop_back();
        return item_done();
    }

    bool string(item_head const& head, item_position position, std::size_t at) {
        std::string_view bytes;
        if (!definite_bytes(head.argument, bytes)) {
            return false;
        }
        if ((head.subtype == markers::character && !is_ascii(bytes)) ||
            (head.subtype == markers::high_precision && !is_json_number(bytes))) {
            return fail(parse_errc::syntax, at);
        }
        return (reader_.string(position, head, {}, bytes) || reader_failed(at)) && item_done();
    }

    bool definite_bytes(std::uint64_t size, std::string_view& bytes) {
        if (size > std::numeric_limits<std::size_t>::max() || !binary::count_fits(source_, size)) {
            return unexpected_end();
        }
        auto const length = static_cast<std::size_t>(size);
        if constexpr (Source::viewable) {
            if (!source_.view(length, bytes)) {
                return unexpected_end();
            }
        } else {
            scratch_.clear();
            if (!source_.append(length, scratch_)) {
                return unexpected_end();
            }
            bytes = scratch_;
        }
        return true;
    }

    bool length_after(std::uint8_t marker, std::uint64_t& size, std::size_t at) {
        item_head head;
        if (!decoded(codec::decode_value(source_, marker, head), at)) {
            return false;
        }
        if (head.kind == item_kind::negative_integer) {
            return fail(parse_errc::syntax, at);
        }
        size = head.argument;
        return true;
    }

    bool item_done() {
        if (frames_.empty()) {
            done_ = true;
            return true;
        }
        auto& top = frames_.back();
        if (top.map) {
            top.key_next = !top.key_next;
            if (!top.key_next) {
                return true;
            }
        }
        if (top.counted) {
            --top.remaining;
        }
        return true;
    }

    std::optional<marker_at> take_marker() {
        if (pending_) {
            return std::exchange(pending_, std::nullopt);
        }
        auto const at = source_.offset();
        std::uint8_t marker;
        if (!source_.take(marker)) {
            unexpected_end();
            return std::nullopt;
        }
        return marker_at{marker, at};
    }

    std::optional<marker_at> next_marker() {
        while (true) {
            auto const next = take_marker();
            if (!next || next->marker != markers::no_op) {
                return next;
            }
        }
    }

    bool decoded(binary::decode_status status, std::size_t at) {
        switch (status) {
        case binary::decode_status::ok:
            return true;
        case binary::decode_status::syntax:
            return fail(parse_errc::syntax, at);
        case binary::decode_status::unexpected_end:
            break;
        }
        return unexpected_end();
    }

    bool unexpected_end() {
        auto const remaining = source_.remaining();
        return fail(parse_errc::unexpected_end, source_.offset() + remaining.value_or(0));
    }

    bool reader_failed(std::size_t at) { return fail(reader_.failure(), at); }

    bool fail(parse_errc errc, std::size_t offset) {
        failure_ = {errc, offset};
        return false;
    }

    Source& source_;
    Reader& reader_;
    format::detail::depth_limit depth_;
    std::vector<frame> frames_;
    std::optional<marker_at> pending_;
    std::string scratch_;
    binary::parse_failure failure_;
    bool done_ = false;
};

template <bool KeepPacked>
struct parser_of {
    template <class Source, class Reader>
    using type = parser<Source, Reader, KeepPacked>;
};

} // namespace bq::format::ubjson::detail
