#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct {uint16_t x,y;uint32_t timestamp;bool pressed,cancel;} s3_touch_sample_t;
typedef struct {s3_touch_sample_t last;uint32_t last_valid;} s3_touch_state_t;
/* No-data packets do not mean finger-up. Loss of valid reports cancels a
 * gesture instead of generating a click at an old coordinate. */
bool s3_touch_update(s3_touch_state_t *,bool valid,bool pressed,uint16_t x,uint16_t y,uint32_t now,s3_touch_sample_t *event);
bool s3_touch_to_display(uint16_t raw_x,uint16_t raw_y,uint16_t *x,uint16_t *y);
