#pragma once

#include <cstddef>
#include <memory>
#include <span>
#include <streambuf>
#include <string_view>

namespace bq::format::detail {

// ADR 0050: a buffer above this capacity is not kept; also the read-or-map threshold.
inline constexpr std::size_t large_input_bytes = std::size_t(1) << 20;

inline constexpr std::size_t stream_piece_bytes = std::size_t(64) << 10;

class stream_buffer {
public:
    char* data() noexcept { return data_.get(); }
    std::size_t size() const noexcept { return size_; }
    std::size_t capacity() const noexcept { return capacity_; }

    std::string_view text() const noexcept { return {data_.get(), size_}; }
    std::span<std::byte const> bytes() const noexcept {
        return std::as_bytes(std::span(data_.get(), size_));
    }

    void reserve(std::size_t capacity);
    void clear() noexcept { size_ = 0; }

    // ADR 0050: reads with `sgetn` in pieces to the end; `size()` is what was read so far,
    // also when the `streambuf` throws.
    void read_to_end(std::streambuf& in);

private:
    std::unique_ptr<char[]> data_;
    std::size_t size_ = 0;
    std::size_t capacity_ = 0;
};

// ADR 0050: takes the thread's buffer out of its slot and puts it back at the end; a nested
// lease finds the slot empty and gets a new buffer.
class stream_buffer_lease {
public:
    stream_buffer_lease() noexcept;
    ~stream_buffer_lease();
    stream_buffer_lease(stream_buffer_lease const&) = delete;
    stream_buffer_lease& operator=(stream_buffer_lease const&) = delete;

    stream_buffer& buffer() noexcept { return buffer_; }

private:
    stream_buffer buffer_;
};

} // namespace bq::format::detail
