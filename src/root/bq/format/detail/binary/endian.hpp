#pragma once

#include <cstddef>
#include <cstdint>

namespace bq::detail::format::binary {

template <class Source>
bool load_big(Source& source, std::size_t size, std::uint64_t& value) {
    value = 0;
    for (std::size_t i = 0; i < size; ++i) {
        std::uint8_t byte;
        if (!source.take(byte)) {
            return false;
        }
        value = value << 8 | byte;
    }
    return true;
}

template <class Source>
bool load_little(Source& source, std::size_t size, std::uint64_t& value) {
    value = 0;
    for (std::size_t i = 0; i < size; ++i) {
        std::uint8_t byte;
        if (!source.take(byte)) {
            return false;
        }
        value |= std::uint64_t{byte} << (8 * i);
    }
    return true;
}

template <class Sink>
bool store_big(Sink& sink, std::size_t size, std::uint64_t value) {
    for (std::size_t i = size; i != 0; --i) {
        if (!sink.put(static_cast<std::uint8_t>(value >> (8 * (i - 1))))) {
            return false;
        }
    }
    return true;
}

template <class Sink>
bool store_little(Sink& sink, std::size_t size, std::uint64_t value) {
    for (std::size_t i = 0; i < size; ++i) {
        if (!sink.put(static_cast<std::uint8_t>(value >> (8 * i)))) {
            return false;
        }
    }
    return true;
}

} // namespace bq::detail::format::binary
