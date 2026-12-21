#include <bq/format/error.hpp>

#include <string>

namespace bq::format {
namespace {

constexpr error_info describe(errc condition) noexcept {
    switch (condition) {
    case errc::syntax:
        return {"syntax error", {}, "syntax"};
    case errc::depth_limit:
        return {"depth limit exceeded", {}, "depth_limit"};
    case errc::entry_limit:
        return {"entry limit exceeded", {}, "entry_limit"};
    case errc::invalid_text:
        return {"invalid text", {}, "invalid_text"};
    case errc::unsupported:
        return {"unsupported input", {}, "unsupported"};
    case errc::invalid_value:
        return {"value cannot be written", {}, "invalid_value"};
    case errc::sink_full:
        return {"output is full", {}, "sink_full"};
    case errc::size_limit:
        return {"size limit exceeded", {}, "size_limit"};
    }
    return {};
}

class condition_category final : public format::error_category {
public:
    char const* name() const noexcept override { return "bq.format"; }

    std::string message(int value) const override {
        auto const info = describe(static_cast<errc>(value));
        return info.message.empty() ? std::string("unknown condition") : std::string(info.message);
    }

    std::string_view error_name(int value) const noexcept override {
        return describe(static_cast<errc>(value)).name;
    }
};

} // namespace

error_category::~error_category() = default;

std::string_view error_name(std::error_code code) noexcept {
    auto const* category = dynamic_cast<error_category const*>(&code.category());
    return category ? category->error_name(code.value()) : std::string_view();
}

std::error_category const& category(errc) noexcept {
    static condition_category const instance;
    return instance;
}

} // namespace bq::format
