#include <bq/format/detail/stream_buffer.hpp>

#include <algorithm>
#include <cstring>
#include <utility>

namespace bq::format::detail {

namespace {

thread_local stream_buffer slot;

} // namespace

void stream_buffer::reserve(std::size_t capacity) {
    if (capacity <= capacity_) {
        return;
    }
    auto data = std::make_unique_for_overwrite<char[]>(capacity);
    if (size_ != 0) {
        std::memcpy(data.get(), data_.get(), size_);
    }
    data_ = std::move(data);
    capacity_ = capacity;
}

void stream_buffer::read_to_end(std::streambuf& in) {
    for (;;) {
        if (capacity_ - size_ < stream_piece_bytes) {
            reserve(std::max(capacity_ * 2, size_ + stream_piece_bytes));
        }
        auto const got = static_cast<std::size_t>(
            in.sgetn(data_.get() + size_, static_cast<std::streamsize>(stream_piece_bytes)));
        size_ += got;
        if (got < stream_piece_bytes) {
            return;
        }
    }
}

stream_buffer_lease::stream_buffer_lease() noexcept : buffer_(std::exchange(slot, {})) {
}

stream_buffer_lease::~stream_buffer_lease() {
    if (buffer_.capacity() <= large_input_bytes) {
        buffer_.clear();
        slot = std::move(buffer_);
    }
}

} // namespace bq::format::detail
