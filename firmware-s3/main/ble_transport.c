/* Bonded/encrypted application transport; this is not a Bluetooth audio profile. */
#include "ble_transport.h"
#include "bluetooth.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_att.h"
#include "os/os_mbuf.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "mbedtls/base64.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/stream_buffer.h"
#include "freertos/semphr.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const ble_uuid128_t s3_ble_service_uuid=BLE_UUID128_INIT(0x16,0x02,0x05,0x2e,0xd1,0x1a,0x2b,0x94,0x42,0x4d,0x4b,0x2c,0x00,0xa1,0xdf,0x88);
static const ble_uuid128_t rx_uuid=BLE_UUID128_INIT(0x16,0x02,0x05,0x2e,0xd1,0x1a,0x2b,0x94,0x42,0x4d,0x4b,0x2c,0x01,0xa1,0xdf,0x88);
static const ble_uuid128_t tx_uuid=BLE_UUID128_INIT(0x16,0x02,0x05,0x2e,0xd1,0x1a,0x2b,0x94,0x42,0x4d,0x4b,0x2c,0x02,0xa1,0xdf,0x88);
static const ble_uuid128_t info_uuid=BLE_UUID128_INIT(0x16,0x02,0x05,0x2e,0xd1,0x1a,0x2b,0x94,0x42,0x4d,0x4b,0x2c,0x03,0xa1,0xdf,0x88);
static atomic_uint connection=BLE_HS_CONN_HANDLE_NONE,failures;
static atomic_uint max_send_ms,retry_count;
static atomic_uint tx_octets=27,tx_phy=1;
static atomic_bool subscribed;
static uint16_t tx_handle;
static StreamBufferHandle_t input;
static StaticStreamBuffer_t input_control;
static SemaphoreHandle_t tx_mutex;
static s3_ble_dispatch_fn route;
static s3_ble_hello_fn hello_message;
static const char *board_id;
static bool authenticated(uint16_t handle){
    struct ble_gap_conn_desc d;
    return ble_gap_conn_find(handle,&d)==0&&d.sec_state.encrypted&&d.sec_state.authenticated;
}
unsigned s3_ble_mtu(void){unsigned c=atomic_load(&connection);return c==BLE_HS_CONN_HANDLE_NONE?0:ble_att_mtu(c);}
unsigned s3_ble_interval_us(void){struct ble_gap_conn_desc d;return ble_gap_conn_find(atomic_load(&connection),&d)==0?d.conn_itvl*1250:0;}
unsigned s3_ble_failures(void){return atomic_load(&failures);}
unsigned s3_ble_max_send_ms(void){return atomic_load(&max_send_ms);}
unsigned s3_ble_retries(void){return atomic_load(&retry_count);}
unsigned s3_ble_tx_octets(void){return atomic_load(&tx_octets);}
unsigned s3_ble_tx_phy(void){return atomic_load(&tx_phy);}
bool s3_ble_stream_ready(void){
    unsigned c=atomic_load(&connection);
    return c!=BLE_HS_CONN_HANDLE_NONE&&atomic_load(&subscribed)&&s3_bluetooth_advertising_allowed()&&authenticated(c)&&s3_ble_mtu()>=335;
}
static int access_value(uint16_t conn,uint16_t attr,struct ble_gatt_access_ctxt *ctx,void *arg){
    (void)attr;
    if(arg==(void *)1){
        char identity[112];int n=snprintf(identity,sizeof(identity),"{\"boardDeviceId\":\"%s\",\"protocol\":\"s3-ble-jsonl-v2\"}",board_id?board_id:"");
        return os_mbuf_append(ctx->om,identity,n)?BLE_ATT_ERR_INSUFFICIENT_RES:0;
    }
    if(!authenticated(conn))return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    if(ctx->op==BLE_GATT_ACCESS_OP_READ_CHR){const uint8_t version=1;return os_mbuf_append(ctx->om,&version,1)?BLE_ATT_ERR_INSUFFICIENT_RES:0;}
    if(!s3_bluetooth_advertising_allowed()||!input)return BLE_ATT_ERR_UNLIKELY;
    uint8_t bytes[512];uint16_t count=OS_MBUF_PKTLEN(ctx->om);
    if(count>sizeof(bytes)||os_mbuf_copydata(ctx->om,0,count,bytes))return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    atomic_store(&connection,conn);
    if(xStreamBufferSend(input,bytes,count,0)!=count){atomic_fetch_add(&failures,1);ble_gap_terminate(conn,BLE_ERR_REM_USER_CONN_TERM);return BLE_ATT_ERR_INSUFFICIENT_RES;}
    return 0;
}
static const struct ble_gatt_chr_def characteristics[]={
    {.uuid=&rx_uuid.u,.access_cb=access_value,.flags=BLE_GATT_CHR_F_WRITE|BLE_GATT_CHR_F_WRITE_NO_RSP|BLE_GATT_CHR_F_WRITE_ENC|BLE_GATT_CHR_F_WRITE_AUTHEN},
    {.uuid=&tx_uuid.u,.access_cb=access_value,.flags=BLE_GATT_CHR_F_READ|BLE_GATT_CHR_F_NOTIFY|BLE_GATT_CHR_F_READ_ENC|BLE_GATT_CHR_F_READ_AUTHEN,.val_handle=&tx_handle},
    {.uuid=&info_uuid.u,.access_cb=access_value,.arg=(void *)1,.flags=BLE_GATT_CHR_F_READ},
    {0}
};
static const struct ble_gatt_svc_def services[]={
    {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=&s3_ble_service_uuid.u,.characteristics=characteristics},{0}
};
void s3_ble_gap_event(struct ble_gap_event *event){
    switch(event->type){
        case BLE_GAP_EVENT_CONNECT:
            if(!event->connect.status){
                atomic_store(&connection,event->connect.conn_handle);
                struct ble_gap_upd_params p={.itvl_min=12,.itvl_max=24,.latency=0,.supervision_timeout=400};
                ble_gap_update_params(event->connect.conn_handle,&p);
                ble_gap_set_data_len(event->connect.conn_handle,251,2120);
                ble_gap_security_initiate(event->connect.conn_handle);
            }break;
        case BLE_GAP_EVENT_DISCONNECT:atomic_store(&connection,BLE_HS_CONN_HANDLE_NONE);atomic_store(&subscribed,false);break;
        case BLE_GAP_EVENT_ENC_CHANGE:
            if(!event->enc_change.status&&authenticated(event->enc_change.conn_handle)){
                s3_bluetooth_pairing_complete();
                int dl=ble_gap_set_data_len(event->enc_change.conn_handle,251,2120);
                int phy=ble_gap_set_prefered_le_phy(event->enc_change.conn_handle,BLE_GAP_LE_PHY_2M_MASK,BLE_GAP_LE_PHY_2M_MASK,0);
                ESP_LOGI("s3-ble","encrypted link data length request=%d phy request=%d",dl,phy);
            }
            break;
        case BLE_GAP_EVENT_DATA_LEN_CHG:atomic_store(&tx_octets,event->data_len_chg.max_tx_octets);break;
        case BLE_GAP_EVENT_PHY_UPDATE_COMPLETE:
            if(!event->phy_updated.status)atomic_store(&tx_phy,event->phy_updated.tx_phy);
            break;
        case BLE_GAP_EVENT_SUBSCRIBE:
            if(event->subscribe.attr_handle==tx_handle){atomic_store(&connection,event->subscribe.conn_handle);atomic_store(&subscribed,event->subscribe.cur_notify);}
            break;
        default:break;
    }
}
static int notify_bytes(unsigned conn,const uint8_t *bytes,size_t count){
    int result=BLE_HS_ENOTCONN;
    for(unsigned retry=0;retry<100&&s3_ble_stream_ready();++retry){
        struct os_mbuf *om=ble_hs_mbuf_from_flat(bytes,count);
        result=om?ble_gatts_notify_custom(conn,tx_handle,om):BLE_HS_ENOMEM;
        if(!result)return 0;
        if(result!=BLE_HS_ENOMEM&&result!=BLE_HS_EAGAIN)break;
        atomic_fetch_add(&retry_count,1);
        vTaskDelay(1);
    }
    return result;
}
static void put_u32(uint8_t *bytes,uint32_t value){for(unsigned i=0;i<4;++i)bytes[i]=value>>(8*i);}
void s3_ble_send(const char *topic,const cJSON *payload,void *context){
    (void)context;if(!s3_ble_stream_ready()||!tx_mutex)return;
    /* A self-contained 40ms IMA frame fits one notification. The host converts
     * this envelope back to audio/chunk JSON before handing it to the bridge. */
    if(!strcmp(topic,"audio/chunk")){
        const cJSON *data=cJSON_GetObjectItemCaseSensitive(payload,"data"),*codec=cJSON_GetObjectItemCaseSensitive(payload,"codec");
        if(cJSON_IsString(data)&&cJSON_IsString(codec)&&!strcmp(codec->valuestring,"ima-adpcm")){
            uint8_t packet[332]={0xa0};size_t decoded=0;
            if(mbedtls_base64_decode(packet+12,320,&decoded,(const unsigned char *)data->valuestring,strlen(data->valuestring))||decoded!=320)return;
            put_u32(packet+1,(uint32_t)cJSON_GetObjectItemCaseSensitive(payload,"captureEpoch")->valuedouble);
            put_u32(packet+5,(uint32_t)cJSON_GetObjectItemCaseSensitive(payload,"seq")->valuedouble);
            int predictor=cJSON_GetObjectItemCaseSensitive(payload,"predictor")->valueint;
            packet[9]=(uint16_t)predictor;packet[10]=(uint16_t)predictor>>8;
            packet[11]=cJSON_GetObjectItemCaseSensitive(payload,"stepIndex")->valueint;
            if(xSemaphoreTake(tx_mutex,pdMS_TO_TICKS(100))!=pdTRUE)return;
            unsigned conn=atomic_load(&connection);int64_t began=esp_timer_get_time();int rc=notify_bytes(conn,packet,sizeof(packet));
            unsigned elapsed=(esp_timer_get_time()-began)/1000;if(elapsed>atomic_load(&max_send_ms))atomic_store(&max_send_ms,elapsed);
            xSemaphoreGive(tx_mutex);
            if(rc){ESP_LOGW("s3-ble","audio notify failed rc=%d",rc);atomic_fetch_add(&failures,1);ble_gap_terminate(conn,BLE_ERR_REM_USER_CONN_TERM);}
            return;
        }
    }
    cJSON *root=cJSON_CreateObject();cJSON_AddStringToObject(root,"topic",topic);cJSON_AddItemToObject(root,"payload",cJSON_Duplicate(payload,true));
    char *line=cJSON_PrintUnformatted(root);cJSON_Delete(root);if(!line)return;
    size_t length=strlen(line);
    if(length>S3_LINE_MAX){free(line);return;}
    if(xSemaphoreTake(tx_mutex,pdMS_TO_TICKS(100))!=pdTRUE){free(line);return;}
    bool ok=true;unsigned conn=atomic_load(&connection);size_t offset=0;int last_error=0;
    while(offset<=length&&s3_ble_stream_ready()){
        /* Keep ATT + L2CAP headers inside one 255-byte HCI ACL buffer. */
        uint8_t chunk[244];size_t maximum=s3_ble_mtu()-3;if(maximum>sizeof(chunk))maximum=sizeof(chunk);
        size_t n=length-offset;if(n>maximum)n=maximum;
        if(n)memcpy(chunk,line+offset,n);
        if(offset+n==length&&n<maximum){chunk[n++]='\n';}
        last_error=notify_bytes(conn,chunk,n);
        if(last_error){ok=false;break;}
        if(offset+n>length){offset=length+1;break;}offset+=n;
    }
    if(offset<=length)ok=false;
    xSemaphoreGive(tx_mutex);free(line);
    if(!ok){ESP_LOGW("s3-ble","notify failed topic=%s rc=%d offset=%u length=%u",topic,last_error,(unsigned)offset,(unsigned)length);atomic_fetch_add(&failures,1);ble_gap_terminate(conn,BLE_ERR_REM_USER_CONN_TERM);}
}
static void transport_task(void *arg){
    (void)arg;char *line=heap_caps_malloc(S3_LINE_MAX+1,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!line){vTaskDelete(NULL);return;}
    size_t used=0;bool discard=false;uint8_t bytes[256];int64_t next_hello=0;
    for(;;){
        size_t n=xStreamBufferReceive(input,bytes,sizeof(bytes),pdMS_TO_TICKS(20));
        if(!s3_ble_stream_ready()){used=0;discard=false;next_hello=0;continue;}
        for(size_t i=0;i<n;++i){
            if(bytes[i]=='\n'){
                if(used&&!discard){line[used]=0;route(line,used,s3_ble_send,NULL,false);}used=0;discard=false;
            }else if(!discard){if(used==S3_LINE_MAX){used=0;discard=true;}else line[used++]=(char)bytes[i];}
        }
        int64_t now=esp_timer_get_time()/1000;
        if(now>=next_hello&&hello_message){
            if(!next_hello)hello_message(s3_ble_send,NULL);
            else {cJSON *p=cJSON_CreateObject();cJSON_AddBoolToObject(p,"connected",true);s3_ble_send("hello",p,NULL);cJSON_Delete(p);}
            next_hello=now+2000;
        }
    }
}
void s3_ble_prepare(s3_ble_dispatch_fn dispatch,s3_ble_hello_fn hello,const char *id){route=dispatch;hello_message=hello;board_id=id;}
esp_err_t s3_ble_register(void){
    if(!route||!board_id)return ESP_ERR_INVALID_STATE;
    uint8_t *storage=heap_caps_malloc(4097,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!storage)return ESP_ERR_NO_MEM;
    input=xStreamBufferCreateStatic(4096,1,storage,&input_control);tx_mutex=xSemaphoreCreateMutex();
    if(!input||!tx_mutex)return ESP_ERR_NO_MEM;
    int rc=ble_gatts_count_cfg(services);if(!rc)rc=ble_gatts_add_svcs(services);
    if(rc)return ESP_FAIL;
    if(xTaskCreate(transport_task,"s3-ble-data",6144,NULL,6,NULL)!=pdPASS)return ESP_ERR_NO_MEM;
    return ESP_OK;
}
