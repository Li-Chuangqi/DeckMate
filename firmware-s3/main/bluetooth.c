/* Standard bonded BLE HID keyboard. Short/double/long KEY3 actions are stored
 * as HID usage + modifier pairs, compatible with the original shortcut model. */
#include "bluetooth.h"
#include "ble_transport.h"
#include "esp_hid_gap.h"
#include "esp_hidd.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_pthread.h"
#include <pthread.h>
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs.h"
#include "freertos/queue.h"
#include <stdatomic.h>
#include <string.h>
typedef struct {uint8_t modifier,key;} chord_t;
static chord_t bindings[3]={{8,6},{8,25},{8,4}};
static atomic_bool enabled,connected;
static atomic_bool usb_preferred,auto_switch=true;
static atomic_int passkey=-1;
static atomic_uint_fast64_t passkey_until;
static esp_hidd_dev_t *device;
static QueueHandle_t keys;
static atomic_bool initialized,worker_running,attempted;
static atomic_int init_error;
static atomic_uint init_stage;
void s3_bluetooth_disconnect_peer(void);
/* The SDK example's subscription hook launches its automatic typing demo.
 * This port sends keys only from explicit device input through key_task. */
void ble_hid_task_start_up(void) {}
static const uint8_t report_map[]={
    0x05,0x01,0x09,0x06,0xa1,0x01,0x85,0x01,
    0x05,0x07,0x19,0xe0,0x29,0xe7,0x15,0x00,0x25,0x01,0x75,0x01,0x95,0x08,0x81,0x02,
    0x95,0x01,0x75,0x08,0x81,0x01,
    0x95,0x05,0x75,0x01,0x05,0x08,0x19,0x01,0x29,0x05,0x91,0x02,
    0x95,0x01,0x75,0x03,0x91,0x01,
    0x95,0x06,0x75,0x08,0x15,0x00,0x25,0x65,0x05,0x07,0x19,0x00,0x29,0x65,0x81,0x00,0xc0};
static esp_hid_raw_report_map_t maps[]={{.data=report_map,.len=sizeof(report_map)}};
static esp_hid_device_config_t configuration={.vendor_id=0x303a,.product_id=0x4001,.version=0x0100,
    .device_name="HachimiDock-S3",.manufacturer_name="HachimoDock S3 port",
    .serial_number="S3-AMOLED-216",.report_maps=maps,.report_maps_len=1};
bool s3_bluetooth_advertising_allowed(void) {return atomic_load(&enabled)&&!atomic_load(&usb_preferred);}
bool s3_bluetooth_enabled(void) {return atomic_load(&enabled);}
bool s3_bluetooth_connected(void) {return atomic_load(&enabled)&&atomic_load(&connected);}
void s3_bluetooth_passkey(uint32_t key) {
    atomic_store(&passkey,(int)key);atomic_store(&passkey_until,esp_timer_get_time()/1000+60000);
}
void s3_bluetooth_pairing_complete(void){atomic_store(&passkey,-1);atomic_store(&passkey_until,0);}
int32_t s3_bluetooth_pairing_code(void) {
    return (uint64_t)(esp_timer_get_time()/1000)<atomic_load(&passkey_until) ? atomic_load(&passkey) : -1;
}
static void callback(void *arg,esp_event_base_t base,int32_t event,void *data) {
    (void)arg;(void)base;(void)data;
    if(event==ESP_HIDD_START_EVENT)esp_hid_ble_gap_adv_start();
    else if(event==ESP_HIDD_CONNECT_EVENT){atomic_store(&connected,true);atomic_store(&passkey,-1);}
    else if(event==ESP_HIDD_DISCONNECT_EVENT){atomic_store(&connected,false);esp_hid_ble_gap_adv_start();}
}
static void host_task(void *arg) {(void)arg;nimble_port_run();nimble_port_freertos_deinit();}
static void key_task(void *arg) {
    (void)arg;chord_t chord;
    for(;;)if(xQueueReceive(keys,&chord,portMAX_DELAY)==pdTRUE&&s3_bluetooth_connected()) {
        uint8_t report[8]={chord.modifier,0,chord.key};
        esp_hidd_dev_input_set(device,0,1,report,sizeof(report));
        vTaskDelay(pdMS_TO_TICKS(30));memset(report,0,sizeof(report));
        esp_hidd_dev_input_set(device,0,1,report,sizeof(report));
    }
}
void ble_store_config_init(void);
static void stage(unsigned value) {atomic_store(&init_stage,value);ESP_LOGW("s3-hid","initialization stage %u",value);}
static esp_err_t start_core(void) {
    if(initialized)return ble_gap_adv_active()?ESP_OK:esp_hid_ble_gap_adv_start();
    esp_err_t result=esp_event_loop_create_default();
    if(result!=ESP_OK&&result!=ESP_ERR_INVALID_STATE)return result;
    stage(1);
    if((result=esp_hid_gap_init(HIDD_BLE_MODE))!=ESP_OK)return result;
    stage(2);
    if((result=esp_hid_ble_gap_adv_init(ESP_HID_APPEARANCE_KEYBOARD,configuration.device_name))!=ESP_OK)return result;
    stage(3);
    if((result=esp_hidd_dev_init(&configuration,ESP_HID_TRANSPORT_BLE,callback,&device))!=ESP_OK)return result;
    if((result=s3_ble_register())!=ESP_OK)return result;
    ble_store_config_init();ble_hs_cfg.store_status_cb=ble_store_util_status_rr;
    keys=xQueueCreate(8,sizeof(chord_t));
    if(!keys||xTaskCreate(key_task,"s3-hid-keys",3072,NULL,4,NULL)!=pdPASS)return ESP_ERR_NO_MEM;
    stage(4);result=esp_nimble_enable(host_task);
    if(result==ESP_OK)initialized=true;
    return result;
}
static esp_err_t save_enabled(void) {
    nvs_handle_t nvs;esp_err_t result=nvs_open("hs3_hid",NVS_READWRITE,&nvs);
    if(result==ESP_OK){result=nvs_set_u8(nvs,"enabled",atomic_load(&enabled));if(result==ESP_OK)result=nvs_set_u8(nvs,"auto",atomic_load(&auto_switch));if(result==ESP_OK)result=nvs_commit(nvs);nvs_close(nvs);}
    return result;
}
static void *initialize_thread(void *unused) {
    (void)unused;
    esp_err_t result=start_core();atomic_store(&init_error,result);
    if(result!=ESP_OK)atomic_store(&enabled,false);
    if(result==ESP_OK&&!atomic_load(&enabled)){s3_bluetooth_disconnect_peer();ble_gap_adv_stop();}
    if(result==ESP_OK)stage(5);
    (void)save_enabled();atomic_store(&worker_running,false);return NULL;
}
static esp_err_t start(void) {
    if(atomic_exchange(&worker_running,true)){atomic_store(&enabled,true);return ESP_OK;}
    if(atomic_load(&attempted)&&!atomic_load(&initialized)){atomic_store(&worker_running,false);return atomic_load(&init_error)?atomic_load(&init_error):ESP_FAIL;}
    if(initialized&&atomic_load(&enabled)){atomic_store(&worker_running,false);return ESP_OK;}
    atomic_store(&enabled,true);atomic_store(&attempted,true);
    esp_pthread_cfg_t cfg=esp_pthread_get_default_config();
    cfg.stack_size=16*1024;cfg.prio=5;cfg.thread_name="s3-hid-init";cfg.pin_to_core=0;
    esp_err_t result=esp_pthread_set_cfg(&cfg);pthread_t thread;
    if(result==ESP_OK&&pthread_create(&thread,NULL,initialize_thread,NULL)==0){pthread_detach(thread);return ESP_OK;}
    atomic_store(&enabled,false);atomic_store(&worker_running,false);atomic_store(&init_error,ESP_ERR_NO_MEM);return ESP_ERR_NO_MEM;
}
void s3_bluetooth_init(void) {
    nvs_handle_t nvs;uint8_t restore=0;
    if(nvs_open("hs3_hid",NVS_READONLY,&nvs)==ESP_OK) {
        chord_t saved[3];size_t bytes=sizeof(saved);
        if(nvs_get_blob(nvs,"bindings",saved,&bytes)==ESP_OK&&bytes==sizeof(saved)) {
            bool valid=true;for(unsigned i=0;i<3;++i)if(saved[i].key<4||saved[i].key>101)valid=false;
            if(valid)memcpy(bindings,saved,sizeof(bindings));
        }
        uint8_t automatic=1;nvs_get_u8(nvs,"auto",&automatic);atomic_store(&auto_switch,automatic);
        nvs_get_u8(nvs,"enabled",&restore);nvs_close(nvs);
    }
    if((restore||atomic_load(&auto_switch))&&start()!=ESP_OK)atomic_store(&enabled,false);
}
void s3_bluetooth_tick(uint64_t now,bool usb_healthy) {
    static uint64_t next;
    if(now<next)return;
    next=now+200;
    bool suppress=atomic_load(&auto_switch)&&usb_healthy;
    atomic_store(&usb_preferred,suppress);
    if(!atomic_load(&initialized))return;
    if(suppress){
        if(s3_bluetooth_connected())s3_bluetooth_disconnect_peer();
        if(ble_gap_adv_active())ble_gap_adv_stop();
    }else if(s3_bluetooth_advertising_allowed()&&!s3_bluetooth_connected()&&!ble_gap_adv_active())esp_hid_ble_gap_adv_start();
}
bool s3_bluetooth_key(unsigned gesture) {
    if(!s3_bluetooth_connected()||gesture>=3)return false;
    (void)xQueueSend(keys,&bindings[gesture],0);return true;
}
static cJSON *status(void) {
    cJSON *p=cJSON_CreateObject();
    cJSON_AddBoolToObject(p,"enabled",atomic_load(&enabled));
    cJSON_AddBoolToObject(p,"connected",atomic_load(&connected));
    cJSON_AddBoolToObject(p,"initializing",atomic_load(&worker_running));
    cJSON_AddBoolToObject(p,"advertising",initialized&&ble_gap_adv_active());
    cJSON_AddBoolToObject(p,"autoSwitch",atomic_load(&auto_switch));
    cJSON_AddBoolToObject(p,"usbPreferred",atomic_load(&usb_preferred));
    cJSON_AddBoolToObject(p,"streamReady",s3_ble_stream_ready());
    cJSON_AddNumberToObject(p,"streamMtu",s3_ble_mtu());
    cJSON_AddNumberToObject(p,"streamIntervalUs",s3_ble_interval_us());
    cJSON_AddNumberToObject(p,"streamFailures",s3_ble_failures());
    cJSON_AddNumberToObject(p,"streamMaxSendMs",s3_ble_max_send_ms());
    cJSON_AddNumberToObject(p,"streamRetries",s3_ble_retries());
    cJSON_AddNumberToObject(p,"streamTxOctets",s3_ble_tx_octets());
    cJSON_AddNumberToObject(p,"streamTxPhy",s3_ble_tx_phy());
    cJSON_AddNumberToObject(p,"pairingCode",s3_bluetooth_pairing_code());
    cJSON_AddNumberToObject(p,"initStage",atomic_load(&init_stage));
    cJSON_AddStringToObject(p,"initError",esp_err_to_name(atomic_load(&init_error)));
    cJSON_AddStringToObject(p,"name",configuration.device_name);
    cJSON *array=cJSON_AddArrayToObject(p,"bindings");
    for(unsigned i=0;i<3;++i){cJSON *v=cJSON_CreateObject();cJSON_AddNumberToObject(v,"modifier",bindings[i].modifier);cJSON_AddNumberToObject(v,"key",bindings[i].key);cJSON_AddItemToArray(array,v);}
    return p;
}
bool s3_bluetooth_route(const char *line,size_t length,s3_emit_fn emit,void *ctx) {
    cJSON *root=cJSON_ParseWithLength(line,length);
    const cJSON *t=cJSON_GetObjectItemCaseSensitive(root,"topic"),*p=cJSON_GetObjectItemCaseSensitive(root,"payload");
    if(!cJSON_IsString(t)||strncmp(t->valuestring,"bluetooth/",10)){cJSON_Delete(root);return false;}
    bool ok=cJSON_IsObject(p);esp_err_t result=ESP_OK;
    if(ok&&!strcmp(t->valuestring,"bluetooth/config")) {
        const cJSON *array=cJSON_GetObjectItemCaseSensitive(p,"bindings");
        chord_t proposed[3];memcpy(proposed,bindings,sizeof(proposed));
        if(array) {
            if(!cJSON_IsArray(array)||cJSON_GetArraySize(array)!=3)ok=false;
            else for(unsigned i=0;i<3;++i) {
                const cJSON *v=cJSON_GetArrayItem(array,i),*m=cJSON_GetObjectItemCaseSensitive(v,"modifier"),*k=cJSON_GetObjectItemCaseSensitive(v,"key");
                if(!cJSON_IsNumber(m)||!cJSON_IsNumber(k)||m->valuedouble<0||m->valuedouble>255||k->valuedouble<4||k->valuedouble>101||m->valuedouble!=m->valueint||k->valuedouble!=k->valueint)ok=false;
                else proposed[i]=(chord_t){m->valueint,k->valueint};
            }
        }
        if(ok) {
            memcpy(bindings,proposed,sizeof(bindings));
            nvs_handle_t nvs;
            result=nvs_open("hs3_hid",NVS_READWRITE,&nvs);
            if(result==ESP_OK){result=nvs_set_blob(nvs,"bindings",bindings,sizeof(bindings));if(result==ESP_OK)result=nvs_commit(nvs);nvs_close(nvs);}
            const cJSON *enable=cJSON_GetObjectItemCaseSensitive(p,"enabled");
            const cJSON *automatic=cJSON_GetObjectItemCaseSensitive(p,"autoSwitch");
            if(cJSON_IsBool(automatic))atomic_store(&auto_switch,cJSON_IsTrue(automatic));
            else if(cJSON_IsBool(enable))atomic_store(&auto_switch,cJSON_IsTrue(enable));
            if(cJSON_IsTrue(enable)&&result==ESP_OK)result=start();
            else if(cJSON_IsFalse(enable)) {atomic_store(&enabled,false);if(initialized){s3_bluetooth_disconnect_peer();ble_gap_adv_stop();}}
            ok=result==ESP_OK;
            if(!ok)atomic_store(&enabled,false);
            if(ok&&!atomic_load(&worker_running))ok=save_enabled()==ESP_OK;
        }
    } else if(ok&&strcmp(t->valuestring,"bluetooth/status"))ok=false;
    cJSON *reply=status();cJSON_AddBoolToObject(reply,"ok",ok);
    const cJSON *request=cJSON_GetObjectItemCaseSensitive(p,"requestId");
    if(request)cJSON_AddItemToObject(reply,"requestId",cJSON_Duplicate(request,true));
    emit("bluetooth/status",reply,ctx);cJSON_Delete(reply);cJSON_Delete(root);return true;
}
