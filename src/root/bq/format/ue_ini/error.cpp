#include <bq/format/error.hpp>
#include <bq/format/ue_ini/error.hpp>

#include <string>

namespace bq::ue_ini {
namespace {

using bq::format::errc;

class read_error_category final : public std::error_category {
public:
    char const* name() const noexcept override { return "bq.ue_ini.read"; }

    std::string message(int value) const override {
        switch (static_cast<read_errc>(value)) {
        case read_errc::entry_limit:
            return "max_entries exceeded";
        }
        return "unknown Unreal INI read error";
    }

    std::error_condition default_error_condition(int value) const noexcept override {
        switch (static_cast<read_errc>(value)) {
        case read_errc::entry_limit:
            return errc::entry_limit;
        }
        return {value, *this};
    }
};

class write_error_category final : public std::error_category {
public:
    char const* name() const noexcept override { return "bq.ue_ini.write"; }

    std::string message(int value) const override {
        switch (static_cast<write_errc>(value)) {
        case write_errc::sink_full:
            return "output is full";
        case write_errc::invalid_value:
            return "value cannot be written as Unreal INI";
        case write_errc::invalid_text:
            return "text is not valid UTF-8";
        }
        return "unknown Unreal INI write error";
    }

    std::error_condition default_error_condition(int value) const noexcept override {
        switch (static_cast<write_errc>(value)) {
        case write_errc::sink_full:
            return errc::sink_full;
        case write_errc::invalid_value:
            return errc::invalid_value;
        case write_errc::invalid_text:
            return errc::invalid_text;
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

} // namespace bq::ue_ini
