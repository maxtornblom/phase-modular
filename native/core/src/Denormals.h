// Flush-to-zero / denormals-are-zero for the scope of a render call (the host may also do this).
#pragma once

#if defined(__SSE__) || defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#define PHASE_FTZ_SSE 1
#endif

namespace phase
{
class DenormalGuard
{
public:
    DenormalGuard() noexcept
    {
#if defined(PHASE_FTZ_SSE)
        saved = _mm_getcsr();
        _mm_setcsr(saved | 0x8040u); // FTZ | DAZ
#elif defined(__aarch64__)
        unsigned long fpcr;
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(fpcr));
        saved = fpcr;
        __asm__ __volatile__("msr fpcr, %0" : : "r"(fpcr | (1ul << 24)));
#endif
    }
    ~DenormalGuard()
    {
#if defined(PHASE_FTZ_SSE)
        _mm_setcsr(saved);
#elif defined(__aarch64__)
        __asm__ __volatile__("msr fpcr, %0" : : "r"(saved));
#endif
    }
    DenormalGuard(const DenormalGuard&) = delete;
    DenormalGuard& operator=(const DenormalGuard&) = delete;

private:
#if defined(PHASE_FTZ_SSE)
    unsigned int saved = 0;
#else
    unsigned long saved = 0;
#endif
};
} // namespace phase
