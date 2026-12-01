# `bq::mapped_file`

`#include <bq/mapped_file.hpp>`

A read-only memory mapping of a byte range of a file. The object is move-only and unmaps the
range when it is destroyed. It is a sized contiguous range of `std::byte`.

```cpp
bq::mapped_file const whole("data.bin");               // the whole file
bq::mapped_file const part("data.bin", 4'100, 512);     // 512 bytes from byte 4100

std::span<std::byte const> bytes = whole.bytes();
for (std::byte b : part) { /* ... */ }

bq::doc const tree = bq::mux.read(bq::mapped_file("data.json"), bq::format::id::json);
```

## Interface

```cpp
mapped_file() noexcept;                                          // empty
explicit mapped_file(std::filesystem::path const& file, std::uint64_t offset = 0,
                     std::size_t length = std::size_t(-1));
mapped_file(std::filesystem::path const& file, std::error_code& ec) noexcept;
mapped_file(std::filesystem::path const& file, std::uint64_t offset, std::error_code& ec) noexcept;
mapped_file(std::filesystem::path const& file, std::uint64_t offset, std::size_t length,
            std::error_code& ec) noexcept;

std::byte const* data() const noexcept;
std::size_t size() const noexcept;
bool empty() const noexcept;
std::byte const* begin() const noexcept;
std::byte const* end() const noexcept;
std::span<std::byte const> bytes() const noexcept;
```

- Move construction and move assignment are `noexcept`. The source becomes empty. Move assignment
  unmaps the target's old range first. There is no copy.
- An empty object has `size() == 0`. Do not read through `data()` then.
- The bytes are read-only. There is no write mapping and no NUL terminator after the last byte.

## Errors

The two error styles follow `std::filesystem`:

```cpp
try {
    bq::mapped_file const mapped(file);
} catch (std::filesystem::filesystem_error const& failure) {
    // failure.path1() == file, failure.code() is the error code
}

std::error_code ec;
bq::mapped_file const mapped(file, ec);
if (ec) { /* mapped.empty() */ }
```

- The constructors without `std::error_code&` throw
  `std::filesystem::filesystem_error("bq::mapped_file", file, code)`.
- The `std::error_code&` constructors clear `ec` on success. On failure they set `ec` and the
  object is empty.

## Range

- `offset` needs no alignment. The class maps from the offset rounded down to the page size
  (POSIX) or the allocation granularity (Win32), and `data()` points to the requested byte.
- A `length` past the end of the file is cut at the end, as `std::string_view::substr` does. The
  default `length` maps to the end.
- `offset == size` or `length == 0` gives an empty mapping and no error.
- `offset > size` is `std::errc::invalid_argument`.
- An empty regular file gives an empty mapping and no error. There is no minimum size.

## Error codes

| Case | Code |
|---|---|
| Open, query or map failure | the system code (`std::system_category()`), for example `no_such_file_or_directory` or `permission_denied` |
| A directory | `std::errc::is_a_directory` |
| Another non-regular file (pipe, socket, device) | `std::errc::not_supported` |
| The range does not fit in the address space | `std::errc::file_too_large` |
| `offset` past the end | `std::errc::invalid_argument` |

Compare a code with `std::errc` values: `ec == std::errc::no_such_file_or_directory`.

The open does not block. On POSIX it uses `O_NONBLOCK`, so a FIFO without a writer gives
`not_supported` at once. On Win32 `GetFileType` rejects every handle that is not a disk file.

## Risks that are not handled

The class reads the file through the page cache. When the file shrinks while it is mapped, or an
I/O error occurs when a page is read, the process gets a signal or an exception, not an error code:

- POSIX: `SIGBUS` when a read touches a page past the new end of the file.
- Win32: `EXCEPTION_IN_PAGE_ERROR` (a structured exception) when a page cannot be read, for
  example on a removed network or removable drive.

The class does not handle these. Map only files that no other process truncates while the
mapping lives, or read the file into memory instead.

## Implementation

- POSIX: `open(O_RDONLY | O_CLOEXEC | O_NONBLOCK)`, `fstat`, `mmap(PROT_READ, MAP_PRIVATE)`,
  `close`.
- Win32: `CreateFileW` (with `FILE_FLAG_BACKUP_SEMANTICS`, so a directory opens and gives
  `is_a_directory`), `GetFileType`, `GetFileInformationByHandle`,
  `CreateFileMappingW(PAGE_READONLY)`, `MapViewOfFile(FILE_MAP_READ)`, `PrefetchVirtualMemory`,
  `CloseHandle`.
- The file and mapping handles close as soon as the range is mapped. The object holds the base
  address and the mapped length for unmapping, and the requested data pointer and size.
