#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct X86;
extern int vita_ai_direct_collision;
void vita_ai_collision_dispatch(struct X86 *cpu, uint32_t target);

#ifdef __cplusplus
}
#endif

#ifdef VITA_AI_COLLISION_TRANSLATION
#include "funcs.h"

// The virtual target is still loaded by the guest at each call site. Use the
// generated direct dispatch only after identifying the original rectangle test.
static inline void vita_ai_collision_site(X86 *c, uint32_t target)
{
    if (vita_ai_direct_collision && target == 0x004f9020u && !recomp_frame_watch) {
        CALL_FN(004f9020);
    } else if (target - GUEST_SHIM_BASE < GUEST_SHIM_END - GUEST_SHIM_BASE && !recomp_frame_watch) {
        recomp_shim_call(c, target);
    } else {
        recomp_call(c, target);
    }
}

void vita_ai_collision_dispatch(X86 *c, uint32_t target)
{
    vita_ai_collision_site(c, target);
}
#endif
