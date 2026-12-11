#pragma once
#include "esp_err.h"
#include "lvgl.h"
#include "driver/i2c_master.h"
esp_err_t s3_board_init(void);
bool s3_key_down(void);
i2c_master_bus_handle_t s3_board_i2c(void);
typedef struct {uint32_t polls,valid,errors,no_data,downs,ups,cancels,overruns,max_queued,max_delay_ms,last_x,last_y,raw_x,raw_y,task_stack_free;} s3_touch_metrics_t;
void s3_board_touch_metrics(s3_touch_metrics_t *out);
typedef struct {
    uint32_t frames,flushes,errors,pixels,total_frame_us,max_frame_us,elapsed_us,completed_tiles,last_error;
    uint32_t frame_bins[64]; /* 4ms upper-bound bins, last is overflow. */
    uint32_t internal_free,internal_min,largest_dma,buffer_lines,refresh_ms;
    uint32_t total_flush_us;
    bool measuring;
} s3_display_metrics_t;
void s3_board_display_metrics(s3_display_metrics_t *out);
void s3_board_display_measure(bool start);
