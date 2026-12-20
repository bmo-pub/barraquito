#include "run.hpp"

#include <filesystem>
#include <initializer_list>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

std::filesystem::path program_path(char const* argv0) {
    std::error_code error;
#if defined(_WIN32)
    wchar_t buffer[32768];
    auto const size = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    if (size > 0 && size < std::size(buffer)) {
        return std::filesystem::path(buffer, buffer + size);
    }
#elif defined(__linux__)
    auto const self = std::filesystem::read_symlink("/proc/self/exe", error);
    if (!error) {
        return self;
    }
#endif
    return std::filesystem::absolute(argv0 ? argv0 : "", error);
}

} // namespace

int main(int argc, char** argv) {
    std::vector<std::string> const arguments(argv + (argc > 0 ? 1 : 0), argv + argc);
    std::initializer_list<char const*> const built_in_names{BQ_BENCHMARK_DATA};
    std::vector<std::filesystem::path> const built_in(built_in_names.begin(), built_in_names.end());
    return bq::benchmark::run_benchmark(arguments, program_path(argc > 0 ? argv[0] : nullptr),
                                        built_in, std::cout, std::cerr);
}
