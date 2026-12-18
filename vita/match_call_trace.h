#pragma once

#include <stdint.h>

#define VITA_MATCH_FRAME_SITES 63
#define VITA_MATCH_CALL_SITES 121
#define VITA_SIMULATION_FIRST_SITE 413
#define VITA_SIMULATION_SITE_COUNT 110

#ifdef __cplusplus
extern "C" {
#endif

extern int vita_match_call_trace;
extern int vita_ai_indirect_trace;
extern int vita_ai_drop_trace;
extern int vita_focus_object_calls;
uint64_t vita_object_call_begin(unsigned slot, uint32_t *generation);
void vita_object_call_end(unsigned slot, uint32_t generation, uint64_t started, uint32_t target, int returned);
extern int vita_simulation_call_trace;
struct X86;
void vita_object_tail_target(const struct X86 *cpu, uint32_t target);
void vita_trace_message_tail(struct X86 *cpu, uint32_t target);
void vita_trace_message_call(struct X86 *cpu, uint32_t target);
void vita_trace_ai_dispatch(struct X86 *cpu, uint32_t target, unsigned slot);
uint64_t vita_match_call_begin(void);
uint64_t vita_simulation_call_begin(void);
void vita_match_call_end(unsigned slot, uint32_t guest_pc, uint64_t start);
void vita_match_indirect_call_end(unsigned slot, uint32_t guest_pc, uint64_t start, uint32_t target);

#ifdef __cplusplus
}
#endif
