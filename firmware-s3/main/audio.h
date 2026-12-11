#pragma once
#include "esp_err.h"
#include "state.h"
esp_err_t s3_audio_init(s3_emit_fn emit,void *context);
bool s3_audio_ready(void);
bool s3_audio_active(void);
bool s3_audio_route(const char *line,size_t length,s3_emit_fn emit,void *context,bool wired);
void s3_audio_set_preferred(s3_emit_fn emit,void *context);
void s3_audio_request_toggle(void);
void s3_audio_request_key(bool down);
void s3_audio_tone(int hz,int milliseconds,int volume);
