#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct X86;
extern int vita_native_fire_motion_mode;
extern uint32_t vita_native_fire_motion_attempts;
extern uint32_t vita_native_fire_motion_admitted;
extern uint32_t vita_native_fire_motion_groups;
extern uint32_t vita_native_fire_motion_steps;

// Fuses movement and its immediate consumer, 0055024a–00550277.
bool vita_native_fire_motion_consumer(struct X86 *cpu);

#ifdef __cplusplus
}
#endif
