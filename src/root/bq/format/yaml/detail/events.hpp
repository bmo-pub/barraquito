#pragma once

#include <bq/base_encoding.hpp>
#include <bq/detail/config.hpp>
#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/node_kind.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/yaml/detail/anchors.hpp>
#include <bq/format/yaml/detail/core_schema.hpp>
#include <bq/format/yaml/detail/names.hpp>
#include <bq/format/yaml/error.hpp>

#include <concepts>
#include <cstddef>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace bq::format::yaml::detail {

inline bool is_merge_key(std::string_view text, bool plain, std::string_view tag) noexcept {
    if (tag.empty()) {
        return plain && text == "<<";
    }
    return tag == names::types::merge;
}

inline bool is_binary_tag(std::string_view tag) noexcept {
    return tag == names::types::binary;
}

inline bool is_container_core_tag(std::string_view tag) noexcept {
    return tag == names::types::sequence || tag == names::types::mapping;
}

// Decodes base64 text in place: scalars point into a buffer the reader owns, and the decoded bytes
// are never longer than the text. Empty when the text is not base64. Used for Keys, which the
// builder copies.
inline std::optional<std::span<std::byte const>> decoded_in_place(std::string_view text) {
    auto const size = base_decoded_size<base64>(text);
    if (!size) {
        return std::nullopt;
    }
    if (*size == 0) {
        return std::span<std::byte const>();
    }
    auto* const first = reinterpret_cast<std::byte*>(const_cast<char*>(text.data()));
    (void)base_decode<base64>(text, std::span(first, *size));
    return std::span<std::byte const>(first, *size);
}

inline std::string_view interop_type(std::string_view text, bool plain,
                                     std::string_view tag) noexcept {
    if (tag.empty()) {
        return plain ? core_type(text) : std::string_view();
    }
    if (tag == names::types::string || is_container_core_tag(tag)) {
        return {};
    }
    return tag;
}

struct event_failure {
    yaml::read_errc errc;
    std::size_t offset;
};

struct scalar_event {
    std::string_view text;
    std::size_t offset;
    bool plain;
    std::string_view tag;
    std::optional<std::size_t> binary_size;
    std::string_view anchor;
};

// What the parser reports, in document order, after tags, anchors and depth are checked. `at` is
// the byte offset of the event. A call returns false to stop the parse; `failure()` then says why.
class BQ_PUBLIC_API event_handler {
public:
    event_handler() = default;
    event_handler(event_handler const&) = delete;
    event_handler& operator=(event_handler const&) = delete;
    virtual ~event_handler();

    virtual bool begin_mapping(std::string_view tag, std::string_view anchor, std::size_t at) = 0;
    virtual bool begin_sequence(std::string_view tag, std::string_view anchor, std::size_t at) = 0;
    virtual bool end_mapping(std::string_view anchor, std::size_t at) = 0;
    virtual bool end_sequence(std::string_view anchor, std::size_t at) = 0;
    virtual bool member_name(std::string_view name, bool plain, std::string_view tag,
                             std::size_t at) = 0;
    // The anchor is defined and finished.
    virtual bool key_alias(std::string_view anchor, std::size_t at) = 0;
    virtual bool value_alias(std::string_view anchor, std::size_t at, std::size_t depth) = 0;
    virtual bool scalar(scalar_event const& value) = 0;
    virtual event_failure failure() const noexcept = 0;
};

enum class binary_reading { raw, filtered };

struct parse_result {
    enum class status { done, failed, raw_binary_rejected };
    status outcome = status::done;
    event_failure failure = {};
};

// With `binary_reading::raw`, a `!!binary` value is read without rapidyaml's filtering: its
// indentation and line breaks are base64 white space. If such a value is not base64, the result
// is `raw_binary_rejected` and the caller reads again with `binary_reading::filtered`.
BQ_PUBLIC_API parse_result parse(std::string_view text, std::size_t max_depth,
                                 binary_reading binary, event_handler& handler);

// Forwards the events to a builder of the Profile and keeps the Native anchor table and merge keys.
template <class Builder, class Profile>
class builder_events final : public event_handler {
    static constexpr bool is_interop = std::same_as<Profile, bq::format::profile::interop_t>;
    using tree_type = std::remove_cvref_t<decltype(std::declval<Builder>().result())>;

    struct no_anchor_table {
        explicit no_anchor_table(tree_type const&) noexcept {}
    };

public:
    builder_events(Builder& builder, std::size_t max_depth, tree_type const& allocator_source)
        : builder_(builder), max_depth_(max_depth), anchored_(allocator_source) {}

    bool begin_mapping(std::string_view tag, std::string_view anchor, std::size_t at) override {
        return begin_container(false, tag, anchor, at);
    }

    bool begin_sequence(std::string_view tag, std::string_view anchor, std::size_t at) override {
        return begin_container(true, tag, anchor, at);
    }

    bool end_mapping(std::string_view anchor, std::size_t at) override {
        if constexpr (is_interop) {
            return builder_.end_mapping() || fail(read_errc::entry_limit, at);
        } else {
            auto const* const mapping = builder_.end_mapping();
            if (!mapping) {
                return fail(read_errc::invalid_merge,
                            levels_.back().first_merge_key_offset.value_or(at));
            }
            auto const merge_key_kind = mapping->payload().empty() ? merge_key_source_kind::mapping
                                                                   : merge_key_source_kind::none;
            record_anchor(anchor, *mapping, node_kind::mapping, merge_key_kind);
            levels_.pop_back();
            return value_finished(merge_key_kind);
        }
    }

    bool end_sequence(std::string_view anchor, std::size_t at) override {
        if constexpr (is_interop) {
            return builder_.end_sequence() || fail(read_errc::entry_limit, at);
        } else {
            auto const* const sequence = builder_.end_sequence();
            if (!sequence) {
                return fail(read_errc::entry_limit, limit_offset(at));
            }
            auto const merge_key_kind = levels_.back().all_merge_key_mappings
                                            ? merge_key_source_kind::sequence
                                            : merge_key_source_kind::none;
            record_anchor(anchor, *sequence, node_kind::sequence, merge_key_kind);
            levels_.pop_back();
            return value_finished(merge_key_kind);
        }
    }

    bool member_name(std::string_view name, bool plain, std::string_view tag,
                     std::size_t at) override {
        if (is_merge_key(name, plain, tag)) {
            if constexpr (is_interop) {
                return builder_.reserved_name(names::merge_key) || fail(read_errc::entry_limit, at);
            } else {
                auto& mapping = levels_.back();
                mapping.expects_merge_key_value = true;
                mapping.merge_key_offset = at;
                if (!mapping.first_merge_key_offset) {
                    mapping.first_merge_key_offset = at;
                }
                builder_.merge_key(name);
                return true;
            }
        }
        if (is_binary_tag(tag)) {
            if (auto const bytes = decoded_in_place(name)) {
                return builder_.binary_name(*bytes) || fail(read_errc::entry_limit, at);
            }
        }
        return builder_.member_name(name) || fail(read_errc::entry_limit, limit_offset(at));
    }

    bool key_alias(std::string_view anchor, std::size_t at) override {
        if constexpr (is_interop) {
            reference_name_.assign(format::detail::interop::alias_prefix);
            reference_name_ += anchor;
            return builder_.reserved_name(reference_name_) || fail(read_errc::entry_limit, at);
        } else {
            auto const& target = *anchored_.find(anchor);
            if (target.kind != node_kind::scalar) {
                return fail(read_errc::unsupported_key, at);
            }
            return builder_.member_name(format::detail::payload_text(target.copy.payload())) ||
                   fail(read_errc::entry_limit, at);
        }
    }

    bool value_alias(std::string_view anchor, std::size_t at, std::size_t depth) override {
        if constexpr (is_interop) {
            (void)depth;
            return builder_.alias(anchor) || fail(read_errc::entry_limit, at);
        } else {
            auto const& target = *anchored_.find(anchor);
            if (exceeds_depth(depth, target.size.height, max_depth_)) {
                return fail(read_errc::depth_limit, limit_offset(at));
            }
            if (!builder_.alias(target.copy, target.kind, target.size.entries)) {
                return fail(read_errc::entry_limit, limit_offset(at));
            }
            return value_finished(target.merge_key_kind);
        }
    }

    bool scalar(scalar_event const& value) override {
        auto const text = value.text;
        auto const decode = [text](std::span<std::byte> out) {
            (void)base_decode<base64>(text, out);
        };
        if constexpr (is_interop) {
            bool const accepted =
                value.binary_size
                    ? builder_.bytes(*value.binary_size, decode, value.anchor)
                    : builder_.typed_scalar(text, interop_type(text, value.plain, value.tag),
                                            value.anchor);
            return accepted || fail(read_errc::entry_limit, value.offset);
        } else {
            auto const* const scalar = value.binary_size
                                           ? builder_.bytes(*value.binary_size, decode)
                                           : builder_.scalar(text);
            if (!scalar) {
                return fail(read_errc::entry_limit, limit_offset(value.offset));
            }
            record_anchor(value.anchor, *scalar, node_kind::scalar, merge_key_source_kind::none);
            return value_finished(merge_key_source_kind::none);
        }
    }

    event_failure failure() const noexcept override { return failure_; }

private:
    struct level {
        explicit level(bool sequence) noexcept : is_sequence(sequence) {}

        bool is_sequence;
        bool all_merge_key_mappings = true;
        bool expects_merge_key_value = false;
        std::size_t merge_key_offset = 0;
        std::optional<std::size_t> first_merge_key_offset;
    };

    bool fail(read_errc errc, std::size_t at) noexcept {
        failure_ = {errc, at};
        return false;
    }

    bool begin_container(bool is_sequence, std::string_view tag, std::string_view anchor,
                         std::size_t at) {
        bool accepted;
        if constexpr (is_interop) {
            accepted = is_sequence ? builder_.begin_sequence(tag, anchor)
                                   : builder_.begin_mapping(tag, anchor);
        } else {
            accepted = is_sequence ? builder_.begin_sequence() : builder_.begin_mapping();
            levels_.emplace_back(is_sequence);
        }
        return accepted || fail(read_errc::entry_limit, limit_offset(at));
    }

    // A limit reached while a merge value is read is reported at its merge key.
    std::size_t limit_offset(std::size_t at) const noexcept {
        if constexpr (!is_interop) {
            for (auto const& open : levels_ | std::views::reverse) {
                if (open.expects_merge_key_value) {
                    return open.merge_key_offset;
                }
            }
        }
        return at;
    }

    bool value_finished(merge_key_source_kind kind) {
        if (levels_.empty()) {
            return true;
        }
        auto& parent = levels_.back();
        parent.all_merge_key_mappings =
            parent.all_merge_key_mappings && kind == merge_key_source_kind::mapping;
        if (parent.expects_merge_key_value) {
            if (kind == merge_key_source_kind::none) {
                return fail(read_errc::invalid_merge, parent.merge_key_offset);
            }
            parent.expects_merge_key_value = false;
            builder_.merge_source(kind);
        }
        return true;
    }

    void record_anchor(std::string_view name, tree_type const& node, node_kind kind,
                       merge_key_source_kind merge_key_kind) {
        if (!name.empty()) {
            anchored_.define(name, node, kind, merge_key_kind);
        }
    }

    Builder& builder_;
    std::size_t max_depth_;
    std::conditional_t<is_interop, no_anchor_table, anchor_table<tree_type>> anchored_;
    std::vector<level> levels_;
    std::string reference_name_;
    event_failure failure_ = {read_errc::syntax, 0};
};

} // namespace bq::format::yaml::detail
