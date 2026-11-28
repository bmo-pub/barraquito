#pragma once

#include <bq/format/detail/binary/item_head.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace bq::detail::format::binary {

enum class container_style { counted, end_marked };

template <head_codec Codec, class Sink>
class emitter {
public:
    using codec = Codec;

    explicit emitter(Sink& sink, container_style style = container_style::counted)
        : sink_(sink), style_(style) {}

    bool text(std::string_view data) { return string(item_kind::text_string, data); }

    bool bytes(std::string_view data) { return string(item_kind::byte_string, data); }

    bool prefixed_text(char prefix, std::string_view data) {
        return head(item_kind::text_string, data.size() + 1) &&
               sink_.put(static_cast<std::uint8_t>(prefix)) && sink_.put_bytes(data);
    }

    bool key(std::string_view data) {
        if constexpr (marker_free_keys<Codec>) {
            return length(data.size()) && sink_.put_bytes(data);
        } else {
            return text(data);
        }
    }

    bool prefixed_key(char prefix, std::string_view data) {
        if constexpr (marker_free_keys<Codec>) {
            return length(data.size() + 1) && sink_.put(static_cast<std::uint8_t>(prefix)) &&
                   sink_.put_bytes(data);
        } else {
            return prefixed_text(prefix, data);
        }
    }

    bool scalar(item_head const& head) { return Codec::encode(sink_, head); }

    // A head whose data the caller gives, such as a packed-array header and its elements.
    bool scalar(item_head const& head, std::string_view data) {
        if (data.size() > Codec::max_size) {
            too_large_ = true;
            return false;
        }
        return Codec::encode(sink_, head) && sink_.put_bytes(data);
    }

    bool ext(std::int8_t type, std::string_view data) {
        if (data.size() > Codec::max_size) {
            too_large_ = true;
            return false;
        }
        auto head = Codec::shortest(item_kind::ext, data.size());
        head.ext_type = type;
        return Codec::encode(sink_, head) && sink_.put_bytes(data);
    }

    bool tag(std::uint64_t number) { return head(item_kind::tag, number); }

    bool begin_array(std::size_t count) { return begin(item_kind::array, count); }

    bool begin_map(std::size_t count) { return begin(item_kind::map, count); }

    bool end_array() { return end(item_kind::array); }

    bool end_map() { return end(item_kind::map); }

    bool too_large() const noexcept { return too_large_; }

private:
    bool begin(item_kind kind, std::size_t count) {
        if (style_ == container_style::counted) {
            return head(kind, count);
        }
        auto open = Codec::shortest(kind, 0);
        open.indefinite = true;
        return Codec::encode(sink_, open);
    }

    bool end(item_kind kind) {
        return style_ == container_style::counted || Codec::encode(sink_, end_head(kind));
    }

    bool length(std::uint64_t size) {
        if (size > Codec::max_size) {
            too_large_ = true;
            return false;
        }
        return Codec::encode_length(sink_, size);
    }

    bool string(item_kind kind, std::string_view data) {
        return head(kind, data.size()) && sink_.put_bytes(data);
    }

    bool head(item_kind kind, std::uint64_t argument) {
        if (argument > Codec::max_size) {
            too_large_ = true;
            return false;
        }
        return Codec::encode(sink_, Codec::shortest(kind, argument));
    }

    Sink& sink_;
    container_style style_;
    bool too_large_ = false;
};

} // namespace bq::detail::format::binary
