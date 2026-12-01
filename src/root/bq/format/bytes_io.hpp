#pragma once

#include <bq/detail/binary.hpp>
#include <bq/format/detail/binary/sink.hpp>

#include <utility>

namespace bq::format {

struct bytes_input {
    template <class I>
    static constexpr bool accepts = bq::detail::byte_element_range<I>;
    static constexpr bool is_text = false;
};

struct bytes_output {
    template <class R>
    static constexpr bool accepts = detail::binary::byte_output<R>;
    using streambuf_sink = detail::binary::streambuf_sink;

    template <class O, class S>
    static auto make_sink(O out, S end) {
        return detail::binary::make_sink(std::move(out), std::move(end));
    }
};

} // namespace bq::format
