#include <bq/format/csv/error.hpp>
#include <bq/format/error.hpp>

#include <string>

namespace bq::csv {
namespace {

using bq::format::errc;

class read_error_category final : public std::error_category {
public:
    char const* name() const noexcept override { return "bq.csv.read"; }

    std::string message(int value) const override {
        switch (static_cast<read_errc>(value)) {
        case read_errc::unexpected_end:
            return "input ends inside a quoted field";
        case read_errc::unsupported_encoding:
            return "input is UTF-16 or UTF-32";
        case read_errc::entry_limit:
            return "max_entries exceeded";
        }
        return "unknown CSV read error";
    }

    std::error_condition default_error_condition(int value) const noexcept override {
        switch (static_cast<read_errc>(value)) {
        case read_errc::unexpected_end:
            return errc::syntax;
        case read_errc::unsupported_encoding:
            return errc::unsupported;
        case read_errc::entry_limit:
            return errc::entry_limit;
        }
        return {value, *this};
    }
};

class write_error_category final : public std::error_category {
public:
    char const* name() const noexcept override { return "bq.csv.write"; }

    std::string message(int value) const override {
        switch (static_cast<write_errc>(value)) {
        case write_errc::sink_full:
            return "output is full";
        case write_errc::invalid_value:
            return "value cannot be written as CSV";
        }
        return "unknown CSV write error";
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

} // namespace bq::csv
