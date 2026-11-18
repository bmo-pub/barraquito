#pragma once

#include <bq/format/detail/builder.hpp>
#include <bq/format/yaml/detail/anchors.hpp>

#include <span>
#include <vector>

namespace bq::detail::yaml {

// The YAML policy of the shared Native builder (ADR 0036): applies merge keys. Each set-aside
// Entry is the value of a merge key, tagged with its source kind.
template <class Tree>
class native_policy {
public:
    using set_aside_tag = merge_key_source_kind;

    bool end_mapping(Tree& mapping, Tree& set_aside,
                     std::span<object_format::set_aside_entry<set_aside_tag> const> entries,
                     bool saw_marker) {
        if (saw_marker) {
            return false;
        }
        sources_.clear();
        auto entry = entries.begin();
        for (auto const& [key, value] : set_aside.children()) {
            if (entry->tag == merge_key_source_kind::mapping) {
                sources_.push_back({entry->position, &value});
            } else {
                for (auto const& [ignored, element] : value.children()) {
                    sources_.push_back({entry->position, &element});
                }
            }
            ++entry;
        }
        apply_merge_keys(mapping, std::span<merge_key_source<Tree> const>(sources_));
        return true;
    }

private:
    std::vector<merge_key_source<Tree>> sources_;
};

} // namespace bq::detail::yaml
