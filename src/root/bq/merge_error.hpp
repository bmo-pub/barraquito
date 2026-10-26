#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>

namespace bq {

enum class merge_errc { repeated_source_key, ambiguous_destination };

class merge_error : public std::runtime_error {
public:
    merge_error(std::size_t depth, merge_errc reason)
        : std::runtime_error(message(depth, reason)), depth_(depth), reason_(reason) {}

    [[nodiscard]] std::size_t depth() const noexcept { return depth_; }

    [[nodiscard]] merge_errc reason() const noexcept { return reason_; }

private:
    static std::string message(std::size_t depth, merge_errc reason) {
        constexpr char const* names[] = {"repeated_source_key", "ambiguous_destination"};
        return std::string("bq::merge_error: ") + names[static_cast<int>(reason)] + " at depth " +
               std::to_string(depth);
    }

    std::size_t depth_;
    merge_errc reason_;
};

} // namespace bq
