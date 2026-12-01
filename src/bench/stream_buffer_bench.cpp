#include <bq/format/detail/stream_buffer.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <ios>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

// ADR 0050: `std::filebuf::sgetn` into the thread's stream buffer against a direct
// `read`/`ReadFile` into the same buffer. Keep `sgetn` if it costs less than 10%.
namespace {

using bq::format::detail::stream_buffer;
using bq::format::detail::stream_buffer_lease;
using bq::format::detail::stream_piece_bytes;

constexpr int samples = 7;
constexpr double sample_seconds = 0.3;

template <class Run>
double mib_per_second(std::size_t bytes, Run run) {
    using clock = std::chrono::steady_clock;
    std::vector<double> rates;
    for (int sample = 0; sample < samples; ++sample) {
        std::size_t runs = 0;
        auto const start = clock::now();
        double elapsed;
        do {
            if (run() != bytes) {
                return -1;
            }
            ++runs;
            elapsed = std::chrono::duration<double>(clock::now() - start).count();
        } while (elapsed < sample_seconds);
        rates.push_back(static_cast<double>(bytes * runs) / elapsed / (1024.0 * 1024.0));
    }
    std::ranges::sort(rates);
    return rates[samples / 2];
}

std::size_t read_with_sgetn(std::filesystem::path const& path, stream_buffer& buffer,
                            bool unbuffered = false) {
    std::filebuf file;
    if (unbuffered) {
        file.pubsetbuf(nullptr, 0);
    }
    file.open(path, std::ios_base::in | std::ios_base::binary);
    buffer.clear();
    buffer.read_to_end(file);
    return buffer.size();
}

std::size_t read_direct(std::filesystem::path const& path, stream_buffer& buffer) {
    std::size_t size = 0;
#ifdef _WIN32
    HANDLE const file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return 0;
    }
    DWORD got = 0;
    while (ReadFile(file, buffer.data() + size, static_cast<DWORD>(stream_piece_bytes), &got,
                    nullptr) &&
           got != 0) {
        size += got;
    }
    CloseHandle(file);
#else
    int const file = ::open(path.c_str(), O_RDONLY);
    if (file < 0) {
        return 0;
    }
    for (;;) {
        auto const got = ::read(file, buffer.data() + size, stream_piece_bytes);
        if (got <= 0) {
            break;
        }
        size += static_cast<std::size_t>(got);
    }
    ::close(file);
#endif
    return size;
}

} // namespace

int main() {
    auto const folder = std::filesystem::temp_directory_path() / "bq_stream_buffer_bench";
    std::filesystem::create_directories(folder);
    std::printf("%-10s %14s %14s %10s %18s %14s\n", "size", "sgetn MiB/s", "direct MiB/s",
                "sgetn cost", "unbuffered MiB/s", "unbuf. cost");
    double worst = 0;
    double worst_unbuffered = 0;
    for (std::size_t const kib : {4, 64, 256, 1023, 16384}) {
        std::size_t const bytes = kib * 1024;
        auto const path = folder / ("input_" + std::to_string(kib) + ".bin");
        {
            std::string content(bytes, '\0');
            for (std::size_t i = 0; i < bytes; ++i) {
                content[i] = static_cast<char>('a' + i % 26);
            }
            std::ofstream(path, std::ios_base::binary)
                .write(content.data(), static_cast<std::streamsize>(bytes));
        }
        stream_buffer_lease lease;
        lease.buffer().reserve(bytes + stream_piece_bytes);
        double const with_sgetn =
            mib_per_second(bytes, [&] { return read_with_sgetn(path, lease.buffer()); });
        double const direct =
            mib_per_second(bytes, [&] { return read_direct(path, lease.buffer()); });
        double const unbuffered =
            mib_per_second(bytes, [&] { return read_with_sgetn(path, lease.buffer(), true); });
        double const cost = (direct / with_sgetn - 1) * 100;
        double const unbuffered_cost = (direct / unbuffered - 1) * 100;
        worst = std::max(worst, cost);
        worst_unbuffered = std::max(worst_unbuffered, unbuffered_cost);
        std::printf("%7zu KiB %14.0f %14.0f %9.1f%% %18.0f %13.1f%%\n", kib, with_sgetn, direct,
                    cost, unbuffered, unbuffered_cost);
    }
    std::filesystem::remove_all(folder);
    std::printf("worst sgetn cost: %.1f%% (buffered filebuf), %.1f%% (unbuffered filebuf)\n", worst,
                worst_unbuffered);
    std::printf("%s\n", std::min(worst, worst_unbuffered) < 10 ? "below 10%: keep sgetn"
                                                               : "10% or more: review the read");
    return 0;
}
