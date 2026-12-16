#pragma once

#include <string>
#include <vector>

namespace bq::benchmark {

// Description lines of this machine and build for the result header, without the "# ".
std::vector<std::string> machine_lines();

// The host name, with characters other than letters, digits, '-', '_' and '.' as '_'.
std::string host_name();

// Pins the calling thread to `cpu`; false when that fails or the system has no way to do it.
bool pin_to_cpu(int cpu);

} // namespace bq::benchmark
