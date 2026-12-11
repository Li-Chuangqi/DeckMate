#pragma once
#include "state.h"
#include "lvgl.h"
void s3_dashboard_init(lv_event_cb_t voice,lv_event_cb_t navigate);
void s3_dashboard_show(unsigned page);
void s3_dashboard_tick(const s3_state_t *state,uint64_t now,bool voice_active,unsigned voice_pending);
void s3_dashboard_benchmark_start(unsigned duration_ms);
bool s3_dashboard_benchmark_active(void);
