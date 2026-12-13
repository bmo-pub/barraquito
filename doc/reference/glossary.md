# Glossary

The terms that the Barraquito documentation uses. A capitalized word in the documentation (for
example *Entry* or *Payload*) has the meaning given here.

## Data model

**Tree**
: A recursive container: one **Payload** and a container of child Trees, the **Children**. The
  user chooses the kind of Children (vector, map, …). `bq::tree`; see [`bq::tree`](api/tree.md).

**Payload**
: The value that each Tree carries beside its Children. A Tree always has exactly one Payload. It
  can be empty.

**Children**
: The container that holds the child Trees of a Tree.

**Entry**
: One element of the Children: one child Tree, together with a **Key** when the Children are
  keyed. The Key belongs to the Entry, not to the child Tree.

**Key**
: The label of an Entry in keyed Children. Several Entries can have the same Key.

**Descendant**
: A child Tree of a Tree, or a child Tree of one of its Descendants.

**Associative Forest**
: Children in which each Tree can be reached by its position and by its Key. Several Trees can
  share a Key. `bq::assoc_forest`.

**Associative Tree**
: A Tree whose Children are an Associative Forest. `bq::assoc_tree`; see
  [`bq::assoc_tree`](api/assoc_tree.md).

**Document**
: An Associative Tree with text Keys and an untyped byte array as its Payload. The central type of
  Barraquito. `bq::doc` and `bq::pmr::doc`; see [`bq::doc`](api/doc.md). The serialized text or
  bytes that a Document is read from or written to are *input* or *output*, not a Document.

**Sub-document**
: A Descendant of a Document. It is a Document too.

**Document View**
: A read-only Associative Tree over the serialized bytes of a bqd input. Its Keys and Payloads
  point into the bytes, so it copies nothing. It is valid only while the bytes are. `bq::doc_view`;
  see [Document View](api/doc_view.md).

**Flexarray**
: A resizable, owning array of trivially copyable elements, with an optional compile-time tag. Its
  bytes can be reinterpreted as another element type and its storage can be transferred.
  `bq::flexarray`; see [Flexarray](api/flexarray.md). The Payload of a Document is a Flexarray of
  `std::byte`.

**Type-agnostic allocator**
: An allocator that can release storage independently of the element type used to allocate it.
  This lets a Flexarray of bytes become a Flexarray of `float` without a copy. See
  [Type-agnostic allocators](api/allocator.md).

**Ordered Multimap**, **Ordered Map**
: A sequence of key–value pairs in the order that the user chooses, with lookup by key. The
  Multimap allows repeated keys; the Map does not. `bq::ordered_multimap`, `bq::ordered_map`; see
  [`bq::ordered_multimap`](api/ordered_multimap.md).

**Compact Vector**
: A `std::vector` replacement whose object is two pointers and whose empty state holds no
  allocation. `bq::compact_vector`; see [`bq::compact_vector`](api/compact_vector.md).

## Access

**Path**
: A sequence of zero or more **Segments** that leads from a Tree to itself or to one of its
  Descendants. An empty Path (`bq::self`) leads to the starting Tree. See [Paths](api/path.md).

**Segment**
: One element of a Path. It selects an Entry by Key, by position or both (`bq::single`,
  `bq::any`, `bq::nth`), or calls for a new Entry (`bq::append`, `bq::prepend`).

**Locator**
: A Segment written as text, such as `"server/port"` or `"item#2"`. It is interpreted when the Path
  is used. `bq::locator`, `"…"_loc`.

**Resolution**
: Following a Path to the Tree it leads to. It fails when a level has no match, more than one match
  where one is required, or an index out of range. Creating Resolution (`t[p]`) adds the missing
  Entries.

**Traversal**
: A depth-first walk that visits a Tree and each of its Descendants and calls a callback for each.
  See [Traversal](api/traversal.md).

**Merge**
: Combining a source Tree into a destination Tree: the Payload is replaced, and the Children are
  combined by Key, recursively. Entries that only the destination has are kept. See
  [`bq::tree`](api/tree.md#merge-a-tree).

**Tree initializer**
: A nested brace description that `bq::make_doc` or `bq::make_tree` applies to a new Tree. See
  [Tree composition](api/make_tree.md).

**Codec**
: A mapping between a C++ value type and its representation in a Tree: in the Payload, in
  Descendants, or both. `as<T>()` decodes and `put()` encodes through a Codec. See
  [Codecs](api/codecs.md).

## Formats

**Format**
: A text or binary syntax that a Document is read from and written to, for example JSON, YAML, bqd
  or CBOR. See [Formats: common rules](formats/common.md).

**Profile**
: One Format's named set of rules that maps Documents to the Format's syntax and back. A Format
  has a Native Profile, an Interop Profile, or both.

**Native Profile**
: The Profile that writes any Document so that it reads back unchanged. It uses **Forms** for what
  the Format cannot spell. When it reads third-party input, it keeps the values but not their
  types. See [Profiles, Markers and Annotations](formats/profiles.md).

**Interop Profile**
: The Profile that reads a Format's input so that it writes back with the same value types and
  structure. It keeps the types in the Document as **Annotations**.

**Marker**
: A reserved name that a Profile recognizes, such as `$b64` or `$items` in Native text, or the
  prefix `$bq:` in an Interop Document. Text that only looks like a Marker is escaped.

**Form**
: A Native construct built from Markers, for example a binary Payload (`{"$b64": "…"}`) or
  repeated Keys (`$key` and `$items`).

**Annotation**
: Interop content in a Document that starts with `$bq:`. It keeps what the input spells beyond
  values: types, tags, styles and references. An Annotation is an **Attribute**, a **Container
  Descriptor**, a **Typed Value** or an **Alias**.

**Attribute**
: An Annotation that is a child Entry with a reserved Key, such as `$bq:t` (the type), whose
  Payload describes its parent.

**Container Descriptor**
: The Annotation in the Payload of a sequence or mapping, such as `$bq:[]` or `$bq:{}&anchor`.

**Typed Value**
: An Annotation that spells a value with its type in one text, where no Attribute can hold the
  type, for example a Key `$bq:(int)1`.

**Alias**
: An Annotation that refers to an anchored Sub-document instead of repeating it: `$bq:*name`.

**Multiplexer**
: The object that reads and writes Documents in any Format of the Registry, chosen at run time.
  `bq::mux`; see [Multiplexer](formats/mux.md).

**Registry**
: The process-wide set of Formats that the Multiplexer chooses from.

**Settings**
: A Document that configures Formats at run time: one Sub-document per Format name, with one Entry
  per option.

**Source**
: Where the input bytes of a Format come from: a file, a stream or bytes in memory.

**Sink**
: Where the output bytes of a Format go: a file, a stream or a byte container.

**Executor**
: The user-supplied object that runs the helper work of a parallel library call. See
  [Executors](api/executor.md).

**Base Encoding**
: A reversible spelling of bytes as text in a fixed alphabet, such as base64 or hex. See
  [Base Encodings](api/base_encoding.md).

## `bqt`

**Payload Reference**
: Payload text `$ref#<size>[@<Locator>]` that stands for a Payload of a Document. `bqt --ref`
  writes it; `bqt --deref` replaces it with the Payload again. See
  [`bqt`](bqt.md#payload-references).
