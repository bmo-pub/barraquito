#pragma once

#include <cstddef>
#include <cstdint>

namespace bq::format::detail {

struct tier_limits {
    std::size_t max_depth;
    std::size_t max_entries;
};

// The default read limits of each Format tier.
inline constexpr tier_limits bqd_tier{64, 4194304};
inline constexpr tier_limits configuration_tier{32, 16384};
inline constexpr tier_limits text_data_tier{64, 1048576};
inline constexpr tier_limits binary_data_tier{64, 4194304};

// The default Native `text_limit` of the text and the binary Formats.
inline constexpr std::size_t text_format_text_limit = 16384;
inline constexpr std::size_t binary_format_text_limit = 4096;

constexpr std::size_t no_limit_if_zero(std::size_t limit) noexcept {
    return limit == 0 ? SIZE_MAX : limit;
}

class depth_limit {
public:
    explicit constexpr depth_limit(std::size_t max_depth) noexcept : max_depth_(max_depth) {}

    constexpr bool enter() noexcept {
        if (max_depth_ != 0 && depth_ == max_depth_) {
            return false;
        }
        ++depth_;
        return true;
    }

    constexpr void leave() noexcept { --depth_; }

    constexpr std::size_t depth() const noexcept { return depth_; }

private:
    std::size_t max_depth_;
    std::size_t depth_ = 0;
};

class entry_limit {
public:
    explicit constexpr entry_limit(std::size_t max_entries) noexcept : max_entries_(max_entries) {}

    constexpr bool count(std::size_t count = 1) noexcept {
        if (max_entries_ != 0 && max_entries_ - entries_ < count) {
            return false;
        }
        entries_ += count;
        return true;
    }

    // The Entries `count` can still accept; SIZE_MAX with no limit.
    constexpr std::size_t left() const noexcept {
        return max_entries_ == 0 ? SIZE_MAX : max_entries_ - entries_;
    }

private:
    std::size_t max_entries_;
    std::size_t entries_ = 1;
};

} // namespace bq::format::detail
