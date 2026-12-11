/* S3 audio hardware boundary. Codec wiring follows Waveshare BSP 2.0.1.
 * DSP uses the upstream HachimoDock standalone AEC/NS/VAD implementation.
 * No microphone stream starts until an explicit host audio/start command. */
#include "audio.h"
#include "adpcm.h"
#include "board.h"
#include "pet_p4_audio_frontend.h"
#include "driver/i2s_std.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "mbedtls/base64.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <stdatomic.h>
#include <string.h>
#include <math.h>

#define FRAME_SAMPLES 320
#define FRAME_BYTES 640
#define PLAY_DEPTH 32
typedef struct { uint32_t epoch;int16_t pcm[FRAME_SAMPLES]; } play_frame_t;
static esp_codec_dev_handle_t microphone,speaker;
static s3_emit_fn transport;
static void *transport_context;
static portMUX_TYPE transport_lock=portMUX_INITIALIZER_UNLOCKED;
static QueueHandle_t playback;
static StaticQueue_t playback_control;
typedef struct {int hz,ms,volume;} tone_t;
static QueueHandle_t tones;
static atomic_bool initialized,active;
static atomic_bool compressed_capture;
static atomic_uint play_epoch,mic_frames,played_frames,queue_failures,codec_errors;
static atomic_uint_fast64_t host_last_ms;
static atomic_uint mic_peak;
static atomic_int last_codec_error;
static TaskHandle_t capture_handle;
static TaskHandle_t sender_handle;
static TaskHandle_t io_handle;
static atomic_uint capture_epoch=1;
typedef struct {int16_t pcm[FRAME_SAMPLES];bool speech;uint32_t epoch,sequence;} capture_frame_t;
static QueueHandle_t capture_output;
static StaticQueue_t capture_output_control;
typedef struct {int16_t mic[FRAME_SAMPLES],reference[FRAME_SAMPLES];uint32_t epoch;} input_frame_t;
static QueueHandle_t capture_input;
static StaticQueue_t capture_input_control;
static atomic_uint io_frames,dsp_input_errors;
typedef struct {int16_t rx[FRAME_SAMPLES*2],tx[FRAME_SAMPLES*2];input_frame_t input;} io_buffers_t;
static io_buffers_t *io_buffers;
typedef struct {
    int16_t stereo[FRAME_SAMPLES*2],mic[FRAME_SAMPLES],clean[FRAME_SAMPLES];
    char encoded[FRAME_BYTES*2];
} capture_buffers_t;
static capture_buffers_t *capture_buffers;
static atomic_uint sender_stage,sender_max_ms;
static atomic_uint_fast64_t sender_started;
static uint64_t now_ms(void) { return esp_timer_get_time()/1000; }
bool s3_audio_ready(void) { return atomic_load(&initialized); }
bool s3_audio_active(void) { return atomic_load(&active); }
static void emit(const char *topic,cJSON *payload) {
    portENTER_CRITICAL(&transport_lock);s3_emit_fn send=transport;void *ctx=transport_context;portEXIT_CRITICAL(&transport_lock);
    if (send) send(topic,payload,ctx);
    cJSON_Delete(payload);
}
void s3_audio_set_preferred(s3_emit_fn send,void *ctx) {
    portENTER_CRITICAL(&transport_lock);
    if(!atomic_load(&active)){transport=send;transport_context=ctx;}
    portEXIT_CRITICAL(&transport_lock);
}
static void stop(void) {
    atomic_store(&active,false);
    atomic_fetch_add(&play_epoch,1);
    atomic_fetch_add(&capture_epoch,1);
    if(playback)xQueueReset(playback);
    if(capture_output)xQueueReset(capture_output);
    if(capture_input)xQueueReset(capture_input);
    pet_p4_afe_reset_stream();
}
static cJSON *status(void) {
    cJSON *p=cJSON_CreateObject();
    cJSON_AddBoolToObject(p,"ready",s3_audio_ready());
    cJSON_AddBoolToObject(p,"active",s3_audio_active());
    cJSON_AddStringToObject(p,"captureCodec",atomic_load(&compressed_capture)?"ima-adpcm":"pcm_s16le");
    cJSON_AddNumberToObject(p,"capturePacketMs",atomic_load(&compressed_capture)?40:20);
    cJSON_AddBoolToObject(p,"aec",pet_p4_afe_ready());
    cJSON_AddStringToObject(p,"aecFailure",pet_p4_afe_failure());
    cJSON_AddNumberToObject(p,"micFrames",atomic_load(&mic_frames));
    cJSON_AddNumberToObject(p,"senderStage",atomic_load(&sender_stage));
    cJSON_AddNumberToObject(p,"senderAgeMs",atomic_load(&sender_stage)==4?0:now_ms()-atomic_load(&sender_started));
    cJSON_AddNumberToObject(p,"senderMaxMs",atomic_load(&sender_max_ms));
    cJSON_AddNumberToObject(p,"playedFrames",atomic_load(&played_frames));
    cJSON_AddNumberToObject(p,"micPeak",atomic_load(&mic_peak));
    cJSON_AddNumberToObject(p,"queueFailures",atomic_load(&queue_failures));
    cJSON_AddNumberToObject(p,"codecErrors",atomic_load(&codec_errors));
    cJSON_AddNumberToObject(p,"lastCodecError",atomic_load(&last_codec_error));
    cJSON_AddNumberToObject(p,"captureStackFree",capture_handle ? uxTaskGetStackHighWaterMark(capture_handle) : 0);
    cJSON_AddNumberToObject(p,"senderStackFree",sender_handle ? uxTaskGetStackHighWaterMark(sender_handle) : 0);
    cJSON_AddNumberToObject(p,"ioStackFree",io_handle ? uxTaskGetStackHighWaterMark(io_handle) : 0);
    cJSON_AddNumberToObject(p,"ioFrames",atomic_load(&io_frames));
    cJSON_AddNumberToObject(p,"dspInputErrors",atomic_load(&dsp_input_errors));
    cJSON_AddNumberToObject(p,"dspInputQueued",capture_input?uxQueueMessagesWaiting(capture_input):0);
    cJSON_AddNumberToObject(p,"internalFree",heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    cJSON_AddNumberToObject(p,"sampleRate",16000);
    cJSON_AddNumberToObject(p,"frameBytes",FRAME_BYTES);
    cJSON_AddNumberToObject(p,"playbackQueued",playback ? uxQueueMessagesWaiting(playback) : 0);
    pet_p4_afe_metrics_t m=pet_p4_afe_metrics();
    cJSON_AddNumberToObject(p,"dspMaxUs",m.max_us);
    cJSON_AddNumberToObject(p,"dspLastUs",m.last_us);
    cJSON_AddNumberToObject(p,"dspP95Us",m.p95_us);
    cJSON_AddNumberToObject(p,"dspP99Us",m.p99_us);
    cJSON_AddNumberToObject(p,"dspAecUs",m.aec_us);
    cJSON_AddNumberToObject(p,"dspNsUs",m.ns_us);
    cJSON_AddNumberToObject(p,"dspVadUs",m.vad_us);
    cJSON_AddNumberToObject(p,"dspOver20msFrames",m.over_20ms_frames);
    cJSON_AddNumberToObject(p,"referenceSamples",m.reference_samples);
    return p;
}
static void audio_failure(const char *reason) {
    stop();
    cJSON *p=cJSON_CreateObject();cJSON_AddStringToObject(p,"reason",reason);emit("audio/error",p);
}
static void capture_task(void *argument) {
    (void)argument;
    int16_t *clean=capture_buffers->clean;
    input_frame_t input;
    for (;;) {
        if(xQueueReceive(capture_input,&input,portMAX_DELAY)!=pdTRUE)continue;
        if(!s3_audio_active()||input.epoch!=atomic_load(&capture_epoch))continue;
        if(!pet_p4_afe_prepare()) {audio_failure("aec_prepare");continue;}
        /* Pair the exact reference with its captured input before DSP. A slow
         * DSP frame can delay this bounded queue, but cannot advance playback
         * independently and accumulate half a second of stale reference. */
        pet_p4_afe_reference(input.reference,FRAME_SAMPLES);
        if(!pet_p4_afe_feed(input.mic)) {audio_failure("aec_processing");continue;}
        if(!s3_audio_active()||input.epoch!=atomic_load(&capture_epoch))continue;
        bool speech;
        while(pet_p4_afe_take(clean,&speech)) {
            capture_frame_t output={.speech=speech,.epoch=input.epoch,.sequence=atomic_fetch_add(&mic_frames,1)};
            memcpy(output.pcm,clean,FRAME_BYTES);
            if(xQueueSend(capture_output,&output,0)!=pdTRUE){audio_failure("capture_transport_stalled");break;}
        }
    }
}
static void sender_task(void *argument) {
    (void)argument;capture_frame_t frame;
    char encoded[FRAME_BYTES*2];
    uint8_t packed[FRAME_SAMPLES];s3_adpcm_state_t codec={0};uint32_t codec_epoch=0;
    for(;;)if(xQueueReceive(capture_output,&frame,portMAX_DELAY)==pdTRUE) {
        if(!s3_audio_active()||frame.epoch!=atomic_load(&capture_epoch))continue;
        atomic_store(&sender_started,now_ms());atomic_store(&sender_stage,1);
        size_t bytes=0;
        bool compress=atomic_load(&compressed_capture);
        if(codec_epoch!=frame.epoch){codec_epoch=frame.epoch;codec=(s3_adpcm_state_t){0};}
        int predictor=codec.predictor,index=codec.index;
        uint32_t sequence=frame.sequence;
        if(compress){
            s3_adpcm_encode(frame.pcm,FRAME_SAMPLES,packed,&codec);
            if(xQueueReceive(capture_output,&frame,pdMS_TO_TICKS(100))!=pdTRUE||!s3_audio_active()||frame.epoch!=codec_epoch)continue;
            s3_adpcm_encode(frame.pcm,FRAME_SAMPLES,packed+FRAME_SAMPLES/2,&codec);
        }
        if(mbedtls_base64_encode((unsigned char *)encoded,sizeof(encoded),&bytes,compress?packed:(unsigned char *)frame.pcm,compress?sizeof(packed):FRAME_BYTES))continue;
        encoded[bytes]=0;
        atomic_store(&sender_stage,2);
        cJSON *p=cJSON_CreateObject();cJSON_AddStringToObject(p,"data",encoded);
        cJSON_AddNumberToObject(p,"seq",sequence);cJSON_AddNumberToObject(p,"captureEpoch",frame.epoch);
        if(compress){cJSON_AddStringToObject(p,"codec","ima-adpcm");cJSON_AddNumberToObject(p,"predictor",predictor);cJSON_AddNumberToObject(p,"stepIndex",index);}
        else {cJSON_AddBoolToObject(p,"speech",frame.speech);cJSON_AddNumberToObject(p,"sampleRate",16000);}
        atomic_store(&sender_stage,3);emit("audio/chunk",p);
        unsigned elapsed=now_ms()-atomic_load(&sender_started);if(elapsed>atomic_load(&sender_max_ms))atomic_store(&sender_max_ms,elapsed);
        atomic_store(&sender_stage,4);
    }
}
static void playback_task(void *argument) {
    (void)argument;
    play_frame_t frame;
    int16_t *stereo=io_buffers->tx;
    tone_t tone={0};unsigned remaining=0;float phase=0;
    for (;;) {
        bool voice=s3_audio_active();bool queued=false;
        uint32_t epoch=atomic_load(&capture_epoch);
        if(voice) {
            if(now_ms()-atomic_load(&host_last_ms)>2000){audio_failure("host_timeout");continue;}
            int result=esp_codec_dev_read(microphone,io_buffers->rx,FRAME_BYTES*2);
            if(result!=ESP_CODEC_DEV_OK){atomic_store(&last_codec_error,result);atomic_fetch_add(&codec_errors,1);audio_failure("microphone_read");continue;}
            if(!s3_audio_active()||epoch!=atomic_load(&capture_epoch))continue;
            unsigned peak=0;
            for(unsigned i=0;i<FRAME_SAMPLES;++i){int sample=((int)io_buffers->rx[i*2]+io_buffers->rx[i*2+1])/2;io_buffers->input.mic[i]=sample;unsigned magnitude=sample<0?-sample:sample;if(magnitude>peak)peak=magnitude;}
            atomic_store(&mic_peak,peak);
            remaining=0;xQueueReset(tones);
            queued=xQueueReceive(playback,&frame,0)==pdTRUE;
            if(!queued || frame.epoch!=atomic_load(&play_epoch))memset(frame.pcm,0,sizeof(frame.pcm));
        } else {
            if(!remaining&&xQueueReceive(tones,&tone,0)==pdTRUE){remaining=tone.ms*16;phase=0;}
            if(!remaining){vTaskDelay(pdMS_TO_TICKS(10));continue;}
            for(unsigned i=0;i<FRAME_SAMPLES;++i) {
                float envelope=remaining<160?remaining/160.f:1.f;
                frame.pcm[i]=remaining?(int16_t)(sinf(phase)*tone.volume*90*envelope):0;
                if(remaining)--remaining;
                phase+=6.283185307f*tone.hz/16000.f;if(phase>=6.283185307f)phase-=6.283185307f;
            }
        }
        /* The reference is the exact PCM submitted to the speaker, including
         * silence and excluding all cancelled generations. */
        for(unsigned i=0;i<FRAME_SAMPLES;++i)stereo[i*2]=stereo[i*2+1]=frame.pcm[i];
        if(esp_codec_dev_write(speaker,stereo,FRAME_BYTES*2)!=ESP_CODEC_DEV_OK) {
            atomic_fetch_add(&codec_errors,1);audio_failure("speaker_write");continue;
        }
        if(queued)atomic_fetch_add(&played_frames,1);
        if(voice&&s3_audio_active()&&epoch==atomic_load(&capture_epoch)) {
            io_buffers->input.epoch=epoch;memcpy(io_buffers->input.reference,frame.pcm,FRAME_BYTES);
            if(xQueueSend(capture_input,&io_buffers->input,0)!=pdTRUE){atomic_fetch_add(&dsp_input_errors,1);audio_failure("dsp_input_overflow");continue;}
            atomic_fetch_add(&io_frames,1);
        }
    }
}
void s3_audio_tone(int hz,int milliseconds,int volume) {
    if(!s3_audio_ready()||s3_audio_active()||hz<20||hz>5000||milliseconds<1||milliseconds>2000||volume<0||volume>100)return;
    tone_t tone={hz,milliseconds,volume};(void)xQueueSend(tones,&tone,0);
}
esp_err_t s3_audio_init(s3_emit_fn send,void *context) {
    transport=send;transport_context=context;
    i2c_master_bus_handle_t bus=s3_board_i2c();
    if(!bus)return ESP_ERR_INVALID_STATE;
    if(i2c_master_probe(bus,0x18,100)!=ESP_OK || i2c_master_probe(bus,0x40,100)!=ESP_OK)return ESP_ERR_NOT_FOUND;
    i2s_chan_handle_t tx,rx;
    i2s_chan_config_t chan=I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1,I2S_ROLE_MASTER);
    chan.auto_clear=true;chan.dma_desc_num=4;chan.dma_frame_num=160;
    ESP_ERROR_CHECK(i2s_new_channel(&chan,&tx,&rx));
    const i2s_std_config_t i2s={
        .clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG(16000),
        .slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_STEREO),
        .gpio_cfg={.mclk=42,.bclk=9,.ws=45,.dout=8,.din=10},
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx,&i2s));
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(rx,&i2s));
    ESP_ERROR_CHECK(i2s_channel_enable(tx));ESP_ERROR_CHECK(i2s_channel_enable(rx));
    audio_codec_i2s_cfg_t data_cfg={.port=I2S_NUM_1,.rx_handle=rx,.tx_handle=tx};
    const audio_codec_data_if_t *data=audio_codec_new_i2s_data(&data_cfg);
    const audio_codec_gpio_if_t *gpio=audio_codec_new_gpio();
    audio_codec_i2c_cfg_t spk_i2c={.port=I2C_NUM_1,.addr=ES8311_CODEC_DEFAULT_ADDR,.bus_handle=bus};
    const audio_codec_ctrl_if_t *spk_ctrl=audio_codec_new_i2c_ctrl(&spk_i2c);
    es8311_codec_cfg_t sc={.ctrl_if=spk_ctrl,.gpio_if=gpio,.codec_mode=ESP_CODEC_DEV_WORK_MODE_DAC,
        .pa_pin=46,.use_mclk=true,.hw_gain={.pa_voltage=5,.codec_dac_voltage=3.3}};
    const audio_codec_if_t *spk_codec=es8311_codec_new(&sc);
    esp_codec_dev_cfg_t sd={.dev_type=ESP_CODEC_DEV_TYPE_OUT,.codec_if=spk_codec,.data_if=data};
    speaker=esp_codec_dev_new(&sd);
    audio_codec_i2c_cfg_t mic_i2c={.port=I2C_NUM_1,.addr=ES7210_CODEC_DEFAULT_ADDR,.bus_handle=bus};
    const audio_codec_ctrl_if_t *mic_ctrl=audio_codec_new_i2c_ctrl(&mic_i2c);
    es7210_codec_cfg_t mc={.ctrl_if=mic_ctrl};
    const audio_codec_if_t *mic_codec=es7210_codec_new(&mc);
    esp_codec_dev_cfg_t md={.dev_type=ESP_CODEC_DEV_TYPE_IN,.codec_if=mic_codec,.data_if=data};
    microphone=esp_codec_dev_new(&md);
    if(!data||!speaker||!microphone)return ESP_ERR_NO_MEM;
    esp_codec_dev_sample_info_t format={.sample_rate=16000,.channel=2,.bits_per_sample=16};
    if(esp_codec_dev_open(speaker,&format)!=ESP_CODEC_DEV_OK || esp_codec_dev_open(microphone,&format)!=ESP_CODEC_DEV_OK)return ESP_FAIL;
    esp_codec_dev_set_out_vol(speaker,45);esp_codec_dev_set_in_gain(microphone,30);
    void *storage=heap_caps_malloc(PLAY_DEPTH*sizeof(play_frame_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!storage)return ESP_ERR_NO_MEM;
    playback=xQueueCreateStatic(PLAY_DEPTH,sizeof(play_frame_t),storage,&playback_control);
    tones=xQueueCreate(8,sizeof(tone_t));if(!tones)return ESP_ERR_NO_MEM;
    if(!playback||!pet_p4_afe_init())return ESP_FAIL;
    void *out_storage=heap_caps_malloc(16*sizeof(capture_frame_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(out_storage)capture_output=xQueueCreateStatic(16,sizeof(capture_frame_t),out_storage,&capture_output_control);
    if(!capture_output)return ESP_ERR_NO_MEM;
    void *in_storage=heap_caps_malloc(8*sizeof(input_frame_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(in_storage)capture_input=xQueueCreateStatic(8,sizeof(input_frame_t),in_storage,&capture_input_control);
    io_buffers=heap_caps_calloc(1,sizeof(*io_buffers),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!capture_input||!io_buffers)return ESP_ERR_NO_MEM;
    capture_buffers=heap_caps_calloc(1,sizeof(*capture_buffers),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!capture_buffers)return ESP_ERR_NO_MEM;
    if(xTaskCreatePinnedToCore(capture_task,"s3-dsp",16384,NULL,12,&capture_handle,1)!=pdPASS)return ESP_ERR_NO_MEM;
    if(xTaskCreate(sender_task,"s3-audio-send",6144,NULL,8,&sender_handle)!=pdPASS)return ESP_ERR_NO_MEM;
    if(xTaskCreatePinnedToCore(playback_task,"s3-audio-io",8192,NULL,14,&io_handle,0)!=pdPASS)return ESP_ERR_NO_MEM;
    atomic_store(&initialized,true);return ESP_OK;
}
void s3_audio_request_toggle(void) {
    cJSON *p=cJSON_CreateObject();
    cJSON_AddStringToObject(p,"action","system_dictation");
    cJSON_AddBoolToObject(p,"active",s3_audio_active());
    emit("input/action",p);
}
void s3_audio_request_key(bool down) {
    cJSON *p=cJSON_CreateObject();
    cJSON_AddStringToObject(p,"action",down?"voice_key_down":"voice_key_up");
    emit("input/action",p);
}
bool s3_audio_route(const char *line,size_t length,s3_emit_fn reply_send,void *reply_ctx,bool wired) {
    cJSON *root=cJSON_ParseWithLength(line,length);
    if(!cJSON_IsObject(root)){cJSON_Delete(root);return false;}
    const cJSON *topic=cJSON_GetObjectItemCaseSensitive(root,"topic");
    const cJSON *p=cJSON_GetObjectItemCaseSensitive(root,"payload");
    if(!cJSON_IsString(topic)||strncmp(topic->valuestring,"audio/",6)){cJSON_Delete(root);return false;}
    const char *t=topic->valuestring;
    bool ok=cJSON_IsObject(p);const char *code="ok";
    portENTER_CRITICAL(&transport_lock);
    bool owner=transport==reply_send&&transport_context==reply_ctx;
    portEXIT_CRITICAL(&transport_lock);
    if(!ok) {code="invalid_payload";}
    else if(!strcmp(t,"audio/status")) {
        cJSON *s=status();const cJSON *id=cJSON_GetObjectItemCaseSensitive(p,"requestId");
        if(id)cJSON_AddItemToObject(s,"requestId",cJSON_Duplicate(id,true));
        reply_send("audio/status",s,reply_ctx);cJSON_Delete(s);
    }
    else if(!strcmp(t,"audio/start")&&cJSON_HasObjectItem(p,"codec")&&(!cJSON_IsString(cJSON_GetObjectItemCaseSensitive(p,"codec"))||
        (strcmp(cJSON_GetObjectItemCaseSensitive(p,"codec")->valuestring,"ima-adpcm")&&strcmp(cJSON_GetObjectItemCaseSensitive(p,"codec")->valuestring,"pcm_s16le")))){ok=false;code="unsupported_codec";}
    else if(!s3_audio_ready()) {ok=false;code="audio_unavailable";}
    else if(s3_audio_active()&&!owner&&strcmp(t,"audio/start")&&strcmp(t,"audio/stop")){ok=false;code="not_audio_owner";}
    else if(!strcmp(t,"audio/start")) {
        if(s3_audio_active()&&!owner&&!wired){ok=false;code="audio_busy";}
        else {
            if(s3_audio_active())stop();
            const cJSON *codec=cJSON_GetObjectItemCaseSensitive(p,"codec");
            atomic_store(&compressed_capture,cJSON_IsString(codec)&&!strcmp(codec->valuestring,"ima-adpcm"));
            s3_audio_set_preferred(reply_send,reply_ctx);atomic_fetch_add(&capture_epoch,1);
            atomic_store(&host_last_ms,now_ms());pet_p4_afe_reset_stream();atomic_store(&active,true);
        }
    } else if(!strcmp(t,"audio/stop")) {if(owner||wired)stop();else {ok=false;code="not_audio_owner";}}
    else if(!strcmp(t,"audio/keepalive")) {atomic_store(&host_last_ms,now_ms());}
    else if(!strcmp(t,"audio/play_begin")||!strcmp(t,"audio/play_flush")) {
        const cJSON *e=cJSON_GetObjectItemCaseSensitive(p,"epoch");
        if(cJSON_IsNumber(e)&&e->valuedouble>=1&&e->valuedouble<=UINT32_MAX) {
            atomic_store(&play_epoch,(unsigned)e->valuedouble);xQueueReset(playback);
        } else ok=false;
    } else if(!strcmp(t,"audio/play_chunk")) {
        const cJSON *encoded=cJSON_GetObjectItemCaseSensitive(p,"data");
        const cJSON *e=cJSON_GetObjectItemCaseSensitive(p,"epoch");
        play_frame_t f;size_t bytes=0;
        if(!s3_audio_active()||!cJSON_IsString(encoded)||strlen(encoded->valuestring)>900||!cJSON_IsNumber(e)
          ||e->valuedouble!=atomic_load(&play_epoch)
          ||mbedtls_base64_decode((unsigned char *)f.pcm,sizeof(f.pcm),&bytes,(unsigned char *)encoded->valuestring,strlen(encoded->valuestring))
          ||bytes!=FRAME_BYTES)ok=false;
        else {
            f.epoch=(unsigned)e->valuedouble;
            if(xQueueSend(playback,&f,0)!=pdTRUE){atomic_fetch_add(&queue_failures,1);ok=false;code="playback_full";}
            else atomic_store(&host_last_ms,now_ms());
        }
    } else if(!strcmp(t,"audio/play_end")) { /* Queue drains naturally. */ }
    else {ok=false;code="unsupported_audio_command";}
    if(!ok||cJSON_HasObjectItem(p,"requestId")) {
        cJSON *reply=cJSON_CreateObject();cJSON_AddStringToObject(reply,"requestTopic",t);
        cJSON_AddBoolToObject(reply,"ok",ok);cJSON_AddStringToObject(reply,"code",ok?"ok":code);
        cJSON_AddNumberToObject(reply,"captureEpoch",atomic_load(&capture_epoch));
        const cJSON *id=cJSON_GetObjectItemCaseSensitive(p,"requestId");
        if(id)cJSON_AddItemToObject(reply,"requestId",cJSON_Duplicate(id,true));
        reply_send("protocol/ack",reply,reply_ctx);cJSON_Delete(reply);
    }
    cJSON_Delete(root);return true;
}
