#pragma once

#include "x86.h"

#ifdef __cplusplus
extern "C" {
#endif
enum {
    vita_division_original = 0,
    vita_division_short = 1,
    vita_division_reciprocal = 3,
    vita_division_reciprocal_count = 5461,
};
extern int vita_short_division;
extern uint32_t vita_division_reciprocals[vita_division_reciprocal_count];
#ifdef __cplusplus
}
#endif

// The two patched instructions in 0054be20 are immediately preceded by CDQ.
// Retain the general helper for a debug-modified high word and for #DE.
static inline void vita_divide_cdq(X86 *cpu, uint32_t divisor, uint32_t at)
{
    const int32_t numerator = (int32_t)cpu->r[R_EAX];
    const int32_t denominator = (int32_t)divisor;
    const int mode = __atomic_load_n(&vita_short_division, __ATOMIC_RELAXED);
    if (!mode || cpu->r[R_EDX] != (uint32_t)(numerator >> 31) ||
            !denominator || (denominator == -1 && numerator == INT32_MIN)) {
        idiv32(cpu, divisor, at);
        return;
    }

    // Positive divisors at these sites are bounded by SAR16, signed /6, +1.
    // Keep a runtime bounds check, including for entry overrides or patched guest state.
    const uint32_t index = divisor - 2u;
    if (mode == vita_division_reciprocal && index < vita_division_reciprocal_count) {
        const uint32_t sign = cpu->r[R_EDX];
        const uint32_t magnitude = (cpu->r[R_EAX] ^ sign) - sign;
        // floor(2^32 / d) underestimates the absolute quotient by at most one.
        uint32_t quotient = (uint32_t)(((uint64_t)magnitude * vita_division_reciprocals[index]) >> 32);
        uint32_t remainder = magnitude - quotient * divisor;
        if (remainder >= divisor) {
            ++quotient;
            remainder -= divisor;
        }
        cpu->r[R_EAX] = (quotient ^ sign) - sign;
        cpu->r[R_EDX] = (remainder ^ sign) - sign;
        return;
    }

    const int32_t quotient = numerator / denominator;
    cpu->r[R_EAX] = (uint32_t)quotient;
    cpu->r[R_EDX] = (uint32_t)(numerator - quotient * denominator);
}
