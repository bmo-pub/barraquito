#pragma once

#include <stdexcept>
#include <string>

namespace bq {

template <class T>
struct type_tag {};

enum class conversion_reason {
    incompatible_size,
    insufficient_alignment,
    invalid_text,
    out_of_range,
    missing_field,
    invalid_structure
};

struct conversion_failure {
    conversion_reason reason;

    friend bool operator==(conversion_failure const&, conversion_failure const&) = default;
};

class conversion_error : public std::runtime_error {
public:
    explicit conversion_error(conversion_reason reason)
        : conversion_error(conversion_failure{reason}) {}

    explicit conversion_error(conversion_failure failure)
        : std::runtime_error(message(failure)), failure_(failure) {}

    [[nodiscard]] conversion_reason reason() const noexcept { return failure_.reason; }

private:
    static char const* name(conversion_reason reason) noexcept {
        switch (reason) {
        case conversion_reason::incompatible_size:
            return "incompatible_size";
        case conversion_reason::insufficient_alignment:
            return "insufficient_alignment";
        case conversion_reason::invalid_text:
            return "invalid_text";
        case conversion_reason::out_of_range:
            return "out_of_range";
        case conversion_reason::missing_field:
            return "missing_field";
        case conversion_reason::invalid_structure:
            return "invalid_structure";
        }
        return "unknown";
    }

    static std::string message(conversion_failure failure) {
        return std::string("bq::conversion_error: ") + name(failure.reason);
    }

    conversion_failure failure_;
};

} // namespace bq
