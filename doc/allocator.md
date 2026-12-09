# Type-agnostic allocators

`#include <bq/allocator.hpp>`

A **type-agnostic allocator** releases storage independently of the element type used to obtain
it: a compatible rebound allocator can deallocate the same storage when the byte extent, the
alignment and the resource are unchanged. This is stronger than ordinary allocator rebinding. It is
not type erasure, object conversion or permission to read arbitrary object representations.

```cpp
bq::pmr::aligned_allocator<std::uint16_t> narrow(&resource);      // at most 64-byte aligned
bq::pmr::aligned_allocator<std::uint64_t> wide(narrow);           // same resource and alignment

std::uint16_t* p = narrow.allocate(8);                            // 16 bytes
using traits = bq::allocator_traits<decltype(narrow)>;
wide.deallocate(traits::rebind_pointer<std::uint64_t>(p), 2);     // the same 16 bytes, 16-aligned
```

## Interface

- `bq::aligned_allocator<T, std::size_t Alignment = 64>`: stateless. A block whose
  [block alignment](#alignment) is at most `__STDCPP_DEFAULT_NEW_ALIGNMENT__` comes from the plain
  `::operator new(bytes)` and goes back to the plain unsized `::operator delete`. Other blocks use
  `::operator new(bytes, std::align_val_t{alignment})` and the matching unsized aligned
  `::operator delete`. No header or per-allocation metadata.
- `bq::pmr::aligned_allocator<T, std::size_t Alignment = 64>`: stores a
  `std::pmr::memory_resource*` and calls `resource()->allocate(n * sizeof(T), alignment)` and
  `resource()->deallocate(p, n * sizeof(T), alignment)` with the block alignment.
- `bq::allocator_traits<A>`: extension of `std::allocator_traits<A>`. It keeps the standard
  interface and behavior and adds allocator capabilities. The primary template derives from
  `std::allocator_traits<A>` and has `is_type_agnostic = false`; `alignment` and
  `rebind_pointer` are then absent. Like `std::allocator_traits<A>`, it can be ill-formed when
  `A` is not an allocator. Both families above set `is_type_agnostic = true`. `std::allocator`
  and `std::pmr::polymorphic_allocator` keep their ordinary traits but are not type-agnostic.
- `bq::type_agnostic_allocator<A>`: concept. It is satisfied when `A` has usable allocator,
  pointer and rebind structure, `bq::allocator_traits<A>` sets `is_type_agnostic = true` and
  keeps the standard traits interface, and it supplies a constant nonzero power-of-two
  `alignment` divisible by `alignof(A::value_type)` and a `noexcept` `rebind_pointer` for its own
  value type. The same checks apply to `rebind_alloc<std::byte>`, which must also have the same
  `alignment` and rebind back to `A`. This catches traits that opt in only some members of a
  family. Allocators whose traits do not set `is_type_agnostic = true`, or set it in a
  malformed specialization, evaluate to `false`. Queries for arbitrary types are not guaranteed
  to be safe: when `std::allocator_traits<A>` is ill-formed, the concept can fail to compile with
  the same error. The concept cannot prove the semantic guarantees below; they are obligations of
  whoever declares an allocator type-agnostic.

Both families provide `value_type`, raw `pointer` and `const_pointer`, `size_type`,
`difference_type`, `rebind`, `allocate(n)`, `deallocate(p, n)`, `max_size()`, `==` and the
propagation traits, and work through `std::allocator_traits` and standard containers. Element
types must be complete, non-cv object types whose alignment divides `Alignment`.

## Alignment

`Alignment` is an upper bound. A block of `bytes` bytes is aligned to
`min(Alignment, bit_floor(bytes))`, and a zero-byte block to `Alignment`. The block alignment
depends only on the byte extent, never on `T`, so allocation and deallocation through rebound
allocators always agree on it. For example, with the default 64: 1 byte gets 1, 17–31 bytes get
16, 32–63 bytes get 32, and 64 bytes or more get 64.

Nothing that fits in a block loses alignment: a type `U` with `sizeof(U) <= bytes` has
`alignof(U) <= bit_floor(bytes)`, so a whole block can always hold, be borrowed as, or be
transferred to `U[]`. Small blocks avoid the slow over-aligned path of the C runtime (glibc
`memalign`, MSVC `_aligned_malloc`). Blocks of 32–63 bytes keep 32-byte alignment and so still
take that path. Isolating a small block on its own cache line (for example to avoid false
sharing) is not a goal: allocate at least `Alignment` bytes for that. See ADR 0007.

`bq::allocator_traits<A>::alignment` is `Alignment`, the upper bound. The default is 64 bytes for
every element type, independent of compiler SIMD flags. `Alignment`
must be a nonzero power of two divisible by `alignof(T)`; otherwise the specialization (and
any `rebind` to such a `T`) does not exist. Rebinding never changes the alignment, so
over-aligned types need an explicit stronger value, for example
`bq::aligned_allocator<over_aligned, 128>`. Different alignments are never allocation-compatible:
there are no conversions between them and they do not compare.

Platform restrictions: the stateless family supports any alignment the implementation's aligned
`operator new` supports (all powers of two on GCC, Clang and MSVC; large values such as page
size or more may waste memory). The PMR family supports what its resource supports;
`std::pmr::new_delete_resource()` accepts any power of two.

## Counts, extents and failure

- Counts are element counts. `max_size()` is `SIZE_MAX / sizeof(T)`, a representational bound,
  not a promise that such an allocation can succeed.
- A count above `max_size()` throws `std::bad_array_new_length` before any byte multiplication
  or backend call.
- Zero counts are forwarded like any other count, as with `std::allocator` and
  `std::pmr::polymorphic_allocator`. `allocate(0)` returns whatever the backend returns (a
  unique non-null pointer from `operator new`); release it with `deallocate(p, 0)`. Do not pass
  `nullptr` to `deallocate`. To keep an empty state free of allocations, do not call
  `allocate(0)`.
- A failed allocation throws `std::bad_alloc` (the PMR family propagates whatever the
  resource throws). It does not change the allocator.
- `deallocate` is `noexcept` and does not run destructors.

## Deallocation preconditions

`deallocate(p, n)` requires that `p` is a valid handle to an outstanding allocation made by a
compatible allocator (same family, same alignment, equal resource) and that
`n * sizeof(T)` equals the byte extent of that allocation, so
`source_count * sizeof(Source) == target_count * sizeof(Target)`. Each allocation is released once. Violations are undefined behavior;
the stateless family cannot detect a wrong count, and a wrong count can select the wrong
`operator delete` form or alignment, because the block alignment follows from the byte extent.

## Pointer conversion

`bq::allocator_traits<A>::rebind_pointer<U>(p)` converts a handle from `A::pointer` to
the pointer of `rebind_alloc<U>`. It is `noexcept`, constant-time, does not allocate and does not
touch elements. Null converts to null, `rebind_pointer<value_type>` returns an equivalent handle,
and converting to `U` and back yields an equivalent usable handle. It works for any allocation
from a compatible rebound allocator, including replacement storage.

It transports a handle only. It does not check that byte extents divide evenly, does not start
object lifetimes, does not grant multiple ownership and does not make typed access valid.

## Object lifetimes

`allocate` supplies uninitialized storage: no element objects are alive. Create objects with
`std::allocator_traits::construct`, `std::construct_at` or placement new before accessing them,
and destroy them before deallocation. Under the C++ object model, storage from `::operator new`
implicitly creates objects of implicit-lifetime types as needed; do not rely on this for
arbitrary PMR resources, and never for other types. Converting a pointer with `rebind_pointer`
does not create or convert objects.

## Stateless family semantics

`bq::aligned_allocator` is empty. All instances with the same alignment compare equal across
element types and convert implicitly between element types (`noexcept`). Propagation is as for
`std::allocator`: `is_always_equal` and `propagate_on_container_move_assignment` are true; copy
assignment and swap do not propagate.

## PMR family semantics

- Default construction selects `std::pmr::get_default_resource()` at construction time.
- `explicit aligned_allocator(std::pmr::memory_resource* r)` uses `r`, which must not be null.
- Converting construction from another element type with the same alignment, and implicit
  construction from `std::pmr::polymorphic_allocator<U>`, keep the source's resource. The latter
  only selects a resource: it does not authorize deallocating storage obtained from the standard
  allocator. To go back, construct `std::pmr::polymorphic_allocator<U>(a.resource())`.
- `resource()` returns the resource. **The caller owns the resource and must keep it alive while
  any allocator or allocation uses it.**
- Two instances with the same alignment are equal when their resources compare equal
  (`*a.resource() == *b.resource()`, so identity or `memory_resource::is_equal`).
- `is_always_equal` and all three propagation traits are false.
  `select_on_container_copy_construction()` returns a default-constructed allocator.

With standard containers this gives the usual non-propagating behavior:

```cpp
using allocator = bq::pmr::aligned_allocator<std::string>;
using strings = std::list<std::string, allocator>;
strings source(allocator{&arena});

strings copy(source);                         // default resource of the moment, not &arena
strings extended(source, allocator{&pool});   // allocator-extended copy: &pool
strings moved(std::move(source));             // move construction keeps &arena
strings peer(allocator{&arena});
swap(moved, peer);                            // valid only because both allocators are equal
copy = moved;                                 // assignment keeps copy's resource, copies elements
copy = std::move(moved);                      // keeps copy's resource; moves elements if unequal
```

Uses-allocator construction accepts a standard PMR allocator:

```cpp
using values = std::vector<int, bq::pmr::aligned_allocator<int>>;
auto v = std::make_obj_using_allocator<values>(std::pmr::polymorphic_allocator<>(&arena), 3, 7);
```

Containers that retype their storage rebind by construction (`Alloc<U>(alloc)`), not by
`select_on_container_copy_construction`, so the resource is kept.

## Declaring a third-party allocator type-agnostic

Specialize `bq::allocator_traits` only when the whole allocator family meets the contract above.
The concept checks only the `std::byte` member of the family; the other members are your
obligation. It also checks that the allocator and its `std::byte` rebind are constructible from
each other, as the standard allocator requirements demand: containers convert between them. The
conversions must not throw.
The specialization must keep the standard allocator-traits interface: derive from
`std::allocator_traits<A>` and add the stronger contract:

```cpp
template <class T>
struct bq::allocator_traits<my_allocator<T>> : std::allocator_traits<my_allocator<T>> {
    static constexpr bool is_type_agnostic = true;
    static constexpr std::size_t alignment = 32;

    template <class U>
    static my_pointer<U> rebind_pointer(my_pointer<T> p) noexcept {
        return {static_cast<U*>(static_cast<void*>(p.address)), p.handle_state};
    }
};
```

A fancy pointer must carry all state needed for deallocation through the conversion; a raw
address alone does not replace that state.
