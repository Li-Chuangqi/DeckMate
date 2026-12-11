/* Native S3 Wi-Fi. Pair keys are delivered only on wired USB. LAN records use
 * fresh session keys, HMAC mutual authentication and AES-256-GCM with ordered
 * direction-specific nonces. No service API credentials are stored here. */
#include "network.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_random.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "nvs.h"
#include "psa/crypto.h"
#include "mbedtls/base64.h"
#include "mbedtls/platform_util.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "lwip/sockets.h"
#include "lwip/tcp.h"
#include <stdatomic.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>

#define LAN_PORT 21345
static s3_dispatch_fn dispatch;
static s3_hello_fn announce;
static atomic_bool online,paired,lan_connected;
static atomic_bool bluetooth_priority;
static bool wifi_paused;
static bool initialized;
static uint8_t pair_key[32],boot_nonce[8];
static SemaphoreHandle_t tx_lock;
static int peer=-1;
static uint32_t tx_sequence;
static psa_key_id_t tx_key;
static esp_timer_handle_t retry_timer;
static esp_netif_t *station;

bool s3_network_online(void) {return atomic_load(&online);}
bool s3_network_ready(void) {return initialized;}
static void retry(void *arg) {(void)arg;if(!atomic_load(&bluetooth_priority))esp_wifi_connect();}
void s3_network_bluetooth_priority(bool active){
    if(!initialized||atomic_exchange(&bluetooth_priority,active)==active)return;
    if(retry_timer)esp_timer_stop(retry_timer);
    /* Stop the offline STA radio too: disconnect alone does not guarantee
     * cancellation of an in-flight channel scan on all IDF versions. */
    if(active&&!atomic_load(&online)){
        wifi_paused=esp_wifi_stop()==ESP_OK;
    }else if(!active&&wifi_paused){
        wifi_paused=false;esp_wifi_start();
        if(retry_timer)esp_timer_start_once(retry_timer,5000000);
    }else if(!active&&!atomic_load(&online)&&retry_timer){
        esp_timer_start_once(retry_timer,5000000);
    }
}
static void wifi_event(void *arg,esp_event_base_t base,int32_t id,void *data) {
    (void)arg;(void)data;
    if(base==IP_EVENT&&id==IP_EVENT_STA_GOT_IP)atomic_store(&online,true);
    if(base==WIFI_EVENT&&id==WIFI_EVENT_STA_DISCONNECTED) {
        atomic_store(&online,false);
        if(retry_timer){esp_timer_stop(retry_timer);if(!atomic_load(&bluetooth_priority))esp_timer_start_once(retry_timer,5000000);}
    }
}
static int exact(int fd,void *buffer,size_t bytes,bool write_data) {
    uint8_t *p=buffer;
    while(bytes) {
        int n=write_data ? send(fd,p,bytes,0) : recv(fd,p,bytes,0);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)return -1;
        p+=n;bytes-=n;
    }
    return 0;
}
static void word(uint8_t *p,uint32_t value) {p[0]=value>>24;p[1]=value>>16;p[2]=value>>8;p[3]=value;}
static uint32_t read_word(const uint8_t *p) {return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
static void nonce(uint8_t *out,unsigned direction,uint32_t sequence) {
    memset(out,0,12);word(out,direction);word(out+8,sequence);
}
static bool equal(const uint8_t *a,const uint8_t *b,size_t n) {
    uint8_t different=0;for(size_t i=0;i<n;++i)different|=a[i]^b[i];return different==0;
}
static bool hmac(const char *label,const uint8_t context[40],uint8_t out[32]) {
    uint8_t message[56];size_t length=strlen(label);
    memcpy(message,label,length);memcpy(message+length,context,40);
    psa_key_attributes_t attrs=PSA_KEY_ATTRIBUTES_INIT;psa_key_id_t id=0;size_t written=0;
    psa_set_key_type(&attrs,PSA_KEY_TYPE_HMAC);psa_set_key_usage_flags(&attrs,PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attrs,PSA_ALG_HMAC(PSA_ALG_SHA_256));
    bool ok=psa_import_key(&attrs,pair_key,32,&id)==PSA_SUCCESS;
    if(ok)ok=psa_mac_compute(id,PSA_ALG_HMAC(PSA_ALG_SHA_256),message,length+40,out,32,&written)==PSA_SUCCESS&&written==32;
    if(id)psa_destroy_key(id);
    psa_reset_key_attributes(&attrs);
    mbedtls_platform_zeroize(message,sizeof(message));
    return ok;
}
void s3_network_send(const char *topic,const cJSON *payload,void *ctx) {
    (void)ctx;
    if(!atomic_load(&lan_connected))return;
    cJSON *root=cJSON_CreateObject();cJSON_AddStringToObject(root,"topic",topic);
    cJSON_AddItemToObject(root,"payload",cJSON_Duplicate(payload,true));
    char *line=cJSON_PrintUnformatted(root);cJSON_Delete(root);
    if(!line)return;
    size_t length=strlen(line);
    if(!length||length>=S3_LINE_MAX){free(line);return;}
    uint8_t *cipher=heap_caps_malloc(length+17,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!cipher){free(line);return;}
    uint8_t header[8],iv[12];
    xSemaphoreTake(tx_lock,portMAX_DELAY);
    if(peer>=0&&tx_sequence!=UINT32_MAX) {
        word(header,tx_sequence);word(header+4,length+1);nonce(iv,2,tx_sequence++);
        line[length]='\n';
        size_t written=0;
        psa_status_t error=psa_aead_encrypt(tx_key,PSA_ALG_GCM,iv,12,header,8,
            (uint8_t *)line,length+1,cipher,length+17,&written);
        if(error!=PSA_SUCCESS||written!=length+17||exact(peer,header,8,true)||exact(peer,cipher,written,true))shutdown(peer,SHUT_RDWR);
    }
    xSemaphoreGive(tx_lock);
    free(cipher);free(line);
}
static bool authenticate(int fd,psa_key_id_t *rx) {
    uint8_t first[23],context[40],response[56],proof[32],expected[32],session[32];
    if(exact(fd,first,sizeof(first),false)||memcmp(first,"HS3LAN1",7))return false;
    memcpy(context,first+7,16);esp_fill_random(context+16,16);memcpy(context+32,boot_nonce,8);
    memcpy(response,context+16,24);if(!hmac("server",context,response+24))return false;
    if(exact(fd,response,sizeof(response),true)||exact(fd,proof,32,false))return false;
    if(!hmac("client",context,expected))return false;
    if(!equal(expected,proof,32))return false;
    if(!hmac("session",context,session))return false;
    psa_key_attributes_t attrs=PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attrs,PSA_KEY_TYPE_AES);psa_set_key_bits(&attrs,256);
    psa_set_key_usage_flags(&attrs,PSA_KEY_USAGE_ENCRYPT|PSA_KEY_USAGE_DECRYPT);psa_set_key_algorithm(&attrs,PSA_ALG_GCM);
    bool ok=psa_import_key(&attrs,session,32,rx)==PSA_SUCCESS;
    psa_reset_key_attributes(&attrs);
    xSemaphoreTake(tx_lock,portMAX_DELAY);
    if(ok){tx_key=*rx;peer=fd;tx_sequence=0;atomic_store(&lan_connected,true);}
    xSemaphoreGive(tx_lock);
    mbedtls_platform_zeroize(session,sizeof(session));mbedtls_platform_zeroize(proof,sizeof(proof));
    return ok;
}
static void serve(int fd) {
    struct timeval timeout={.tv_sec=2};
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
    setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
    int yes=1;setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&yes,sizeof(yes));
    psa_key_id_t rx=0;
    if(!authenticate(fd,&rx)){if(rx)psa_destroy_key(rx);return;}
    uint8_t *cipher=heap_caps_malloc(S3_LINE_MAX+16,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    char *plain=heap_caps_malloc(S3_LINE_MAX+1,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(cipher&&plain) {
        announce(s3_network_send,NULL);
        uint32_t sequence=0;
        while(atomic_load(&online)&&atomic_load(&paired)) {
            uint8_t header[8],iv[12];
            if(exact(fd,header,8,false))break;
            uint32_t incoming=read_word(header),length=read_word(header+4);
            if(incoming!=sequence||sequence==UINT32_MAX||!length||length>S3_LINE_MAX)break;
            ++sequence;
            if(exact(fd,cipher,length+16,false))break;
            nonce(iv,1,incoming);
            size_t written=0;
            if(psa_aead_decrypt(rx,PSA_ALG_GCM,iv,12,header,8,cipher,length+16,(uint8_t *)plain,S3_LINE_MAX,&written)!=PSA_SUCCESS||written!=length)break;
            plain[length]=0;
            if(plain[length-1]=='\n')--length;
            dispatch(plain,length,s3_network_send,NULL,false);
        }
    }
    free(cipher);free(plain);
    xSemaphoreTake(tx_lock,portMAX_DELAY);
    atomic_store(&lan_connected,false);peer=-1;tx_key=0;
    xSemaphoreGive(tx_lock);
    psa_destroy_key(rx);
}
static void server(void *arg) {
    (void)arg;
    for(;;) {
        if(!atomic_load(&online)||!atomic_load(&paired)){vTaskDelay(pdMS_TO_TICKS(500));continue;}
        int listener=socket(AF_INET,SOCK_STREAM,IPPROTO_IP);
        if(listener<0){vTaskDelay(pdMS_TO_TICKS(1000));continue;}
        int yes=1;setsockopt(listener,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof(yes));
        struct sockaddr_in address={.sin_family=AF_INET,.sin_port=htons(LAN_PORT),.sin_addr.s_addr=INADDR_ANY};
        if(bind(listener,(struct sockaddr *)&address,sizeof(address))||listen(listener,1)){close(listener);vTaskDelay(pdMS_TO_TICKS(1000));continue;}
        while(atomic_load(&online)&&atomic_load(&paired)) {
            fd_set read_set;FD_ZERO(&read_set);FD_SET(listener,&read_set);struct timeval timeout={.tv_sec=1};
            if(select(listener+1,&read_set,NULL,NULL,&timeout)<=0)continue;
            int fd=accept(listener,NULL,NULL);
            if(fd>=0){serve(fd);shutdown(fd,SHUT_RDWR);close(fd);}
        }
        close(listener);
    }
}
esp_err_t s3_network_init(s3_dispatch_fn route,s3_hello_fn hello) {
    dispatch=route;announce=hello;
    esp_err_t result=esp_netif_init();if(result!=ESP_OK)return result;
    result=esp_event_loop_create_default();if(result!=ESP_OK&&result!=ESP_ERR_INVALID_STATE)return result;
    station=esp_netif_create_default_wifi_sta();if(!station)return ESP_ERR_NO_MEM;
    wifi_init_config_t cfg=WIFI_INIT_CONFIG_DEFAULT();
    if((result=esp_wifi_init(&cfg))!=ESP_OK)return result;
    const esp_timer_create_args_t timer={.callback=retry,.name="s3-wifi-retry"};
    if((result=esp_timer_create(&timer,&retry_timer))!=ESP_OK)return result;
    esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,NULL);
    esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,NULL);
    tx_lock=xSemaphoreCreateMutex();if(!tx_lock)return ESP_ERR_NO_MEM;
    if(psa_crypto_init()!=PSA_SUCCESS)return ESP_FAIL;
    esp_fill_random(boot_nonce,sizeof(boot_nonce));
    nvs_handle_t nvs;
    if(nvs_open("hs3_lan",NVS_READONLY,&nvs)==ESP_OK){size_t size=32;atomic_store(&paired,nvs_get_blob(nvs,"pair_key",pair_key,&size)==ESP_OK&&size==32);nvs_close(nvs);}
    esp_wifi_set_mode(WIFI_MODE_STA);
    if((result=esp_wifi_start())!=ESP_OK)return result;
    wifi_config_t saved={0};
    if(esp_wifi_get_config(WIFI_IF_STA,&saved)==ESP_OK&&saved.sta.ssid[0])esp_wifi_connect();
    if(xTaskCreate(server,"s3-lan",12288,NULL,5,NULL)!=pdPASS)return ESP_ERR_NO_MEM;
    initialized=true;return ESP_OK;
}
static cJSON *status(void) {
    cJSON *p=cJSON_CreateObject();cJSON_AddBoolToObject(p,"ready",initialized);
    cJSON_AddBoolToObject(p,"online",atomic_load(&online));cJSON_AddBoolToObject(p,"paired",atomic_load(&paired));
    cJSON_AddBoolToObject(p,"bluetoothPriority",atomic_load(&bluetooth_priority));cJSON_AddBoolToObject(p,"wifiPaused",wifi_paused);
    cJSON_AddBoolToObject(p,"connected",atomic_load(&lan_connected));cJSON_AddNumberToObject(p,"port",LAN_PORT);
    esp_netif_ip_info_t ip;
    if(station&&esp_netif_get_ip_info(station,&ip)==ESP_OK){char address[20];snprintf(address,sizeof(address),IPSTR,IP2STR(&ip.ip));cJSON_AddStringToObject(p,"address",address);}
    cJSON_AddStringToObject(p,"protocol","hs3-lan-aes256gcm-v1");return p;
}
bool s3_network_route(const char *line,size_t length,s3_emit_fn emit,void *ctx,bool wired) {
    cJSON *root=cJSON_ParseWithLength(line,length);
    const cJSON *t=cJSON_GetObjectItemCaseSensitive(root,"topic"),*p=cJSON_GetObjectItemCaseSensitive(root,"payload");
    if(!cJSON_IsString(t)||strncmp(t->valuestring,"network/",8)){cJSON_Delete(root);return false;}
    bool ok=cJSON_IsObject(p)&&initialized;
    cJSON *reply=NULL;
    if(ok&&!strcmp(t->valuestring,"network/configure")&&wired) {
        const cJSON *ssid=cJSON_GetObjectItemCaseSensitive(p,"ssid"),*password=cJSON_GetObjectItemCaseSensitive(p,"password");
        ok=cJSON_IsString(ssid)&&strlen(ssid->valuestring)>0&&strlen(ssid->valuestring)<=32&&cJSON_IsString(password)&&strlen(password->valuestring)<=63;
        if(ok) {
            wifi_config_t cfg={0};memcpy(cfg.sta.ssid,ssid->valuestring,strlen(ssid->valuestring));memcpy(cfg.sta.password,password->valuestring,strlen(password->valuestring));
            cfg.sta.pmf_cfg.capable=true;
            esp_wifi_disconnect();
            ok=esp_wifi_set_config(WIFI_IF_STA,&cfg)==ESP_OK;
            if(ok)ok=esp_wifi_connect()==ESP_OK;
            mbedtls_platform_zeroize(&cfg,sizeof(cfg));
        }
    } else if(ok&&!strcmp(t->valuestring,"network/pair")&&wired) {
        if(!atomic_load(&paired)) {
            uint8_t fresh[32];esp_fill_random(fresh,sizeof(fresh));nvs_handle_t nvs;
            ok=nvs_open("hs3_lan",NVS_READWRITE,&nvs)==ESP_OK;
            if(ok){ok=nvs_set_blob(nvs,"pair_key",fresh,32)==ESP_OK&&nvs_commit(nvs)==ESP_OK;nvs_close(nvs);}
            if(ok){memcpy(pair_key,fresh,32);atomic_store(&paired,true);}mbedtls_platform_zeroize(fresh,sizeof(fresh));
        }
        reply=status();
        if(ok){unsigned char encoded[48];size_t written=0;mbedtls_base64_encode(encoded,sizeof(encoded),&written,pair_key,32);encoded[written]=0;cJSON_AddStringToObject(reply,"pairKey",(char *)encoded);mbedtls_platform_zeroize(encoded,sizeof(encoded));}
    } else if(ok&&!strcmp(t->valuestring,"network/unpair")&&wired) {
        nvs_handle_t nvs;ok=nvs_open("hs3_lan",NVS_READWRITE,&nvs)==ESP_OK;
        if(ok){ok=nvs_erase_key(nvs,"pair_key")==ESP_OK&&nvs_commit(nvs)==ESP_OK;nvs_close(nvs);}
        if(ok){atomic_store(&paired,false);xSemaphoreTake(tx_lock,portMAX_DELAY);if(peer>=0)shutdown(peer,SHUT_RDWR);xSemaphoreGive(tx_lock);mbedtls_platform_zeroize(pair_key,sizeof(pair_key));}
    } else if(ok&&strcmp(t->valuestring,"network/status"))ok=false;
    if(!reply)reply=status();
    cJSON_AddBoolToObject(reply,"ok",ok);
    const cJSON *request=cJSON_GetObjectItemCaseSensitive(p,"requestId");
    if(request)cJSON_AddItemToObject(reply,"requestId",cJSON_Duplicate(request,true));
    emit("network/status",reply,ctx);cJSON_Delete(reply);cJSON_Delete(root);return true;
}
