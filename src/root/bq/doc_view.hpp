#pragma once

#include <bq/flexarray.hpp>
#include <bq/mapped_file.hpp>
#include <bq/tree.hpp>
#include <bq/view_children.hpp>

#include <cstddef>
#include <memory>
#include <memory_resource>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace bq {

using doc_view_node = tree<flexarray_view<std::byte const>, view_children>;

static_assert(std::is_trivially_destructible_v<doc_view_node>);

class doc_view;

namespace detail::view {

using byte_holder = std::variant<std::monostate, mapped_file, std::vector<std::byte>, std::string,
                                 bq::flexarray<std::byte>>;

// The heap block of a Document View: the arena and the bytes its Keys and Payloads point into.
struct state {
    state(std::pmr::memory_resource* upstream, byte_holder&& holder)
        : arena(upstream), owned(std::move(holder)) {}

    std::pmr::monotonic_buffer_resource arena;
    byte_holder owned;
    std::span<std::byte const> bytes;
};

struct state_delete {
    void operator()(state* block) const noexcept {
        auto* const upstream = block->arena.upstream_resource();
        std::destroy_at(block);
        upstream->deallocate(block, sizeof(state), alignof(state));
    }
};

using state_ptr = std::unique_ptr<state, state_delete>;

inline state_ptr make_state(std::pmr::memory_resource* upstream, byte_holder&& holder) {
    auto* const memory = upstream->allocate(sizeof(state), alignof(state));
    try {
        return state_ptr(
            std::construct_at(static_cast<state*>(memory), upstream, std::move(holder)));
    } catch (...) {
        upstream->deallocate(memory, sizeof(state), alignof(state));
        throw;
    }
}

struct doc_view_access;

} // namespace detail::view

// A read-only Document whose Keys and Payloads point into the bytes it was built from.
class doc_view : public doc_view_node {
public:
    doc_view() noexcept = default;

    doc_view(doc_view&& other) noexcept
        : doc_view_node(std::exchange(other.root(), doc_view_node())),
          state_(std::move(other.state_)) {}

    doc_view& operator=(doc_view&& other) noexcept {
        root() = std::exchange(other.root(), doc_view_node());
        state_ = std::move(other.state_);
        return *this;
    }

    doc_view(doc_view const&) = delete;
    doc_view& operator=(doc_view const&) = delete;
    ~doc_view() = default;

    [[nodiscard]] std::span<std::byte const> bytes() const noexcept {
        return state_ ? state_->bytes : std::span<std::byte const>();
    }

private:
    friend struct detail::view::doc_view_access;

    doc_view(detail::view::state_ptr block, doc_view_node const& root) noexcept
        : doc_view_node(root), state_(std::move(block)) {}

    doc_view_node& root() noexcept { return *this; }

    detail::view::state_ptr state_;
};

namespace detail::view {

struct doc_view_access {
    [[nodiscard]] static doc_view make(state_ptr block, doc_view_node const& root) noexcept {
        return doc_view(std::move(block), root);
    }
};

} // namespace detail::view

} // namespace bq
