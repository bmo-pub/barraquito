#pragma once

#include <bq/format/xml/detail/syntax.hpp>

#include <optional>
#include <string_view>
#include <vector>

namespace bq::format::xml::detail {

struct raw_attribute {
    std::string_view name;
    std::string_view value;
};

// The XML attributes of a start tag that Expat accepted, in order, with values as written, or
// nothing when `tag` is not a start tag: `<` Name (S Name S? = S? ("…" | '…'))* S? /?>`.
inline std::optional<std::vector<raw_attribute>> raw_attributes(std::string_view tag) {
    scanner scan(tag);
    auto const name = [&scan] {
        return scan.take_while(
            [](char c) { return !is_xml_space(c) && c != '=' && c != '/' && c != '>'; });
    };
    if (!scan.skip('<')) {
        return std::nullopt;
    }
    name();
    std::vector<raw_attribute> found;
    for (;;) {
        scan.skip_space();
        if (scan.at_end()) {
            return std::nullopt;
        }
        if (scan.next_is('/') || scan.next_is('>')) {
            return found;
        }
        auto const attribute_name = name();
        scan.skip_space();
        if (attribute_name.empty() || !scan.skip('=')) {
            return std::nullopt;
        }
        scan.skip_space();
        auto const value = scan.quoted();
        if (!value) {
            return std::nullopt;
        }
        found.push_back({attribute_name, *value});
    }
}

} // namespace bq::format::xml::detail
