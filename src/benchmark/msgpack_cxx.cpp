#if BQ_BENCHMARK_MSGPACK

#include "libraries.hpp"

#include <msgpack.hpp>

#include <optional>

namespace bq::benchmark {

namespace {

std::optional<msgpack::object_handle> unpack(std::span<std::byte const> data) {
    try {
        return msgpack::unpack(reinterpret_cast<char const*>(data.data()), data.size());
    } catch (std::exception const&) {
        return std::nullopt;
    }
}

} // namespace

// msgpack-cxx copies str and bin values into its zone: the bytes are contiguous, as in bq.
binary_library msgpack_cxx_library() {
    return {
        .name = "msgpack-cxx",
        .version = MSGPACK_VERSION,
        .read =
            [](std::span<std::byte const> data) {
                auto const handle = unpack(data);
                do_not_optimize(&handle);
                return handle.has_value();
            },
        .bind_write =
            [](std::span<std::byte const> data) -> bound_write {
                auto handle = unpack(data);
                if (!handle) {
                    return {};
                }
                auto shared = std::make_shared<msgpack::object_handle>(std::move(*handle));
                return [shared](written const& then) {
                    msgpack::sbuffer buffer;
                    msgpack::pack(buffer, shared->get());
                    then(std::as_bytes(std::span(buffer.data(), buffer.size())));
                    return buffer.size() > 0;
                };
            },
    };
}

} // namespace bq::benchmark

#endif
