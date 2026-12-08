#include <bq/executor.hpp>
#include <bq/format/detail/atomic_shared_pointer.hpp>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace bq {
namespace {

using default_executor = format::detail::atomic_shared_pointer<executor>;

default_executor& process_default() {
    static default_executor instance(nullptr);
    return instance;
}

std::size_t hardware_threads() {
    return std::max(std::thread::hardware_concurrency(), 1u);
}

thread_local scoped_executor const* innermost_scope = nullptr;

} // namespace

std::size_t executor::max_concurrency() const {
    return hardware_threads();
}

// Spec "Executor wake cost": each worker sleeps on its own wake word, so a submit of N calls wakes
// at most N idle workers, not all of them.
struct thread_pool::state {
    struct entry {
        std::shared_ptr<std::function<void()> const> work;
        std::size_t calls_left;
    };

    struct alignas(64) worker {
        std::atomic<std::uint32_t> wake = 0;
        std::thread thread;
    };

    explicit state(std::size_t count) : workers(count) { idle.reserve(count); }

    void run_worker(worker& self) {
        std::unique_lock lock(mutex);
        for (;;) {
            if (stopping) {
                return;
            }
            if (queue.empty()) {
                idle.push_back(&self);
                auto const seen = self.wake.load(std::memory_order_relaxed);
                lock.unlock();
                self.wake.wait(seen, std::memory_order_acquire);
                lock.lock();
                continue;
            }
            auto& front = queue.front();
            auto const work = front.work;
            if (--front.calls_left == 0) {
                queue.pop_front();
            }
            lock.unlock();
            (*work)();
            lock.lock();
        }
    }

    static void wake_up(worker& sleeper) {
        sleeper.wake.fetch_add(1, std::memory_order_release);
        sleeper.wake.notify_one();
    }

    void stop_and_join() {
        {
            std::lock_guard const lock(mutex);
            stopping = true;
            queue.clear();
            idle.clear();
        }
        for (auto& sleeper : workers) {
            wake_up(sleeper);
        }
        for (auto& sleeper : workers) {
            if (sleeper.thread.joinable()) {
                sleeper.thread.join();
            }
        }
    }

    std::mutex mutex;
    std::deque<entry> queue;
    std::vector<worker*> idle;
    bool stopping = false;
    std::vector<worker> workers;
};

thread_pool::thread_pool(std::size_t threads)
    : state_(std::make_unique<state>(threads == 0 ? hardware_threads() : threads)) {
    try {
        for (auto& self : state_->workers) {
            self.thread = std::thread([state = state_.get(), &self] { state->run_worker(self); });
        }
    } catch (...) {
        state_->stop_and_join();
        throw;
    }
}

thread_pool::~thread_pool() {
    state_->stop_and_join();
}

void thread_pool::submit(std::size_t count, std::function<void()> const& work) {
    if (count == 0) {
        return;
    }
    auto shared = std::make_shared<std::function<void()> const>(work);
    std::vector<state::worker*> woken;
    {
        std::lock_guard const lock(state_->mutex);
        state_->queue.push_back({std::move(shared), count});
        auto const wake = std::min(count, state_->idle.size());
        woken.assign(state_->idle.end() - static_cast<std::ptrdiff_t>(wake), state_->idle.end());
        state_->idle.resize(state_->idle.size() - wake);
    }
    for (auto* sleeper : woken) {
        state::wake_up(*sleeper);
    }
}

std::size_t thread_pool::max_concurrency() const {
    return state_->workers.size() + 1;
}

void set_default_executor(std::shared_ptr<executor> executor) {
    process_default().store(std::move(executor));
}

scoped_executor::scoped_executor(executor* executor) noexcept
    : executor_(executor), outer_(innermost_scope) {
    innermost_scope = this;
}

scoped_executor::~scoped_executor() {
    innermost_scope = outer_;
}

std::shared_ptr<executor> current_executor() {
    if (innermost_scope != nullptr) {
        return std::shared_ptr<executor>(std::shared_ptr<executor>(), innermost_scope->executor_);
    }
    return process_default().load();
}

} // namespace bq
