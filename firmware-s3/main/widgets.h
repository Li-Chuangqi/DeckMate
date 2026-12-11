#pragma once
#include "state.h"
#include "lvgl.h"
bool s3_widgets_init(void);
bool s3_widgets_route(const char *,size_t,s3_emit_fn,void *);
void s3_widgets_tick(uint64_t now);
void s3_widgets_close(void);
bool s3_widgets_running(void);
unsigned s3_widgets_count(void);
const char *s3_widgets_title(unsigned index);
const char *s3_widgets_error(void);
void s3_widgets_launch(unsigned index);
void s3_widgets_key(unsigned key);
