#pragma once

#ifdef __cplusplus
extern "C" {
#endif

struct X86;
void vita_p8_capture(struct X86 *cpu);
void vita_p8_begin_unlock_call(struct X86 *cpu, unsigned target);
void vita_p8_end_unlock_call(void);
void vita_async_palette_wait(void);

#ifdef __cplusplus
}
#include <cstdint>
#include <cstdio>
void vita_configure_indexed_present();
bool vita_normal_indexed_present();
void vita_p8_handoff();
bool vita_p8_begin_present(const X86 *cpu, unsigned target, unsigned pitch);
void vita_p8_end_present();
void vita_p8_audit_read(unsigned target, unsigned reason);
void vita_p8_audit_lock(const X86 *cpu, unsigned target, unsigned flags, bool full);
bool vita_async_palette_configure(int mode);
void vita_async_palette_report(FILE *log);
void vita_p8_async_hook(X86 *cpu, uint32_t index);

#endif
