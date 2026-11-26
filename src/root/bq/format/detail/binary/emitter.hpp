#pragma once

#include <bq/format/detail/binary/item_head.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace bq::detail::format::binary {

// Definite lengths only.
template <head_codec Codec, class Sink>
class emitter {
public:
    explicit emitter(Sink& sink) : sink_(sink) {}

    bool text(std::string_view data) { return string(item_kind::text_string, data); }

    bool bytes(std::string_view data) { return string(item_kind::byte_string, data); }

    bool prefixed_text(char prefix, std::string_view data) {
        return head(item_kind::text_string, data.size() + 1) &&
               sink_.put(static_cast<std::uint8_t>(prefix)) && sink_.put_bytes(data);
    }

    bool scalar(item_head const& head) { return Codec::encode(sink_, head); }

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

    bool begin_array(std::size_t count) { return head(item_kind::array, count); }

    bool begin_map(std::size_t count) { return head(item_kind::map, count); }

    bool too_large() const noexcept { return too_large_; }

private:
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
    bool too_large_ = false;
};

} // namespace bq::detail::format::binary
