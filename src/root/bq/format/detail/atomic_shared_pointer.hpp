#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <utility>

namespace bq::format::detail {

#if defined(__cpp_lib_atomic_shared_ptr)
template <class T>
class atomic_shared_pointer {
public:
    explicit atomic_shared_pointer(std::shared_ptr<T> value) noexcept : value_(std::move(value)) {}

    std::shared_ptr<T> load() const noexcept { return value_.load(); }
    void store(std::shared_ptr<T> value) noexcept { value_.store(std::move(value)); }

private:
    std::atomic<std::shared_ptr<T>> value_;
};
#else
template <class T>
class atomic_shared_pointer {
public:
    explicit atomic_shared_pointer(std::shared_ptr<T> value) noexcept : value_(std::move(value)) {}

    std::shared_ptr<T> load() const noexcept {
        std::lock_guard const lock(mutex_);
        return value_;
    }

    void store(std::shared_ptr<T> value) noexcept {
        std::lock_guard const lock(mutex_);
        value_.swap(value);
    }

private:
    mutable std::mutex mutex_;
    std::shared_ptr<T> value_;
};
#endif

} // namespace bq::format::detail
