#pragma once

// Decaying loops and envelopes end in denormal numbers, which many CPUs handle ten to a hundred times slower than
// ordinary ones. Not every host switches them off, so the engine does it for the length of each render call.
#if defined(__SSE2__) || defined(_M_X64)
#include <xmmintrin.h>
#define GASPIPE_FLUSHES_DENORMALS 1
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
#include <cstdint>
#define GASPIPE_FLUSHES_DENORMALS 1
#else
#define GASPIPE_FLUSHES_DENORMALS 0
#endif

namespace downspout::gaspipe {

class NoDenormals {
public:
#if defined(__SSE2__) || defined(_M_X64)
    NoDenormals() noexcept : saved_(_mm_getcsr()) { _mm_setcsr(saved_ | 0x8040u); }   // flush to zero, denormals are zero
    ~NoDenormals() { _mm_setcsr(saved_); }
private:
    unsigned int saved_;
#elif GASPIPE_FLUSHES_DENORMALS
    NoDenormals() noexcept
    {
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(saved_));
        const std::uint64_t flushing = saved_ | (std::uint64_t {1} << 24);
        __asm__ __volatile__("msr fpcr, %0" : : "r"(flushing));
    }
    ~NoDenormals() { __asm__ __volatile__("msr fpcr, %0" : : "r"(saved_)); }
private:
    std::uint64_t saved_ = 0;
#else
    NoDenormals() noexcept {}
    ~NoDenormals() {}
#endif
public:
    NoDenormals(const NoDenormals&) = delete;
    NoDenormals& operator=(const NoDenormals&) = delete;
};

}  // namespace downspout::gaspipe
