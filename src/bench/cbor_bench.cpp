#include <bq/doc.hpp>
#include <bq/format/cbor.hpp>
#include <bq/format/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <ranges>
#include <sstream>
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

std::vector<std::byte> written_by_inserter(bq::doc const& doc) {
    std::vector<std::byte> out;
    (void)bq::cbor.write(doc,
                         std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel));
    return out;
}

template <class Element>
bool written_to(bq::doc const& doc, std::vector<Element>& out) {
    return bq::cbor.write(doc, out).has_value();
}

std::optional<std::string> load(std::string const& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

std::optional<std::vector<std::string>> default_paths() {
#ifdef BQ_CORPUS_JSON_BENCH_DATA
    std::vector<std::string> paths;
    for (auto const& entry : std::filesystem::directory_iterator(BQ_CORPUS_JSON_BENCH_DATA)) {
        if (entry.path().extension() == ".json") {
            paths.push_back(entry.path().string());
        }
    }
    std::ranges::sort(paths);
    return paths;
#else
    std::fprintf(stderr, "cbor_bench: no input files: pass paths, or get dep/json and rebuild "
                         "(see dep/README.md)\n");
    return std::nullopt;
#endif
}

} // namespace

int main(int argc, char** argv) {
    std::vector<std::string> paths(argv + 1, argv + argc);
    if (paths.empty()) {
        auto found = default_paths();
        if (!found) {
            return 2;
        }
        paths = std::move(*found);
    }

    std::printf("%-22s %9s %10s %10s %10s %7s %7s\n", "file", "bytes", "inserter", "byte", "uint8",
                "u8/byte", "u8/ins");
    std::fflush(stdout);
    for (auto const& path : paths) {
        auto const loaded = load(path);
        if (!loaded) {
            std::fprintf(stderr, "cbor_bench: cannot read %s\n", path.c_str());
            return 1;
        }
        auto const doc = bq::json.read(*loaded);
        if (!doc) {
            std::fprintf(stderr, "cbor_bench: cannot read %s as JSON\n", path.c_str());
            return 1;
        }
        std::string const name = std::filesystem::path(path).filename().string();
        auto const size = written_by_inserter(*doc).size();
        std::vector<std::byte> byte_out(size);
        std::vector<std::uint8_t> uint8_out(size);

        double const inserter =
            mib_per_second(size, [&] { return !written_by_inserter(*doc).empty(); });
        double const byte = mib_per_second(size, [&] { return written_to(*doc, byte_out); });
        double const uint8 = mib_per_second(size, [&] { return written_to(*doc, uint8_out); });
        std::printf("%-22.*s %9zu %10.0f %10.0f %10.0f %7.2f %7.2f\n",
                    static_cast<int>(name.size()), name.data(), size, inserter, byte, uint8,
                    uint8 / byte, uint8 / inserter);
        std::fflush(stdout);
    }
}
