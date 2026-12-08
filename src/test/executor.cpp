#include <bq/detail/parallel.hpp>
#include <bq/executor.hpp>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

class counting_executor final : public bq::executor {
public:
    void submit(std::size_t count, std::function<void()> const&) override { submitted += count; }

    std::size_t submitted = 0;
};

class default_installed {
public:
    explicit default_installed(std::shared_ptr<bq::executor> executor) {
        bq::set_default_executor(std::move(executor));
    }
    default_installed(default_installed const&) = delete;
    default_installed& operator=(default_installed const&) = delete;
    ~default_installed() { bq::set_default_executor(nullptr); }
};

void wait_until_at_least(std::atomic<std::size_t> const& counter, std::size_t target) {
    for (auto seen = counter.load(); seen < target; seen = counter.load()) {
        counter.wait(seen);
    }
}

void count_one(std::atomic<std::size_t>& counter) {
    counter.fetch_add(1);
    counter.notify_all();
}

class late_executor final : public bq::executor {
public:
    void submit(std::size_t count, std::function<void()> const& work) override {
        for (std::size_t i = 0; i < count; ++i) {
            held.push_back(work);
        }
    }

    void run_held() {
        for (auto& work : std::exchange(held, {})) {
            work();
        }
    }

    std::vector<std::function<void()>> held;
};

// A queue of `size` items that the caller and the helpers claim one at a time.
class shared_queue {
public:
    explicit shared_queue(std::size_t size) : claims_(size) {}

    void work(bq::detail::parallel_call const& call) {
        while (!call.revoked()) {
            auto const item = next_.fetch_add(1);
            if (item >= claims_.size()) {
                return;
            }
            claims_[item].fetch_add(1);
        }
    }

    void work_all() {
        for (auto item = next_.fetch_add(1); item < claims_.size(); item = next_.fetch_add(1)) {
            claims_[item].fetch_add(1);
        }
    }

    bool each_item_claimed_once() const {
        return std::ranges::all_of(claims_, [](auto const& claims) { return claims.load() == 1; });
    }

private:
    std::atomic<std::size_t> next_ = 0;
    std::vector<std::atomic<std::size_t>> claims_;
};

} // namespace

BOOST_AUTO_TEST_SUITE(executor)

BOOST_AUTO_TEST_CASE(nothing_installed_gives_null) {
    BOOST_TEST(bq::current_executor() == nullptr);
}

BOOST_AUTO_TEST_CASE(the_default_is_returned_when_no_scope_is_open) {
    auto const pool = std::make_shared<counting_executor>();
    default_installed const installed(pool);
    BOOST_TEST(bq::current_executor() == pool);
}

BOOST_AUTO_TEST_CASE(a_scope_wins_over_the_default_without_owning_its_executor) {
    default_installed const installed(std::make_shared<counting_executor>());
    counting_executor scoped;
    {
        bq::scoped_executor const scope(&scoped);
        auto const current = bq::current_executor();
        BOOST_TEST(current.get() == &scoped);
        BOOST_TEST(current.use_count() == 0);
    }
    BOOST_TEST(bq::current_executor().get() != &scoped);
}

BOOST_AUTO_TEST_CASE(a_null_scope_hides_the_default) {
    default_installed const installed(std::make_shared<counting_executor>());
    {
        bq::scoped_executor const scope(nullptr);
        BOOST_TEST(bq::current_executor() == nullptr);
    }
    BOOST_TEST(bq::current_executor() != nullptr);
}

BOOST_AUTO_TEST_CASE(the_innermost_scope_wins_and_closing_it_restores_the_outer_one) {
    counting_executor outer;
    counting_executor inner;
    bq::scoped_executor const outer_scope(&outer);
    {
        bq::scoped_executor const hiding(nullptr);
        {
            bq::scoped_executor const inner_scope(&inner);
            BOOST_TEST(bq::current_executor().get() == &inner);
        }
        BOOST_TEST(bq::current_executor() == nullptr);
    }
    BOOST_TEST(bq::current_executor().get() == &outer);
}

BOOST_AUTO_TEST_CASE(a_scope_applies_only_to_its_own_thread) {
    auto const fallback = std::make_shared<counting_executor>();
    default_installed const installed(fallback);
    counting_executor scoped;
    bq::scoped_executor const scope(&scoped);

    std::shared_ptr<bq::executor> seen_elsewhere;
    std::thread([&] { seen_elsewhere = bq::current_executor(); }).join();

    BOOST_TEST(seen_elsewhere == fallback);
    BOOST_TEST(bq::current_executor().get() == &scoped);
}

BOOST_AUTO_TEST_CASE(a_thread_pool_runs_work_count_times) {
    std::atomic<std::size_t> runs = 0;
    {
        bq::thread_pool pool(3);
        pool.submit(10, [&] { count_one(runs); });
        pool.submit(0, [&] { count_one(runs); });
        wait_until_at_least(runs, 10);
    }
    BOOST_TEST(runs.load() == 10u);
}

BOOST_AUTO_TEST_CASE(a_thread_pool_counts_the_caller_in_its_concurrency) {
    BOOST_TEST(bq::thread_pool(1).max_concurrency() == 2u);
    BOOST_TEST(bq::thread_pool(4).max_concurrency() == 5u);
}

BOOST_AUTO_TEST_CASE(a_thread_pool_of_zero_threads_uses_the_hardware_count) {
    auto const hardware = std::max<std::size_t>(std::thread::hardware_concurrency(), 1);
    BOOST_TEST(bq::thread_pool(0).max_concurrency() == hardware + 1);
    BOOST_TEST(bq::thread_pool().max_concurrency() == hardware + 1);
    BOOST_TEST(counting_executor().max_concurrency() == hardware);
}

BOOST_AUTO_TEST_CASE(single_calls_wake_a_sleeping_thread_pool_each_time) {
    bq::thread_pool pool(4);
    std::atomic<std::size_t> runs = 0;
    for (std::size_t call = 1; call <= 300; ++call) {
        pool.submit(1, [&] { count_one(runs); });
        wait_until_at_least(runs, call);
        if (call % 50 == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
    }
    BOOST_TEST(runs.load() == 300u);
}

BOOST_AUTO_TEST_CASE(calls_submitted_while_every_thread_is_busy_run_when_one_is_free) {
    bq::thread_pool pool(2);
    std::atomic<std::size_t> blocked = 0;
    std::atomic<bool> release = false;
    std::atomic<std::size_t> runs = 0;
    pool.submit(2, [&] {
        count_one(blocked);
        release.wait(false);
    });
    wait_until_at_least(blocked, 2);
    pool.submit(3, [&] { count_one(runs); });
    pool.submit(1, [&] { count_one(runs); });
    release = true;
    release.notify_all();
    wait_until_at_least(runs, 4);
    BOOST_TEST(runs.load() == 4u);
}

BOOST_AUTO_TEST_CASE(calls_submitted_from_many_threads_all_run) {
    constexpr std::size_t submitters = 6;
    constexpr std::size_t rounds = 200;
    bq::thread_pool pool(3);
    std::atomic<std::size_t> runs = 0;
    {
        std::vector<std::thread> threads;
        for (std::size_t i = 0; i < submitters; ++i) {
            threads.emplace_back([&, i] {
                for (std::size_t round = 0; round < rounds; ++round) {
                    pool.submit(1 + (i + round) % 4, [&] { count_one(runs); });
                }
            });
        }
        for (auto& thread : threads) {
            thread.join();
        }
    }
    std::size_t expected = 0;
    for (std::size_t i = 0; i < submitters; ++i) {
        for (std::size_t round = 0; round < rounds; ++round) {
            expected += 1 + (i + round) % 4;
        }
    }
    wait_until_at_least(runs, expected);
    BOOST_TEST(runs.load() == expected);
}

BOOST_AUTO_TEST_CASE(destroying_a_thread_pool_drops_queued_calls_and_joins_running_ones) {
    std::atomic<std::size_t> started = 0;
    std::atomic<bool> release = false;
    std::atomic<std::size_t> finished = 0;
    {
        auto pool = std::make_unique<bq::thread_pool>(1);
        pool->submit(5, [&] {
            count_one(started);
            release.wait(false);
            count_one(finished);
        });
        wait_until_at_least(started, 1);
        std::thread releaser([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            release = true;
            release.notify_all();
        });
        pool.reset();
        BOOST_TEST(finished.load() == 1u);
        releaser.join();
    }
    BOOST_TEST(started.load() == 1u);
}

BOOST_AUTO_TEST_CASE(a_call_without_an_executor_runs_each_helper_on_its_own_thread) {
    std::atomic<std::size_t> runs = 0;
    std::mutex mutex;
    std::set<std::thread::id> threads;
    bq::detail::parallel_call call(nullptr, 3);
    call.start([&] {
        {
            std::lock_guard const lock(mutex);
            threads.insert(std::this_thread::get_id());
        }
        count_one(runs);
    });
    wait_until_at_least(runs, 3);
    call.finish();
    BOOST_TEST(runs.load() == 3u);
    BOOST_TEST(threads.size() == 3u);
    BOOST_TEST(!threads.contains(std::this_thread::get_id()));
}

BOOST_AUTO_TEST_CASE(the_caller_does_all_the_work_when_the_executor_never_runs_jobs) {
    counting_executor never_runs;
    shared_queue queue(100);
    {
        bq::detail::parallel_call call(&never_runs, 3);
        call.start([&] { queue.work(call); });
        queue.work_all();
        call.finish();
    }
    BOOST_TEST(never_runs.submitted == 3u);
    BOOST_TEST(queue.each_item_claimed_once());
}

BOOST_AUTO_TEST_CASE(jobs_that_start_after_finish_return_without_running) {
    late_executor late;
    auto job_runs = std::make_shared<std::size_t>(0);
    {
        bq::detail::parallel_call call(&late, 2);
        call.start([job_runs] { ++*job_runs; });
        call.finish();
    }
    late.run_held();
    BOOST_TEST(*job_runs == 0u);
}

BOOST_AUTO_TEST_CASE(a_call_on_a_saturated_pool_finishes_on_the_caller) {
    std::atomic<bool> release = false;
    std::atomic<std::size_t> blocking = 0;
    bq::thread_pool pool(1);
    pool.submit(1, [&] {
        count_one(blocking);
        release.wait(false);
    });
    wait_until_at_least(blocking, 1);

    shared_queue queue(100);
    {
        bq::detail::parallel_call call(&pool, 1);
        call.start([&] { queue.work(call); });
        queue.work_all();
        call.finish();
    }
    release = true;
    release.notify_all();
    BOOST_TEST(queue.each_item_claimed_once());
}

BOOST_AUTO_TEST_CASE(a_call_nested_in_a_job_on_a_one_thread_pool_does_not_deadlock) {
    bq::thread_pool pool(1);
    shared_queue inner_queue(100);
    std::atomic<std::size_t> outer_jobs_done = 0;
    {
        bq::detail::parallel_call outer(&pool, 1);
        outer.start([&] {
            {
                bq::detail::parallel_call inner(&pool, 1);
                inner.start([&] { inner_queue.work(inner); });
                inner_queue.work_all();
                inner.finish();
            }
            count_one(outer_jobs_done);
        });
        wait_until_at_least(outer_jobs_done, 1);
        outer.finish();
    }
    BOOST_TEST(inner_queue.each_item_claimed_once());
}

BOOST_AUTO_TEST_CASE(the_first_exception_of_a_job_is_rethrown_once) {
    std::atomic<std::size_t> throwing = 0;
    std::size_t caught = 0;
    {
        bq::detail::parallel_call call(nullptr, 4);
        call.start([&] {
            count_one(throwing);
            throw std::runtime_error("job failed");
        });
        wait_until_at_least(throwing, 4);
        try {
            call.finish();
        } catch (std::runtime_error const& error) {
            BOOST_TEST(error.what() == std::string_view("job failed"));
            ++caught;
        }
        BOOST_CHECK_NO_THROW(call.finish());
    }
    BOOST_TEST(caught == 1u);
}

BOOST_AUTO_TEST_CASE(destroying_a_call_without_finish_waits_for_running_jobs) {
    std::atomic<std::size_t> started = 0;
    std::atomic<std::size_t> finished = 0;
    {
        bq::detail::parallel_call call(nullptr, 2);
        call.start([&] {
            count_one(started);
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            count_one(finished);
            throw std::runtime_error("not rethrown by the destructor");
        });
        wait_until_at_least(started, 2);
    }
    BOOST_TEST(finished.load() == 2u);
}

BOOST_AUTO_TEST_SUITE_END()
