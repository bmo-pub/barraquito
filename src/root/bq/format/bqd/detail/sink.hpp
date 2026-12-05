#pragma once

#include <bq/detail/sink.hpp>
#include <bq/format/bytes_io.hpp>
#include <bq/format/detail/binary/sink.hpp>
#include <bq/format/detail/stream_buffer.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <streambuf>
#include <string_view>
#include <utility>

namespace bq::format::bqd::detail {

class counting_sink {
public:
    bool put(std::uint8_t) noexcept {
        ++written_;
        return true;
    }

    bool put_bytes(std::string_view bytes) noexcept {
        written_ += bytes.size();
        return true;
    }

    std::size_t written() const noexcept { return written_; }

private:
    std::size_t written_ = 0;
};

// Spec "Sink use": appends into room reserved for the exact size; never zero-fills.
template <class C>
class container_sink {
public:
    explicit container_sink(C& container) noexcept : container_(container) {}

    void reserve(std::size_t size) { container_.reserve(container_.size() + size); }

    bool put(std::uint8_t byte) {
        container_.push_back(static_cast<std::byte>(byte));
        ++written_;
        return true;
    }

    bool put_bytes(std::string_view bytes) {
        auto const* const first = reinterpret_cast<std::byte const*>(bytes.data());
        container_.insert(container_.end(), first, first + bytes.size());
        written_ += bytes.size();
        return true;
    }

    std::size_t written() const noexcept { return written_; }

    std::back_insert_iterator<C> finish() && { return std::back_inserter(container_); }

private:
    C& container_;
    std::size_t written_ = 0;
};

inline constexpr std::size_t stream_buffer_bytes = 64 * 1024;
inline constexpr std::size_t bypass_bytes = 2 * stream_buffer_bytes;
inline constexpr std::size_t bypass_chunk_bytes = 16 * 1024 * 1024;

// Spec "Sinks": a 64 KiB buffer (ADR 0050's thread buffer); runs of 128 KiB or more go to `sputn`
// directly.
class streambuf_sink {
public:
    explicit streambuf_sink(std::streambuf& out) : out_(out) {
        lease_.buffer().reserve(stream_buffer_bytes);
        buffer_ = lease_.buffer().data();
    }

    streambuf_sink(streambuf_sink const&) = delete;
    streambuf_sink& operator=(streambuf_sink const&) = delete;

    bool put(std::uint8_t byte) {
        if (used_ == stream_buffer_bytes && !flush()) {
            return false;
        }
        buffer_[used_++] = static_cast<char>(byte);
        return true;
    }

    bool put_bytes(std::string_view bytes) {
        if (bytes.size() >= bypass_bytes) {
            if (!flush()) {
                return false;
            }
            while (!bytes.empty()) {
                auto const chunk = bytes.substr(0, bypass_chunk_bytes);
                if (!send(chunk.data(), chunk.size())) {
                    return false;
                }
                bytes.remove_prefix(chunk.size());
            }
            return true;
        }
        while (!bytes.empty()) {
            if (used_ == stream_buffer_bytes && !flush()) {
                return false;
            }
            auto const count = std::min(bytes.size(), stream_buffer_bytes - used_);
            std::memcpy(buffer_ + used_, bytes.data(), count);
            used_ += count;
            bytes.remove_prefix(count);
        }
        return true;
    }

    std::size_t written() const noexcept { return sent_ + used_; }

    bool failed() const noexcept { return failed_; }

    bool finish() { return flush(); }

private:
    bool flush() {
        auto const whole = send(buffer_, used_);
        used_ = 0;
        return whole;
    }

    bool send(char const* data, std::size_t size) {
        if (failed_) {
            return false;
        }
        if (size == 0) {
            return true;
        }
        auto const taken = out_.sputn(data, static_cast<std::streamsize>(size));
        sent_ += static_cast<std::size_t>(
            std::clamp(taken, std::streamsize{0}, static_cast<std::streamsize>(size)));
        failed_ = taken != static_cast<std::streamsize>(size);
        return !failed_;
    }

    std::streambuf& out_;
    format::detail::stream_buffer_lease lease_;
    char* buffer_ = nullptr;
    std::size_t used_ = 0;
    std::size_t sent_ = 0;
    bool failed_ = false;
};

template <class O, class S>
concept reservable_back_inserter =
    format::detail::binary::buffered_back_inserter<O, S> &&
    requires(typename O::container_type& container, std::size_t size) { container.reserve(size); };

template <class Sink>
concept reservable_sink = requires(Sink& sink, std::size_t size) { sink.reserve(size); };

struct output : format::bytes_output {
    using streambuf_sink = detail::streambuf_sink;

    template <class O, class S>
    static auto make_sink(O out, S end) {
        if constexpr (reservable_back_inserter<O, S>) {
            return container_sink<typename O::container_type>(bq::detail::inserted_container(out));
        } else {
            return format::bytes_output::make_sink(std::move(out), std::move(end));
        }
    }
};

} // namespace bq::format::bqd::detail
