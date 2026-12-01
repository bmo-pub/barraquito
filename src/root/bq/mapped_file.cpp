#include <bq/mapped_file.hpp>

#include <algorithm>
#include <expected>
#include <limits>
#include <utility>

#if defined(_WIN32)
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0602
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0602
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace bq {

namespace {

bool fits_in_memory(std::uint64_t size) noexcept {
    if constexpr (sizeof(std::uint64_t) > sizeof(std::size_t)) {
        return size <= std::numeric_limits<std::size_t>::max();
    }
    return true;
}

std::expected<detail::mapped_window, std::error_code>
choose_window(std::uint64_t file_size, std::uint64_t offset, std::size_t length,
              std::uint64_t granularity) noexcept {
    if (offset > file_size) {
        return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }
    auto const data_size = std::min<std::uint64_t>(file_size - offset, length);
    if (data_size == 0) {
        return detail::mapped_window{};
    }
    auto const mapped_offset = offset - offset % granularity;
    auto const data_offset = offset - mapped_offset;
    if (!fits_in_memory(data_offset + data_size)) {
        return std::unexpected(std::make_error_code(std::errc::file_too_large));
    }
    return detail::mapped_window{mapped_offset, static_cast<std::size_t>(data_offset + data_size),
                                 static_cast<std::size_t>(data_offset),
                                 static_cast<std::size_t>(data_size)};
}

} // namespace

#if defined(_WIN32)

namespace {

class handle {
public:
    explicit handle(HANDLE value) noexcept : value_(value) {}
    handle(handle const&) = delete;
    handle& operator=(handle const&) = delete;
    ~handle() {
        if (valid()) {
            CloseHandle(value_);
        }
    }

    bool valid() const noexcept { return value_ != nullptr && value_ != INVALID_HANDLE_VALUE; }
    HANDLE get() const noexcept { return value_; }

private:
    HANDLE value_;
};

std::error_code last_error() noexcept {
    return std::error_code(static_cast<int>(GetLastError()), std::system_category());
}

std::uint64_t allocation_granularity() noexcept {
    SYSTEM_INFO information;
    GetSystemInfo(&information);
    return information.dwAllocationGranularity;
}

} // namespace

mapped_file::mapped_file(std::filesystem::path const& file, std::uint64_t offset,
                         std::size_t length, std::error_code& error) noexcept {
    error.clear();
    // `FILE_FLAG_BACKUP_SEMANTICS`: a directory opens, so it gives `is_a_directory`.
    handle const opened(CreateFileW(
        file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    if (!opened.valid()) {
        error = last_error();
        return;
    }
    SetLastError(NO_ERROR);
    if (auto const type = GetFileType(opened.get()); type != FILE_TYPE_DISK) {
        error = type == FILE_TYPE_UNKNOWN && GetLastError() != NO_ERROR
                    ? last_error()
                    : std::make_error_code(std::errc::not_supported);
        return;
    }
    BY_HANDLE_FILE_INFORMATION information;
    if (!GetFileInformationByHandle(opened.get(), &information)) {
        error = last_error();
        return;
    }
    if ((information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        error = std::make_error_code(std::errc::is_a_directory);
        return;
    }
    auto const file_size =
        (std::uint64_t(information.nFileSizeHigh) << 32) | information.nFileSizeLow;
    auto const chosen = choose_window(file_size, offset, length, allocation_granularity());
    if (!chosen) {
        error = chosen.error();
        return;
    }
    if (chosen->data_size == 0) {
        return;
    }
    handle const section(CreateFileMappingW(opened.get(), nullptr, PAGE_READONLY, 0, 0, nullptr));
    if (!section.valid()) {
        error = last_error();
        return;
    }
    void* const address =
        MapViewOfFile(section.get(), FILE_MAP_READ, static_cast<DWORD>(chosen->mapped_offset >> 32),
                      static_cast<DWORD>(chosen->mapped_offset), chosen->mapped_length);
    if (address == nullptr) {
        error = last_error();
        return;
    }
    adopt(address, *chosen);
    WIN32_MEMORY_RANGE_ENTRY range{const_cast<std::byte*>(data()), size()};
    PrefetchVirtualMemory(GetCurrentProcess(), 1, &range, 0);
}

void mapped_file::unmap() noexcept {
    if (base_ != nullptr) {
        UnmapViewOfFile(base_);
    }
}

#else

namespace {

class descriptor {
public:
    explicit descriptor(int value) noexcept : value_(value) {}
    descriptor(descriptor const&) = delete;
    descriptor& operator=(descriptor const&) = delete;
    ~descriptor() {
        if (value_ >= 0) {
            ::close(value_);
        }
    }

    int get() const noexcept { return value_; }

private:
    int value_;
};

std::error_code last_error() noexcept {
    return std::error_code(errno, std::system_category());
}

} // namespace

mapped_file::mapped_file(std::filesystem::path const& file, std::uint64_t offset,
                         std::size_t length, std::error_code& error) noexcept {
    error.clear();
    // `O_NONBLOCK`: a FIFO without a writer does not block.
    descriptor const opened(::open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK));
    if (opened.get() < 0) {
        error = last_error();
        return;
    }
    struct stat status{};
    if (::fstat(opened.get(), &status) != 0) {
        error = last_error();
        return;
    }
    if (S_ISDIR(status.st_mode)) {
        error = std::make_error_code(std::errc::is_a_directory);
        return;
    }
    if (!S_ISREG(status.st_mode)) {
        error = std::make_error_code(std::errc::not_supported);
        return;
    }
    auto const chosen = choose_window(static_cast<std::uint64_t>(status.st_size), offset, length,
                                      static_cast<std::uint64_t>(::sysconf(_SC_PAGESIZE)));
    if (!chosen) {
        error = chosen.error();
        return;
    }
    if (chosen->data_size == 0) {
        return;
    }
    void* const address = ::mmap(nullptr, chosen->mapped_length, PROT_READ, MAP_PRIVATE,
                                 opened.get(), static_cast<off_t>(chosen->mapped_offset));
    if (address == MAP_FAILED) {
        error = last_error();
        return;
    }
    adopt(address, *chosen);
}

void mapped_file::unmap() noexcept {
    if (base_ != nullptr) {
        ::munmap(base_, window_.mapped_length);
    }
}

#endif

void mapped_file::adopt(void* base, detail::mapped_window const& window) noexcept {
    base_ = base;
    window_ = window;
}

mapped_file::mapped_file(std::filesystem::path const& file, std::uint64_t offset,
                         std::size_t length) {
    std::error_code error;
    *this = mapped_file(file, offset, length, error);
    if (error) {
        throw std::filesystem::filesystem_error("bq::mapped_file", file, error);
    }
}

mapped_file::mapped_file(std::filesystem::path const& file, std::error_code& error) noexcept
    : mapped_file(file, 0, std::size_t(-1), error) {
}

mapped_file::mapped_file(std::filesystem::path const& file, std::uint64_t offset,
                         std::error_code& error) noexcept
    : mapped_file(file, offset, std::size_t(-1), error) {
}

mapped_file::mapped_file(mapped_file&& other) noexcept
    : base_(std::exchange(other.base_, nullptr)), window_(std::exchange(other.window_, {})) {
}

mapped_file& mapped_file::operator=(mapped_file&& other) noexcept {
    mapped_file taken(std::move(other));
    std::swap(base_, taken.base_);
    std::swap(window_, taken.window_);
    return *this;
}

mapped_file::~mapped_file() {
    unmap();
}

} // namespace bq
