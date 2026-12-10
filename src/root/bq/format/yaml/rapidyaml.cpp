#include <bq/format/yaml/detail/anchor_scope.hpp>
#include <bq/format/yaml/detail/events.hpp>
#include <bq/format/yaml/detail/names.hpp>
#include <bq/format/yaml/error.hpp>

#include <ryml_private.hpp>

#include <algorithm>
#include <cstddef>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::yaml::detail {

event_handler::~event_handler() = default;

namespace {

constexpr std::size_t unknown_offset = static_cast<std::size_t>(-1);

struct ryml_handler_failure {
    yaml::read_errc errc;
    std::size_t offset = unknown_offset;
};

// A `!!binary` value read without rapidyaml's filtering is not base64: read again with filtering.
struct raw_binary_failure {};

[[noreturn]] void throw_parse_error(c4::csubstr, c4::yml::ErrorDataParse const& data, void*) {
    throw ryml_handler_failure{read_errc::syntax, data.ymlloc.offset};
}

[[noreturn]] void throw_basic_error(c4::csubstr, c4::yml::ErrorDataBasic const&, void*) {
    throw ryml_handler_failure{read_errc::syntax};
}

[[noreturn]] void throw_visit_error(c4::csubstr, c4::yml::ErrorDataVisit const&, void*) {
    throw ryml_handler_failure{read_errc::syntax};
}

c4::yml::Callbacks throwing_callbacks() {
    c4::yml::Callbacks callbacks;
    callbacks.set_error_parse(throw_parse_error)
        .set_error_basic(throw_basic_error)
        .set_error_visit(throw_visit_error);
    return callbacks;
}

std::string_view view(c4::csubstr text) noexcept {
    return {text.str, text.len};
}

constexpr std::string_view core_tag_prefix = "tag:yaml.org,2002:";
constexpr std::string_view non_specific_tag = "!";

// A container tag as stored in a marker: `!!seq` and `!!map` are no tag.
std::string_view container_tag(std::string_view tag) noexcept {
    return is_container_core_tag(tag) ? std::string_view() : tag;
}

struct ryml_handler_state : c4::yml::ParserState {
    c4::yml::type_bits node_bits;
};

// Failures throw `ryml_handler_failure`; `parse` catches it.
class ryml_handler : public c4::yml::EventHandlerStack<ryml_handler, ryml_handler_state> {
    using base = c4::yml::EventHandlerStack<ryml_handler, ryml_handler_state>;

public:
    using state = ryml_handler_state;
    enum { requires_strings_on_buffers = false };

    ryml_handler(event_handler& handler, std::size_t max_depth)
        : base(throwing_callbacks()), handler_(handler), max_depth_(max_depth) {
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

    void begin_map_key_flow() { fail(read_errc::unsupported_key); }
    void begin_map_key_block() { fail(read_errc::unsupported_key); }
    void begin_seq_key_flow() { fail(read_errc::unsupported_key); }
    void begin_seq_key_block() { fail(read_errc::unsupported_key); }

    void begin_map_val_flow() { begin_container<c4::yml::MAP | c4::yml::FLOW_SL>(); }
    void begin_map_val_block() { begin_container<c4::yml::MAP | c4::yml::BLOCK>(); }
    void end_map_block() { end_container<false>(); }
    void end_map_flow(bool, c4::yml::type_bits = c4::yml::FLOW_ML1) { end_container<false>(); }

    void begin_seq_val_flow() { begin_container<c4::yml::SEQ | c4::yml::FLOW_SL>(); }
    void begin_seq_val_block() { begin_container<c4::yml::SEQ | c4::yml::BLOCK>(); }
    void end_seq_block() { end_container<true>(); }
    void end_seq_flow(bool, c4::yml::type_bits = c4::yml::FLOW_ML1) { end_container<true>(); }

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
        fail_at(read_errc::unsupported_key, at == 0 ? 0 : at - 1);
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
        accept(handler_.key_alias(name, offset_of(alias)));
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
            fail(read_errc::syntax);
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

    [[noreturn]] void fail(read_errc errc) const { fail_at(errc, offset()); }

    [[noreturn]] static void fail_at(read_errc errc, std::size_t at) {
        throw ryml_handler_failure{errc, at};
    }

    void accept(bool accepted) const {
        if (!accepted) {
            auto const failure = handler_.failure();
            fail_at(failure.errc, failure.offset);
        }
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
            fail_at(read_errc::syntax, offset_of(raw));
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

    // A yaml.org name is bare only when it is in the type repository.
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
            fail(read_errc::multiple_documents);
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
            fail_at(read_errc::depth_limit, at);
        }
        ++depth_;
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
        accept(is_sequence ? handler_.begin_sequence(tag, anchor, offset())
                           : handler_.begin_mapping(tag, anchor, offset()));
        enable_<bits>();
        _push();
    }

    template <bool is_sequence>
    void end_container() {
        flush();
        auto const anchor = anchors_.close();
        accept(is_sequence ? handler_.end_sequence(anchor, offset())
                           : handler_.end_mapping(anchor, offset()));
        --depth_;
        _pop();
    }

    // An alias refers to the closest preceding anchor of its name, which must be finished.
    std::string_view referenced_anchor(c4::csubstr alias) {
        auto const name = view(alias.sub(1));
        auto const at = offset_of(alias);
        switch (anchors_.resolve(name)) {
        case anchor_lookup::found:
            return name;
        case anchor_lookup::unknown:
            fail_at(read_errc::unknown_anchor, at);
        case anchor_lookup::recursive:
            fail_at(read_errc::recursive_alias, at);
        }
        return name;
    }

    void key(c4::csubstr text, bool plain) {
        flush();
        enable_<c4::yml::KEY>();
        accept(
            handler_.member_name(view(text), plain, std::exchange(key_tag_, {}), offset_of(text)));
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
        auto const pending = *pending_;
        pending_.reset();
        if (pending.alias) {
            accept(handler_.value_alias(pending.text, pending.offset, depth_));
        } else {
            accept(handler_.scalar({.text = pending.text,
                                    .offset = pending.offset,
                                    .plain = pending.plain,
                                    .tag = pending.tag,
                                    .binary_size = pending.binary_size,
                                    .anchor = pending.anchor}));
        }
    }

    void value_is_first_key_of_new_mapping() {
        if (!pending_) {
            fail(read_errc::unsupported_key);
        }
        auto const pending = *pending_;
        pending_.reset();
        if (pending.anchor_offset) {
            fail_at(read_errc::unsupported_key, *pending.anchor_offset);
        }
        enter_at(pending.offset);
        anchors_.open({});
        accept(handler_.begin_mapping({}, {}, pending.offset));
        if (pending.alias) {
            accept(handler_.key_alias(pending.text, pending.offset));
        } else {
            accept(handler_.member_name(pending.text, pending.plain, pending.tag, pending.offset));
        }
        this->m_curr->node_bits = {};
        enable_<c4::yml::MAP | c4::yml::FLOW_SL>();
        _push();
    }

    event_handler& handler_;
    std::size_t max_depth_;
    std::size_t depth_ = 0;
    std::size_t documents_ = 0;
    std::optional<pending_value> pending_;
    std::string_view key_tag_;
    std::string_view value_tag_;
    std::optional<std::size_t> value_anchor_offset_;
    std::string_view value_anchor_;
    anchor_scope anchors_;
    bool value_unfiltered_ = false;
    c4::yml::ParserOptions* raw_binary_options_ = nullptr;
    c4::yml::TagDirectives tag_directives_;
    c4::yml::TagCache tag_cache_;
    std::deque<std::string> stored_tags_;
    std::vector<std::unique_ptr<char[]>> arena_chunks_;
    c4::substr arena_rest_;
};

// rapidyaml has no options setter; the engine's own `m_options` is not const, so this is defined.
template <class Engine>
c4::yml::ParserOptions& mutable_options(Engine& parser) noexcept {
    return const_cast<c4::yml::ParserOptions&>(parser.options());
}

} // namespace

parse_result parse(std::string_view text, std::size_t max_depth, binary_reading binary,
                   event_handler& handler) {
    std::string buffer(text);
    ryml_handler adapter(handler, max_depth);
    c4::yml::ParseEngine<ryml_handler> parser(&adapter);
    if (binary == binary_reading::raw) {
        adapter.read_raw_binary(mutable_options(parser));
    }
    try {
        parser.parse_in_place_ev("", c4::substr(buffer.data(), buffer.size()));
    } catch (ryml_handler_failure const& failure) {
        auto const at = failure.offset == unknown_offset ? adapter.offset() : failure.offset;
        auto errc = failure.errc;
        if (errc == read_errc::syntax && at >= buffer.size()) {
            errc = read_errc::unexpected_end;
        }
        return {parse_result::status::failed, {errc, at}};
    } catch (raw_binary_failure const&) {
        return {parse_result::status::raw_binary_rejected};
    }
    return {};
}

} // namespace bq::format::yaml::detail
