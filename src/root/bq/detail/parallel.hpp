#pragma once

#include <bq/executor.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#endif

namespace bq::detail {

// Spec "Threads", `threads'`: `threads`, or `max_concurrency()` when it is 0 (the hardware count,
// at least 1, without an Executor).
inline std::size_t thread_limit(std::size_t threads, executor const* executor) {
    if (threads != 0) {
        return threads;
    }
    if (executor != nullptr) {
        return executor->max_concurrency();
    }
    return std::max(std::thread::hardware_concurrency(), 1u);
}

// The threads of one parallel call, the caller included, and the Executor that runs the helpers.
struct thread_plan {
    std::size_t threads = 1;
    std::shared_ptr<bq::executor> executor;
};

// Spec "Threads": `min(threads', most)` threads, with `current_executor()` read once. One thread,
// with no Executor read, for `threads = 1` or `most < 2`.
inline thread_plan plan_threads(std::size_t threads, std::uint64_t most) {
    if (threads == 1 || most < 2) {
        return {};
    }
    auto executor = current_executor();
    auto const count = std::min<std::uint64_t>(thread_limit(threads, executor.get()), most);
    return {static_cast<std::size_t>(count), std::move(executor)};
}

// A short busy-wait step for spin loops.
inline void cpu_pause() noexcept {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    _mm_pause();
#elif defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#elif defined(__aarch64__)
    asm volatile("yield");
#endif
}

// Spec "Threads in read": spins with a pause for about `spin` (the probe's 1-3 ms), then blocks
// with `atomic::wait`, until `word` no longer holds `old`. Returns the new value.
template <class T>
T wait_while_equal(std::atomic<T> const& word, T old,
                   std::chrono::microseconds spin = std::chrono::microseconds(2000)) noexcept {
    auto const deadline = std::chrono::steady_clock::now() + spin;
    for (unsigned step = 1;; ++step) {
        if (auto const seen = word.load(std::memory_order_acquire); seen != old) {
            return seen;
        }
        cpu_pause();
        if (step % 64 == 0 && std::chrono::steady_clock::now() > deadline) {
            break;
        }
    }
    for (;;) {
        word.wait(old, std::memory_order_acquire);
        if (auto const seen = word.load(std::memory_order_acquire); seen != old) {
            return seen;
        }
    }
}

// Spec "Internal protocol": the helper threads of one parallel call. The caller works the same
// queue as the jobs, so a call finishes even when no job ever runs.
class parallel_call {
public:
    // helpers = threads - 1, already capped by the caller. executor may be null.
    parallel_call(executor* executor, std::size_t helpers)
        : executor_(executor), helpers_(helpers), state_(std::make_shared<state>()) {}

    parallel_call(parallel_call const&) = delete;
    parallel_call& operator=(parallel_call const&) = delete;

    ~parallel_call() { wait_for_jobs(); }

    // Starts the helpers; each runs `job` once. `job` loops on the call's shared queue.
    void start(std::function<void()> job) {
        state_->job = std::move(job);
        auto entry = [state = state_] { state->run_job(); };
        if (executor_ != nullptr) {
            executor_->submit(helpers_, entry);
            return;
        }
        threads_.reserve(helpers_);
        for (std::size_t i = 0; i < helpers_; ++i) {
            threads_.emplace_back(entry);
        }
    }

    // True when the caller revoked the call; jobs check it before they take work.
    bool revoked() const noexcept { return (state_->word.load(std::memory_order_acquire) & revoked_bit) != 0; }

    // Revokes jobs that have not started and waits for the ones that did. Rethrows the first
    // exception of a job, once.
    void finish() {
        wait_for_jobs();
        if (auto error = std::exchange(state_->error, nullptr)) {
            std::rethrow_exception(std::move(error));
        }
    }

private:
    static constexpr std::size_t revoked_bit = 1;
    static constexpr std::size_t failed_bit = 2;
    static constexpr std::size_t one_active = 4;

    struct state {
        // A job that starts after revocation returns without touching `job`, so the caller's
        // stack is not used after `finish` returns.
        void run_job() noexcept {
            auto seen = word.load(std::memory_order_relaxed);
            do {
                if ((seen & revoked_bit) != 0) {
                    return;
                }
            } while (!word.compare_exchange_weak(seen, seen + one_active, std::memory_order_acquire,
                                                 std::memory_order_relaxed));
            try {
                job();
            } catch (...) {
                if ((word.fetch_or(failed_bit, std::memory_order_relaxed) & failed_bit) == 0) {
                    error = std::current_exception();
                }
            }
            auto const left = word.fetch_sub(one_active, std::memory_order_acq_rel) - one_active;
            if (left < one_active && (left & revoked_bit) != 0) {
                word.notify_all();
            }
        }

        std::atomic<std::size_t> word = 0;
        std::exception_ptr error;
        std::function<void()> job;
    };

    void wait_for_jobs() noexcept {
        auto seen = state_->word.fetch_or(revoked_bit, std::memory_order_acq_rel) | revoked_bit;
        while (seen >= one_active) {
            state_->word.wait(seen, std::memory_order_acquire);
            seen = state_->word.load(std::memory_order_acquire);
        }
        for (auto& thread : threads_) {
            if (thread.joinable()) {
                thread.join();
            }
        }
        state_->job = nullptr;
    }

    executor* executor_;
    std::size_t helpers_;
    std::shared_ptr<state> state_;
    std::vector<std::thread> threads_;
};

} // namespace bq::detail
