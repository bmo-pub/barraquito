#include <bq/doc.hpp>
#include <bq/format/json/read.hpp>
#include <bq/format/json/write.hpp>
#include <bq/format/yaml/read.hpp>
#include <bq/format/yaml/write.hpp>
#include <bq/make_tree.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <random>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr int samples = 5;
constexpr double sample_seconds = 0.3;

template <class Run>
double mib_per_second(std::size_t bytes, Run run) {
    using clock = std::chrono::steady_clock;
    if (!run()) {
        return -1;
    }
    std::vector<double> rates;
    for (int sample = 0; sample < samples; ++sample) {
        std::size_t runs = 0;
        auto const start = clock::now();
        double elapsed;
        do {
            run();
            ++runs;
            elapsed = std::chrono::duration<double>(clock::now() - start).count();
        } while (elapsed < sample_seconds);
        rates.push_back(static_cast<double>(bytes * runs) / elapsed / (1024.0 * 1024.0));
    }
    std::ranges::sort(rates);
    return rates[samples / 2];
}

std::string random_bytes(std::size_t size) {
    std::mt19937_64 random(size);
    std::string bytes(size, '\0');
    for (auto& byte : bytes) {
        byte = static_cast<char>(random() & 0xFF);
    }
    return bytes;
}

std::string yaml_text(bq::doc const& doc) {
    std::string out;
    (void)bq::yaml::write(
        doc, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel));
    return out;
}

std::string json_text(bq::doc const& doc) {
    std::string out;
    (void)bq::json::write(
        doc, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel));
    return out;
}

} // namespace

// Reads one large binary Payload: YAML `!!binary |` against JSON `{"$b64": "…"}`. Rates are MiB of
// decoded bytes per second, so that both Formats are compared on the same Document.
int main() {
    std::printf("%-10s %10s %10s  %8s %8s %6s\n", "payload", "yaml bytes", "json bytes", "yaml",
                "json", "ratio");
    std::fflush(stdout);
    for (std::size_t const mib : {1, 8, 32}) {
        auto const size = mib * 1024 * 1024;
        auto const doc = bq::make_doc({{"data", random_bytes(size)}});
        auto const yaml = yaml_text(doc);
        auto const json = json_text(doc);
        if (!yaml.starts_with("data: !!binary |\n") || bq::yaml::read(yaml) != doc ||
            bq::json::read(json) != doc) {
            std::fprintf(stderr, "yaml_bench: %zu MiB does not round-trip\n", mib);
            return 1;
        }
        auto const yaml_rate =
            mib_per_second(size, [&] { return bq::yaml::read(yaml).has_value(); });
        auto const json_rate =
            mib_per_second(size, [&] { return bq::json::read(json).has_value(); });
        std::printf("%7zu MiB %10zu %10zu  %8.0f %8.0f %6.2f\n", mib, yaml.size(), json.size(),
                    yaml_rate, json_rate, yaml_rate / json_rate);
        std::fflush(stdout);
    }
}
