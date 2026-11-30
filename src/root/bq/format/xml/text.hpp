#pragma once

#include <bq/format/xml/detail/emitter.hpp>

#include <string>
#include <string_view>

namespace bq::format::xml {

// Plain text as Interop text: `&`, `<`, `>` and CR become references.
inline std::string escaped(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    detail::put_escaped(text, detail::text_escape, [&result](std::string_view run) {
        result.append(run);
        return true;
    });
    return result;
}

} // namespace bq::format::xml
