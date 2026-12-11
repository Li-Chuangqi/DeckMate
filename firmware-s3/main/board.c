/* Board wiring follows Waveshare BSP 2.0.1. Render in PSRAM and stage bounded
 * chunks in internal DMA memory: direct PSRAM DMA underflows under live audio. */
#include "board.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_co5300.h"
#include "esp_lcd_touch_cst9217.h"
#include "esp_timer.h"
#include "touch_state.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include <stdatomic.h>
#include <string.h>

static esp_lcd_panel_handle_t panel;
static esp_lcd_touch_handle_t touch;
static lv_display_t *display;
static i2c_master_bus_handle_t board_bus;
static QueueHandle_t touch_events;
static TaskHandle_t touch_task_handle;
static atomic_uint touch_polls,touch_valid,touch_errors,touch_no_data,touch_downs,touch_ups,touch_cancels,touch_overruns,touch_max_queued,touch_max_delay,touch_last_x,touch_last_y;
static atomic_uint touch_raw_x,touch_raw_y;
static portMUX_TYPE display_metrics_lock=portMUX_INITIALIZER_UNLOCKED;
static s3_display_metrics_t display_metrics;
static uint32_t measure_started,refresh_started,pending_started;
static bool pending_last;
#ifndef S3_SCROLL_OPTIMIZED
#define S3_SCROLL_OPTIMIZED 1
#endif
#ifndef S3_DRAW_LINES
#define S3_DRAW_LINES 48
#endif
#if S3_SCROLL_OPTIMIZED
static SemaphoreHandle_t flush_semaphore;
static uint8_t *dma_stage;
#define S3_DMA_LINES 24
#endif
void s3_board_display_measure(bool start){
    uint32_t now=(uint32_t)esp_timer_get_time();
    portENTER_CRITICAL(&display_metrics_lock);
    if(start){memset(&display_metrics,0,sizeof(display_metrics));measure_started=now;}
    else if(display_metrics.measuring)display_metrics.elapsed_us=now-measure_started;
    display_metrics.measuring=start;
    portEXIT_CRITICAL(&display_metrics_lock);
}
void s3_board_display_metrics(s3_display_metrics_t *out){
    portENTER_CRITICAL(&display_metrics_lock);
    *out=display_metrics;
    if(out->measuring)out->elapsed_us=(uint32_t)esp_timer_get_time()-measure_started;
    portEXIT_CRITICAL(&display_metrics_lock);
    out->internal_free=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    out->internal_min=heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    out->largest_dma=heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA);
    out->buffer_lines=S3_DRAW_LINES;out->refresh_ms=S3_SCROLL_OPTIMIZED?16:20;
}
static void refresh_begin(lv_event_t *event){(void)event;refresh_started=(uint32_t)esp_timer_get_time();}
i2c_master_bus_handle_t s3_board_i2c(void) { return board_bus; }
static const char *TAG="hachi-s3-board";
static const co5300_lcd_init_cmd_t init_cmds[] = {
    {0x11,(uint8_t[]){0},0,600},
    {0xfe,(uint8_t[]){0x20},1,0}, {0x19,(uint8_t[]){0x10},1,0},
    {0x1c,(uint8_t[]){0xa0},1,0}, {0xfe,(uint8_t[]){0},1,0},
    {0xc4,(uint8_t[]){0x80},1,0}, {0x3a,(uint8_t[]){0x55},1,0},
    {0x35,(uint8_t[]){0},1,0}, {0x53,(uint8_t[]){0x20},1,0},
    {0x51,(uint8_t[]){0xa0},1,0}, {0x63,(uint8_t[]){0xff},1,0},
    {0x2a,(uint8_t[]){0,0,1,0xdf},4,0}, {0x2b,(uint8_t[]){0,0,1,0xdf},4,0},
    {0x36,(uint8_t[]){0xa0},1,0}, {0x29,(uint8_t[]){0},0,600},
};
static bool flush_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *e, void *ctx) {
    (void)io; (void)e;
    uint32_t elapsed=(uint32_t)esp_timer_get_time()-pending_started;
    portENTER_CRITICAL_ISR(&display_metrics_lock);
    if(display_metrics.measuring)++display_metrics.completed_tiles;
    if(pending_last&&display_metrics.measuring){
        ++display_metrics.frames;display_metrics.total_frame_us+=elapsed;
        if(elapsed>display_metrics.max_frame_us)display_metrics.max_frame_us=elapsed;
        unsigned bin=(elapsed+3999)/4000;if(bin) --bin;
        ++display_metrics.frame_bins[bin<64?bin:63];
    }
    portEXIT_CRITICAL_ISR(&display_metrics_lock);
#if S3_SCROLL_OPTIMIZED
    (void)ctx;BaseType_t wake=pdFALSE;xSemaphoreGiveFromISR(flush_semaphore,&wake);
    /* This IDF LCD SPI callback does not forward its return value to the
     * driver. Request a switch here so a tile never waits for the next tick. */
    if(wake==pdTRUE)portYIELD_FROM_ISR();
    return wake==pdTRUE;
#else
    lv_display_flush_ready(ctx);
    return false;
#endif
}
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *pixels) {
    uint32_t started=(uint32_t)esp_timer_get_time();
    size_t count=(a->x2-a->x1+1)*(a->y2-a->y1+1);
    portENTER_CRITICAL(&display_metrics_lock);
    if(display_metrics.measuring){++display_metrics.flushes;display_metrics.pixels+=count;}
    portEXIT_CRITICAL(&display_metrics_lock);
    lv_draw_sw_rgb565_swap(pixels,count);
#if S3_SCROLL_OPTIMIZED
    size_t row_bytes=(a->x2-a->x1+1)*2;
    unsigned rows_max=((480*S3_DMA_LINES*2)/row_bytes)&~1U;
    bool last=lv_display_flush_is_last(d);
    for(int y=a->y1;y<=a->y2;){
        unsigned rows=a->y2-y+1;if(rows>rows_max)rows=rows_max;
        memcpy(dma_stage,pixels+(y-a->y1)*row_bytes,rows*row_bytes);
        pending_last=last&&y+(int)rows>a->y2;pending_started=refresh_started;
        esp_err_t result=esp_lcd_panel_draw_bitmap(panel,a->x1,y,a->x2+1,y+rows,dma_stage);
        if(result==ESP_OK&&xSemaphoreTake(flush_semaphore,pdMS_TO_TICKS(500))!=pdTRUE)result=ESP_ERR_TIMEOUT;
        if(result!=ESP_OK){
            portENTER_CRITICAL(&display_metrics_lock);++display_metrics.errors;display_metrics.last_error=result;portEXIT_CRITICAL(&display_metrics_lock);break;
        }
        y+=rows;
    }
    lv_display_flush_ready(d);
#else
    pending_last=lv_display_flush_is_last(d);pending_started=refresh_started;
    esp_err_t result=esp_lcd_panel_draw_bitmap(panel,a->x1,a->y1,a->x2+1,a->y2+1,pixels);
    if (result!=ESP_OK){
        portENTER_CRITICAL(&display_metrics_lock);++display_metrics.errors;display_metrics.last_error=result;portEXIT_CRITICAL(&display_metrics_lock);
        lv_display_flush_ready(d);
    }
#endif
    portENTER_CRITICAL(&display_metrics_lock);
    if(display_metrics.measuring)display_metrics.total_flush_us+=(uint32_t)esp_timer_get_time()-started;
    portEXIT_CRITICAL(&display_metrics_lock);
}
static void round_area(lv_event_t *e) {
    lv_area_t *a=lv_event_get_param(e);
    a->x1 &= ~1; a->y1 &= ~1; a->x2 |= 1; a->y2 |= 1;
}
static void touch_read(lv_indev_t *indev, lv_indev_data_t *data) {
    static s3_touch_sample_t current;
    s3_touch_sample_t event;uint32_t now=esp_timer_get_time()/1000;
    data->timestamp=now;
    if(xQueueReceive(touch_events,&event,0)==pdTRUE) {
        current=event;data->timestamp=event.timestamp;
        uint32_t delay=now-event.timestamp;
        if(delay>atomic_load(&touch_max_delay))atomic_store(&touch_max_delay,delay);
        if(event.cancel)lv_indev_reset(indev,NULL);
    }
    data->point.x=current.x;data->point.y=current.y;
    data->state=current.pressed?LV_INDEV_STATE_PRESSED:LV_INDEV_STATE_RELEASED;
    data->continue_reading=uxQueueMessagesWaiting(touch_events)>0;
}
static void touch_sampler(void *unused) {
    (void)unused;s3_touch_state_t state={0};TickType_t wake=xTaskGetTickCount();
    for(;;) {
        esp_lcd_touch_point_data_t point={0};uint8_t points=0;
        esp_err_t result=esp_lcd_touch_read_data(touch);atomic_fetch_add(&touch_polls,1);
        bool valid=result==ESP_OK;
        if(valid){valid=esp_lcd_touch_get_data(touch,&point,&points,1)==ESP_OK;atomic_fetch_add(&touch_valid,1);}
        else if(result==ESP_ERR_INVALID_RESPONSE)atomic_fetch_add(&touch_no_data,1);
        else atomic_fetch_add(&touch_errors,1);
        if(valid&&points) {
            atomic_store(&touch_raw_x,point.x);atomic_store(&touch_raw_y,point.y);
            valid=s3_touch_to_display(point.x,point.y,&point.x,&point.y);
        }
        s3_touch_sample_t event;uint32_t now=esp_timer_get_time()/1000;bool was_pressed=state.last.pressed;
        if(s3_touch_update(&state,valid,points>0,point.x,point.y,now,&event)) {
            atomic_store(&touch_last_x,event.x);atomic_store(&touch_last_y,event.y);
            if(event.cancel)atomic_fetch_add(&touch_cancels,1);
            else if(!event.pressed)atomic_fetch_add(&touch_ups,1);
            else if(!was_pressed)atomic_fetch_add(&touch_downs,1);
            if(xQueueSend(touch_events,&event,0)!=pdTRUE) {
                atomic_fetch_add(&touch_overruns,1);xQueueReset(touch_events);
                s3_touch_sample_t cancel=event;cancel.pressed=false;cancel.cancel=true;
                xQueueSend(touch_events,&cancel,0);
                if(event.pressed)xQueueSend(touch_events,&event,0);
            }
            unsigned queued=uxQueueMessagesWaiting(touch_events);
            if(queued>atomic_load(&touch_max_queued))atomic_store(&touch_max_queued,queued);
        }
        vTaskDelayUntil(&wake,pdMS_TO_TICKS(10)>0?pdMS_TO_TICKS(10):1);
    }
}
void s3_board_touch_metrics(s3_touch_metrics_t *out) {
    *out=(s3_touch_metrics_t){.polls=atomic_load(&touch_polls),.valid=atomic_load(&touch_valid),.errors=atomic_load(&touch_errors),.no_data=atomic_load(&touch_no_data),.downs=atomic_load(&touch_downs),.ups=atomic_load(&touch_ups),.cancels=atomic_load(&touch_cancels),.overruns=atomic_load(&touch_overruns),.max_queued=atomic_load(&touch_max_queued),.max_delay_ms=atomic_load(&touch_max_delay),.last_x=atomic_load(&touch_last_x),.last_y=atomic_load(&touch_last_y),.raw_x=atomic_load(&touch_raw_x),.raw_y=atomic_load(&touch_raw_y),.task_stack_free=touch_task_handle?uxTaskGetStackHighWaterMark(touch_task_handle):0};
}
static uint32_t tick(void) { return (uint32_t)(esp_timer_get_time()/1000); }
bool s3_key_down(void) { return gpio_get_level(GPIO_NUM_18)==0; }
esp_err_t s3_board_init(void) {
    i2c_master_bus_handle_t bus;
    const i2c_master_bus_config_t bus_cfg={
        .i2c_port=I2C_NUM_1,.sda_io_num=GPIO_NUM_15,.scl_io_num=GPIO_NUM_14,
        .clk_source=I2C_CLK_SRC_DEFAULT,.glitch_ignore_cnt=7,.flags.enable_internal_pullup=true};
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg,&bus),TAG,"I2C");
    board_bus=bus;
    /* Preserve rail voltages; enable only the board's 3V3 rail. PWR is an
     * AXP2101 input, never a GPIO. No battery charging settings are changed. */
    i2c_master_dev_handle_t pmu;
    const i2c_device_config_t pmu_cfg={.device_address=0x34,.scl_speed_hz=400000};
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus,&pmu_cfg,&pmu),TAG,"PMU");
    uint8_t reg=0x80,value;
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(pmu,&reg,1,&value,1,100),TAG,"AXP2101 read");
    uint8_t command[]={reg,(uint8_t)(value|1)};
    ESP_RETURN_ON_ERROR(i2c_master_transmit(pmu,command,2,100),TAG,"AXP2101 DCDC1");
    reg=0x90;
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(pmu,&reg,1,&value,1,100),TAG,"AXP2101 ALDO read");
    command[0]=reg;command[1]=value|1;
    ESP_RETURN_ON_ERROR(i2c_master_transmit(pmu,command,2,100),TAG,"AXP2101 ALDO1 audio rail");
    ESP_RETURN_ON_ERROR(i2c_master_bus_rm_device(pmu),TAG,"PMU release");
    const spi_bus_config_t spi=CO5300_PANEL_BUS_QSPI_CONFIG(38,4,5,6,7,480*S3_DMA_LINES*2);
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST,&spi,SPI_DMA_CH_AUTO),TAG,"QSPI");
    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_io_spi_config_t io_cfg=CO5300_PANEL_IO_QSPI_CONFIG(12,NULL,NULL);
    io_cfg.trans_queue_depth=2;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST,&io_cfg,&io),TAG,"LCD IO");
    co5300_vendor_config_t vendor={.init_cmds=init_cmds,.init_cmds_size=sizeof(init_cmds)/sizeof(init_cmds[0]),.flags.use_qspi_interface=1};
    const esp_lcd_panel_dev_config_t cfg={.reset_gpio_num=39,.rgb_ele_order=LCD_RGB_ELEMENT_ORDER_RGB,.bits_per_pixel=16,.vendor_config=&vendor};
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_co5300(io,&cfg,&panel),TAG,"CO5300");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel),TAG,"LCD reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel),TAG,"LCD init");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(panel,true),TAG,"LCD on");

    extern void s3_lv_memory_init(void);
    s3_lv_memory_init();
    lv_init(); lv_tick_set_cb(tick);
    display=lv_display_create(480,480);
    if (!display) return ESP_ERR_NO_MEM;
    size_t bytes=480*S3_DRAW_LINES*2;
    void *a=heap_caps_aligned_alloc(64,bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    void *b=heap_caps_aligned_alloc(64,bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (!a || !b) return ESP_ERR_NO_MEM;
    lv_display_set_color_format(display,LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display,a,b,bytes,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display,flush);
    lv_display_add_event_cb(display,refresh_begin,LV_EVENT_REFR_START,NULL);
    lv_timer_set_period(lv_display_get_refr_timer(display),S3_SCROLL_OPTIMIZED?16:20);
#if S3_SCROLL_OPTIMIZED
    flush_semaphore=xSemaphoreCreateBinary();if(!flush_semaphore)return ESP_ERR_NO_MEM;
    dma_stage=heap_caps_malloc(480*S3_DMA_LINES*2,MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA);
    if(!dma_stage)return ESP_ERR_NO_MEM;
#endif
    s3_board_display_measure(true);
    lv_display_add_event_cb(display,round_area,LV_EVENT_INVALIDATE_AREA,NULL);
    const esp_lcd_panel_io_callbacks_t callbacks={.on_color_trans_done=flush_done};
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_register_event_callbacks(io,&callbacks,display),TAG,"LCD callback");

    esp_lcd_panel_io_handle_t touch_io;
    esp_lcd_panel_io_i2c_config_t ti=ESP_LCD_TOUCH_IO_I2C_CST9217_CONFIG();
    ti.scl_speed_hz=400000;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(bus,&ti,&touch_io),TAG,"touch IO");
    const esp_lcd_touch_config_t tc={.x_max=480,.y_max=480,.rst_gpio_num=40,.int_gpio_num=11};
    ESP_RETURN_ON_ERROR(esp_lcd_touch_new_i2c_cst9217(touch_io,&tc,&touch),TAG,"touch");
    lv_indev_t *input=lv_indev_create();
    if (!input) return ESP_ERR_NO_MEM;
    touch_events=xQueueCreate(64,sizeof(s3_touch_sample_t));
    if(!touch_events)return ESP_ERR_NO_MEM;
    lv_indev_set_type(input,LV_INDEV_TYPE_POINTER); lv_indev_set_read_cb(input,touch_read);
    lv_timer_set_period(lv_indev_get_read_timer(input),10);
    if(xTaskCreatePinnedToCore(touch_sampler,"s3-touch",4096,NULL,6,&touch_task_handle,0)!=pdPASS)return ESP_ERR_NO_MEM;
    const gpio_config_t key={.pin_bit_mask=1ULL<<18,.mode=GPIO_MODE_INPUT,.pull_up_en=GPIO_PULLUP_ENABLE};
    return gpio_config(&key);
}
