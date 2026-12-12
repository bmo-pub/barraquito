#pragma once

#include <bq/flexarray.hpp>
#include <bq/ordered_multimap.hpp>
#include <bq/tree.hpp>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#define BQ_TEST_UNREADABLE_PAYLOADS 1
#elif __has_include(<sys/mman.h>)
#include <sys/mman.h>
#include <unistd.h>

#define BQ_TEST_UNREADABLE_PAYLOADS 1
#endif

#if BQ_TEST_UNREADABLE_PAYLOADS

#include <cstddef>
#include <cstring>
#include <new>
#include <string_view>

namespace bq::test {

template <class Node>
using view_entries = bq::ordered_multimap<std::string_view, Node>;

// A Tree whose Payloads point into memory that the Tree does not own.
using payload_view_tree = bq::tree<bq::flexarray_view<std::byte const>, view_entries>;

// One readable page of `a`, then pages that fault on any access. A writer that reads past the
// first byte of a Payload made by `payload` crashes.
class unreadable_bytes {
public:
    explicit unreadable_bytes(std::size_t size) : page_(page_size()), size_(page_ + size) {
        memory_ = static_cast<std::byte*>(reserve_unreadable(size_));
        if (!make_readable(memory_, page_)) {
            release(memory_, size_);
            throw std::bad_alloc();
        }
        std::memset(memory_, 'a', page_);
    }

    unreadable_bytes(unreadable_bytes const&) = delete;
    unreadable_bytes& operator=(unreadable_bytes const&) = delete;

    ~unreadable_bytes() { release(memory_, size_); }

    payload_view_tree payload() const {
        return payload_view_tree(bq::flexarray_view<std::byte const>(memory_, size_));
    }

private:
#if defined(_WIN32)
    static std::size_t page_size() {
        SYSTEM_INFO info;
        GetSystemInfo(&info);
        return info.dwPageSize;
    }

    static void* reserve_unreadable(std::size_t size) {
        void* const memory = VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS);
        if (memory == nullptr) {
            throw std::bad_alloc();
        }
        return memory;
    }

    static bool make_readable(void* memory, std::size_t size) {
        DWORD previous;
        return VirtualProtect(memory, size, PAGE_READWRITE, &previous) != 0;
    }

    static void release(void* memory, std::size_t) { VirtualFree(memory, 0, MEM_RELEASE); }
#else
    static std::size_t page_size() { return static_cast<std::size_t>(sysconf(_SC_PAGESIZE)); }

    static void* reserve_unreadable(std::size_t size) {
        void* const memory = mmap(nullptr, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (memory == MAP_FAILED) {
            throw std::bad_alloc();
        }
        return memory;
    }

    static bool make_readable(void* memory, std::size_t size) {
        return mprotect(memory, size, PROT_READ | PROT_WRITE) == 0;
    }

    static void release(void* memory, std::size_t size) { munmap(memory, size); }
#endif

    std::size_t page_;
    std::size_t size_;
    std::byte* memory_ = nullptr;
};

inline payload_view_tree text_view(std::string_view text) {
    return payload_view_tree(bq::flexarray_view<std::byte const>(
        reinterpret_cast<std::byte const*>(text.data()), text.size()));
}

// `[first, large, large, …]` with `count` large elements. With an Interop Descriptor when
// `descriptor` is not empty.
inline payload_view_tree sequence_of_unreadable(unreadable_bytes const& large, std::size_t count,
                                                std::string_view first,
                                                std::string_view descriptor = {}) {
    auto tree = text_view(descriptor);
    tree.children().emplace_back(std::string_view(), text_view(first));
    for (std::size_t i = 0; i < count; ++i) {
        tree.children().emplace_back(std::string_view(), large.payload());
    }
    return tree;
}

} // namespace bq::test

#endif
