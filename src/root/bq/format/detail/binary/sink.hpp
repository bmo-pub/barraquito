#pragma once

#include <bq/detail/binary.hpp>
#include <bq/detail/sink.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <ranges>
#include <span>
#include <streambuf>
#include <string_view>
#include <utility>

namespace bq::format::detail::binary {

template <class O>
struct output_element {
    using type = std::byte;
};

template <class O>
    requires bq::detail::byte_element<std::iter_value_t<O>>
struct output_element<O> {
    using type = std::iter_value_t<O>;
};

// ADR 0019: the output's value type when it is a byte element, else std::byte.
template <class O>
using output_element_t = typename output_element<O>::type;

template <class R>
concept byte_output = std::ranges::output_range<R, output_element_t<std::ranges::iterator_t<R>>>;

inline constexpr std::size_t sink_buffer_bytes = 4096;

template <class O, class S>
class generic_sink {
public:
    using element_type = output_element_t<O>;

    generic_sink(O out, S end) : out_(std::move(out)), end_(std::move(end)) {}

    bool put(std::uint8_t byte) {
        if (out_ == end_) {
            return false;
        }
        *out_ = static_cast<element_type>(byte);
        ++out_;
        ++written_;
        return true;
    }

    bool put_bytes(std::string_view bytes) {
        if constexpr (sized) {
            auto const count = std::min(bytes.size(), static_cast<std::size_t>(end_ - out_));
            if constexpr (contiguous_bytes) {
                if (count != 0) {
                    std::memcpy(std::to_address(out_), bytes.data(), count);
                }
                out_ += static_cast<std::iter_difference_t<O>>(count);
            } else {
                for (std::size_t i = 0; i < count; ++i, ++out_) {
                    *out_ = static_cast<element_type>(static_cast<std::uint8_t>(bytes[i]));
                }
            }
            written_ += count;
            return count == bytes.size();
        } else {
            for (auto const c : bytes) {
                if (!put(static_cast<std::uint8_t>(c))) {
                    return false;
                }
            }
            return true;
        }
    }

    std::size_t written() const noexcept { return written_; }

    O finish() && { return std::move(out_); }

private:
    static constexpr bool sized = std::sized_sentinel_for<S, O>;
    static constexpr bool contiguous_bytes =
        std::contiguous_iterator<O> && bq::detail::byte_element<std::iter_value_t<O>>;

    O out_;
    S end_;
    std::size_t written_ = 0;
};

template <class C>
concept byte_appendable = requires(C& container, std::byte const* first) {
    container.insert(container.end(), first, first);
};

template <class C>
class buffered_sink {
public:
    explicit buffered_sink(C& container) : container_(container) {}

    buffered_sink(buffered_sink const&) = delete;
    buffered_sink& operator=(buffered_sink const&) = delete;

    bool put(std::uint8_t byte) {
        if (used_ == buffer_.size()) {
            flush();
        }
        buffer_[used_++] = static_cast<std::byte>(byte);
        ++written_;
        return true;
    }

    bool put_bytes(std::string_view bytes) {
        written_ += bytes.size();
        while (!bytes.empty()) {
            if (used_ == buffer_.size()) {
                flush();
            }
            auto const count = std::min(bytes.size(), buffer_.size() - used_);
            std::ranges::copy(std::as_bytes(std::span(bytes.data(), count)),
                              buffer_.begin() + static_cast<std::ptrdiff_t>(used_));
            used_ += count;
            bytes.remove_prefix(count);
        }
        return true;
    }

    std::size_t written() const noexcept { return written_; }

    std::back_insert_iterator<C> finish() && {
        flush();
        return std::back_inserter(container_);
    }

private:
    void flush() {
        container_.insert(container_.end(), buffer_.data(), buffer_.data() + used_);
        used_ = 0;
    }

    C& container_;
    std::array<std::byte, sink_buffer_bytes> buffer_;
    std::size_t used_ = 0;
    std::size_t written_ = 0;
};

class streambuf_sink {
public:
    explicit streambuf_sink(std::streambuf& out) noexcept : characters_(out) {}

    bool put(std::uint8_t byte) { return characters_.put(static_cast<char>(byte)); }

    bool put_bytes(std::string_view bytes) {
        return characters_.put_run(bytes.begin(), bytes.end());
    }

    std::size_t written() const noexcept { return characters_.written(); }

    bool failed() const noexcept { return characters_.failed(); }

    bool finish() { return characters_.finish(); }

private:
    bq::detail::streambuf_sink characters_;
};

template <class O, class S>
concept buffered_back_inserter =
    std::same_as<S, std::unreachable_sentinel_t> && requires { typename O::container_type; } &&
    std::same_as<O, std::back_insert_iterator<typename O::container_type>> &&
    std::same_as<typename O::container_type::value_type, std::byte> &&
    byte_appendable<typename O::container_type>;

template <class O, class S>
auto make_sink(O out, S end) {
    if constexpr (buffered_back_inserter<O, S>) {
        return buffered_sink<typename O::container_type>(bq::detail::inserted_container(out));
    } else {
        return generic_sink<O, S>(std::move(out), std::move(end));
    }
}

} // namespace bq::format::detail::binary
