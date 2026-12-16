#pragma once

// The `.json.lz4` and `.msgpack.lz4` files: one standard LZ4 frame, as the lz4 command line tool
// reads and writes it. Built only with bqz, the only format that brings the lz4 dependency.

#include "harness.hpp"

#include <span>
#include <string>

namespace bq::benchmark {

// LZ4 level 1 (acceleration 1) in independent 1 MiB blocks, with the content size.
bytes lz4_compress(std::span<std::byte const> raw);

// Any frame without a dictionary; false when the frame is damaged or not supported.
bool lz4_decompress(std::span<std::byte const> frame, std::string& out);
bool lz4_decompress(std::span<std::byte const> frame, bytes& out);

} // namespace bq::benchmark
