#pragma once

#include <bq/format/detail/binary/item_head.hpp>
#include <bq/format/detail/binary/source.hpp>
#include <bq/format/detail/limits.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::detail::format::binary {

enum class parse_errc {
    syntax,
    unexpected_end,
    trailing_data,
    depth_limit,
    entry_limit,
    unsupported_key
};

struct parse_failure {
    parse_errc errc = parse_errc::syntax;
    std::size_t offset = 0;
};

enum class item_position { value, key };

using tag_list = std::span<std::uint64_t const>;

// Reader protocol (all return false on failure, with the reason in `failure()`):
//   begin_container(head, tags), end_container(),
//   string(position, head, tags, bytes), scalar(position, head, tags).
template <head_codec Codec, class Source, class Reader>
class parser {
public:
    parser(Source& source, Reader& reader, std::size_t max_depth)
        : source_(source), reader_(reader), depth_(max_depth) {}

    bool parse() {
        while (true) {
            if (!frames_.empty() && !frames_.back().indefinite && frames_.back().remaining == 0) {
                if (!close_container()) {
                    return false;
                }
            } else if (!item()) {
                return false;
            }
            if (done_) {
                return source_.empty() || fail(parse_errc::trailing_data, source_.offset());
            }
        }
    }

    parse_failure const& failure() const noexcept { return failure_; }

private:
    struct frame {
        std::uint64_t remaining;
        bool indefinite;
        bool map;
        bool key_next;
    };

    bool item() {
        auto const at = source_.offset();
        item_head head;
        if (!decode(head, at)) {
            return false;
        }
        if constexpr (Codec::has_tags) {
            if (head.kind == item_kind::tag) {
                tags_.push_back(head.argument);
                return true;
            }
        }
        if constexpr (Codec::has_indefinite) {
            if (head.kind == item_kind::break_stop) {
                return break_stop(at);
            }
        }
        auto const position = next_position();
        if (is_container(head.kind)) {
            return container(head, position, at);
        }
        if (has_data(head.kind)) {
            return string(head, position, at) && item_done();
        }
        return (reader_.scalar(position, head, tags()) || reader_failed(at)) && item_done();
    }

    bool decode(item_head& head, std::size_t at) {
        switch (Codec::decode(source_, head)) {
        case decode_status::ok:
            return true;
        case decode_status::syntax:
            return fail(parse_errc::syntax, at);
        case decode_status::unexpected_end:
            break;
        }
        return unexpected_end();
    }

    item_position next_position() const noexcept {
        return !frames_.empty() && frames_.back().map && frames_.back().key_next
                   ? item_position::key
                   : item_position::value;
    }

    bool break_stop(std::size_t at) {
        if (!tags_.empty() || frames_.empty() || !frames_.back().indefinite ||
            (frames_.back().map && !frames_.back().key_next)) {
            return fail(parse_errc::syntax, at);
        }
        return close_container();
    }

    bool container(item_head const& head, item_position position, std::size_t at) {
        if (position == item_position::key) {
            return fail(parse_errc::unsupported_key, at);
        }
        if (!depth_.enter()) {
            return fail(parse_errc::depth_limit, at);
        }
        bool const map = head.kind == item_kind::map;
        if (!reader_.begin_container(head, tags())) {
            return reader_failed(at);
        }
        tags_.clear();
        if (!head.indefinite && !count_fits(source_, head.argument, map ? 2 : 1)) {
            return unexpected_end();
        }
        frames_.push_back({head.argument, head.indefinite, map, true});
        return true;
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
        if (head.indefinite) {
            scratch_.clear();
            if (!chunks(head.kind)) {
                return false;
            }
            bytes = scratch_;
        } else if (!definite_bytes(head.argument, bytes)) {
            return false;
        }
        return reader_.string(position, head, tags(), bytes) || reader_failed(at);
    }

    bool definite_bytes(std::uint64_t size, std::string_view& bytes) {
        if (size > std::numeric_limits<std::size_t>::max() || !count_fits(source_, size)) {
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

    bool chunks(item_kind kind) {
        while (true) {
            auto const at = source_.offset();
            item_head chunk;
            if (!decode(chunk, at)) {
                return false;
            }
            if (chunk.kind == item_kind::break_stop) {
                return true;
            }
            if (chunk.kind != kind || chunk.indefinite) {
                return fail(parse_errc::syntax, at);
            }
            if (chunk.argument > std::numeric_limits<std::size_t>::max() ||
                !count_fits(source_, chunk.argument) ||
                !source_.append(static_cast<std::size_t>(chunk.argument), scratch_)) {
                return unexpected_end();
            }
        }
    }

    bool item_done() {
        tags_.clear();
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
        if (!top.indefinite) {
            --top.remaining;
        }
        return true;
    }

    tag_list tags() const noexcept { return tags_; }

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
    depth_limit depth_;
    std::vector<frame> frames_;
    std::vector<std::uint64_t> tags_;
    std::string scratch_;
    parse_failure failure_;
    bool done_ = false;
};

} // namespace bq::detail::format::binary
