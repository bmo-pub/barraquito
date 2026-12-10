#pragma once

#include <bq/detail/config.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <system_error>

namespace bq {

namespace detail {

// The mapped pages of a `mapped_file`, and the requested bytes inside them.
struct mapped_window {
    std::uint64_t mapped_offset = 0;
    std::size_t mapped_length = 0;
    std::size_t data_offset = 0;
    std::size_t data_size = 0;
};

} // namespace detail

// A read-only memory mapping of a byte range of a file. Not handled: a file that shrinks while
// mapped raises `SIGBUS` on POSIX; an I/O error in a mapped page raises `EXCEPTION_IN_PAGE_ERROR`
// on Win32.
class BQ_PUBLIC_API mapped_file {
public:
    mapped_file() noexcept = default;
    explicit mapped_file(std::filesystem::path const& file, std::uint64_t offset = 0,
                         std::size_t length = std::size_t(-1));
    mapped_file(std::filesystem::path const& file, std::error_code& error) noexcept;
    mapped_file(std::filesystem::path const& file, std::uint64_t offset,
                std::error_code& error) noexcept;
    mapped_file(std::filesystem::path const& file, std::uint64_t offset, std::size_t length,
                std::error_code& error) noexcept;

    mapped_file(mapped_file&& other) noexcept;
    mapped_file& operator=(mapped_file&& other) noexcept;
    ~mapped_file();

    std::byte const* data() const noexcept {
        return static_cast<std::byte const*>(base_) + window_.data_offset;
    }
    std::size_t size() const noexcept { return window_.data_size; }
    bool empty() const noexcept { return size() == 0; }
    std::byte const* begin() const noexcept { return data(); }
    std::byte const* end() const noexcept { return data() + size(); }
    std::span<std::byte const> bytes() const noexcept { return {data(), size()}; }

private:
    void adopt(void* base, detail::mapped_window const& window) noexcept;
    void unmap() noexcept;

    void* base_ = nullptr;
    detail::mapped_window window_;
};

} // namespace bq
