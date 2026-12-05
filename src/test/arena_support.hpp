#pragma once

#include <bq/doc.hpp>
#include <bq/path.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <memory_resource>
#include <string>
#include <string_view>
#include <utility>

namespace bq::test {

class counting_upstream : public std::pmr::memory_resource {
public:
    std::size_t allocations = 0;

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        ++allocations;
        return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }

    void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(p, bytes, alignment);
    }

    bool do_is_equal(memory_resource const& other) const noexcept override {
        return this == &other;
    }
};

// Spec section 4: a reader may keep working memory on the heap if it frees it before it returns.
enum class transient_heap { forbidden, allowed };

class arena {
public:
    counting_upstream upstream;
    std::pmr::monotonic_buffer_resource resource{&upstream};

    [[nodiscard]] std::pmr::polymorphic_allocator<> allocator() noexcept { return &resource; }

    template <class Operation>
    auto reach(Operation&& operation, transient_heap heap = transient_heap::forbidden) {
        heap_check const check(upstream, heap);
        default_resource_scope const scope(std::pmr::null_memory_resource());
        return std::forward<Operation>(operation)();
    }

private:
    class heap_check {
    public:
        heap_check(counting_upstream const& upstream, transient_heap heap) noexcept
            : upstream_(upstream), refills_before_(upstream.allocations), heap_(heap) {}

        heap_check(heap_check const&) = delete;
        heap_check& operator=(heap_check const&) = delete;

        ~heap_check() {
            auto const news = counting_.news();
            auto const calls = counting_.calls();
            auto const deletes = calls.plain_delete + calls.aligned_delete;
            auto const refills = upstream_.allocations - refills_before_;
            if (heap_ == transient_heap::allowed) {
                BOOST_TEST(news - deletes == refills);
            } else {
                BOOST_TEST(news == refills);
                BOOST_TEST(deletes == 0u);
            }
        }

    private:
        counting_upstream const& upstream_;
        std::size_t refills_before_;
        transient_heap heap_;
        new_calls_scope counting_;
    };
};

using heap_key_doc = bq::pmr::assoc_tree<std::string, bq::pmr::flexarray<std::byte>>;

template <class Tree>
void check_resource(Tree const& tree, std::pmr::memory_resource* resource) {
    BOOST_TEST(tree.children().get_allocator().resource() == resource);
    BOOST_TEST(tree.payload().get_allocator().resource() == resource);
    for (auto const& [key, child] : tree.children()) {
        BOOST_TEST(key.get_allocator().resource() == resource);
        check_resource(child, resource);
    }
}

// More Entries than `IndexThreshold`, so the root builds its index.
inline constexpr std::size_t indexed_width = 20;

inline std::string entry_key(std::size_t n) {
    auto key = "entry " + std::to_string(n) + " ";
    key.resize(40, 'k');
    return key;
}

inline std::string entry_text(std::size_t n) {
    auto text = "payload " + std::to_string(n) + " ";
    text.resize(100, 'p');
    return text;
}

template <class Tree>
Tree fill_sample(Tree root) {
    for (std::size_t n = 0; n < indexed_width; ++n) {
        auto const key = entry_key(n);
        root.put(bq::single(std::string_view(key)) / bq::single(std::string_view(key)),
                 entry_text(n));
    }
    return root;
}

inline bq::doc sample() {
    return fill_sample(bq::doc());
}

inline bq::pmr::doc sample(std::pmr::polymorphic_allocator<> allocator) {
    return fill_sample(bq::pmr::doc(allocator));
}

inline void check_sample(bq::pmr::doc const& tree, std::pmr::memory_resource* resource) {
    bq::test::check_resource(tree, resource);
    BOOST_TEST_REQUIRE(tree.children().size() == indexed_width);
    for (std::size_t n = 0; n < indexed_width; ++n) {
        auto const key = entry_key(n);
        BOOST_TEST(tree.as<std::string>(bq::single(std::string_view(key)) /
                                        bq::single(std::string_view(key))) == entry_text(n));
    }
}

} // namespace bq::test
