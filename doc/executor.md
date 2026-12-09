# Executors

`#include <bq/executor.hpp>`

A parallel library call (for example [`bq::bqz`](bqz.md#threads) `read`, `view` and `write` with
`threads` above 1) gets its helper threads from an Executor. The library keeps no thread pool of
its own (ADR 0027). With no Executor installed, the call starts its own threads and joins them
before it returns.

```cpp
int main() {
    bq::set_default_executor(std::make_shared<bq::thread_pool>());   // hardware count
    // ... parallel calls use the pool ...
    bq::set_default_executor(nullptr);                               // before main returns
}

void load_on(bq::executor& pool) {
    bq::scoped_executor const scope(&pool);   // this thread only, until the scope ends
    // ... parallel calls on this thread use `pool` ...
}
```

## Interface

```cpp
namespace bq {

class executor {
public:
    virtual ~executor() = default;
    virtual void submit(std::size_t count, std::function<void()> const& work) = 0;
    virtual std::size_t max_concurrency() const;   // default: hardware_concurrency(), at least 1
};

class thread_pool final : public executor {
public:
    explicit thread_pool(std::size_t threads = 0);   // 0 = hardware_concurrency(), at least 1
    ~thread_pool() override;                          // drops calls not started, joins
    void submit(std::size_t count, std::function<void()> const& work) override;
    std::size_t max_concurrency() const override;     // threads + 1 (the caller)
};

void set_default_executor(std::shared_ptr<executor> executor);
class scoped_executor { public: explicit scoped_executor(executor* executor) noexcept; };
std::shared_ptr<executor> current_executor();

}
```

### `bq::executor`

- `submit(count, work)` runs `work` up to `count` times on other threads. It may return at once,
  and it may run each call late or never. `work` does not throw and can be called any number of
  times, also after the library call that submitted it has returned (it then returns at once).
- `max_concurrency()` is what `threads = 0` means, counting the calling thread. The default is
  `std::thread::hardware_concurrency()`, at least 1.

### `bq::thread_pool`

A ready-made Executor: `threads` worker threads (0 = the hardware count) on one queue. Each worker
takes one call at a time. An idle worker sleeps on its own `std::atomic::wait` word, so a submit of
N calls wakes at most N workers (a condition variable woke all of them: about 190 µs per call
against 30–120 µs, see [bench.md](bench.md#executor-wake-cost)). `max_concurrency()` is
`threads + 1`, because the calling thread works too. The destructor drops the calls that have not started and joins the workers. Not copyable or
movable.

### Installation

- `set_default_executor(executor)` swaps the process default atomically. Null (the start value)
  means that each parallel call starts its own threads.
- `scoped_executor(executor)` makes a caller-owned Executor the innermost one on this thread until
  the scope is destroyed. Scopes nest. A scope with null hides the default: inside it, calls start
  their own threads.
- `current_executor()` returns the innermost scope on this thread (as a `shared_ptr` with no
  owner), else the process default, else null.

A parallel call reads `current_executor()` once, at the start of its parallel path. With
`threads = 1` it reads no Executor.

## Lifetime rules

- An Executor must outlive its installation and every call that uses it.
- Reset the default with `set_default_executor(nullptr)` before `main` returns. A pool that is
  still the default is destroyed during static destruction, after other static objects it may
  need.
- A scope does not follow work to other threads: a job that runs on a pool thread sees that
  thread's scopes and the process default, not the caller's scope.

## Nested calls

A parallel call never waits for a job that has not started. The calling thread takes work from
the same queue as its helpers; when the queue is empty it revokes the jobs that have not started
and waits only for the jobs that did. So a call on a saturated pool, on a one-thread pool, or
from inside a job of the same pool does not deadlock: in the worst case the calling thread does
all the work.

## Wrapping a user pool

Implement `submit` with the pool's "post a task" function. Copy `work` once and post `count`
tasks that call it:

```cpp
class my_pool_executor final : public bq::executor {
public:
    explicit my_pool_executor(my_pool& pool) : pool_(pool) {}

    void submit(std::size_t count, std::function<void()> const& work) override {
        auto shared = std::make_shared<std::function<void()> const>(work);
        for (std::size_t i = 0; i < count; ++i) {
            pool_.post([shared] { (*shared)(); });
        }
    }

    std::size_t max_concurrency() const override { return pool_.size() + 1; }

private:
    my_pool& pool_;
};
```

A C++26 `std::execution` scheduler works the same way: start a detached sender built from the
scheduler's `bulk` with `count` iterations, each calling `work`. `submit` must not wait for the
sender to complete.
