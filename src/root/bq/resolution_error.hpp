#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>

namespace bq {

enum class resolution_errc { missing, ambiguous, out_of_range, exists };

namespace detail {

struct resolution_failure {
    std::size_t depth;
    resolution_errc reason;
};

} // namespace detail

class resolution_error : public std::out_of_range {
public:
    resolution_error(std::size_t depth, resolution_errc reason)
        : resolution_error(detail::resolution_failure{depth, reason}) {}

    explicit resolution_error(detail::resolution_failure failure)
        : std::out_of_range(message(failure)), failure_(failure) {}

    [[nodiscard]] std::size_t depth() const noexcept { return failure_.depth; }

    [[nodiscard]] resolution_errc reason() const noexcept { return failure_.reason; }

private:
    static std::string message(detail::resolution_failure failure) {
        constexpr char const* names[] = {"missing", "ambiguous", "out_of_range", "exists"};
        return std::string("bq::resolution_error: ") + names[static_cast<int>(failure.reason)] +
               " at depth " + std::to_string(failure.depth);
    }

    detail::resolution_failure failure_;
};

} // namespace bq
