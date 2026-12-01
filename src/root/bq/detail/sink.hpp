#pragma once

#include <bq/base_encoding.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <span>
#include <streambuf>
#include <utility>

namespace bq::detail {

inline constexpr std::size_t sink_buffer_characters = 4096;

template <class O, class S>
class generic_sink {
public:
    generic_sink(O out, S end) : out_(std::move(out)), end_(std::move(end)) {}

    bool put(char c) {
        if (out_ == end_) {
            return false;
        }
        *out_ = c;
        ++out_;
        ++written_;
        return true;
    }

    template <class I, class Last>
    bool put_run(I first, Last last) {
        if constexpr (checks_capacity_once) {
            auto const size = static_cast<std::size_t>(std::ranges::distance(first, last));
            auto count = size;
            if constexpr (sized) {
                count = std::min(count, static_cast<std::size_t>(end_ - out_));
            }
            out_ = std::ranges::copy_n(std::move(first), static_cast<std::ptrdiff_t>(count),
                                       std::move(out_))
                       .out;
            written_ += count;
            return count == size;
        } else {
            for (; first != last; ++first) {
                if (!put(*first)) {
                    return false;
                }
            }
            return true;
        }
    }

    template <base_alphabet A>
    bool put_base_encoded(std::span<std::byte const> data) {
        if constexpr (checks_capacity_once) {
            std::size_t capacity = 0;
            if constexpr (sized) {
                capacity = static_cast<std::size_t>(end_ - out_);
            }
            auto end = base_encode<A>(data, std::ranges::subrange(std::move(out_), end_));
            if (!end) {
                written_ += capacity;
                return false;
            }
            out_ = std::move(*end);
            written_ += base_encoded_size<A>(data.size());
            return true;
        } else {
            constexpr std::size_t scratch_characters = 256;
            constexpr auto chunk_bytes = scratch_characters /
                                         static_cast<std::size_t>(A.group_characters()) *
                                         static_cast<std::size_t>(A.group_bytes());
            std::array<char, scratch_characters> scratch;
            for (std::size_t offset = 0; offset < data.size(); offset += chunk_bytes) {
                auto const chunk =
                    data.subspan(offset, std::min(chunk_bytes, data.size() - offset));
                auto const end = base_encode<A>(chunk, scratch);
                if (!put_run(scratch.begin(), *end)) {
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
    static constexpr bool checks_capacity_once =
        sized || std::same_as<S, std::unreachable_sentinel_t>;

    O out_;
    S end_;
    std::size_t written_ = 0;
};

template <class C>
concept range_appendable = requires(C& container, std::span<char const> characters) {
    container.append_range(characters);
};

template <class C>
concept bulk_appendable =
    range_appendable<C> || requires(C& container, char const* first, char const* last) {
        container.insert(container.end(), first, last);
    };

template <class C>
C& inserted_container(std::back_insert_iterator<C> const& it) noexcept {
    struct access : std::back_insert_iterator<C> {
        static C& container_of(std::back_insert_iterator<C> const& inserter) noexcept {
            return *(inserter.*&access::container);
        }
    };
    return access::container_of(it);
}

template <bulk_appendable C>
class buffered_sink {
public:
    explicit buffered_sink(C& container) : container_(container) {}

    buffered_sink(buffered_sink const&) = delete;
    buffered_sink& operator=(buffered_sink const&) = delete;

    bool put(char c) {
        if (used_ == buffer_.size()) {
            flush();
        }
        buffer_[used_++] = c;
        ++written_;
        return true;
    }

    template <class I, class Last>
    bool put_run(I first, Last last) {
        if constexpr (std::sized_sentinel_for<Last, I>) {
            auto remaining = static_cast<std::size_t>(last - first);
            written_ += remaining;
            while (remaining != 0) {
                if (used_ == buffer_.size()) {
                    flush();
                }
                auto const count = std::min(remaining, buffer_.size() - used_);
                first = std::ranges::copy_n(std::move(first), static_cast<std::ptrdiff_t>(count),
                                            buffer_.begin() + used_)
                            .in;
                used_ += count;
                remaining -= count;
            }
        } else {
            for (; first != last; ++first) {
                put(*first);
            }
        }
        return true;
    }

    template <base_alphabet A>
    bool put_base_encoded(std::span<std::byte const> data) {
        constexpr auto group_characters = static_cast<std::size_t>(A.group_characters());
        constexpr auto group_bytes = static_cast<std::size_t>(A.group_bytes());
        while (!data.empty()) {
            if (buffer_.size() - used_ < group_characters) {
                flush();
            }
            auto const tail = std::span(buffer_).subspan(used_);
            auto const chunk =
                data.first(std::min(data.size(), tail.size() / group_characters * group_bytes));
            auto const end = base_encode<A>(chunk, tail);
            auto const count = static_cast<std::size_t>(*end - tail.begin());
            used_ += count;
            written_ += count;
            data = data.subspan(chunk.size());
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
        auto const characters = std::span<char const>(buffer_.data(), used_);
        if constexpr (range_appendable<C>) {
            container_.append_range(characters);
        } else {
            container_.insert(container_.end(), characters.begin(), characters.end());
        }
        used_ = 0;
    }

    C& container_;
    std::array<char, sink_buffer_characters> buffer_;
    std::size_t used_ = 0;
    std::size_t written_ = 0;
};

// ADR 0049: a short `sputn` fails this and every later put; `written()` is then what the
// streambuf took.
class streambuf_sink {
public:
    explicit streambuf_sink(std::streambuf& out) noexcept : out_(out) {}

    streambuf_sink(streambuf_sink const&) = delete;
    streambuf_sink& operator=(streambuf_sink const&) = delete;

    bool put(char c) {
        if (used_ == buffer_.size() && !flush()) {
            return false;
        }
        buffer_[used_++] = c;
        return true;
    }

    template <class I, class Last>
    bool put_run(I first, Last last) {
        if constexpr (std::sized_sentinel_for<Last, I>) {
            auto remaining = static_cast<std::size_t>(last - first);
            while (remaining != 0) {
                if (used_ == buffer_.size() && !flush()) {
                    return false;
                }
                auto const count = std::min(remaining, buffer_.size() - used_);
                first = std::ranges::copy_n(std::move(first), static_cast<std::ptrdiff_t>(count),
                                            buffer_.begin() + used_)
                            .in;
                used_ += count;
                remaining -= count;
            }
        } else {
            for (; first != last; ++first) {
                if (!put(*first)) {
                    return false;
                }
            }
        }
        return true;
    }

    template <base_alphabet A>
    bool put_base_encoded(std::span<std::byte const> data) {
        constexpr auto group_characters = static_cast<std::size_t>(A.group_characters());
        constexpr auto group_bytes = static_cast<std::size_t>(A.group_bytes());
        while (!data.empty()) {
            if (buffer_.size() - used_ < group_characters && !flush()) {
                return false;
            }
            auto const tail = std::span(buffer_).subspan(used_);
            auto const chunk =
                data.first(std::min(data.size(), tail.size() / group_characters * group_bytes));
            auto const end = base_encode<A>(chunk, tail);
            used_ += static_cast<std::size_t>(*end - tail.begin());
            data = data.subspan(chunk.size());
        }
        return true;
    }

    std::size_t written() const noexcept { return flushed_ + used_; }

    bool failed() const noexcept { return failed_; }

    bool finish() { return flush(); }

private:
    bool flush() {
        if (failed_) {
            return false;
        }
        auto const taken = out_.sputn(buffer_.data(), static_cast<std::streamsize>(used_));
        auto const whole = taken == static_cast<std::streamsize>(used_);
        flushed_ += whole ? used_ : static_cast<std::size_t>(std::max<std::streamsize>(taken, 0));
        used_ = 0;
        failed_ = !whole;
        return whole;
    }

    std::streambuf& out_;
    std::array<char, sink_buffer_characters> buffer_;
    std::size_t used_ = 0;
    std::size_t flushed_ = 0;
    bool failed_ = false;
};

template <class O, class S>
concept buffered_back_inserter =
    std::same_as<S, std::unreachable_sentinel_t> && requires { typename O::container_type; } &&
    std::same_as<O, std::back_insert_iterator<typename O::container_type>> &&
    bulk_appendable<typename O::container_type>;

template <class O, class S>
auto make_sink(O out, S end) {
    if constexpr (buffered_back_inserter<O, S>) {
        return buffered_sink<typename O::container_type>(inserted_container(out));
    } else {
        return generic_sink<O, S>(std::move(out), std::move(end));
    }
}

} // namespace bq::detail
