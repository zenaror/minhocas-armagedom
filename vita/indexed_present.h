#pragma once

#ifdef __cplusplus
extern "C" {
#endif

struct X86;
void vita_p8_capture(struct X86 *cpu);
void vita_p8_begin_unlock_call(struct X86 *cpu, unsigned target);
void vita_p8_end_unlock_call(void);

#ifdef __cplusplus
}
void vita_configure_indexed_present();
bool vita_normal_indexed_present();
void vita_p8_handoff();
bool vita_p8_begin_present(const X86 *cpu, unsigned target, unsigned pitch);
void vita_p8_end_present();
void vita_p8_audit_read(unsigned target, unsigned reason);
void vita_p8_audit_lock(const X86 *cpu, unsigned target, unsigned flags, bool full);

#endif
