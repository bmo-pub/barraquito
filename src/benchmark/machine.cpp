#include "machine.hpp"

#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/utsname.h>
#include <unistd.h>
#endif

#if defined(__linux__)
#include <sched.h>
#endif

#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif

#if defined(_MSC_VER)
#include <intrin.h>
#elif defined(__x86_64__) || defined(__i386__)
#include <cpuid.h>
#endif

namespace bq::benchmark {

namespace {

std::string trimmed(std::string text) {
    auto const first = text.find_first_not_of(" \t\r\n");
    auto const last = text.find_last_not_of(" \t\r\n");
    return first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
}

// The value after "key:" or "key=" in the first line of a text file that starts with `key`.
std::string file_value(char const* path, std::string const& key) {
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        if (line.starts_with(key)) {
            auto const separator = line.find_first_of(":=", key.size());
            if (separator != std::string::npos) {
                auto value = trimmed(line.substr(separator + 1));
                if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
                    value = value.substr(1, value.size() - 2);
                }
                return value;
            }
        }
    }
    return {};
}

std::string cpu_name() {
#if defined(_MSC_VER) || defined(__x86_64__) || defined(__i386__)
    std::array<std::uint32_t, 12> brand{};
    for (std::uint32_t leaf = 0; leaf < 3; ++leaf) {
#if defined(_MSC_VER)
        int registers[4];
        __cpuid(registers, static_cast<int>(0x80000002 + leaf));
        std::memcpy(&brand[leaf * 4], registers, sizeof(registers));
#else
        __get_cpuid(0x80000002 + leaf, &brand[leaf * 4], &brand[leaf * 4 + 1],
                    &brand[leaf * 4 + 2], &brand[leaf * 4 + 3]);
#endif
    }
    std::string name(reinterpret_cast<char const*>(brand.data()), sizeof(brand));
    name = trimmed(name.c_str());
    if (!name.empty()) {
        return name;
    }
#endif
#if defined(__APPLE__)
    char buffer[256];
    std::size_t size = sizeof(buffer);
    if (sysctlbyname("machdep.cpu.brand_string", buffer, &size, nullptr, 0) == 0) {
        return buffer;
    }
#endif
#if defined(__linux__)
    for (auto const* key : {"model name", "Model", "Hardware"}) {
        if (auto value = file_value("/proc/cpuinfo", key); !value.empty()) {
            return value;
        }
    }
#endif
    return "unknown";
}

double memory_gib() {
#if defined(_WIN32)
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status)) {
        return static_cast<double>(status.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0);
    }
    return 0;
#elif defined(__APPLE__)
    std::uint64_t size = 0;
    std::size_t length = sizeof(size);
    sysctlbyname("hw.memsize", &size, &length, nullptr, 0);
    return static_cast<double>(size) / (1024.0 * 1024.0 * 1024.0);
#else
    return static_cast<double>(sysconf(_SC_PHYS_PAGES)) * static_cast<double>(sysconf(_SC_PAGE_SIZE)) /
           (1024.0 * 1024.0 * 1024.0);
#endif
}

std::string os_name() {
#if defined(_WIN32)
    using rtl_get_version = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW info{};
    info.dwOSVersionInfoSize = sizeof(info);
    if (auto const module = GetModuleHandleW(L"ntdll.dll")) {
        if (auto const function = reinterpret_cast<rtl_get_version>(
                reinterpret_cast<void*>(GetProcAddress(module, "RtlGetVersion")))) {
            function(&info);
        }
    }
    return "Windows " + std::to_string(info.dwMajorVersion) + "." +
           std::to_string(info.dwMinorVersion) + " build " + std::to_string(info.dwBuildNumber);
#else
    utsname names{};
    uname(&names);
    std::string result = std::string(names.sysname) + " " + names.release + " " + names.machine;
#if defined(__linux__)
    if (auto pretty = file_value("/etc/os-release", "PRETTY_NAME"); !pretty.empty()) {
        result += ", " + pretty;
    }
    std::string release = names.release;
    if (release.find("microsoft") != std::string::npos ||
        release.find("Microsoft") != std::string::npos) {
        result += ", WSL";
    }
#endif
    return result;
#endif
}

std::string power_source() {
#if defined(_WIN32)
    SYSTEM_POWER_STATUS status{};
    if (GetSystemPowerStatus(&status)) {
        if (status.ACLineStatus == 1) {
            return "AC";
        }
        if (status.ACLineStatus == 0) {
            return "battery";
        }
    }
    return "unknown";
#elif defined(__linux__)
    for (auto const* name : {"AC", "AC0", "ACAD", "ADP0", "ADP1"}) {
        auto const folder = std::string("/sys/class/power_supply/") + name + "/online";
        std::ifstream in(folder);
        int online = -1;
        if (in >> online) {
            return online ? "AC" : "battery";
        }
    }
    return "unknown";
#else
    return "unknown";
#endif
}

std::string compiler() {
#if defined(__clang__)
    std::string name = "Clang " __clang_version__;
#elif defined(__GNUC__)
    std::string name = "GCC " __VERSION__;
#elif defined(_MSC_VER)
    std::string name = "MSVC " + std::to_string(_MSC_FULL_VER);
#else
    std::string name = "unknown";
#endif
#if defined(_LIBCPP_VERSION)
    name += ", libc++ " + std::to_string(_LIBCPP_VERSION);
#elif defined(__GLIBCXX__)
    name += ", libstdc++ " + std::to_string(__GLIBCXX__);
#elif defined(_MSVC_STL_VERSION)
    name += ", MSVC STL " + std::to_string(_MSVC_STL_VERSION);
#endif
#if defined(NDEBUG)
    name += ", NDEBUG";
#endif
    return trimmed(name);
}

} // namespace

std::vector<std::string> machine_lines() {
    char memory[32];
    std::snprintf(memory, sizeof(memory), "%.1f GiB", memory_gib());
    return {
        "cpu: " + cpu_name(),
        "logical cpus: " + std::to_string(std::thread::hardware_concurrency()),
        std::string("memory: ") + memory,
        "os: " + os_name(),
        "power: " + power_source(),
        "compiler: " + compiler(),
    };
}

std::string host_name() {
    std::string name;
#if defined(_WIN32)
    char buffer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD size = sizeof(buffer);
    if (GetComputerNameA(buffer, &size)) {
        name.assign(buffer, size);
    }
#else
    char buffer[256] = {};
    if (gethostname(buffer, sizeof(buffer) - 1) == 0) {
        name = buffer;
    }
#endif
    if (name.empty()) {
        return "unknown";
    }
    for (auto& c : name) {
        auto const u = static_cast<unsigned char>(c);
        if (!std::isalnum(u) && c != '-' && c != '_' && c != '.') {
            c = '_';
        }
    }
    return name;
}

bool pin_to_cpu(int cpu) {
#if defined(_WIN32)
    return cpu < 64 && SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR{1} << cpu) != 0;
#elif defined(__linux__)
    if (cpu >= CPU_SETSIZE) {
        return false;
    }
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    return sched_setaffinity(0, sizeof(set), &set) == 0;
#else
    (void)cpu;
    return false;
#endif
}

} // namespace bq::benchmark
