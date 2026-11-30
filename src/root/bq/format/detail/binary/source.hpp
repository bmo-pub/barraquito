#pragma once

#include <bq/detail/binary.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace bq::format::detail::binary {

class contiguous_source {
public:
    template <bq::detail::byte_element T>
    contiguous_source(T const* first, std::size_t size) noexcept
        : first_(reinterpret_cast<unsigned char const*>(first)), at_(first_), end_(first_ + size) {}

    static constexpr bool viewable = true;

    bool empty() const noexcept { return at_ == end_; }

    bool take(std::uint8_t& byte) noexcept {
        if (at_ == end_) {
            return false;
        }
        byte = *at_++;
        return true;
    }

    std::optional<std::size_t> remaining() const noexcept {
        return static_cast<std::size_t>(end_ - at_);
    }

    std::size_t offset() const noexcept { return static_cast<std::size_t>(at_ - first_); }

    bool view(std::size_t size, std::string_view& out) noexcept {
        if (size > static_cast<std::size_t>(end_ - at_)) {
            at_ = end_;
            return false;
        }
        out = {reinterpret_cast<char const*>(at_), size};
        at_ += size;
        return true;
    }

    bool append(std::size_t size, std::string& out) {
        std::string_view bytes;
        if (!view(size, bytes)) {
            return false;
        }
        out.append(bytes);
        return true;
    }

private:
    unsigned char const* first_;
    unsigned char const* at_;
    unsigned char const* end_;
};

// Single pass. Never allocates a claimed size before the bytes arrive, unless the input is sized.
template <std::input_iterator I, std::sentinel_for<I> S>
class iterator_source {
public:
    iterator_source(I it, S end) : it_(std::move(it)), end_(std::move(end)) {}

    static constexpr bool viewable = false;

    bool empty() const { return it_ == end_; }

    bool take(std::uint8_t& byte) {
        if (it_ == end_) {
            return false;
        }
        byte = static_cast<std::uint8_t>(*it_);
        ++it_;
        ++offset_;
        return true;
    }

    std::optional<std::size_t> remaining() const {
        if constexpr (sized) {
            return static_cast<std::size_t>(end_ - it_);
        } else {
            return std::nullopt;
        }
    }

    std::size_t offset() const noexcept { return offset_; }

    bool append(std::size_t size, std::string& out) {
        if constexpr (sized) {
            if (size > static_cast<std::size_t>(end_ - it_)) {
                offset_ += static_cast<std::size_t>(end_ - it_);
                it_ = std::ranges::next(std::move(it_), end_);
                return false;
            }
            out.reserve(out.size() + size);
        }
        for (; size != 0; --size) {
            std::uint8_t byte;
            if (!take(byte)) {
                return false;
            }
            out.push_back(static_cast<char>(byte));
        }
        return true;
    }

private:
    static constexpr bool sized = std::sized_sentinel_for<S, I>;

    I it_;
    S end_;
    std::size_t offset_ = 0;
};

template <class Source>
bool count_fits(Source const& source, std::uint64_t count, std::size_t item_size = 1) {
    auto const remaining = source.remaining();
    return !remaining || count <= *remaining / item_size;
}

} // namespace bq::format::detail::binary
