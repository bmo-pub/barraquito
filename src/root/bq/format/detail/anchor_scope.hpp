#pragma once

#include <algorithm>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bq::detail::object_format {

struct transparent_string_hash {
    using is_transparent = void;

    std::size_t operator()(std::string_view name) const noexcept {
        return std::hash<std::string_view>{}(name);
    }
};

enum class anchor_lookup { found, unknown, recursive };

// The closest preceding anchor of a name labels a node from now on. An alias may not refer to the
// anchor of an open container (one of its ancestors). Every container start calls `open` and
// every container end calls `close`, with or without a name.
class anchor_scope {
public:
    void define(std::string_view name) {
        if (!name.empty()) {
            (void)assign(name);
        }
    }

    void open(std::string_view name) {
        if (name.empty()) {
            open_.push_back({unnamed, {}});
            return;
        }
        auto const& defined = assign(name);
        open_.push_back({defined.second, defined.first});
    }

    // The name stays valid as long as the scope.
    std::string_view close() {
        auto const name = open_.back().name;
        open_.pop_back();
        return name;
    }

    anchor_lookup resolve(std::string_view name) const {
        auto const found = serials_.find(name);
        if (found == serials_.end()) {
            return anchor_lookup::unknown;
        }
        return std::ranges::contains(open_, found->second, &open_container::serial)
                   ? anchor_lookup::recursive
                   : anchor_lookup::found;
    }

private:
    using serial_map =
        std::unordered_map<std::string, std::size_t, transparent_string_hash, std::equal_to<>>;

    static constexpr std::size_t unnamed = static_cast<std::size_t>(-1);

    struct open_container {
        std::size_t serial;
        std::string_view name;
    };

    serial_map::value_type const& assign(std::string_view name) {
        auto found = serials_.find(name);
        if (found == serials_.end()) {
            found = serials_.emplace(std::string(name), next_serial_).first;
        } else {
            found->second = next_serial_;
        }
        ++next_serial_;
        return *found;
    }

    serial_map serials_;
    std::vector<open_container> open_;
    std::size_t next_serial_ = 0;
};

} // namespace bq::detail::object_format
