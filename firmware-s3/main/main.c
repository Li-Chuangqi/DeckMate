#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include "esp_pthread.h"
#include "esp_attr.h"
#include "board.h"
#include "state.h"
#include "audio.h"
#include "bluetooth.h"
#include "ble_transport.h"
#include "network.h"
#include "widgets.h"
#include "dashboard.h"
#include <stdatomic.h>
#include "driver/usb_serial_jtag.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_mac.h"
#include "esp_spiffs.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include "src/draw/snapshot/lv_snapshot.h"
#include "mbedtls/base64.h"

LV_FONT_DECLARE(pet_p4_font_cn_16);
LV_FONT_DECLARE(s3_font_cn_24);
static EXT_RAM_BSS_ATTR s3_state_t state, snapshot;
static SemaphoreHandle_t state_lock, tx_lock;
static char board_id[32];
static lv_obj_t *pet, *title, *body, *status_label;
static lv_image_dsc_t frame;
static FILE *clip;
static char last_lifecycle[32];
static unsigned frame_count, frame_index;
static uint64_t next_frame;
static bool assets_ready;
static atomic_uint_fast64_t last_usb_bind;
static lv_obj_t *catalog_page,*settings_page,*close_app,*network_label,*voice_button_label,*bluetooth_label;
static atomic_uint page,nav_clicks,voice_clicks;
static lv_obj_t *aux_nav[2];
static atomic_uint requested_page=99;
static atomic_uint requested_benchmark;
static atomic_bool capture_pending,capture_rle;
static atomic_bool voice_display_active;
static atomic_uint ui_stack_free;
static atomic_uint ui_phase_us[5],ui_loop_samples;
static void profile_phase(unsigned stage,uint32_t *previous){uint32_t t=esp_timer_get_time();atomic_fetch_add(&ui_phase_us[stage],t-*previous);*previous=t;}
static uint64_t voice_request_at,last_voice_click;
static unsigned voice_pending;
static lv_obj_t *button(lv_obj_t *,const char *,int,int,int,lv_event_cb_t,uintptr_t);
static void launch_component(lv_event_t *);

static uint64_t now_ms(void) { return esp_timer_get_time()/1000; }
static void send(const char *topic, const cJSON *payload, void *ctx) {
    (void)ctx;
    cJSON *root=cJSON_CreateObject();
    cJSON_AddStringToObject(root,"topic",topic);
    cJSON_AddItemToObject(root,"payload",cJSON_Duplicate(payload,true));
    char *line=cJSON_PrintUnformatted(root);
    if (line) {
        xSemaphoreTake(tx_lock,portMAX_DELAY);
        const char *p=line; size_t left=strlen(line);
        while (left) {
            int n=usb_serial_jtag_write_bytes(p,left,pdMS_TO_TICKS(100));
            if (n<=0) break;
            p+=n; left-=n;
        }
        usb_serial_jtag_write_bytes("\n",1,pdMS_TO_TICKS(100));
        xSemaphoreGive(tx_lock);
    }
    free(line); cJSON_Delete(root);
}
static void hello(s3_emit_fn reply_send,void *reply_ctx) {
    cJSON *p=cJSON_CreateObject();
    cJSON_AddStringToObject(p,"boardDeviceId",board_id);
    cJSON_AddStringToObject(p,"runtime","esp-s3");
    cJSON_AddStringToObject(p,"deviceModel","Waveshare ESP32-S3-Touch-AMOLED-2.16");
    cJSON_AddStringToObject(p,"fw",esp_app_get_description()->version);
    cJSON_AddNumberToObject(p,"protocolSchema",7);
    cJSON_AddStringToObject(p,"wireProtocol","pet-usb-jsonl-v3");
    cJSON *hw=cJSON_AddObjectToObject(p,"hardware");
    uint32_t flash=0; esp_flash_get_size(NULL,&flash);
    cJSON_AddStringToObject(hw,"soc","ESP32-S3 Xtensa LX7");
    cJSON_AddNumberToObject(hw,"flashBytes",flash);
    cJSON_AddNumberToObject(hw,"psramBytes",heap_caps_get_total_size(MALLOC_CAP_SPIRAM));
    cJSON *caps=cJSON_AddObjectToObject(p,"capabilities");
    cJSON_AddNumberToObject(caps,"version",1);
    cJSON_AddBoolToObject(caps,"usbOnly",!s3_network_ready());
    cJSON_AddStringToObject(caps,"lanProtocol","hs3-lan-aes256gcm-v1");
    cJSON_AddBoolToObject(caps,"wifi",s3_network_ready());
    cJSON_AddStringToObject(caps,"bluetoothShortcutKeys","hid-usage-v1");
    cJSON_AddBoolToObject(caps,"nativeUsb",false); /* no P4 bulk endpoint */
    cJSON_AddBoolToObject(caps,"bulk",false);
    cJSON *display=cJSON_AddObjectToObject(caps,"display");
    cJSON_AddNumberToObject(display,"width",480); cJSON_AddNumberToObject(display,"height",480);
    cJSON_AddNumberToObject(display,"logicalWidth",480); cJSON_AddNumberToObject(display,"logicalHeight",480);
    cJSON_AddStringToObject(display,"panel","CO5300-QSPI");
    cJSON_AddStringToObject(display,"layout","square-underline");cJSON_AddStringToObject(display,"voiceMode","doubao_fn");cJSON_AddNumberToObject(display,"quotaTrackOpacity",26);cJSON_AddNumberToObject(display,"quotaRemainingOpacity",128);cJSON_AddNumberToObject(display,"bodyFontPx",24);cJSON_AddNumberToObject(display,"statusFontPx",28);
    cJSON *features=cJSON_AddObjectToObject(caps,"features");
    cJSON_AddBoolToObject(features,"mainPage",true);
    cJSON_AddBoolToObject(features,"agentDashboard",true);
    cJSON_AddBoolToObject(features,"protocolAck",true);
    cJSON_AddBoolToObject(features,"touchInput",true);
    cJSON_AddBoolToObject(features,"s3Components",s3_widgets_count()>0);
    const char *off[]={"widgets","widgetInventory","componentCenter","firmwareOta","screenshot","conversationSubtitles","controls","miniAppPage","miniAppState","diagnostics","safeReboot"};
    for (unsigned i=0;i<sizeof(off)/sizeof(off[0]);++i) cJSON_AddBoolToObject(features,off[i],false);
    const char *audio_features[]={"voiceCapture","audioPlayback","audioAec","audioVad","audioFullDuplex"};
    for(unsigned i=0;i<sizeof(audio_features)/sizeof(audio_features[0]);++i)cJSON_AddBoolToObject(features,audio_features[i],s3_audio_ready());
    cJSON *appearance=cJSON_AddObjectToObject(caps,"appearance");
    cJSON_AddItemToObject(appearance,"formats",cJSON_CreateArray());
    cJSON_AddBoolToObject(appearance,"builtinReady",assets_ready);
    cJSON_AddItemToObject(caps,"screenPages",cJSON_CreateStringArray((const char *[]){"main"},1));
    reply_send("hello",p,reply_ctx); cJSON_Delete(p);
}
static void dispatch_line(const char *line,size_t length,s3_emit_fn reply_send,void *reply_ctx,bool wired) {
    if(!line||!length||length>S3_LINE_MAX)return;
    const char *end=NULL;
    cJSON *root=cJSON_ParseWithLengthOpts(line,length,&end,false);
    if(!cJSON_IsObject(root)){cJSON_Delete(root);return;}
    while(end<line+length&&(*end==' '||*end=='\r'||*end=='\n'||*end=='\t'))++end;
    if(end!=line+length){cJSON_Delete(root);return;}
    const cJSON *topic=cJSON_GetObjectItemCaseSensitive(root,"topic");
    if(cJSON_IsString(topic)&&!strcmp(topic->valuestring,"display/status")){
        s3_display_metrics_t m;s3_board_display_metrics(&m);cJSON *p=cJSON_CreateObject();
        cJSON_AddBoolToObject(p,"ok",true);cJSON_AddStringToObject(p,"fw",esp_app_get_description()->version);
        cJSON_AddNumberToObject(p,"frames",m.frames);cJSON_AddNumberToObject(p,"flushes",m.flushes);cJSON_AddNumberToObject(p,"errors",m.errors);
        cJSON_AddNumberToObject(p,"completedTiles",m.completed_tiles);cJSON_AddNumberToObject(p,"lastError",m.last_error);
        cJSON_AddNumberToObject(p,"totalFlushUs",m.total_flush_us);cJSON_AddNumberToObject(p,"uiLoopSamples",atomic_load(&ui_loop_samples));
        cJSON *phases=cJSON_AddArrayToObject(p,"uiPhaseUs");for(unsigned i=0;i<5;++i)cJSON_AddItemToArray(phases,cJSON_CreateNumber(atomic_load(&ui_phase_us[i])));
        cJSON_AddNumberToObject(p,"pixels",m.pixels);cJSON_AddNumberToObject(p,"elapsedUs",m.elapsed_us);cJSON_AddNumberToObject(p,"totalFrameUs",m.total_frame_us);cJSON_AddNumberToObject(p,"maxFrameUs",m.max_frame_us);
        cJSON_AddNumberToObject(p,"internalFree",m.internal_free);cJSON_AddNumberToObject(p,"internalMin",m.internal_min);cJSON_AddNumberToObject(p,"largestDmaBlock",m.largest_dma);
        cJSON_AddNumberToObject(p,"bufferLines",m.buffer_lines);cJSON_AddNumberToObject(p,"refreshMs",m.refresh_ms);
        cJSON_AddBoolToObject(p,"measuring",m.measuring);cJSON_AddBoolToObject(p,"benchmarkActive",s3_dashboard_benchmark_active());
        cJSON *bins=cJSON_AddArrayToObject(p,"frameTimeBins4ms");for(unsigned i=0;i<64;++i)cJSON_AddItemToArray(bins,cJSON_CreateNumber(m.frame_bins[i]));
        const cJSON *payload=cJSON_GetObjectItemCaseSensitive(root,"payload"),*id=cJSON_GetObjectItemCaseSensitive(payload,"requestId");
        if(id)cJSON_AddItemToObject(p,"requestId",cJSON_Duplicate(id,true));
        reply_send("display/status",p,reply_ctx);cJSON_Delete(p);cJSON_Delete(root);return;
    }
    if(wired&&cJSON_IsString(topic)&&!strcmp(topic->valuestring,"display/benchmark")){
        const cJSON *p=cJSON_GetObjectItemCaseSensitive(root,"payload"),*duration=cJSON_GetObjectItemCaseSensitive(p,"durationMs"),*target=cJSON_GetObjectItemCaseSensitive(p,"page");
        bool ok=cJSON_IsNumber(duration)&&duration->valuedouble==duration->valueint&&duration->valueint>=3000&&duration->valueint<=30000&&cJSON_IsNumber(target)&&target->valuedouble==target->valueint&&(target->valueint==4||target->valueint==5||target->valueint==6)&&!s3_dashboard_benchmark_active()&&!atomic_load(&requested_benchmark);
        if(ok){atomic_store(&requested_page,target->valueint);atomic_store(&requested_benchmark,duration->valueint);}
        cJSON *reply=cJSON_CreateObject();cJSON_AddBoolToObject(reply,"ok",ok);const cJSON *id=cJSON_GetObjectItemCaseSensitive(p,"requestId");
        if(id)cJSON_AddItemToObject(reply,"requestId",cJSON_Duplicate(id,true));
        reply_send("protocol/ack",reply,reply_ctx);cJSON_Delete(reply);cJSON_Delete(root);return;
    }
    if(wired&&cJSON_IsString(topic)&&(!strcmp(topic->valuestring,"s3/page")||!strcmp(topic->valuestring,"s3/capture"))) {
        const cJSON *p=cJSON_GetObjectItemCaseSensitive(root,"payload"),*v=cJSON_GetObjectItemCaseSensitive(p,"page");
        bool ok=false;
        if(!strcmp(topic->valuestring,"s3/page")&&cJSON_IsNumber(v)&&v->valuedouble==v->valueint&&(v->valueint==0||v->valueint==1||v->valueint==2||(v->valueint>=4&&v->valueint<=6))) {atomic_store(&requested_page,v->valueint);ok=true;}
        if(!strcmp(topic->valuestring,"s3/capture")&&!s3_audio_active()) {
            const cJSON *format=cJSON_GetObjectItemCaseSensitive(p,"format");
            atomic_store(&capture_rle,cJSON_IsString(format)&&!strcmp(format->valuestring,"rgb565-rle"));
            atomic_store(&capture_pending,true);ok=true;
        }
        cJSON *reply=cJSON_CreateObject();cJSON_AddBoolToObject(reply,"ok",ok);
        const cJSON *id=cJSON_GetObjectItemCaseSensitive(p,"requestId");if(id)cJSON_AddItemToObject(reply,"requestId",cJSON_Duplicate(id,true));
        reply_send("protocol/ack",reply,reply_ctx);cJSON_Delete(reply);cJSON_Delete(root);return;
    }
    if(cJSON_IsString(topic)&&!strcmp(topic->valuestring,"input/status")) {
        s3_touch_metrics_t m;s3_board_touch_metrics(&m);cJSON *p=cJSON_CreateObject();
        cJSON_AddBoolToObject(p,"ok",true);cJSON_AddNumberToObject(p,"page",atomic_load(&page));
        cJSON_AddNumberToObject(p,"uiStackFree",atomic_load(&ui_stack_free));
        cJSON_AddNumberToObject(p,"navClicks",atomic_load(&nav_clicks));cJSON_AddNumberToObject(p,"voiceClicks",atomic_load(&voice_clicks));
        cJSON_AddNumberToObject(p,"polls",m.polls);cJSON_AddNumberToObject(p,"validPackets",m.valid);cJSON_AddNumberToObject(p,"readErrors",m.errors);cJSON_AddNumberToObject(p,"noData",m.no_data);
        cJSON_AddNumberToObject(p,"downs",m.downs);cJSON_AddNumberToObject(p,"ups",m.ups);cJSON_AddNumberToObject(p,"cancels",m.cancels);cJSON_AddNumberToObject(p,"queueOverruns",m.overruns);
        cJSON_AddNumberToObject(p,"maxQueued",m.max_queued);cJSON_AddNumberToObject(p,"maxInputDelayMs",m.max_delay_ms);cJSON_AddNumberToObject(p,"lastX",m.last_x);cJSON_AddNumberToObject(p,"lastY",m.last_y);cJSON_AddNumberToObject(p,"touchStackFree",m.task_stack_free);
        cJSON_AddNumberToObject(p,"rawX",m.raw_x);cJSON_AddNumberToObject(p,"rawY",m.raw_y);
        const cJSON *payload=cJSON_GetObjectItemCaseSensitive(root,"payload"),*id=cJSON_GetObjectItemCaseSensitive(payload,"requestId");
        if(id)cJSON_AddItemToObject(p,"requestId",cJSON_Duplicate(id,true));
        reply_send("input/status",p,reply_ctx);cJSON_Delete(p);cJSON_Delete(root);return;
    }
    if(cJSON_IsString(topic)&&(!strcmp(topic->valuestring,"bind")||!strcmp(topic->valuestring,"ack"))) {
        if(wired)atomic_store(&last_usb_bind,now_ms());
        if(wired||now_ms()-atomic_load(&last_usb_bind)>6000)s3_audio_set_preferred(reply_send,reply_ctx);
    }
    cJSON_Delete(root);
    if(s3_audio_route(line,length,reply_send,reply_ctx,wired)
       ||s3_bluetooth_route(line,length,reply_send,reply_ctx)
       ||s3_network_route(line,length,reply_send,reply_ctx,wired)
       ||s3_widgets_route(line,length,reply_send,reply_ctx))return;
    xSemaphoreTake(state_lock,portMAX_DELAY);
    s3_receive(&state,line,length,now_ms(),reply_send,reply_ctx);
    xSemaphoreGive(state_lock);
}
static void rx_task(void *arg) {
    (void)arg;
    char *line=heap_caps_malloc(S3_LINE_MAX+1,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (!line) vTaskDelete(NULL);
    size_t used=0; bool discard=false;
    uint8_t buf[256];
    uint64_t next_hello=0;
    for (;;) {
        int n=usb_serial_jtag_read_bytes(buf,sizeof(buf),pdMS_TO_TICKS(20));
        for (int i=0;i<n;++i) {
            if (buf[i]=='\n') {
                if (!discard && used) {
                    line[used]=0;
                    dispatch_line(line,used,send,NULL,true);
                }
                used=0; discard=false;
            } else if (!discard) {
                if (used==S3_LINE_MAX) { used=0; discard=true; }
                else line[used++]=(char)buf[i];
            }
        }
        if (now_ms()>=next_hello) { hello(send,NULL); next_hello=now_ms()+2000; }
    }
}
static void next_session(lv_event_t *event) {
    if(event&&(page!=0||lv_event_get_target(event)!=lv_screen_active()))return;
    if(s3_widgets_running()){s3_widgets_key(5);return;}
    xSemaphoreTake(state_lock,portMAX_DELAY); s3_select(&state,1); xSemaphoreGive(state_lock);
}
static void voice_button_clicked(lv_event_t *event) {
    if(event&&lv_event_get_current_target(event)==lv_screen_active()&&(page!=0||lv_event_get_target(event)!=lv_screen_active()))return;
    uint64_t now=now_ms();if(now-last_voice_click<200)return;last_voice_click=now;
    atomic_fetch_add(&voice_clicks,1);voice_request_at=now;
    voice_pending=atomic_load(&voice_display_active)?2:voice_pending==1?0:1;
    s3_audio_request_toggle();
}
static void show_page(unsigned target) {
    if(target!=3)s3_widgets_close();
    page=target;
    s3_dashboard_show(target);
    for(unsigned i=0;i<2;++i)if(aux_nav[i]){if(target>=4&&target<=6)lv_obj_add_flag(aux_nav[i],LV_OBJ_FLAG_HIDDEN);else lv_obj_remove_flag(aux_nav[i],LV_OBJ_FLAG_HIDDEN);}
    if(target>=4&&target<=6)lv_obj_add_flag(status_label,LV_OBJ_FLAG_HIDDEN);else lv_obj_remove_flag(status_label,LV_OBJ_FLAG_HIDDEN);
    if(target==1&&catalog_page){lv_obj_clean(catalog_page);for(unsigned i=0;i<s3_widgets_count();++i)button(catalog_page,s3_widgets_title(i),0,i*64,416,launch_component,i);}
    lv_obj_t *objects[]={pet,title,body,catalog_page,settings_page,close_app};
    bool visible[]={target==0,target==0,target==0,target==1,target==2,target==3};
    for(unsigned i=0;i<6;++i)if(objects[i]){if(visible[i])lv_obj_remove_flag(objects[i],LV_OBJ_FLAG_HIDDEN);else lv_obj_add_flag(objects[i],LV_OBJ_FLAG_HIDDEN);}
}
static void navigate(lv_event_t *e){atomic_fetch_add(&nav_clicks,1);show_page((unsigned)(uintptr_t)lv_event_get_user_data(e));}
static void launch_component(lv_event_t *e){s3_widgets_launch((unsigned)(uintptr_t)lv_event_get_user_data(e));if(s3_widgets_running())show_page(3);}
static void bluetooth_toggle(lv_event_t *e) {
    (void)e;
    const char *line=s3_bluetooth_enabled()?"{\"topic\":\"bluetooth/config\",\"payload\":{\"enabled\":false}}":"{\"topic\":\"bluetooth/config\",\"payload\":{\"enabled\":true}}";
    s3_bluetooth_route(line,strlen(line),send,NULL);
}
static lv_obj_t *button(lv_obj_t *parent,const char *text,int x,int y,int w,lv_event_cb_t cb,uintptr_t value) {
    lv_obj_t *b=lv_button_create(parent);lv_obj_set_pos(b,x,y);lv_obj_set_size(b,w,48);
    lv_obj_set_style_radius(b,12,0);lv_obj_set_style_bg_color(b,lv_color_hex(0x202020),0);
    lv_obj_set_style_text_color(b,lv_color_white(),0);lv_obj_set_style_text_font(b,&s3_font_cn_24,0);
    lv_obj_set_style_bg_color(b,lv_color_hex(0x555555),LV_STATE_PRESSED);
    lv_obj_set_style_border_color(b,lv_color_white(),LV_STATE_PRESSED);lv_obj_set_style_border_width(b,2,LV_STATE_PRESSED);
    lv_obj_set_ext_click_area(b,4);
    lv_obj_t *label=lv_label_create(b);lv_label_set_text(label,text);lv_obj_center(label);
    lv_obj_add_event_cb(b,cb,LV_EVENT_CLICKED,(void *)value);return label;
}
static void label(lv_obj_t **out, int y, int height) {
    *out=lv_label_create(lv_screen_active());
    lv_obj_set_size(*out,360,height); lv_obj_align(*out,LV_ALIGN_TOP_MID,0,y);
    lv_obj_set_style_text_font(*out,&pet_p4_font_cn_16,0);
    lv_obj_set_style_text_align(*out,LV_TEXT_ALIGN_CENTER,0);
    lv_label_set_long_mode(*out,LV_LABEL_LONG_DOT);
}
static void set_label_if_changed(lv_obj_t *object,const char *text) {if(strcmp(lv_label_get_text(object),text))lv_label_set_text(object,text);}
static void ui_init(void) {
    lv_obj_set_style_bg_color(lv_screen_active(),lv_color_black(),0);
    lv_obj_set_style_text_color(lv_screen_active(),lv_color_white(),0);
    lv_obj_remove_flag(lv_screen_active(),LV_OBJ_FLAG_SCROLLABLE);
    label(&status_label,32,24);
    pet=lv_image_create(lv_screen_active());
    lv_obj_set_pos(pet,140,82); lv_image_set_pivot(pet,100,100); lv_image_set_scale(pet,328);
    label(&title,318,24); label(&body,350,36);
    lv_obj_add_flag(lv_screen_active(),LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(lv_screen_active(),next_session,LV_EVENT_SHORT_CLICKED,NULL);
    lv_obj_add_event_cb(lv_screen_active(),voice_button_clicked,LV_EVENT_LONG_PRESSED,NULL);
    frame.header.magic=LV_IMAGE_HEADER_MAGIC;
    frame.header.cf=LV_COLOR_FORMAT_RGB565; frame.header.w=200; frame.header.h=200; frame.header.stride=400;
    frame.data_size=200*200*2;
    frame.data=heap_caps_malloc(frame.data_size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(frame.data ? ESP_OK : ESP_ERR_NO_MEM);
    catalog_page=lv_obj_create(lv_screen_active());lv_obj_set_pos(catalog_page,16,82);lv_obj_set_size(catalog_page,448,334);
    lv_obj_set_style_bg_color(catalog_page,lv_color_black(),0);lv_obj_set_style_border_width(catalog_page,0,0);
    lv_obj_set_style_pad_all(catalog_page,4,0);
    settings_page=lv_obj_create(lv_screen_active());lv_obj_set_pos(settings_page,16,82);lv_obj_set_size(settings_page,448,334);
    lv_obj_set_style_bg_color(settings_page,lv_color_black(),0);lv_obj_set_style_border_width(settings_page,0,0);
    lv_obj_set_style_text_font(settings_page,&s3_font_cn_24,0);
    network_label=lv_label_create(settings_page);lv_obj_set_pos(network_label,0,0);lv_obj_set_width(network_label,416);
    lv_label_set_text(network_label,"Wi-Fi：未连接\n电脑端可配置网络");
    voice_button_label=button(settings_page,"开始语音",0,84,416,voice_button_clicked,0);
    bluetooth_label=button(settings_page,"开启蓝牙快捷键",0,146,416,bluetooth_toggle,0);
    lv_obj_t *hint=lv_label_create(settings_page);lv_obj_set_pos(hint,0,210);lv_obj_set_width(hint,416);lv_label_set_text(hint,"KEY3 短按切换会话\n长按开始 / 结束语音");
    button(settings_page,"宠物页面",0,306,416,navigate,0);
    button(settings_page,"打开组件",0,366,416,navigate,1);
    s3_dashboard_init(voice_button_clicked,navigate);
    close_app=lv_obj_get_parent(button(lv_screen_active(),"返回组件",164,54,152,navigate,1));
    aux_nav[0]=lv_obj_get_parent(button(lv_screen_active(),"主页",16,430,216,navigate,4));
    aux_nav[1]=lv_obj_get_parent(button(lv_screen_active(),"设置",248,430,216,navigate,2));
    show_page(4);
}
static void animate(uint64_t now) {
    if (strcmp(last_lifecycle,snapshot.lifecycle)) {
        snprintf(last_lifecycle,sizeof(last_lifecycle),"%s",snapshot.lifecycle);
        if (clip) fclose(clip);
        char path[96]; snprintf(path,sizeof(path),"/assets/%s.rgb",snapshot.lifecycle);
        clip=assets_ready ? fopen(path,"rb") : NULL;
        frame_index=0; frame_count=0; next_frame=0;
        if (clip) {
            fseek(clip,0,SEEK_END); long bytes=ftell(clip); rewind(clip);
            if (bytes>0 && bytes%frame.data_size==0) frame_count=bytes/frame.data_size;
        }
    }
    if (!clip || !frame_count || now<next_frame) return;
    if (frame_index==frame_count) { rewind(clip); frame_index=0; }
    if (fread((void *)frame.data,1,frame.data_size,clip)!=frame.data_size) {
        fclose(clip); clip=NULL; lv_label_set_text(body,"动画资源读取失败"); return;
    }
    ++frame_index; next_frame=now+167;
    lv_image_cache_drop(&frame); lv_image_set_src(pet,&frame); lv_obj_invalidate(pet);
}
static void capture_screen(void) {
    if(!atomic_exchange(&capture_pending,false)||s3_audio_active())return;
    lv_obj_update_layout(lv_screen_active());lv_refr_now(NULL);
    lv_draw_buf_t *image=lv_snapshot_take(lv_screen_active(),LV_COLOR_FORMAT_RGB565);
    if(!image)return;
    uint8_t *packed=NULL;const uint8_t *data=image->data;size_t total=image->data_size;
    if(atomic_exchange(&capture_rle,false))packed=heap_caps_malloc(image->data_size*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(packed){
        size_t at=0;total=0;
        while(at<image->data_size){
            uint8_t lo=data[at],hi=data[at+1];uint32_t count=1;
            while(count<65535&&at+(count+1)*2<=image->data_size&&data[at+count*2]==lo&&data[at+count*2+1]==hi)++count;
            packed[total++]=count&255;packed[total++]=count>>8;packed[total++]=lo;packed[total++]=hi;at+=count*2;
        }
        data=packed;
    }
    cJSON *p=cJSON_CreateObject();
    cJSON_AddNumberToObject(p,"width",image->header.w);cJSON_AddNumberToObject(p,"height",image->header.h);
    cJSON_AddNumberToObject(p,"stride",image->header.stride);cJSON_AddNumberToObject(p,"size",total);
    cJSON_AddNumberToObject(p,"rawSize",image->data_size);cJSON_AddStringToObject(p,"format",packed?"rgb565-rle":"rgb565");
    send("s3/capture-begin",p,NULL);cJSON_Delete(p);
    char encoded[4097];
    for(size_t offset=0;offset<total;offset+=3072){
        size_t n=total-offset;if(n>3072)n=3072;
        size_t len=0;if(mbedtls_base64_encode((unsigned char *)encoded,sizeof(encoded),&len,data+offset,n))break;
        encoded[len]=0;p=cJSON_CreateObject();cJSON_AddNumberToObject(p,"offset",offset);cJSON_AddStringToObject(p,"data",encoded);
        send("s3/capture-chunk",p,NULL);cJSON_Delete(p);vTaskDelay(1);
    }
    p=cJSON_CreateObject();send("s3/capture-end",p,NULL);cJSON_Delete(p);free(packed);lv_draw_buf_destroy(image);
}
static void *application_thread(void *argument) {
    (void)argument;
    ESP_ERROR_CHECK(nvs_flash_init()); /* no automatic erase of existing NVS */
    state_lock=xSemaphoreCreateMutex(); tx_lock=xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(state_lock && tx_lock ? ESP_OK : ESP_ERR_NO_MEM);
    s3_state_init(&state);
    uint8_t mac[6]; ESP_ERROR_CHECK(esp_read_mac(mac,ESP_MAC_WIFI_STA));
    snprintf(board_id,sizeof(board_id),"s3-%02x%02x%02x%02x%02x%02x",mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
    usb_serial_jtag_driver_config_t usb={.tx_buffer_size=8192,.rx_buffer_size=8192};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb));
    const esp_vfs_spiffs_conf_t fs={.base_path="/assets",.partition_label="storage",.max_files=5,.format_if_mount_failed=false};
    assets_ready=esp_vfs_spiffs_register(&fs)==ESP_OK;
    ESP_ERROR_CHECK(s3_board_init());
    ui_init();
    if(assets_ready&&s3_widgets_init()) {
        for(unsigned i=0;i<s3_widgets_count();++i)button(catalog_page,s3_widgets_title(i),0,i*64,416,launch_component,i);
    }
    BaseType_t task=xTaskCreate(rx_task,"s3-usb",8192,NULL,4,NULL);
    ESP_ERROR_CHECK(task==pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    esp_err_t audio_result=s3_audio_init(send,NULL);
    if(audio_result!=ESP_OK) {
        snprintf(state.text,sizeof(state.text),"音频初始化失败：%s",esp_err_to_name(audio_result));
    }
    esp_err_t network_result=s3_network_init(dispatch_line,hello);
    if(network_result!=ESP_OK)snprintf(state.text,sizeof(state.text),"Wi-Fi 初始化失败：%s",esp_err_to_name(network_result));
    s3_ble_prepare(dispatch_line,hello,board_id);
    s3_bluetooth_init();
    bool old_key=false,long_press=false; uint64_t pressed_at=0;
    char old_title[192]="",old_body[512]="",old_status[128]="";
    for (;;) {
        uint32_t phase_started=esp_timer_get_time();
        uint64_t now=now_ms();
        uint64_t usb_bind=atomic_load(&last_usb_bind);
        s3_bluetooth_tick(now,usb_bind&&now-usb_bind<2500);
        s3_network_bluetooth_priority(s3_bluetooth_connected());
        unsigned requested=atomic_exchange(&requested_page,99);if(requested!=99)show_page(requested);
        unsigned benchmark=atomic_exchange(&requested_benchmark,0);if(benchmark){for(unsigned i=0;i<5;++i)atomic_store(&ui_phase_us[i],0);atomic_store(&ui_loop_samples,0);s3_dashboard_benchmark_start(benchmark);}
        bool key=s3_key_down();
        if(key && !old_key) {pressed_at=now;long_press=false;}
        if(key && !long_press && now-pressed_at>=50 && !s3_widgets_running()) {
            s3_audio_request_key(true);long_press=true;atomic_fetch_add(&voice_clicks,1);
        }
        if(!key && old_key) {
            if(long_press)s3_audio_request_key(false);
            else if(now-pressed_at>=50)next_session(NULL);
        }
        old_key=key;
        s3_widgets_tick(now);
        if(s3_widgets_running()&&page!=3)show_page(3);
        else if(!s3_widgets_running()&&page==3)show_page(1);
        profile_phase(0,&phase_started);
        xSemaphoreTake(state_lock,portMAX_DELAY);
        s3_state_tick(&state,now); memcpy(&snapshot,&state,sizeof(state));
        xSemaphoreGive(state_lock);
        profile_phase(1,&phase_started);
        if (strcmp(old_title,snapshot.title)) {
            snprintf(old_title,sizeof(old_title),"%s",snapshot.title); lv_label_set_text(title,old_title);
        }
        const char *text=assets_ready ? snapshot.text : "缺少动画资源，请烧录 storage 镜像";
        char pairing[96];int32_t passkey=s3_bluetooth_pairing_code();
        if(passkey>=0){snprintf(pairing,sizeof(pairing),"蓝牙配对码：%06ld",(long)passkey);text=pairing;}
        if (strcmp(old_body,text)) {
            snprintf(old_body,sizeof(old_body),"%s",text); lv_label_set_text(body,old_body);
        }
        char status[128];
        const char *phase=!strcmp(snapshot.lifecycle,"working") ? "工作中" : !strcmp(snapshot.lifecycle,"waiting_user") ? "等待确认" : !strcmp(snapshot.lifecycle,"done") ? "已完成" : !strcmp(snapshot.lifecycle,"error") ? "出错了" : "休息中";
        snprintf(status,sizeof(status),"%s / %s  %u/%u",snapshot.online ? (s3_network_online()?"已连接":"USB") : "离线",phase,snapshot.count ? snapshot.selected+1 : 0,snapshot.count);
        if(passkey>=0)snprintf(status,sizeof(status),"蓝牙配对码 %06ld",(long)passkey);
        if (strcmp(old_status,status)) {
            snprintf(old_status,sizeof(old_status),"%s",status); lv_label_set_text(status_label,status);
        }
        bool active=snapshot.input_voice_mode?(snapshot.input_voice_active&&snapshot.online&&s3_audio_active()):s3_audio_active();
        atomic_store(&voice_display_active,active);
        if((voice_pending==1&&active)||(voice_pending==2&&!active)||now-voice_request_at>8000)voice_pending=0;
        if(page==2) {
            set_label_if_changed(network_label,s3_network_online()?"Wi-Fi：已连接\n电脑端可管理网络":"Wi-Fi：未连接\n电脑端可配置网络");
            set_label_if_changed(voice_button_label,voice_pending==1?"正在连接…":voice_pending==2?"正在结束…":active?"结束语音":"开始语音");
            set_label_if_changed(bluetooth_label,s3_bluetooth_enabled()?(s3_bluetooth_connected()?"蓝牙已连接 / 点击关闭":"蓝牙等待配对 / 点击关闭"):"开启蓝牙快捷键");
        }
        profile_phase(2,&phase_started);s3_dashboard_tick(&snapshot,now,active,voice_pending);profile_phase(3,&phase_started);
        if(page==0)animate(now);
        lv_timer_handler();capture_screen();profile_phase(4,&phase_started);atomic_fetch_add(&ui_loop_samples,1);
        atomic_store(&ui_stack_free,uxTaskGetStackHighWaterMark(NULL)); vTaskDelay(pdMS_TO_TICKS(10));
    }
}
static void *json_allocate(size_t size) {
    return heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
}
void app_main(void) {
    /* Bounded catalog/session JSON belongs in PSRAM; preserve internal SRAM
     * for DMA, BLE and audio even when all 40 agents report at once. */
    cJSON_Hooks json_hooks={.malloc_fn=json_allocate,.free_fn=heap_caps_free};
    cJSON_InitHooks(&json_hooks);
    /* WAMR's ESP-IDF platform uses pthread_self/TLS. A raw FreeRTOS main task
     * is not registered with pthreads and aborts when a guest opens. Keep all
     * LVGL and guest execution on this one registered UI thread. */
    esp_pthread_cfg_t cfg=esp_pthread_get_default_config();
    cfg.stack_size=24*1024;cfg.prio=4;cfg.thread_name="s3-ui";cfg.pin_to_core=1;
    ESP_ERROR_CHECK(esp_pthread_set_cfg(&cfg));
    pthread_t thread;
    int result=pthread_create(&thread,NULL,application_thread,NULL);
    ESP_ERROR_CHECK(result==0?ESP_OK:ESP_ERR_NO_MEM);
    pthread_detach(thread);
}
