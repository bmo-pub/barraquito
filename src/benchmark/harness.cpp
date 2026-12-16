#include "harness.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <optional>
#include <ostream>
#include <stdexcept>

namespace bq::benchmark {

namespace {

using clock = std::chrono::steady_clock;

double seconds_since(clock::time_point start) {
    return std::chrono::duration<double>(clock::now() - start).count();
}

double median(std::vector<double> values) {
    std::ranges::sort(values);
    auto const middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2;
}

bool run_once(row const& r) {
    try {
        return r.run();
    } catch (...) {
        return false;
    }
}

// Calls the row until at least `seconds` have passed: seconds per call, or nothing on failure.
std::optional<double> sample(row const& r, double seconds) {
    std::size_t calls = 0;
    auto const start = clock::now();
    double elapsed;
    do {
        if (!run_once(r)) {
            return std::nullopt;
        }
        ++calls;
        elapsed = seconds_since(start);
    } while (elapsed < seconds);
    return elapsed / static_cast<double>(calls);
}

constexpr std::string_view row_format = "{:<32} {:<5} {:<26} {:>12} {:>14} {:>7} {:>9} {:>10}\n";

} // namespace

void do_not_optimize(void const* pointer) {
#if defined(_MSC_VER) && !defined(__clang__)
    static void const* volatile sink;
    sink = pointer;
    _ReadWriteBarrier();
#else
    asm volatile("" : : "r"(pointer) : "memory");
#endif
}

void make_reference(group& g, std::string_view name) {
    auto const found = std::ranges::find(g.rows, name, &row::name);
    if (found != g.rows.end()) {
        std::rotate(g.rows.begin(), found, found + 1);
    }
}

void print_columns(std::ostream& out) {
    out << std::format(row_format, "input", "op", "row", "bytes", "ns", "spread", "rel_time",
                       "MiB/s")
        << std::flush;
}

void measure(group const& g, sampling const& timing, std::ostream& out) {
    auto const count = g.rows.size();
    std::vector<bool> failed(count, false);
    for (std::size_t i = 0; i < count; ++i) {
        failed[i] = !sample(g.rows[i], timing.warmup_seconds);
    }
    std::vector<std::vector<double>> times(count);
    for (int round = 0; round < timing.rounds; ++round) {
        for (std::size_t step = 0; step < count; ++step) {
            auto const i = round % 2 ? count - 1 - step : step;
            if (failed[i]) {
                continue;
            }
            if (auto const seconds = sample(g.rows[i], timing.min_seconds)) {
                times[i].push_back(*seconds);
            } else {
                failed[i] = true;
            }
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        auto const& name = g.rows[i].name;
        if (failed[i] || times[i].empty()) {
            out << std::format(row_format, g.input, g.op, name, g.bytes, "failed", "-", "-", "-");
            continue;
        }
        auto const typical = median(times[i]);
        auto const [low, high] = std::ranges::minmax(times[i]);
        std::vector<double> relative;
        if (!failed[0]) {
            for (std::size_t round = 0; round < times[i].size() && round < times[0].size();
                 ++round) {
                relative.push_back(times[i][round] / times[0][round]);
            }
        }
        out << std::format(row_format, g.input, g.op, name, g.bytes,
                           std::format("{:.0f}", typical * 1e9),
                           std::format("{:.1f}%", 100 * (high - low) / typical),
                           relative.empty() ? std::string("-")
                                            : std::format("{:.3f}", median(relative)),
                           std::format("{:.1f}", static_cast<double>(g.bytes) / typical /
                                                     (1024.0 * 1024.0)));
    }
    out << std::flush;
}

bytes read_file(std::filesystem::path const& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot read " + file.string());
    }
    in.seekg(0, std::ios::end);
    bytes content(static_cast<std::size_t>(in.tellg()));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(content.data()), static_cast<std::streamsize>(content.size()));
    if (!in) {
        throw std::runtime_error("cannot read " + file.string());
    }
    return content;
}

} // namespace bq::benchmark
