#include <bq/format/error.hpp>
#include <bq/format/ubjson/error.hpp>

#include <string>

namespace bq::ubjson {
namespace {

using bq::format::errc;

class read_error_category final : public std::error_category {
public:
    char const* name() const noexcept override { return "bq.ubjson.read"; }

    std::string message(int value) const override {
        switch (static_cast<read_errc>(value)) {
        case read_errc::syntax:
            return "syntax error";
        case read_errc::unexpected_end:
            return "unexpected end of input";
        case read_errc::trailing_data:
            return "data after the root value";
        case read_errc::depth_limit:
            return "max_depth exceeded";
        case read_errc::entry_limit:
            return "max_entries exceeded";
        }
        return "unknown UBJSON read error";
    }

    std::error_condition default_error_condition(int value) const noexcept override {
        switch (static_cast<read_errc>(value)) {
        case read_errc::syntax:
        case read_errc::unexpected_end:
        case read_errc::trailing_data:
            return errc::syntax;
        case read_errc::depth_limit:
            return errc::depth_limit;
        case read_errc::entry_limit:
            return errc::entry_limit;
        }
        return {value, *this};
    }
};

class write_error_category final : public std::error_category {
public:
    char const* name() const noexcept override { return "bq.ubjson.write"; }

    std::string message(int value) const override {
        switch (static_cast<write_errc>(value)) {
        case write_errc::sink_full:
            return "output is full";
        case write_errc::invalid_value:
            return "value cannot be written as UBJSON";
        }
        return "unknown UBJSON write error";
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

} // namespace bq::ubjson
