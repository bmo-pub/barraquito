#include <bq/format/error.hpp>
#include <bq/format/yaml/error.hpp>

#include <string>

namespace bq::yaml {
namespace {

using bq::format::errc;

class read_error_category final : public std::error_category {
public:
    char const* name() const noexcept override { return "bq.yaml.read"; }

    std::string message(int value) const override {
        switch (static_cast<read_errc>(value)) {
        case read_errc::syntax:
            return "syntax error";
        case read_errc::unexpected_end:
            return "unexpected end of input";
        case read_errc::depth_limit:
            return "max_depth exceeded";
        case read_errc::entry_limit:
            return "max_entries exceeded";
        case read_errc::multiple_documents:
            return "more than one document";
        case read_errc::unsupported_key:
            return "key is not a scalar";
        case read_errc::unsupported_encoding:
            return "input is not UTF-8";
        case read_errc::unknown_anchor:
            return "alias to an unknown anchor";
        case read_errc::recursive_alias:
            return "alias inside its own anchor";
        case read_errc::invalid_merge:
            return "merge key in a mapping with a marker";
        }
        return "unknown YAML read error";
    }

    std::error_condition default_error_condition(int value) const noexcept override {
        switch (static_cast<read_errc>(value)) {
        case read_errc::syntax:
        case read_errc::unexpected_end:
        case read_errc::unknown_anchor:
        case read_errc::recursive_alias:
        case read_errc::invalid_merge:
            return errc::syntax;
        case read_errc::depth_limit:
            return errc::depth_limit;
        case read_errc::entry_limit:
            return errc::entry_limit;
        case read_errc::multiple_documents:
        case read_errc::unsupported_key:
        case read_errc::unsupported_encoding:
            return errc::unsupported;
        }
        return {value, *this};
    }
};

class write_error_category final : public std::error_category {
public:
    char const* name() const noexcept override { return "bq.yaml.write"; }

    std::string message(int value) const override {
        switch (static_cast<write_errc>(value)) {
        case write_errc::sink_full:
            return "output is full";
        case write_errc::invalid_value:
            return "value cannot be written as YAML";
        }
        return "unknown YAML write error";
    }

    std::error_condition default_error_condition(int value) const noexcept override {
        switch (static_cast<write_errc>(value)) {
        case write_errc::sink_full:
            return errc::sink_full;
        case write_errc::invalid_value:
            return errc::invalid_value;
        }
        return {value, *this};
    }
};

} // namespace

std::error_category const& read_category() noexcept {
    static read_error_category const instance;
    return instance;
}

std::error_category const& write_category() noexcept {
    static write_error_category const instance;
    return instance;
}

} // namespace bq::yaml
