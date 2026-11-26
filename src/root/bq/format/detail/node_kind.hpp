#pragma once

// Part of the public `bq/format/interop.hpp`; a separate header so that the shared Annotation code
// below `interop.hpp` can use it.
namespace bq::interop {

enum class node_kind { scalar, sequence, mapping };

} // namespace bq::interop
