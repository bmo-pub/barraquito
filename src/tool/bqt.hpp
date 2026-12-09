#pragma once

#include <iosfwd>
#include <span>
#include <string>

namespace bq::tool {

int run_bqt(std::span<std::string const> arguments, std::istream& in, std::ostream& out,
            std::ostream& err);

} // namespace bq::tool
