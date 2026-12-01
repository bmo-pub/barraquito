#include <bq/format.hpp>
#include <bq/format/detail/atomic_shared_pointer.hpp>

#include <memory>
#include <utility>

namespace bq::format {
namespace {

using settings_pointer = std::shared_ptr<bq::doc const>;

using default_settings = format::detail::atomic_shared_pointer<bq::doc const>;

default_settings& process_default() {
    static default_settings instance(std::make_shared<bq::doc const>());
    return instance;
}

thread_local bq::doc const* innermost_scope = nullptr;

} // namespace

scoped_settings::scoped_settings(bq::doc const& settings) noexcept : previous_(innermost_scope) {
    innermost_scope = &settings;
}

scoped_settings::~scoped_settings() {
    innermost_scope = previous_;
}

void set_default_settings(bq::doc settings) {
    process_default().store(std::make_shared<bq::doc const>(std::move(settings)));
}

std::shared_ptr<bq::doc const> current_settings() {
    if (innermost_scope != nullptr) {
        return settings_pointer(settings_pointer(), innermost_scope);
    }
    return process_default().load();
}

} // namespace bq::format
