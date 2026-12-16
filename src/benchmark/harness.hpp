#pragma once

#include "run_options.hpp"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <memory>
#include <memory_resource>
#include <string>
#include <string_view>
#include <vector>

namespace bq::benchmark {

using bytes = std::vector<std::byte>;

void do_not_optimize(void const* pointer);

// One timed call. `run` returns false or throws on failure; the row is then marked as failed.
struct row {
    std::string name;
    std::function<bool()> run;
};

// Rows that do the same work on one input, timed in interleaved rounds. The first row is the
// reference of the `rel_time` column.
struct group {
    std::string input;
    std::string op;
    std::size_t bytes = 0;
    std::vector<row> rows;
};

// Moves the row `name` to the front, where it is the reference of its group.
void make_reference(group& g, std::string_view name);

void print_columns(std::ostream& out);
void measure(group const& g, sampling const& timing, std::ostream& out);

bytes read_file(std::filesystem::path const& file);

// A read into a bq::pmr::doc in a new monotonic arena; the Document dies before the arena.
template <class Read>
bool arena_read(Read read) {
    std::pmr::monotonic_buffer_resource arena;
    auto const result = read(std::pmr::polymorphic_allocator<>(&arena));
    do_not_optimize(&result);
    return result.has_value();
}

// A monotonic arena over one buffer that stays allocated between calls, for the `bq-arena-reuse`
// diagnostic rows: the timed calls touch memory that is already mapped. When a call needs more
// than the buffer, the arena takes the extra from the heap and the next call gets a larger buffer.
class reused_arena {
public:
    template <class Read>
    bool read(Read read) {
        overflow_.bytes = 0;
        bool ok = false;
        {
            std::pmr::monotonic_buffer_resource arena(buffer_.get(), size_, &overflow_);
            auto const result = read(std::pmr::polymorphic_allocator<>(&arena));
            do_not_optimize(&result);
            ok = result.has_value();
        }
        if (overflow_.bytes > 0) {
            size_ += 2 * overflow_.bytes;
            buffer_ = std::make_unique_for_overwrite<std::byte[]>(size_);
        }
        return ok;
    }

private:
    struct counting_upstream : std::pmr::memory_resource {
        std::size_t bytes = 0;
        void* do_allocate(std::size_t n, std::size_t alignment) override {
            bytes += n;
            return std::pmr::new_delete_resource()->allocate(n, alignment);
        }
        void do_deallocate(void* p, std::size_t n, std::size_t alignment) override {
            std::pmr::new_delete_resource()->deallocate(p, n, alignment);
        }
        bool do_is_equal(memory_resource const& other) const noexcept override {
            return this == &other;
        }
    };

    std::size_t size_ = 64 * 1024;
    std::unique_ptr<std::byte[]> buffer_ = std::make_unique_for_overwrite<std::byte[]>(size_);
    counting_upstream overflow_;
};

// The `bq-arena-reuse` row of `read(allocator)`. One call before timing grows the arena to fit a
// whole load.
template <class Read>
row arena_reuse_row(std::string name, Read read) {
    auto const arena = std::make_shared<reused_arena>();
    arena->read(read);
    return {std::move(name), [arena, read] { return arena->read(read); }};
}

} // namespace bq::benchmark
