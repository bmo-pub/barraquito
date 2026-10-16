#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>

namespace bq {

enum class path_reason { missing, ambiguous, out_of_range, exists };

namespace detail {

struct path_failure {
    std::size_t depth;
    path_reason reason;
};

} // namespace detail

class path_error : public std::out_of_range {
public:
    path_error(std::size_t depth, path_reason reason)
        : path_error(detail::path_failure{depth, reason}) {}

    explicit path_error(detail::path_failure failure)
        : std::out_of_range(message(failure)), failure_(failure) {}

    [[nodiscard]] std::size_t depth() const noexcept { return failure_.depth; }

    [[nodiscard]] path_reason reason() const noexcept { return failure_.reason; }

private:
    static std::string message(detail::path_failure failure) {
        constexpr char const* names[] = {"missing", "ambiguous", "out_of_range", "exists"};
        return std::string("bq::path_error: ") + names[static_cast<int>(failure.reason)] +
               " at depth " + std::to_string(failure.depth);
    }

    detail::path_failure failure_;
};

} // namespace bq
