# Use threads for bqz

Use this guide to make bqz reads and writes of large Documents faster with more threads, and to
run them on a thread pool that you already have.

bqz splits its data into blocks of 1 MiB. With more than one thread, a call compresses or
decompresses several blocks at the same time. Threads are off by default.

## Turn on threads for one call

Set the `threads` option. `0` means as many as the Executor allows:

```cpp
#include <bq/format/bqz.hpp>

bq::bqz.write(scene, out, {.threads = 0});
auto const loaded = bq::bqz.read(bytes, {.threads = 0});
auto const view = bq::bqz.view(bq::mapped_file("scene.bqz"), {.threads = 4});
```

With the Multiplexer, use the Settings key `threads`:

```cpp
auto const settings = bq::make_doc({{"bqz", {{"threads", "0"}}}});
bq::doc const scene = bq::mux.read(std::filesystem::path("scene.bqz"), bq::format::id::detect,
                                   {}, settings);
```

With `bqt`: `bqt -s '{bqz{threads~0}}' scene.bqz -o scene.json`.

Without an Executor, each call starts its own threads and joins them before it returns.

## Reuse a thread pool

Starting threads costs time on each call. Install a pool once:

```cpp
#include <bq/executor.hpp>

int main() {
    bq::set_default_executor(std::make_shared<bq::thread_pool>());   // one thread per core
    // … every parallel call uses the pool …
    bq::set_default_executor(nullptr);                               // before main returns
}
```

Reset the default before `main` returns. Otherwise the pool is destroyed during static
destruction.

To use a pool on one thread only, for a scope:

```cpp
bq::thread_pool pool(2);
{
    bq::scoped_executor const scope(&pool);
    auto const view = bq::bqz.view(bytes, {.threads = 0});   // uses `pool`
}
```

## Use your own thread pool

Derive from `bq::executor`. `submit` posts `count` tasks that call `work`, and returns without
waiting:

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

- `max_concurrency()` counts the calling thread, because it works too.
- A task can run late, or after the library call has returned. `work` then returns at once.
- A C++26 `std::execution` scheduler works the same way: start a detached `bulk` sender with
  `count` iterations, each calling `work`.

The calling thread always does work too. A call on a busy pool, or from a task of the same pool,
does not deadlock.

## Choose a block size

| `block_size` | Effect |
|---|---|
| 64 KiB | more blocks to share between threads; about 4.6% larger output, about 22% slower decode |
| 1 MiB (default) | a good balance |
| 4 MiB | smaller output, faster decode on one thread, but few blocks: parallel `read` gives almost nothing |

## Check

- A Document smaller than two blocks is read and written serially.
- `read` uses at most 4 threads; more threads do not help.
- The output of `write` is the same bytes for every value of `threads`.
- A file from the `lz4` command-line tool has no content size, so it decodes serially.

## Related

- [bqz: Threads](../../reference/formats/bqz.md#threads)
- [Executors](../../reference/api/executor.md)
