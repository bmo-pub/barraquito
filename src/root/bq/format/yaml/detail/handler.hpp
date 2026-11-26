#pragma once

#include <bq/base_encoding.hpp>
#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/node_kind.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/yaml/detail/anchor_scope.hpp>
#include <bq/format/yaml/detail/anchors.hpp>
#include <bq/format/yaml/detail/core_schema.hpp>
#include <bq/format/yaml/detail/names.hpp>

#include <ryml_all.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <deque>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bq::detail::yaml {

enum class handler_errc {
    syntax,
    depth_limit,
    entry_limit,
    multiple_documents,
    unsupported_key,
    unknown_anchor,
    recursive_alias,
    invalid_merge
};

inline constexpr std::size_t unknown_offset = static_cast<std::size_t>(-1);

struct handler_failure {
    handler_errc errc;
    std::size_t offset = unknown_offset;
};

// A `!!binary` value read without rapidyaml's filtering is not base64: read again with filtering.
struct raw_binary_failure {};

[[noreturn]] inline void throw_parse_error(c4::csubstr, c4::yml::ErrorDataParse const& data,
                                           void*) {
    throw handler_failure{handler_errc::syntax, data.ymlloc.offset};
}

[[noreturn]] inline void throw_basic_error(c4::csubstr, c4::yml::ErrorDataBasic const&, void*) {
    throw handler_failure{handler_errc::syntax};
}

[[noreturn]] inline void throw_visit_error(c4::csubstr, c4::yml::ErrorDataVisit const&, void*) {
    throw handler_failure{handler_errc::syntax};
}

inline c4::yml::Callbacks throwing_callbacks() {
    c4::yml::Callbacks callbacks;
    callbacks.set_error_parse(throw_parse_error)
        .set_error_basic(throw_basic_error)
        .set_error_visit(throw_visit_error);
    return callbacks;
}

inline std::string_view view(c4::csubstr text) noexcept {
    return {text.str, text.len};
}

inline constexpr std::string_view core_tag_prefix = "tag:yaml.org,2002:";
inline constexpr std::string_view non_specific_tag = "!";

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

// A container tag as stored in a marker: `!!seq` and `!!map` are no tag.
inline std::string_view container_tag(std::string_view tag) noexcept {
    return is_container_core_tag(tag) ? std::string_view() : tag;
}

// Decodes base64 text in place: rapidyaml scalars point into buffers the reader owns, and the
// decoded bytes are never longer than the text. Empty when the text is not base64. Used for Keys,
// which the builder copies.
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

struct handler_state : c4::yml::ParserState {
    c4::yml::type_bits node_bits;
};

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

// Turns rapidyaml parse events into Native or Interop builder events. Failures leave by throwing
// `handler_failure`; `bq::yaml::read` catches it.
template <class Builder, class Profile = bq::format::native_t>
class handler : public c4::yml::EventHandlerStack<handler<Builder, Profile>, handler_state> {
    using base = c4::yml::EventHandlerStack<handler<Builder, Profile>, handler_state>;
    static constexpr bool is_interop = std::same_as<Profile, bq::format::interop_t>;
    using tree_type = std::remove_cvref_t<decltype(std::declval<Builder>().result())>;

    struct no_anchor_table {
        explicit no_anchor_table(tree_type const&) noexcept {}
    };

public:
    using state = handler_state;
    enum { requires_strings_on_buffers = false };

    handler(Builder& builder, std::size_t max_depth, tree_type const& allocator_source)
        : base(throwing_callbacks()), builder_(builder), max_depth_(max_depth),
          anchored_(allocator_source) {
        this->_stack_reset_root();
        this->m_curr->flags |= c4::yml::RUNK | c4::yml::RTOP;
        this->m_curr->node_bits = {};
    }

    // rapidyaml filtering of a large literal block costs more than the base64 decode. With
    // `options` (the parser's own), a `!!binary` value is read unfiltered: its indentation and
    // line breaks are base64 white space. Raw text that is not base64 throws
    // `raw_binary_failure`.
    void read_raw_binary(c4::yml::ParserOptions& options) noexcept {
        raw_binary_options_ = &options;
    }

    std::size_t offset() const noexcept { return this->m_curr->pos.offset; }

    std::size_t offset_of(c4::csubstr text) const noexcept {
        auto const& source = this->m_src;
        if (text.str == nullptr || text.str < source.str || text.str > source.str + source.len) {
            return offset();
        }
        return static_cast<std::size_t>(text.str - source.str);
    }

    c4::yml::id_type m_curr_doc = 0;

    c4::yml::TagDirectives& tag_directives() noexcept { return tag_directives_; }
    c4::yml::TagCache& tag_cache() noexcept { return tag_cache_; }

    void start_parse(char const* filename, c4::substr source) {
        this->_stack_start_parse(filename, source);
    }
    void finish_parse() { this->_stack_finish_parse(); }
    void cancel_parse() {
        while (this->m_stack.size() > 1) {
            _pop();
        }
    }

    void begin_stream() {}
    void end_stream() { flush(); }

    void begin_doc() {
        begin_document();
        if (this->_stack_should_push_on_begin_doc()) {
            _push();
            enable_<c4::yml::DOC>();
        }
    }
    void end_doc() {
        flush();
        if (this->_stack_should_pop_on_end_doc()) {
            _pop();
        }
    }
    void begin_doc_expl() {
        begin_document();
        _push();
        enable_<c4::yml::DOC>();
    }
    void end_doc_expl() { end_doc(); }

    void begin_map_key_flow() { fail(handler_errc::unsupported_key); }
    void begin_map_key_block() { fail(handler_errc::unsupported_key); }
    void begin_seq_key_flow() { fail(handler_errc::unsupported_key); }
    void begin_seq_key_block() { fail(handler_errc::unsupported_key); }

    void begin_map_val_flow() { begin_container<c4::yml::MAP | c4::yml::FLOW_SL>(); }
    void begin_map_val_block() { begin_container<c4::yml::MAP | c4::yml::BLOCK>(); }
    void end_map_block() { end_mapping(); }
    void end_map_flow(bool, c4::yml::type_bits = c4::yml::FLOW_ML1) { end_mapping(); }

    void begin_seq_val_flow() { begin_container<c4::yml::SEQ | c4::yml::FLOW_SL>(); }
    void begin_seq_val_block() { begin_container<c4::yml::SEQ | c4::yml::BLOCK>(); }
    void end_seq_block() { end_sequence(); }
    void end_seq_flow(bool, c4::yml::type_bits = c4::yml::FLOW_ML1) { end_sequence(); }

    void add_sibling() {
        flush();
        this->m_curr->node_bits = {};
        key_tag_ = {};
        drop_value_annotations();
    }

    void actually_val_is_first_key_of_new_map_flow() { value_is_first_key_of_new_mapping(); }
    void actually_val_is_first_key_of_new_map_block() { value_is_first_key_of_new_mapping(); }

    void set_key_scalar_plain_empty() { key({}, true); }
    void set_key_scalar_plain(c4::csubstr text) { key(text, true); }
    void set_key_scalar_dquoted(c4::csubstr text) { key(text, false); }
    void set_key_scalar_squoted(c4::csubstr text) { key(text, false); }
    void set_key_scalar_literal(c4::csubstr text) { key(text, false); }
    void set_key_scalar_folded(c4::csubstr text) { key(text, false); }

    void set_val_scalar_plain_empty() { value({}, true); }
    void set_val_scalar_plain(c4::csubstr text) { value(text, true); }
    void set_val_scalar_dquoted(c4::csubstr text) { value(text, false); }
    void set_val_scalar_squoted(c4::csubstr text) { value(text, false); }
    void set_val_scalar_literal(c4::csubstr text) { value(text, false); }
    void set_val_scalar_folded(c4::csubstr text) { value(text, false); }

    void mark_key_scalar_unfiltered() { throw raw_binary_failure{}; }
    void mark_val_scalar_unfiltered() { value_unfiltered_ = true; }

    void set_key_anchor(c4::csubstr anchor) {
        auto const at = offset_of(anchor);
        fail_at(handler_errc::unsupported_key, at == 0 ? 0 : at - 1);
    }
    void set_val_anchor(c4::csubstr anchor) {
        enable_<c4::yml::VALANCH>();
        auto const at = offset_of(anchor);
        value_anchor_offset_ = at == 0 ? 0 : at - 1;
        value_anchor_ = view(anchor);
    }

    // rapidyaml sends an alias with its `*`.
    void set_key_ref(c4::csubstr alias) {
        auto const name = referenced_anchor(alias);
        flush();
        enable_<c4::yml::KEY>();
        key_tag_ = {};
        key_alias(name, offset_of(alias));
    }
    void set_val_ref(c4::csubstr alias) {
        auto const name = referenced_anchor(alias);
        enable_<c4::yml::VAL>();
        pending_ = pending_value{.text = name, .offset = offset_of(alias), .alias = true};
        drop_value_annotations();
    }

    void set_key_tag(c4::csubstr tag) {
        enable_<c4::yml::KEYTAG>();
        key_tag_ = tag_name(tag);
    }
    void set_val_tag(c4::csubstr tag) {
        enable_<c4::yml::VALTAG>();
        value_tag_ = tag_name(tag);
        if (raw_binary_options_ != nullptr && is_binary_tag(value_tag_)) {
            raw_binary_options_->scalar_filtering(false);
        }
    }

    void add_directive_yaml(c4::csubstr) {}
    void add_directive_tag(c4::csubstr handle, c4::csubstr prefix) {
        if (!tag_directives_.add(handle, prefix, m_curr_doc)) {
            fail(handler_errc::syntax);
        }
    }

    c4::substr arena() noexcept { return {}; }
    c4::substr arena_rem() noexcept { return arena_rest_; }
    c4::substr alloc_arena(std::size_t size) {
        if (size > arena_rest_.len) {
            auto const chunk_size = std::max(size, min_arena_chunk);
            arena_chunks_.push_back(std::make_unique<char[]>(chunk_size));
            arena_rest_ = {arena_chunks_.back().get(), chunk_size};
        }
        auto const allocated = arena_rest_.first(size);
        arena_rest_ = arena_rest_.sub(size);
        return allocated;
    }

    void _push() {
        this->_stack_push();
        this->m_curr->node_bits = {};
    }
    void _pop() { this->_stack_pop(); }

    template <c4::yml::type_bits bits>
    void enable_() noexcept {
        this->m_curr->node_bits |= bits;
    }
    template <c4::yml::type_bits bits>
    bool has_any_() const noexcept {
        return (this->m_curr->node_bits & bits) != 0;
    }

private:
    static constexpr std::size_t min_arena_chunk = 4096;

    struct pending_value {
        std::string_view text;
        std::size_t offset;
        bool plain = false;
        std::optional<std::size_t> anchor_offset = {};
        std::string_view tag = {};
        std::optional<std::size_t> binary_size = {};
        bool alias = false;
        std::string_view anchor = {};
    };

    struct level {
        explicit level(bool sequence) noexcept : is_sequence(sequence) {}

        bool is_sequence;
        bool all_merge_key_mappings = true;
        bool expects_merge_key_value = false;
        std::size_t merge_key_offset = 0;
        std::optional<std::size_t> first_merge_key_offset;
    };

    [[noreturn]] void fail(handler_errc errc) const { fail_at(errc, offset()); }

    [[noreturn]] static void fail_at(handler_errc errc, std::size_t at) {
        throw handler_failure{errc, at};
    }

    // Reading rule 7: after `%TAG` expansion, `tag:yaml.org,2002:x` is `x`, a local tag keeps its
    // spelling, and any other tag is `!<uri>`. rapidyaml sends `!<uri>` as `<uri>`. Escapes in
    // the tag are kept as written.
    std::string_view tag_name(c4::csubstr raw) {
        auto const tag = view(raw);
        if (tag.size() >= 2 && tag.front() == '<' && tag.back() == '>') {
            return uri_tag_name(tag.substr(1, tag.size() - 2));
        }
        if (tag == non_specific_tag) {
            return tag;
        }
        if (auto const* directive = tag_directives_.lookup(raw, m_curr_doc)) {
            auto& expanded = stored_tags_.emplace_back(view(directive->prefix));
            expanded += tag.substr(directive->handle.len);
            return uri_tag_name(expanded);
        }
        if (tag.starts_with("!!")) {
            return core_tag_name(tag.substr(2));
        }
        if (c4::yml::is_custom_tag(raw)) {
            fail_at(handler_errc::syntax, offset_of(raw));
        }
        return tag;
    }

    std::string_view uri_tag_name(std::string_view uri) {
        if (uri.starts_with(core_tag_prefix)) {
            return core_tag_name(uri.substr(core_tag_prefix.size()));
        }
        if (uri.starts_with('!')) {
            return uri;
        }
        return verbatim_tag({}, uri);
    }

    // A yaml.org name is bare only when it is in the type repository (ADR 0030).
    std::string_view core_tag_name(std::string_view name) {
        return names::is_repository_name(name) ? name : verbatim_tag(core_tag_prefix, name);
    }

    std::string_view verbatim_tag(std::string_view prefix, std::string_view rest) {
        auto& verbatim = stored_tags_.emplace_back("!<");
        verbatim += prefix;
        verbatim += rest;
        verbatim += '>';
        return verbatim;
    }

    void begin_document() {
        if (documents_++ != 0) {
            fail(handler_errc::multiple_documents);
        }
    }

    void drop_value_annotations() noexcept {
        value_tag_ = {};
        value_anchor_ = {};
        value_anchor_offset_.reset();
        value_unfiltered_ = false;
        if (raw_binary_options_ != nullptr) {
            raw_binary_options_->scalar_filtering(true);
        }
    }

    void enter() { enter_at(offset()); }

    void enter_at(std::size_t at) {
        if (max_depth_ != 0 && depth_ == max_depth_) {
            fail_at(handler_errc::depth_limit, at);
        }
        ++depth_;
    }

    void check(bool accepted) const {
        if (!accepted) {
            fail_at(handler_errc::entry_limit, limit_offset(offset()));
        }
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

    void open_level(bool is_sequence) {
        if constexpr (!is_interop) {
            levels_.emplace_back(is_sequence);
        }
    }

    void value_finished(merge_key_source_kind kind) {
        if (levels_.empty()) {
            return;
        }
        auto& parent = levels_.back();
        parent.all_merge_key_mappings =
            parent.all_merge_key_mappings && kind == merge_key_source_kind::mapping;
        if (parent.expects_merge_key_value) {
            if (kind == merge_key_source_kind::none) {
                fail_at(handler_errc::invalid_merge, parent.merge_key_offset);
            }
            parent.expects_merge_key_value = false;
            builder_.merge_source(kind);
        }
    }

    void record_anchor(std::string_view name, tree_type const& node, node_kind kind,
                       merge_key_source_kind merge_key_kind) {
        if (!name.empty()) {
            anchored_.define(name, node, kind, merge_key_kind);
        }
    }

    template <c4::yml::type_bits bits>
    void begin_container() {
        constexpr bool is_sequence = (bits & c4::yml::SEQ) != 0;
        flush();
        auto const tag = container_tag(value_tag_);
        auto const anchor = value_anchor_;
        drop_value_annotations();
        enter();
        anchors_.open(anchor);
        if constexpr (is_interop) {
            check(is_sequence ? builder_.begin_sequence(tag, anchor)
                              : builder_.begin_mapping(tag, anchor));
        } else {
            check(is_sequence ? builder_.begin_sequence() : builder_.begin_mapping());
        }
        open_level(is_sequence);
        enable_<bits>();
        _push();
    }

    void end_mapping() {
        flush();
        auto const anchor = anchors_.close();
        if constexpr (is_interop) {
            check(builder_.end_mapping());
        } else {
            auto const* const mapping = builder_.end_mapping();
            if (!mapping) {
                fail_at(handler_errc::invalid_merge,
                        levels_.back().first_merge_key_offset.value_or(offset()));
            }
            auto const merge_key_kind = mapping->payload().empty() ? merge_key_source_kind::mapping
                                                                   : merge_key_source_kind::none;
            record_anchor(anchor, *mapping, node_kind::mapping, merge_key_kind);
            levels_.pop_back();
            value_finished(merge_key_kind);
        }
        leave();
    }

    void end_sequence() {
        flush();
        auto const anchor = anchors_.close();
        if constexpr (is_interop) {
            check(builder_.end_sequence());
        } else {
            auto const* const sequence = builder_.end_sequence();
            check(sequence != nullptr);
            auto const merge_key_kind = levels_.back().all_merge_key_mappings
                                            ? merge_key_source_kind::sequence
                                            : merge_key_source_kind::none;
            record_anchor(anchor, *sequence, node_kind::sequence, merge_key_kind);
            levels_.pop_back();
            value_finished(merge_key_kind);
        }
        leave();
    }

    void leave() {
        --depth_;
        _pop();
    }

    // An alias refers to the closest preceding anchor of its name, which must be finished.
    std::string_view referenced_anchor(c4::csubstr alias) {
        return preceding_anchor(view(alias.sub(1)), offset_of(alias));
    }

    auto const& anchored_node(std::string_view name) { return *anchored_.find(name); }

    void key_alias(std::string_view name, std::size_t at) {
        if constexpr (is_interop) {
            reference_name_.assign(format::interop::alias_prefix);
            reference_name_ += name;
            reserved_name(reference_name_, at);
        } else {
            auto const& target = anchored_node(name);
            if (target.kind != node_kind::scalar) {
                fail_at(handler_errc::unsupported_key, at);
            }
            if (!builder_.member_name(format::payload_text(target.copy.payload()))) {
                fail_at(handler_errc::entry_limit, at);
            }
        }
    }

    void value_alias(std::string_view name, std::size_t at) {
        auto const& target = anchored_node(name);
        if (exceeds_depth(depth_, target.size.height, max_depth_)) {
            fail_at(handler_errc::depth_limit, limit_offset(at));
        }
        if (!builder_.alias(target.copy, target.kind, target.size.entries)) {
            fail_at(handler_errc::entry_limit, limit_offset(at));
        }
        value_finished(target.merge_key_kind);
    }

    std::string_view preceding_anchor(std::string_view name, std::size_t at) const {
        switch (anchors_.resolve(name)) {
        case anchor_lookup::found:
            return name;
        case anchor_lookup::unknown:
            fail_at(handler_errc::unknown_anchor, at);
        case anchor_lookup::recursive:
            fail_at(handler_errc::recursive_alias, at);
        }
        return name;
    }

    void key(c4::csubstr text, bool plain) {
        flush();
        enable_<c4::yml::KEY>();
        member_name(view(text), plain, std::exchange(key_tag_, {}), offset_of(text));
    }

    void member_name(std::string_view name, bool plain, std::string_view tag, std::size_t at) {
        if (is_merge_key(name, plain, tag)) {
            if constexpr (is_interop) {
                reserved_name(names::merge_key, at);
            } else {
                auto& mapping = levels_.back();
                mapping.expects_merge_key_value = true;
                mapping.merge_key_offset = at;
                if (!mapping.first_merge_key_offset) {
                    mapping.first_merge_key_offset = at;
                }
                builder_.merge_key(name);
            }
            return;
        }
        if (is_binary_tag(tag)) {
            if (auto const bytes = decoded_in_place(name)) {
                if (!builder_.binary_name(*bytes)) {
                    fail_at(handler_errc::entry_limit, at);
                }
                return;
            }
        }
        if (!builder_.member_name(name)) {
            fail_at(handler_errc::entry_limit, limit_offset(at));
        }
    }

    void reserved_name(std::string_view name, std::size_t at) {
        if constexpr (is_interop) {
            if (!builder_.reserved_name(name)) {
                fail_at(handler_errc::entry_limit, at);
            }
        }
    }

    void value(c4::csubstr text, bool plain) {
        std::optional<std::size_t> binary_size;
        if (is_binary_tag(value_tag_)) {
            auto const size = base_decoded_size<base64>(view(text));
            if (size) {
                binary_size = *size;
            } else if (value_unfiltered_) {
                throw raw_binary_failure{};
            }
        }
        enable_<c4::yml::VAL>();
        pending_ = pending_value{.text = view(text),
                                 .offset = offset_of(text),
                                 .plain = plain,
                                 .anchor_offset = value_anchor_offset_,
                                 .tag = value_tag_,
                                 .binary_size = binary_size,
                                 .anchor = value_anchor_};
        anchors_.define(value_anchor_);
        drop_value_annotations();
    }

    void flush() {
        if (!pending_) {
            return;
        }
        auto const& pending = *pending_;
        auto const text = pending.text;
        auto const decode = [text](std::span<std::byte> out) {
            (void)base_decode<base64>(text, out);
        };
        if constexpr (is_interop) {
            bool accepted = false;
            if (pending.alias) {
                accepted = builder_.alias(text);
            } else if (pending.binary_size) {
                accepted = builder_.bytes(*pending.binary_size, decode, pending.anchor);
            } else {
                accepted = builder_.typed_scalar(
                    text, interop_type(text, pending.plain, pending.tag), pending.anchor);
            }
            if (!accepted) {
                fail_at(handler_errc::entry_limit, pending.offset);
            }
        } else {
            if (pending.alias) {
                value_alias(text, pending.offset);
                pending_.reset();
                return;
            }
            auto const* const scalar = pending.binary_size
                                           ? builder_.bytes(*pending.binary_size, decode)
                                           : builder_.scalar(text);
            if (!scalar) {
                fail_at(handler_errc::entry_limit, limit_offset(pending.offset));
            }
            record_anchor(pending.anchor, *scalar, node_kind::scalar, merge_key_source_kind::none);
            value_finished(merge_key_source_kind::none);
        }
        pending_.reset();
    }

    void value_is_first_key_of_new_mapping() {
        if (!pending_) {
            fail(handler_errc::unsupported_key);
        }
        auto const pending = *pending_;
        pending_.reset();
        if (pending.anchor_offset) {
            fail_at(handler_errc::unsupported_key, *pending.anchor_offset);
        }
        enter_at(pending.offset);
        anchors_.open({});
        if (!builder_.begin_mapping()) {
            fail_at(handler_errc::entry_limit, limit_offset(pending.offset));
        }
        open_level(false);
        if (pending.alias) {
            key_alias(pending.text, pending.offset);
        } else {
            member_name(pending.text, pending.plain, pending.tag, pending.offset);
        }
        this->m_curr->node_bits = {};
        enable_<c4::yml::MAP | c4::yml::FLOW_SL>();
        _push();
    }

    Builder& builder_;
    std::size_t max_depth_;
    std::size_t depth_ = 0;
    std::size_t documents_ = 0;
    std::optional<pending_value> pending_;
    std::string_view key_tag_;
    std::string_view value_tag_;
    std::optional<std::size_t> value_anchor_offset_;
    std::string_view value_anchor_;
    anchor_scope anchors_;
    std::conditional_t<is_interop, no_anchor_table, anchor_table<tree_type>> anchored_;
    std::vector<level> levels_;
    std::string reference_name_;
    bool value_unfiltered_ = false;
    c4::yml::ParserOptions* raw_binary_options_ = nullptr;
    c4::yml::TagDirectives tag_directives_;
    c4::yml::TagCache tag_cache_;
    std::deque<std::string> stored_tags_;
    std::vector<std::unique_ptr<char[]>> arena_chunks_;
    c4::substr arena_rest_;
};

} // namespace bq::detail::yaml
