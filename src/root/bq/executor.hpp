#pragma once

#include <cstddef>
#include <functional>
#include <memory>

namespace bq {

// ADR 0068: where parallel calls get their helper threads. The library keeps no pool.
class executor {
public:
    virtual ~executor() = default;
    // Runs `work` up to `count` times on other threads. May return at once, and may run each
    // call late or never. `work` does not throw and can be called any number of times.
    virtual void submit(std::size_t count, std::function<void()> const& work) = 0;
    // What `threads = 0` means, counting the caller. Default: hardware_concurrency(), at least 1.
    virtual std::size_t max_concurrency() const;
};

class thread_pool final : public executor {
public:
    // 0 = hardware_concurrency(), at least 1.
    explicit thread_pool(std::size_t threads = 0);
    // Drops calls not started and joins.
    ~thread_pool() override;
    thread_pool(thread_pool const&) = delete;
    thread_pool& operator=(thread_pool const&) = delete;
    void submit(std::size_t count, std::function<void()> const& work) override;
    // threads + 1 (the caller).
    std::size_t max_concurrency() const override;

private:
    struct state;
    std::unique_ptr<state> state_;
};

// Swaps the process default atomically. Null: each parallel call starts its own threads.
void set_default_executor(std::shared_ptr<executor> executor);

// Makes a caller-owned Executor this thread's innermost one until destroyed. Null hides the
// default.
class scoped_executor {
public:
    explicit scoped_executor(executor* executor) noexcept;
    scoped_executor(scoped_executor const&) = delete;
    scoped_executor& operator=(scoped_executor const&) = delete;
    ~scoped_executor();

private:
    friend std::shared_ptr<executor> current_executor();

    executor* executor_;
    scoped_executor const* outer_;
};

// The innermost scope on this thread (non-owning), else the process default, else null.
std::shared_ptr<executor> current_executor();

} // namespace bq
