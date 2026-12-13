# Tagged dynamic arrays

`#include <bq/flexarray.hpp>`

A contiguous owning array with a runtime size, a type-agnostic allocator and a compile-time tag,
a ref that accesses and mutates an existing owner, a span-like view of its elements, and explicit
casts that retag or retype them.

```cpp
struct position;

bq::flexarray<float, position> positions(3, 0.0f);       // fits inline, no allocation
bq::flexarray_view<float, position> view = positions;    // borrows the elements
positions.resize(5);                                     // 20 bytes of 16-byte aligned heap
                                                         // storage; keeps 3 elements,
                                                         // 2 uninitialized

bq::flexarray_ref<float, position> ref = positions;      // refers to the owner
ref.resize(2);                                           // resizes positions
bq::flexarray<float, position> taken = ref.extract();    // positions is now empty

bq::flexarray<std::byte> bytes(16);
auto floats = bq::flexarray_cast<bq::flexarray<float, position>>(std::move(bytes)); // no copy
```

## Types

- `bq::flexarray<T, Tag = void, Allocator = bq::aligned_allocator<T>>`: owning array.
- `bq::pmr::flexarray<T, Tag = void>`: `bq::flexarray<T, Tag, bq::pmr::aligned_allocator<T>>`.
- `bq::flexarray_ref<T, Tag = void, Allocator = bq::aligned_allocator<std::remove_const_t<T>>>`:
  non-owning handle to an existing owner, including structural mutation. `T` may be const.
- `bq::pmr::flexarray_ref<T, Tag = void>`: the ref with
  `bq::pmr::aligned_allocator<std::remove_const_t<T>>`.
- `bq::flexarray_view<T, Tag = void>`: non-owning view of elements, like a dynamic-extent
  `std::span`. `T` may be const.

All expose `value_type`, `tag_type`, `size_type`, `difference_type`, `reference`,
`const_reference`, `pointer`, `const_pointer`, `iterator`, `const_iterator`, `reverse_iterator`
and `const_reverse_iterator`. The owner and the ref also expose `allocator_type`; the ref and
the view expose `element_type`. Forward iterators are raw pointers; reverse iterators use
`std::reverse_iterator`.

`Allocator` must satisfy `bq::type_agnostic_allocator` (see [Type-agnostic allocators](allocator.md)) with
`value_type` equal to `T`. `std::allocator` and `std::pmr::polymorphic_allocator` are rejected.
Alignment of heap storage comes from the allocator. The heap block is always exactly the array's
byte size, and the supplied allocators align it to `min(Alignment, bit_floor(bytes))`: at most 64
bytes by default, and enough for every type that fits in the block (see
[Type-agnostic allocators](allocator.md#alignment)). Over-aligned elements need an explicitly stronger
allocator, for example `bq::aligned_allocator<T, 128>`. Short arrays are stored inline, with only
the owner object's alignment (see Inline storage).

## Supported elements

An owner's `T` must be a non-cv, non-array object type that is trivially copyable, trivially
copy-constructible, trivially copy-assignable and trivially destructible (and, where the library
provides `std::is_implicit_lifetime`, an implicit-lifetime type). These types are
implicit-lifetime types and have no const or reference members. A trivial default constructor
is not required: a type with a user-provided default constructor or no default constructor
is accepted. A view accepts the same types, optionally const.

### Element lifetimes

Size construction and growth begin the lifetimes of the new elements (and of their subobjects)
without initializing them and without calling any constructor. The implementation uses
`std::start_lifetime_as_array` when the library provides it, otherwise it applies `std::memmove`
to the new storage onto itself, which implicitly creates the elements. New elements have
indeterminate values: write them before reading them. Fill operations initialize elements
explicitly.

## Owner

- Construction: default (empty), `flexarray(alloc)`, `flexarray(n, alloc = {})` (uninitialized),
  `flexarray(n, value, alloc = {})`, `flexarray(std::from_range, range, alloc = {})`, copy, move,
  allocator-extended copy and move, and the two explicit copies below.
- Access: `operator[]`, `at` (throws `std::out_of_range`), `front`, `back`, `data`, `begin`/`end`,
  `cbegin`/`cend`, `rbegin`/`rend`, `crbegin`/`crend`. `data()` always returns `T*`, also with
  fancy-pointer allocators, and returns `nullptr` when the owner is empty.
- Size: `size` (elements, not bytes), `size_bytes` (`size() * sizeof(T)`), `empty`, `max_size`.
  Standard containers have no `size_bytes`; it is provided because the owner, the ref and the view
  describe the same byte storage.
- Modification: `resize(n)`, `resize(n, value)`, `assign(n, value)`, `assign_range(range)`,
  `fill(value)`, `clear`, `swap`, and copy and move assignment. Byte owners also have
  `assign_storage(owner)` (see below).

There is no capacity, `reserve`, append or `push_back`. Storage holds exactly `size()`
elements, either inline in the owner object or in one allocation of exactly `size_bytes()`
bytes (see Inline storage).

- An empty owner holds no allocation and never calls the allocator. `allocate(0)` is never
  called.
- `resize(n)` keeps the first `min(n, size())` elements. New elements are uninitialized.
  `resize(n, value)` sets the new elements to `value`. A size change replaces the storage, also
  when it shrinks: it allocates unless the new size fits inline. A same-size resize keeps the
  storage. `resize(0)` releases the storage.
- `assign(n, value)` and `assign_range(range)` replace the contents and keep the storage when
  the size does not change. `clear()` releases the storage.
- A count above `max_size()` throws `std::length_error` before any allocation and before any
  change to the owner.
- Copying operations that allocate leave the owner unchanged if the allocation or, for
  `assign_range`, the iteration throws.
- A same-size `assign_range` writes in place and does not allocate, also for ranges whose
  iteration or conversion can throw. If it throws, the owner keeps its size and storage, but the
  values of its elements are unspecified. Through a retyped ref, the owner's elements are then
  objects of the ref's element type (see Lifetimes).
- `assign_range` requires that the range does not refer to the owner's own elements, except for
  a matching-element span (below).

### Inline storage

The owner object has a small inline buffer that overlaps its heap handle and byte count, as a
short string does in a string object. An array that fits in it allocates nothing. An array that
does not fit allocates from the allocator as described above, with the allocator's exact byte
extent and alignment. There is no interface to query or change this; storage is selected by size
alone.

- The buffer holds the bytes that the object has beside its byte count: 15 bytes for a raw
  pointer handle on a 64-bit platform, so `bq::flexarray<T>` stays two words. Wider fancy-pointer
  handles give a larger buffer.
- The buffer starts at an address aligned to `alignof` of the owner (8 on 64-bit platforms). An
  element type fits when `size() * sizeof(T)` fits in the buffer and `alignof(T)` is at most
  that alignment. Otherwise it always allocates. The owner is never over-aligned to make room.
- Inline storage does not have the allocator's alignment. Casts check it (see Checks and
  failures).
- `data()` is `nullptr` only when the owner is empty. A non-empty inline array's `data()` points
  into the owner object.
- A change between inline and heap storage is a reallocation: it invalidates views and element
  pointers, as a heap reallocation does. It does not affect refs. Growth out of the buffer leaves
  the owner unchanged if the allocation or the element writes throw. A shrink into the buffer
  copies the elements first and then releases the heap allocation.
- Copy and move of an inline array copy the bytes and do not call the allocator. A moved-from
  inline owner is empty. The allocator rules below are otherwise unchanged.

Iterators are raw pointers. A range-based loop, or a loop over a cached `data()` and `size()`,
selects the storage once. Use these loops in hot code while the owner is not structurally
modified.

An indexed loop such as `for (i = 0; i < a.size(); ++i) a[i]...` decodes the size and selects the
storage on every call to `size()` and `operator[]`. The compiler can move this work out of the
loop, but this is not guaranteed. It depends on the compiler, the element type and the stores in
the loop.

### Span assignment

`assign_range(span)` with a `std::span<T, N>` or `std::span<T const, N>` of the owner's own
element type `T` (any extent) copies the object representations. It is valid if the span refers
to the owner's own elements, including self-assignment and an overlapping subspan.

- At the same size it writes in place with `std::memmove` and does not allocate. At another
  size it copies into new storage while the span is still valid, then releases the old storage.
  An empty span releases the storage without reading the span or allocating.
- The count is checked against `max_size()` before any change. If the allocation fails, the
  owner is unchanged.
- The destination allocator is always kept.
- Spans of another element type, including `std::span<T volatile>`, and all other ranges keep the
  element-by-element conversion and the non-overlap requirement.
- To copy the representation of other types into a byte owner, pass the bytes explicitly:
  `bytes.assign_range(std::as_bytes(std::span(values)))`. `assign_range` never reinterprets a
  typed range by itself.

The same applies through a writable ref.

### Storage assignment

A byte owner, `bq::flexarray<std::byte, Tag, A>`, has `assign_storage(source)`. It replaces its
contents with the object representation of another owner, `bq::flexarray<U, SourceTag, B>`, of
any supported element type, tag and allocator. The destination keeps its element type and tag.
No numeric or endianness conversion takes place. Refs stay bound to their own owners.

| Source | Result |
| --- | --- |
| `const&`, or a const rvalue | Copy. If `B` rebinds to `A`'s byte allocator, copy-assignment propagation applies; otherwise the destination allocator is kept |
| Non-const rvalue, `B` rebinds to `A`'s byte allocator | Transfer if `propagate_on_container_move_assignment` is true (the allocator moves too) or the allocators compare equal; otherwise copy with the destination allocator |
| Non-const rvalue, other allocator family | Copy with the destination allocator |

- A transfer allocates nothing and leaves the source empty. A copy from a non-const rvalue leaves
  the source valid; its contents and size are unspecified.
- At the same byte size, with the allocator kept, a copy writes in place without allocating.
- Assigning an owner to itself, by copy or by move, changes nothing.
- If an allocation fails, the destination's contents and allocator and the source are unchanged.
- The rvalue overload is `noexcept` only when the allocator types guarantee a transfer: same
  allocator family and `propagate_on_container_move_assignment` or `is_always_equal`. Allocators
  that are equal at run time, for example two PMR allocators with the same resource, still
  transfer without allocating, but the operation is not `noexcept`.
- `assign_storage` accepts owners only. For refs, views and spans, use `assign_range` with
  `std::as_bytes`. `assign`, `operator=` and `flexarray_cast` are unchanged.

### Copies from views and other allocators

- `explicit flexarray(flexarray_view<T const, Tag> source, alloc = {})` copies the viewed elements.
- `explicit flexarray(flexarray<T, Tag, OtherAllocator> const& source, alloc = {})` copies an owner
  with another allocator type, for example a `bq::flexarray<T>` into a `bq::pmr::flexarray<T>`.

Both copy the representation of `source.size()` elements into new storage, aligned as every owner
is, and allocate only from `alloc`. The tags must match. Uses-allocator construction works with
both.

### Range construction and assignment

`std::from_range` construction and `assign_range` accept input ranges that are sized or forward,
with references convertible to `T`. An unsized forward range (for example a contiguous range
with a terminator sentinel) is counted with `std::ranges::distance` before it is copied. Unsized
single-pass ranges are rejected. Elements are converted one by one, as with any container.

### Allocators

| Operation | Allocator of the result |
| --- | --- |
| Default, size, fill or range construction without an allocator | Default-constructed |
| Copy construction | `select_on_container_copy_construction(source.get_allocator())` |
| Move construction | Moved from the source; the allocation is transferred |
| Allocator-extended copy or move | The supplied allocator; a move copies when it is unequal |
| Copy and move assignment, `swap` | Standard propagation traits |

- Move construction, and moves to an equal allocator, transfer the allocation without copying
  elements and leave the source empty. An inline source moves its bytes and makes no allocator
  call.
- A move to an unequal allocator (allocator-extended move, or move assignment that does not
  propagate) copies, and allocates unless the elements fit inline. On success the source is valid
  with unspecified contents. If the allocation fails, both owners are unchanged.
- Copy assignment keeps the destination allocator unless
  `propagate_on_container_copy_assignment` is true. Then the destination adopts the source
  allocator and releases its old storage through its old allocator.
- `swap` exchanges allocators only when `propagate_on_container_swap` is true. Otherwise the
  allocators must compare equal; swapping unequal allocators is undefined behavior and is not
  checked.
- `swap` is `noexcept` for every allocator and never allocates. Without propagation it exchanges
  only the storage: the heap handle and byte count, or the inline bytes. With propagation it also
  swaps the allocators, which the allocator requirements forbid to throw. This is stronger than
  the `noexcept(propagate_on_container_swap || is_always_equal)` of standard containers, whose
  weaker form only permits a throwing check of the equal-allocator precondition.
- Self-move assignment leaves the owner valid.
- Uses-allocator construction works, including from `std::pmr::polymorphic_allocator` through
  the conversion defined by `<bq/allocator.hpp>`. A `std::pmr::vector<bq::pmr::flexarray<T>>`
  passes its resource to its elements.
- PMR copy construction selects the default resource of the moment, not the source resource.
  The caller owns every resource and must keep it alive while an owner or allocation uses it.

The owner keeps the allocator's own handle, so fancy-pointer allocators work. The handle that
`allocate` returned is used for deallocation, with the same byte extent and alignment. For raw
pointers, an owner is a pointer and a byte count, overlapped by the inline buffer, and the
(possibly empty) allocator, so a `bq::flexarray<T>` is two words and a `bq::pmr::flexarray<T>` is
three.

## Ref

A `flexarray_ref` refers to the storage of an existing owner with the same element type
(optionally const), tag and allocator type. Use `bq::pmr::flexarray_ref` for `bq::pmr::flexarray`.
Use `flexarray_cast` for a ref with another element type or tag.

- Construction: implicit from an lvalue owner, and from a const lvalue owner when `T` is const.
  `flexarray_ref<T, Tag, A>` converts implicitly to `flexarray_ref<T const, Tag, A>`. A ref cannot
  borrow from a temporary owner, const or not.
- Deduction: `flexarray_ref r(owner)` deduces `flexarray_ref<T, Tag, A>` from an lvalue owner and
  `flexarray_ref<T const, Tag, A>` from a const lvalue owner.
- Access: the same as the owner, including `get_allocator` and `max_size`. Element access
  observes the owner's current storage.
- Modification: `resize(n)`, `resize(n, value)`, `assign(n, value)`, `assign_range(range)`,
  `fill(value)` and `clear` change the actual owner, with the same rules and guarantees as the
  owner operations. The owner keeps its allocator.
- Extraction: `ref.extract()` returns a `flexarray<std::remove_const_t<T>, Tag, A>` that holds
  the owner's allocation and a copy of its allocator (for PMR, the same resource). The owner is
  left empty with its allocator. No allocation and no element copy occur; inline elements move
  their bytes into the result. The ref stays bound to
  the now-empty owner. The name follows `std::flat_map::extract` and Boost's
  `extract_sequence`; it is not `move()`, because `std::move(ref)` only copies the handle.

Copy and move construction and assignment of a ref copy or rebind the handle. They never copy
elements and never extract ownership: `other = ref` makes `other` refer to `ref`'s owner, and
`std::move(ref)` is an ordinary handle copy. Use `ref.assign_range(source)` to copy elements and
`ref.extract()` to take ownership. Assigning an owner to a ref (`ref = owner`) is ill-formed: write
`ref.assign_range(owner)` to copy its elements, or `ref = flexarray_ref<T, Tag, A>(owner)` to
rebind.

Constness is shallow, as for smart pointers and `std::span`. A ref is like a pointer to its
owner: the handle's own state is only which owner it refers to. A const `flexarray_ref<T, Tag>`
cannot be rebound, but it gives mutable elements and can resize, assign, fill, clear and extract,
because these operations change the owner, not the handle. `cbegin`, `cend`, `crbegin` and
`crend` give const elements. The element type and the handle type control access:

| Need | Type |
| --- | --- |
| Change elements and structure | `flexarray_ref<T, Tag>` |
| Change elements only | `flexarray_view<T, Tag>` |
| Read only, observe the owner's changes | `flexarray_ref<T const, Tag>` |
| Read only, snapshot of the elements | `flexarray_view<T const, Tag>` |

A `flexarray_ref<T const, Tag>` gives read-only elements and cannot resize, assign, fill, clear
or extract. Unlike `const` on the handle, this survives copies.

A ref is one pointer to the owner's storage, not to its elements, so it stays usable when the
storage changes between inline and heap. It does not allocate, it uses no virtual dispatch, and it
does not reinterpret the owner object as another type. Mutation through a ref
writes the owner's own storage, so the owner sees it also in optimized builds. Refs are contiguous,
sized and borrowed ranges.

The owner, and its allocator or memory resource, must outlive the ref. A structural change is a
size change, `clear`, an assignment that reallocates, `extract()`, a move out of the owner, an
assignment to the owner or `swap`. There is no generation tracking.

- A ref whose element type is the owner's element type (optionally const, with any tag) stays
  valid until the owner is destroyed. Structural changes through the owner or through any ref do
  not invalidate it: it observes the owner's current contents. After a move out of the owner or a
  `swap`, it still refers to the same owner object, not to the elements that moved.
- A retyped ref, whose element type differs from the owner's, is invalidated like a view: a
  structural change through the owner or through any other handle invalidates it. A structural
  change through the retyped ref itself keeps it usable.
- Views are invalidated by every structural change (see below).

## View

- Construction: default (empty), `flexarray_view(pointer, count)`, explicit
  `flexarray_view(range)` from a sized contiguous range, implicit conversion from an lvalue owner
  or a ref, and implicit conversion from `flexarray_view<U, Tag>` to
  `flexarray_view<U const, Tag>`. A ref of const elements converts only to a view of const
  elements. As with `std::span`, `flexarray_view(pointer, count)` requires
  `[pointer, pointer + count)` to be a valid range; otherwise the behavior is undefined, also for
  casts of the view.
- Deduction: `flexarray_view v(source)` deduces the element type and tag of an lvalue owner (const
  elements for a const owner), a ref or a view. For a standard contiguous range, such as
  `std::vector` or `std::span`, it deduces the element type and no tag. A temporary owner does not
  deduce. `flexarray_view(pointer, count)` deduces the pointee type.
- Access: `data`, `size`, `size_bytes`, `empty`, `operator[]`, `at` (throws `std::out_of_range`,
  as C++26 `std::span::at`), `front`, `back`, `begin`/`end`, `cbegin`/`cend`, `rbegin`/`rend`,
  `crbegin`/`crend`.
- Slicing: `first(n)`, `last(n)` and `subspan(offset, count = std::dynamic_extent)`. The result
  has the same tag. As with `std::span`, out-of-range arguments are undefined behavior.

A view borrows elements only. It does not own them, it cannot resize them, and it does not
extend their lifetime. A view is a `std::ranges::view`, a `borrowed_range` and a
`contiguous_range`. Owners are contiguous ranges. A `std::span` can be made from either, but the
tag is lost, as with any standard view or range adaptor (see Tags).

Constness follows `std::span`: a const view still gives mutable elements. Use
`flexarray_view<T const, Tag>` for read-only access. As with C++23 `std::span`, `cbegin`/`cend`
and `crbegin`/`crend` give read-only element access for both mutable-element and const-element
views, regardless of handle constness. Ordinary `begin`/`end` and `rbegin`/`rend` retain
shallow constness.

A view cannot borrow from a temporary owner. Construction or conversion from an rvalue owner,
const or not, is ill-formed, also through the range constructor. Temporary views and refs are usable
sources because they do not own storage.

An operation that releases or replaces an owner's storage (a size change, `clear`, a move out of
the owner, an assignment that reallocates, destruction), directly or through a ref, invalidates the
views of its elements.

`swap` invalidates views and element pointers into inline storage. The inline bytes move to the
other object, and the old addresses then hold the other owner's contents. Reacquire views of
inline storage after a swap.

Views and element pointers into heap storage stay valid after `swap`. They refer to the elements
now held by the other owner. This is also true when the other owner was inline. Refs stay bound
to their own owners.

## Tags

A tag is a compile-time role, for example position or normal. It is not stored, it has no
runtime ID, and it does not check values.

- An owner or a ref converts implicitly to a view only with the same tag and the same element
  type (or with const added). A ref binds implicitly only to an owner with the same tag.
- A pointer, span or untagged range can be given a tag by explicit construction:
  `flexarray_view<float, position>(span)` or `flexarray<float, position>(std::from_range, untagged)`.
- A tagged owner, ref or view cannot be converted, assigned, range-constructed or range-assigned to
  another tag, or to no tag. Retag it with `flexarray_cast`.
- Tags are checked only where an owner, ref or view is used directly. Any standard view, range
  adaptor, `std::span` or iterator pair drops the tag, because the element iterators are pointers.
  This is intended: to strip or replace a tag in range construction or range assignment, pass
  the source through an adaptor, for example
  `flexarray<float>(std::from_range, positions | std::views::all)`.
- `==` compares elements of owners, refs and views with the same tag, independently of allocator, when
  the elements support `a == b` with a boolean-testable result. Element types need not be identical. There is no
  `==` across tags or with standard containers; use `std::ranges::equal` to compare elements
  independently of tags.

## Casts

`bq::flexarray_cast<Target>(source)` retags and/or retypes an owner, a ref or a view. `Target` is
the complete result type. The cast keeps the byte representation: it is not an element-wise
numeric conversion, and it does no endianness conversion.

| `Target` | Accepted sources | Result |
| --- | --- | --- |
| `flexarray_view<U, Tag>` | lvalue owner, ref, view | View of the same bytes |
| `flexarray_ref<U, Tag, A>` | lvalue owner, ref | Ref to the same owner |
| `flexarray<U, Tag, A>` | lvalue or const owner, ref, view | Owner with a copy of the bytes |
| `flexarray<U, Tag, A>` | non-const rvalue owner with a compatible allocator | Owner that takes the allocation |

- A cast never discards constness. A source with const elements casts only to a const-element
  view or ref. A const owner gives const elements; a const ref handle does not (constness of
  ref handles is shallow).
- A view or a ref cannot be cast from a temporary owner. Temporary refs and views are valid
  sources: they do not own storage, and casting them never consumes their owner.
- A ref target needs a compatible allocator: `A` rebound to `std::byte` must be the type that the
  source's allocator rebinds to (same family and alignment). For `bq::pmr::flexarray`, use
  `bq::pmr::flexarray_ref<U, Tag>`.
- A ref target with mutable elements needs `sizeof(U)` to be a multiple of `sizeof` of the
  source's element type. A const-element ref target has no such restriction. For mutable access
  to narrower elements without structural changes, cast to `flexarray_view<U, Tag>`. To change
  the structure as narrower elements, transfer ownership with an owning cast.

### Checks and failures

The cast checks that the byte count of the source is a multiple of `sizeof(U)`. A borrowed result
or an ownership transfer also checks that the storage address is aligned for `U`. An owning copy
allocates its own suitably aligned storage, so it does not check the source address.

Inline storage only has the owner object's alignment. A view checks the actual address. A ref or
an ownership transfer of inline storage requires `alignof(U)` to be at most the owner's
alignment, because an extraction or a transfer moves the inline bytes into another owner object.
Heap storage has the allocator's alignment for its size, which is enough for every `U` that fits
in it, so a whole-array check passes for it. With the
default layout on a 64-bit platform, an element type with alignment above 8 is at least 16 bytes.
It never fits inline, so a whole-array cast of inline storage cannot fail on alignment. A subview
at an offset can fail. On failure,
the cast throws `bq::flexarray_cast_error` (derived from `std::runtime_error`). Its `reason()` is a
`bq::flexarray_cast_errc`: `incompatible_size` or `insufficient_alignment`. A failed check never
changes the source. An empty borrowed result needs no alignment, so the cast succeeds. Its
`data()` is the source address when that address is aligned for `U`, otherwise `nullptr`.

An exception constructed with a value outside the enumerators keeps that `reason()`, and its
`what()` names `unknown`.

Allocation failures are not cast failures: they propagate as thrown by the allocator, and the
source is unchanged.

### Allocators of owning casts

| Source | Allocator of the result |
| --- | --- |
| Owner or ref whose allocator rebinds to the same byte allocator as `A` | Constructed from the source allocator (for PMR, the same resource) |
| View, or an owner or ref with another allocator family or alignment | Default-constructed |

Owning casts do not use `select_on_container_copy_construction`. A PMR cast keeps the source
resource, whereas PMR copy construction selects the default resource.

- An lvalue owning cast always allocates and copies, also when it keeps the source resource.
- A non-const rvalue owner with a compatible allocator transfers its allocation: no allocation
  and no element copy. Inline storage moves its bytes into the result. The source is left empty
  with its allocator. The result releases the
  allocation through its own allocator, with the original handle and byte extent.
- An rvalue owner with an incompatible allocator is copied. On success the source is valid; its
  contents and size are unspecified.

### Retyped refs

A retyped ref refers to the owner's own allocation storage, as any ref does. Its size is the owner's
byte count divided by `sizeof(U)`. A structural change through it (resize, assignment, `clear`)
replaces the owner's storage with storage for `U` elements. Its `extract()` returns a
`flexarray<U, Tag, A>` that takes the allocation and starts the lifetimes of its `U` elements, as
an ownership transfer does (see Lifetimes). The byte extent is kept exactly, so deallocation
always uses the extent of the allocation.

A mutable retyped ref can only widen: `sizeof(U)` is a multiple of the source's element size,
and by induction of the owner's element size. Every byte count that a structural change through
a ref writes is then a whole number of owner elements, so the owner never has hidden bytes, and an
owner with `size() == 0` holds no allocation. A structural change through the owner can still
leave a byte count that is not a multiple of a widened ref's `sizeof(U)`. This is one reason why
such a change invalidates retyped refs (see Ref).

After a structural change through a retyped ref, the owner's storage holds `U` objects, not
objects of the owner's element type `T`. Unless `T` is a byte type, operations of the owner then
fall into three groups:

- Valid, without restoring: `size`, `empty`, `max_size`, `get_allocator`, `clear`, a same-size
  `resize`, move construction and assignment, `swap`, copy construction from the owner,
  destruction, owning casts, ref casts, view casts to a byte type or to `U`, and `extract()` of a
  ref of type `U`.
- Valid and restoring: `assign(n, value)`, `assign_range`, copy assignment into the owner, a
  resize that changes the size, `extract()` of a ref of type `T`, and an ownership transfer
  `flexarray_cast<flexarray<T, Tag, A>>(std::move(owner))`. Each starts the lifetimes of `T`
  objects. The resize, the extraction and the transfer keep the existing bytes as values of `T`.
- Undefined until restored: element access (`operator[]`, `at`, `front`, `back`, `data`,
  iteration), `fill`, `==`, and views of type `T`.

A copy of such an owner holds objects of type `T` with the copied bytes.

### Lifetimes

Size and alignment checks do not make typed access valid. The caller must ensure that the bytes
are valid object representations of `U` for the native ABI.

- Borrowed casts (views and refs) do not start or end object lifetimes.
- A borrowed cast to a byte type (`std::byte`, `unsigned char` or `char`, optionally const) is
  always valid: it accesses the object representation of whatever objects are alive.
- A non-empty borrowed cast to any other `U` requires objects of type `U` to be alive at the
  address. This applies to the cast itself, not only to access through the result. Element
  access through the result, including `fill`, has the same precondition. Access to the same
  elements through the source type stays valid where objects of that type are alive.
- An owner of `std::byte` or `unsigned char` provides storage for other objects. Its allocation
  and growth implicitly create objects nested within its elements, so a borrowed cast from such an
  owner to an implicit-lifetime `U` is valid, and the owner's own elements stay alive. One set of
  objects can exist per creation: to use the same bytes as another, unrelated type, first
  recreate them, for example with a structural change, a same-size assignment or `std::memcpy`.
- An owning copy creates its `U` elements by copying the bytes, as `std::memcpy` does.
- An ownership transfer starts the lifetimes of `U` elements over the existing bytes and keeps
  their values (`std::start_lifetime_as_array` when the library provides it, otherwise the
  equivalent `std::memmove` onto the same storage). The old elements end their lifetimes, so
  views and retyped refs of the source are invalidated. Refs of the source's own element type
  stay bound to the now-empty source.
- A structural change through a retyped ref starts the lifetimes of `U` elements in the
  replacement storage, as growth of an owner does. An assignment that keeps the size starts them
  in the existing storage before it writes the new values. Access through the owner's element
  type then needs objects of that type. An owner of a byte type keeps valid access to the
  object representation.
- `extract()` on a ref starts the lifetimes of its element type over the existing bytes and
  keeps their values, as an ownership transfer does.
- Operations of the library that only copy, check or rebind (resize copies, size and alignment
  checks, owning copies, ref binding) use the storage address and never access elements as `U`.
