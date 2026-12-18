#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_draw_site_trace;
extern int vita_draw_ledger;
uint64_t vita_draw_site_begin(void);
uint64_t vita_draw_ledger_begin(void);
void vita_draw_ledger_end(unsigned slot, uint32_t pc, uint64_t start, uint32_t target);
extern int vita_event_routes;
uint64_t vita_event_callback_begin(void);
void vita_event_callback_end(uint64_t start, uint32_t target);
#ifdef __cplusplus
}
#endif
