#pragma once

#include <bq/detail/config.hpp>

#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace bq {

template <class Container, class Allocator = std::allocator<void>>
class boxed {
    using traits = std::allocator_traits<Allocator>;

public:
    using container_type = Container;
    using allocator_type = Allocator;

    boxed() noexcept(noexcept(Allocator())) = default;

    explicit boxed(allocator_type const& alloc) noexcept : allocator_(alloc) {}

    boxed(boxed const& other)
        : boxed(other, traits::select_on_container_copy_construction(other.allocator_)) {}

    boxed(boxed const& other, allocator_type const& alloc) : allocator_(alloc) {
        if (other.box_) {
            box_ = make_box(*other.box_);
        }
    }

    boxed(boxed&& other) noexcept
        : allocator_(std::move(other.allocator_)), box_(std::exchange(other.box_, nullptr)) {}

    boxed(boxed&& other, allocator_type const& alloc) : allocator_(alloc) {
        if (allocator_ == other.allocator_) {
            box_ = std::exchange(other.box_, nullptr);
        } else if (other.box_) {
            box_ = make_box(std::move(*other.box_));
        }
    }

    boxed& operator=(boxed const& other) {
        if (this == &other) {
            return *this;
        }
        if constexpr (traits::propagate_on_container_copy_assignment::value) {
            if (allocator_ != other.allocator_) {
                reset();
            }
            allocator_ = other.allocator_;
        }
        assign_elements(other);
        return *this;
    }

    boxed&
    operator=(boxed&& other) noexcept(traits::propagate_on_container_move_assignment::value ||
                                      traits::is_always_equal::value) {
        if (this == &other) {
            return *this;
        }
        if (can_take_box_from(other)) {
            reset();
            if constexpr (traits::propagate_on_container_move_assignment::value) {
                allocator_ = std::move(other.allocator_);
            }
            box_ = std::exchange(other.box_, nullptr);
        } else {
            assign_elements(std::move(other));
        }
        return *this;
    }

    ~boxed() { reset(); }

    [[nodiscard]] Container& operator*() {
        if (!box_) {
            box_ = make_box();
        }
        return *box_;
    }

    [[nodiscard]] Container const& operator*() const {
        if (box_) {
            return *box_;
        }
        static Container const empty{};
        return empty;
    }

    [[nodiscard]] Container* operator->() { return std::addressof(**this); }

    [[nodiscard]] Container const* operator->() const { return std::addressof(**this); }

    [[nodiscard]] allocator_type get_allocator() const noexcept { return allocator_; }

    void swap(boxed& other) noexcept {
        if constexpr (traits::propagate_on_container_swap::value) {
            std::ranges::swap(allocator_, other.allocator_);
        }
        std::ranges::swap(box_, other.box_);
    }

    friend void swap(boxed& lhs, boxed& rhs) noexcept { lhs.swap(rhs); }

    friend bool operator==(boxed const& lhs, boxed const& rhs) {
        return lhs.box_ == rhs.box_ || *lhs == *rhs;
    }

private:
    using box_allocator = typename traits::template rebind_alloc<Container>;
    using box_traits = std::allocator_traits<box_allocator>;

    template <class... Args>
    Container* make_box(Args&&... args) {
        box_allocator alloc(allocator_);
        Container* box = box_traits::allocate(alloc, 1);
        try {
            construct(box, std::forward<Args>(args)...);
        } catch (...) {
            box_traits::deallocate(alloc, box, 1);
            throw;
        }
        return box;
    }

    template <class... Args>
    void construct(Container* box, Args&&... args) {
        if constexpr (std::uses_allocator_v<Container, Allocator> &&
                      std::is_constructible_v<Container, std::allocator_arg_t, Allocator const&,
                                              Args...>) {
            ::new (static_cast<void*>(box))
                Container(std::allocator_arg, allocator_, std::forward<Args>(args)...);
        } else if constexpr (std::uses_allocator_v<Container, Allocator> &&
                             std::is_constructible_v<Container, Args..., Allocator const&>) {
            ::new (static_cast<void*>(box)) Container(std::forward<Args>(args)..., allocator_);
        } else {
            ::new (static_cast<void*>(box)) Container(std::forward<Args>(args)...);
        }
    }

    bool can_take_box_from(boxed const& other) const noexcept {
        if constexpr (traits::propagate_on_container_move_assignment::value) {
            return true;
        } else {
            return allocator_ == other.allocator_;
        }
    }

    template <class Other>
    void assign_elements(Other&& other) {
        if (!other.box_) {
            reset();
        } else if (box_) {
            *box_ = std::forward_like<Other>(*other.box_);
        } else {
            box_ = make_box(std::forward_like<Other>(*other.box_));
        }
    }

    void reset() noexcept {
        if (box_) {
            box_allocator alloc(allocator_);
            std::destroy_at(box_);
            box_traits::deallocate(alloc, box_, 1);
            box_ = nullptr;
        }
    }

    BQ_NO_UNIQUE_ADDRESS Allocator allocator_{};
    Container* box_ = nullptr;
};

} // namespace bq
