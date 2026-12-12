#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/detail/text_check.hpp>
#include <bq/format/xml/detail/names.hpp>
#include <bq/format/xml/detail/syntax.hpp>
#include <bq/format/xml/detail/tree.hpp>
#include <bq/format/xml/error.hpp>
#include <bq/format/xml/options.hpp>

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <span>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bq::format::xml::detail {

// With `ascii`, a non-ASCII name is written in the key form, where it is escaped.
constexpr bool is_element_name(std::string_view key, bool ascii) noexcept {
    return is_name(key) && !key.starts_with(names::marker_prefix) &&
           (!ascii || format::detail::is_ascii(key));
}

inline constexpr std::string_view xml_declaration = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>";

constexpr bool is_text_form(std::string_view payload, std::size_t text_limit) noexcept {
    return payload.size() <= format::detail::no_limit_if_zero(text_limit) && is_chars(payload);
}

enum class child_form { attributes, element, bare_text, key_form };

template <class Tree>
bool attributes_fit(Tree const& attribute_entry, std::size_t text_limit, bool ascii) {
    if (!attribute_entry.payload().empty() || is_leaf(attribute_entry)) {
        return false;
    }
    std::unordered_set<std::string_view> seen;
    for (auto const& [name, attribute] : attribute_entry.children()) {
        if (!is_leaf(attribute) || !is_text_form(payload_of(attribute), text_limit) ||
            !is_element_name(name, ascii) || name == names::marker_declaration ||
            !seen.insert(name).second) {
            return false;
        }
    }
    return true;
}

template <class Tree>
std::vector<child_form> child_forms(Tree const& tree, std::size_t text_limit, bool ascii) {
    std::vector<child_form> forms;
    bool has_element = false;
    for (auto const& [key, child] : tree.children()) {
        if (key == names::attributes && forms.empty() && attributes_fit(child, text_limit, ascii)) {
            forms.push_back(child_form::attributes);
        } else if (key == names::text && is_leaf(child) &&
                   is_text_form(payload_of(child), text_limit) &&
                   !is_whitespace_only(payload_of(child)) &&
                   (forms.empty() || forms.back() != child_form::bare_text)) {
            forms.push_back(child_form::bare_text);
        } else {
            forms.push_back(is_element_name(key, ascii) ? child_form::element
                                                        : child_form::key_form);
            has_element = true;
        }
    }
    bool const writes_payload_element =
        !tree.payload().empty() &&
        std::ranges::any_of(forms, [](child_form form) { return form != child_form::attributes; });
    if (!has_element && !writes_payload_element) {
        std::ranges::replace(forms, child_form::bare_text, child_form::key_form);
    }
    return forms;
}

// Accepts all markup but Markers, so a writer on it stops at the first Marker it needs.
class marker_probe {
public:
    static bool indents() noexcept { return false; }
    static bool line(std::size_t) noexcept { return true; }
    static bool start_tag(std::string_view name) noexcept { return !is_marker(name); }
    static bool attribute(std::string_view name, std::string_view) noexcept {
        return !is_marker(name);
    }
    static bool base64_attribute(std::string_view name, std::span<std::byte const>) noexcept {
        return !is_marker(name);
    }
    static bool end_start_tag() noexcept { return true; }
    static bool end_empty_element() noexcept { return true; }
    static bool end_tag(std::string_view) noexcept { return true; }
    static bool put(std::string_view) noexcept { return true; }
    static bool text(std::string_view) noexcept { return true; }
    static bool base64(std::span<std::byte const>, std::size_t, bool) noexcept { return true; }

private:
    static bool is_marker(std::string_view name) noexcept {
        return name.starts_with(names::marker_prefix);
    }
};

template <class Emitter>
class native_writer {
public:
    native_writer(Emitter& emitter, bq::format::xml::write_options const& options) noexcept
        : emitter_(emitter), text_limit_(options.text_limit), declaration_(options.declaration),
          ascii_(options.ascii) {}

    template <format::detail::source_document Tree>
    bool write(Tree const& root) {
        marker_probe probe;
        declares_markers_ =
            !native_writer<marker_probe>(probe, {.text_limit = text_limit_, .ascii = ascii_})
                 .write_root(root);
        return write_root(root);
    }

    template <format::detail::source_document Tree>
    bool write_root(Tree const& root) {
        if (declaration_ && !(emitter_.put(xml_declaration) && emitter_.line(0))) {
            return false;
        }
        if (root.payload().empty() && std::ranges::distance(root.children()) == 1) {
            auto const& [key, child] = *std::ranges::begin(root.children());
            if (key != names::attributes && key != names::text) {
                return entry(key, child, 0, emitter_.indents());
            }
        }
        return element({names::root}, root, 0, emitter_.indents());
    }

    bq::format::xml::write_errc error() const noexcept {
        return bq::format::xml::write_errc::sink_full;
    }

    static void const* failed_tree() noexcept { return nullptr; }

private:
    enum class key_spelling { none, name, name64 };

    struct tag {
        std::string_view name;
        key_spelling spelling = key_spelling::none;
        std::string_view key = {};
    };

    template <class Tree>
    bool entry(std::string_view key, Tree const& tree, std::size_t depth, bool layout) {
        if (is_element_name(key, ascii_)) {
            return element({key}, tree, depth, layout);
        }
        auto const spelling = is_chars(key) ? key_spelling::name : key_spelling::name64;
        return element({names::key, spelling, key}, tree, depth, layout);
    }

    bool key_attribute(tag const& t) {
        switch (t.spelling) {
        case key_spelling::name:
            return emitter_.attribute(names::key_name, t.key);
        case key_spelling::name64:
            return emitter_.base64_attribute(names::key_name64, std::as_bytes(std::span(t.key)));
        default:
            return true;
        }
    }

    template <class Tree>
    bool element(tag const& t, Tree const& tree, std::size_t depth, bool layout) {
        bool const declares = std::exchange(declares_markers_, false);
        auto const forms = child_forms(tree, text_limit_, ascii_);
        if (!emitter_.start_tag(t.name) || !key_attribute(t)) {
            return false;
        }
        auto child = std::ranges::begin(tree.children());
        auto form = forms.begin();
        if (form != forms.end() && *form == child_form::attributes) {
            for (auto const& [name, attribute] : child->second.children()) {
                if (!emitter_.attribute(name, payload_of(attribute))) {
                    return false;
                }
            }
            ++child;
            ++form;
        }
        auto const payload = payload_of(tree);
        bool const leaf = form == forms.end();
        if (leaf && !text_form(payload) &&
            !emitter_.attribute(names::encoding, names::base64_encoding)) {
            return false;
        }
        if (declares && !emitter_.attribute(names::marker_declaration, names::marker_namespace)) {
            return false;
        }
        if (leaf) {
            if (payload.empty()) {
                return emitter_.end_empty_element();
            }
            return emitter_.end_start_tag() && payload_content(payload, depth, layout) &&
                   emitter_.end_tag(t.name);
        }
        bool const child_layout =
            layout && std::ranges::find(form, forms.end(), child_form::bare_text) == forms.end();
        if (!emitter_.end_start_tag()) {
            return false;
        }
        if (!payload.empty() && !((!child_layout || emitter_.line(depth + 1)) &&
                                  payload_element(payload, depth + 1, child_layout))) {
            return false;
        }
        for (; form != forms.end(); ++form, ++child) {
            auto const& [child_key, child_tree] = *child;
            if (child_layout && !emitter_.line(depth + 1)) {
                return false;
            }
            bool const written = *form == child_form::bare_text
                                     ? emitter_.text(payload_of(child_tree))
                                     : entry(child_key, child_tree, depth + 1, child_layout);
            if (!written) {
                return false;
            }
        }
        return (!child_layout || emitter_.line(depth)) && emitter_.end_tag(t.name);
    }

    bool payload_element(std::string_view payload, std::size_t depth, bool layout) {
        return emitter_.start_tag(names::payload) &&
               (text_form(payload) ||
                emitter_.attribute(names::encoding, names::base64_encoding)) &&
               emitter_.end_start_tag() && payload_content(payload, depth, layout) &&
               emitter_.end_tag(names::payload);
    }

    bool payload_content(std::string_view payload, std::size_t depth, bool layout) {
        if (text_form(payload)) {
            return emitter_.text(payload);
        }
        return emitter_.base64(std::as_bytes(std::span(payload)), depth, layout);
    }

    bool text_form(std::string_view payload) const noexcept {
        return is_text_form(payload, text_limit_);
    }

    Emitter& emitter_;
    std::size_t text_limit_;
    bool declaration_;
    bool ascii_;
    bool declares_markers_ = false;
};

} // namespace bq::format::xml::detail
