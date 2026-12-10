#include <bq/doc.hpp>
#include <bq/format/xml.hpp>
#include <bq/make_tree.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <iterator>
#include <random>
#include <ranges>
#include <string>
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

// Many small records: short element names and short text, so the cost is in the markup.
bq::doc records(std::size_t count) {
    std::mt19937_64 random(count);
    bq::doc doc;
    auto& list = doc.children().emplace_back("records").second;
    for (std::size_t i = 0; i < count; ++i) {
        auto const id = std::to_string(i);
        auto const score = std::to_string(random() % 100000);
        list.children().emplace_back(
            "record", bq::make_doc({{"id", id},
                                    {"name", "item " + id},
                                    {"score", score},
                                    {"tags", bq::make_doc({{"tag", "a"}, {"tag", "b"}})}}));
    }
    return doc;
}

std::string xml_text(bq::doc const& doc) {
    std::string out;
    (void)bq::xml.write(doc,
                        std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel));
    return out;
}

} // namespace

// Reads XML text as Native and as Interop. Rates are MiB of XML text per second.
int main() {
    std::printf("%-16s %10s  %8s %8s\n", "input", "xml bytes", "native", "interop");
    std::fflush(stdout);
    struct input {
        char const* name;
        bq::doc doc;
    };
    std::vector<input> inputs;
    inputs.push_back({"records 20k", records(20000)});
    inputs.push_back({"base64 8 MiB", bq::make_doc({{"data", random_bytes(8 * 1024 * 1024)}})});
    for (auto const& [name, doc] : inputs) {
        auto const xml = xml_text(doc);
        if (bq::xml.read(xml) != doc) {
            std::fprintf(stderr, "xml_bench: %s does not round-trip\n", name);
            return 1;
        }
        auto const native_rate =
            mib_per_second(xml.size(), [&] { return bq::xml.read(xml).has_value(); });
        auto const interop_rate = mib_per_second(
            xml.size(), [&] { return bq::xml.read(xml, bq::profile::interop).has_value(); });
        std::printf("%-16s %10zu  %8.0f %8.0f\n", name, xml.size(), native_rate, interop_rate);
        std::fflush(stdout);
    }
}
