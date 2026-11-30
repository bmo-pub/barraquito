#pragma once

#include <bq/format/detail/limits.hpp>
#include <bq/format/xml/detail/syntax.hpp>
#include <bq/format/xml/detail/tree.hpp>
#include <bq/format/xml/error.hpp>

#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace bq::format::xml::detail {

template <class Tree>
struct element_frame {
    Tree* tree;
    bool has_child_elements = false;
};

struct expat_attribute {
    std::string_view name;
    std::string_view value;
};

// Expat's null-terminated array of name and value pairs.
class expat_attributes {
public:
    class iterator {
    public:
        using value_type = expat_attribute;
        using difference_type = std::ptrdiff_t;

        iterator() = default;
        explicit iterator(char const** pair) noexcept : pair_(pair) {}

        expat_attribute operator*() const noexcept { return {pair_[0], pair_[1]}; }

        iterator& operator++() noexcept {
            pair_ += 2;
            return *this;
        }

        iterator operator++(int) noexcept {
            auto const previous = *this;
            ++*this;
            return previous;
        }

        bool operator==(std::default_sentinel_t) const noexcept { return *pair_ == nullptr; }

    private:
        char const** pair_ = nullptr;
    };

    explicit expat_attributes(char const** pairs) noexcept : pairs_(pairs) {}

    iterator begin() const noexcept { return iterator(pairs_); }

    static std::default_sentinel_t end() noexcept { return {}; }

private:
    char const** pairs_;
};

// The text piece joined across Expat's character-data callbacks, the open elements, and the limits.
template <class Tree>
class handler_state {
public:
    handler_state(Tree& root, std::size_t max_depth, std::size_t max_entries)
        : depth_(max_depth), entries_(max_entries) {
        frames_.push_back({&root});
    }

    bq::format::xml::read_errc failure() const noexcept { return failure_; }

    bool fail(bq::format::xml::read_errc code) noexcept {
        failure_ = code;
        return false;
    }

    bool count(std::size_t entries = 1) {
        return entries_.count(entries) || fail(bq::format::xml::read_errc::entry_limit);
    }

    bool enter() { return depth_.enter() || fail(bq::format::xml::read_errc::depth_limit); }

    void append_text(std::string_view text) { text_.append(text); }

    std::string_view text() const noexcept { return text_; }

    void clear_text() noexcept { text_.clear(); }

    element_frame<Tree>& top() noexcept { return frames_.back(); }

    bool in_document_root() const noexcept { return frames_.size() == 1; }

    void push(Tree& tree) { frames_.push_back({&tree}); }

    void pop() noexcept {
        frames_.pop_back();
        depth_.leave();
    }

private:
    format::detail::depth_limit depth_;
    format::detail::entry_limit entries_;
    std::vector<element_frame<Tree>> frames_;
    std::string text_;
    bq::format::xml::read_errc failure_ = bq::format::xml::read_errc::syntax;
};

} // namespace bq::format::xml::detail
