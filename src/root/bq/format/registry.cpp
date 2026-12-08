#include <bq/format.hpp>
#include <bq/format/detail/atomic_shared_pointer.hpp>

#include <algorithm>
#include <cassert>
#include <memory>
#include <mutex>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::registry {
namespace {

using list = std::vector<mux::base const*>;
using list_pointer = std::shared_ptr<list const>;

// ADR 0058: the start list follows the Format table; a Format that is not built is absent.
list_pointer built_formats() {
    auto formats = std::make_shared<list>();
#if BQ_FORMAT_BQD
    formats->push_back(&bqd::mux_base());
#endif
#if BQ_FORMAT_BQZ
    formats->push_back(&bqz::mux_base());
#endif
#if BQ_FORMAT_JSON
    formats->push_back(&json::mux_base());
#endif
#if BQ_FORMAT_YAML
    formats->push_back(&yaml::mux_base());
#endif
#if BQ_FORMAT_TOML
    formats->push_back(&toml::mux_base());
#endif
#if BQ_FORMAT_UE_INI
    formats->push_back(&ue_ini::mux_base());
#endif
#if BQ_FORMAT_XML
    formats->push_back(&xml::mux_base());
#endif
#if BQ_FORMAT_CBOR
    formats->push_back(&cbor::mux_base());
#endif
#if BQ_FORMAT_MSGPACK
    formats->push_back(&msgpack::mux_base());
#endif
#if BQ_FORMAT_BSON
    formats->push_back(&bson::mux_base());
#endif
#if BQ_FORMAT_UBJSON
    formats->push_back(&ubjson::mux_base());
#endif
#if BQ_FORMAT_CSV
    formats->push_back(&csv::mux_base());
#endif
    return formats;
}

struct storage {
    format::detail::atomic_shared_pointer<list const> current{built_formats()};
    std::mutex add_mutex;
};

storage& state() {
    static storage instance;
    return instance;
}

[[maybe_unused]] bool is_valid_extension(std::string_view extension) noexcept {
    return !extension.empty() && std::ranges::none_of(extension, [](char c) {
        return c == '.' || (c >= 'A' && c <= 'Z');
    });
}

bool equals_ignoring_ascii_case(std::u8string_view text, std::string_view lower_case) noexcept {
    return std::ranges::equal(text, lower_case, [](char8_t c, char lower) {
        auto const folded =
            c >= u8'A' && c <= u8'Z' ? static_cast<char>(c - u8'A' + 'a') : static_cast<char>(c);
        return folded == lower;
    });
}

} // namespace

mux::base const* registry_t::detect(std::filesystem::path const& file) const {
    auto const dotted = file.filename().extension().u8string();
    if (dotted.size() < 2) {
        return nullptr;
    }
    auto const extension = std::u8string_view(dotted).substr(1);
    for (auto const* format : *formats_ | std::views::reverse) {
        if (std::ranges::any_of(format->extensions(), [&](std::string_view known) {
                return equals_ignoring_ascii_case(extension, known);
            })) {
            return format;
        }
    }
    return nullptr;
}

mux::base const* registry_t::find(format_id id) const noexcept {
    if (id == format::id::detect) {
        return nullptr;
    }
    auto const found = std::ranges::find(*formats_, id.name, &mux::base::name);
    return found == formats_->end() ? nullptr : *found;
}

registry_t get() noexcept {
    return registry_t(state().current.load());
}

void add(mux::base const& format) {
    assert(std::ranges::all_of(format.extensions(), is_valid_extension));
    auto& registry = state();
    std::lock_guard const lock(registry.add_mutex);
    auto formats = std::make_shared<list>(*registry.current.load());
    std::erase_if(*formats, [&](mux::base const* known) { return known->name() == format.name(); });
    formats->push_back(&format);
    registry.current.store(std::move(formats));
}

} // namespace bq::format::registry
