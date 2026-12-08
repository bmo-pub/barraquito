#include <bq/format/error.hpp>

#include <string>

namespace bq::format {
namespace {

class condition_category final : public std::error_category {
public:
    char const* name() const noexcept override { return "bq.format"; }

    std::string message(int value) const override {
        switch (static_cast<errc>(value)) {
        case errc::syntax:
            return "syntax error";
        case errc::depth_limit:
            return "depth limit exceeded";
        case errc::entry_limit:
            return "entry limit exceeded";
        case errc::invalid_text:
            return "invalid text";
        case errc::unsupported:
            return "unsupported input";
        case errc::invalid_value:
            return "value cannot be written";
        case errc::sink_full:
            return "output is full";
        case errc::size_limit:
            return "size limit exceeded";
        }
        return "unknown condition";
    }
};

} // namespace

std::error_category const& category(errc) noexcept {
    static condition_category const instance;
    return instance;
}

} // namespace bq::format
