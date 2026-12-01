#pragma once

#include <cstddef>
#include <stdexcept>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <pthread.h>
#endif

namespace bq::test {

inline constexpr std::size_t small_stack_bytes = std::size_t{1} << 20;

// `std::thread` cannot set a stack size. `work` must not throw.
template <class Work>
void run_with_stack(std::size_t stack_bytes, Work& work) {
#if defined(_WIN32)
    struct start {
        static DWORD WINAPI run(LPVOID context) {
            (*static_cast<Work*>(context))();
            return 0;
        }
    };
    HANDLE const thread = CreateThread(nullptr, stack_bytes, &start::run, &work,
                                       STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (thread == nullptr) {
        throw std::runtime_error("CreateThread failed");
    }
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
#else
    struct start {
        static void* run(void* context) {
            (*static_cast<Work*>(context))();
            return nullptr;
        }
    };
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, stack_bytes);
    pthread_t thread;
    int const created = pthread_create(&thread, &attributes, &start::run, &work);
    pthread_attr_destroy(&attributes);
    if (created != 0) {
        throw std::runtime_error("pthread_create failed");
    }
    pthread_join(thread, nullptr);
#endif
}

} // namespace bq::test
