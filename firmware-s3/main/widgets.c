/* The upstream bounded Hachi WASM ABI on an S3, with a round-screen viewport.
 * All guest execution and LVGL access belong to the application/UI task.
 * Protocol tasks enqueue commands; guests have no filesystem or mic imports. */
#include "widgets.h"
#include "hachi_runtime.h"
#include "audio.h"
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "nvs.h"
#include "mbedtls/base64.h"
#include "psa/crypto.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define LIMIT 12
typedef struct {char id[25],title[97],file[33];} entry_t;
typedef struct {cJSON *root;s3_emit_fn emit;void *context;} command_t;
static entry_t catalog[LIMIT];
static unsigned count,selected,frames,failures;
static bool ready,running,dirty;
static char error[160];
static EXT_RAM_BSS_ATTR hachi_runtime_t runtime;
static hachi_saves_t saves,stored;
static void *pool;
static uint8_t *module;
static uint16_t *pixels;
static lv_obj_t *viewport,*image,*texts[HACHI_TEXT_LIMIT];
static lv_image_dsc_t picture;
static QueueHandle_t commands;
static uint64_t last_frame,last_save,last_touch;
static bool touching;
static unsigned builtin_count;
static FILE *upload;
static entry_t pending;
static size_t upload_size,upload_used;
static char upload_sha[65];
static uint64_t upload_deadline;
LV_FONT_DECLARE(pet_p4_font_cn_16);

static uint32_t hash(const void *data,size_t bytes) {
    const uint8_t *p=data;uint32_t result=2166136261u;
    while(bytes--)result=(result^*p++)*16777619u;
    return result;
}
static bool valid_id(const char *id) {
    if(!*id||strlen(id)>24)return false;
    for(const char *p=id;*p;++p)if(!((*p>='a'&&*p<='z')||(*p>='0'&&*p<='9')||*p=='-'||*p=='_'))return false;
    return true;
}
static bool save_catalog(void) {
    cJSON *list=cJSON_CreateArray();
    for(unsigned i=builtin_count;i<count;++i){cJSON *item=cJSON_CreateObject();cJSON_AddStringToObject(item,"id",catalog[i].id);cJSON_AddStringToObject(item,"title",catalog[i].title);cJSON_AddStringToObject(item,"file",catalog[i].file);cJSON_AddItemToArray(list,item);}
    char *json=cJSON_PrintUnformatted(list);cJSON_Delete(list);if(!json)return false;
    nvs_handle_t handle;bool ok=nvs_open("hs3_widgets",NVS_READWRITE,&handle)==ESP_OK;
    if(ok){ok=nvs_set_str(handle,"catalog",json)==ESP_OK&&nvs_commit(handle)==ESP_OK;nvs_close(handle);}
    free(json);return ok;
}
static void abort_upload(void) {
    if(upload){fclose(upload);upload=NULL;}
    unlink("/assets/upload.tmp");upload_used=upload_size=0;
}
static void save_key(char key[16]) {snprintf(key,16,"w%08lx",(unsigned long)hash(catalog[selected].id,strlen(catalog[selected].id)));}
static void persist(void) {
    if(!dirty||!running)return;
    nvs_handle_t handle;char key[16];save_key(key);
    if(nvs_open("hs3_widgets",NVS_READWRITE,&handle)==ESP_OK) {
        if(nvs_set_blob(handle,key,&saves,sizeof(saves))==ESP_OK&&nvs_commit(handle)==ESP_OK){stored=saves;dirty=false;}
        nvs_close(handle);
    }
}
void s3_widgets_close(void) {
    if(running){persist();hachi_close(&runtime);}
    running=false;touching=false;free(module);module=NULL;
    if(viewport)lv_obj_add_flag(viewport,LV_OBJ_FLAG_HIDDEN);
}
bool s3_widgets_running(void) {return running;}
unsigned s3_widgets_count(void) {return count;}
const char *s3_widgets_title(unsigned index) {return index<count?catalog[index].title:"";}
const char *s3_widgets_error(void) {return error;}
static int host_read(int kind,hachi_snapshot_t *out) {
    memset(out,0,sizeof(*out));
    if(kind==HACHI_HOST_MONOTONIC){out->time_ms=esp_timer_get_time()/1000;return HACHI_HOST_READY;}
    if(kind==HACHI_HOST_LOCAL){time_t now=time(NULL);if(now>1700000000){out->time_ms=(uint64_t)now*1000;out->value=480;return HACHI_HOST_READY;}}
    return HACHI_HOST_UNAVAILABLE;
}
static void effects(void) {
    for(unsigned i=0;i<runtime.tone_count;++i)s3_audio_tone(runtime.tones[i].hz,runtime.tones[i].ms,runtime.tones[i].volume);
    if(memcmp(&stored,&saves,sizeof(saves)))dirty=true;
}
static void guest_event(int type,int a,int b) {
    if(!running)return;
    if(!hachi_event_run(&runtime,type,a,b)){snprintf(error,sizeof(error),"组件运行中断");++failures;s3_widgets_close();return;}
    effects();
}
void s3_widgets_key(unsigned key) {if(key>=1&&key<=7){guest_event(4,key,0);guest_event(5,key,0);}}
static void touch_event(lv_event_t *event) {
    lv_indev_t *input=lv_event_get_indev(event);if(!input||!running)return;
    lv_point_t point;lv_indev_get_point(input,&point);
    int x=(point.x-64)*runtime.width/352,y=(point.y-108)*runtime.height/264;
    if(x<0)x=0;
    if(y<0)y=0;
    if(x>=runtime.width)x=runtime.width-1;
    if(y>=runtime.height)y=runtime.height-1;
    lv_event_code_t code=lv_event_get_code(event);uint64_t now=esp_timer_get_time()/1000;
    if(code==LV_EVENT_PRESSED){touching=true;last_touch=now;guest_event(1,x,y);}
    else if(code==LV_EVENT_PRESSING&&touching&&now-last_touch>=33){last_touch=now;guest_event(2,x,y);}
    else if(code==LV_EVENT_RELEASED&&touching){touching=false;guest_event(3,x,y);}
    else if(code==LV_EVENT_PRESS_LOST&&touching){touching=false;guest_event(6,x,y);}
}
bool s3_widgets_init(void) {
    commands=xQueueCreate(4,sizeof(command_t));if(!commands)return false;
    FILE *file=fopen("/assets/components.json","rb");if(!file)return false;
    char *metadata=malloc(8193);if(!metadata){fclose(file);return false;}
    size_t bytes=fread(metadata,1,8193,file);bool complete=bytes<=8192&&feof(file);fclose(file);
    if(!complete){free(metadata);return false;}
    cJSON *root=cJSON_ParseWithLength(metadata,bytes),*item;free(metadata);
    cJSON_ArrayForEach(item,root) {
        const cJSON *id=cJSON_GetObjectItemCaseSensitive(item,"id"),*title=cJSON_GetObjectItemCaseSensitive(item,"title"),*name=cJSON_GetObjectItemCaseSensitive(item,"file");
        if(count==LIMIT)break;
        if(!cJSON_IsString(id)||!cJSON_IsString(title)||!cJSON_IsString(name)||strlen(id->valuestring)>24||strlen(title->valuestring)>96||strlen(name->valuestring)>32||strchr(name->valuestring,'/')||strstr(name->valuestring,".."))continue;
        snprintf(catalog[count].id,sizeof(catalog[count].id),"%s",id->valuestring);
        snprintf(catalog[count].title,sizeof(catalog[count].title),"%s",title->valuestring);
        snprintf(catalog[count].file,sizeof(catalog[count].file),"%s",name->valuestring);++count;
    }
    cJSON_Delete(root);
    builtin_count=count;
    nvs_handle_t catalog_nvs;
    if(nvs_open("hs3_widgets",NVS_READONLY,&catalog_nvs)==ESP_OK) {
        size_t size=0;
        if(nvs_get_str(catalog_nvs,"catalog",NULL,&size)==ESP_OK&&size<=8192) {
            char *json=malloc(size);
            if(json&&nvs_get_str(catalog_nvs,"catalog",json,&size)==ESP_OK) {
                root=cJSON_Parse(json);
                cJSON_ArrayForEach(item,root) {
                    const cJSON *id=cJSON_GetObjectItemCaseSensitive(item,"id"),*title=cJSON_GetObjectItemCaseSensitive(item,"title"),*name=cJSON_GetObjectItemCaseSensitive(item,"file");
                    if(count==LIMIT)break;
                    if(!cJSON_IsString(id)||!valid_id(id->valuestring)||!cJSON_IsString(title)||strlen(title->valuestring)>96||!cJSON_IsString(name)||strlen(name->valuestring)>32||strchr(name->valuestring,'/')||strstr(name->valuestring,".."))continue;
                    snprintf(catalog[count].id,25,"%s",id->valuestring);snprintf(catalog[count].title,97,"%s",title->valuestring);snprintf(catalog[count].file,33,"%s",name->valuestring);++count;
                }
                cJSON_Delete(root);
            }
            free(json);
        }
        nvs_close(catalog_nvs);
    }
    abort_upload();
    pool=heap_caps_malloc(HACHI_POOL_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    pixels=heap_caps_malloc(640*480*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!pool||!pixels||!hachi_runtime_init(pool,HACHI_POOL_BYTES))return false;
    viewport=lv_obj_create(lv_screen_active());lv_obj_remove_style_all(viewport);
    lv_obj_set_pos(viewport,64,108);lv_obj_set_size(viewport,352,264);
    lv_obj_remove_flag(viewport,LV_OBJ_FLAG_SCROLLABLE);lv_obj_add_flag(viewport,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(viewport,touch_event,LV_EVENT_ALL,NULL);
    image=lv_image_create(viewport);lv_obj_set_pos(image,0,0);lv_image_set_pivot(image,0,0);
    for(unsigned i=0;i<HACHI_TEXT_LIMIT;++i){texts[i]=lv_label_create(viewport);lv_obj_set_style_text_font(texts[i],&pet_p4_font_cn_16,0);lv_obj_add_flag(texts[i],LV_OBJ_FLAG_HIDDEN);}
    lv_obj_add_flag(viewport,LV_OBJ_FLAG_HIDDEN);
    ready=true;return true;
}
void s3_widgets_launch(unsigned index) {
    s3_widgets_close();error[0]=0;
    if(!ready||index>=count){snprintf(error,sizeof(error),"组件不可用");return;}
    selected=index;
    char path[80];snprintf(path,sizeof(path),"/assets/%s",catalog[index].file);
    FILE *file=fopen(path,"rb");if(!file){snprintf(error,sizeof(error),"组件文件缺失");return;}
    fseek(file,0,SEEK_END);long bytes=ftell(file);rewind(file);
    if(bytes<=0||bytes>HACHI_MAX_MODULE){fclose(file);snprintf(error,sizeof(error),"组件大小不支持");return;}
    module=heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    bool loaded=module&&fread(module,1,bytes,file)==(size_t)bytes;fclose(file);
    memset(&saves,0,sizeof(saves));nvs_handle_t handle;char key[16];save_key(key);
    if(nvs_open("hs3_widgets",NVS_READONLY,&handle)==ESP_OK){size_t size=sizeof(saves);nvs_get_blob(handle,key,&saves,&size);nvs_close(handle);}
    stored=saves;dirty=false;
    if(!loaded||!hachi_open_host(&runtime,module,bytes,pixels,640*480,&saves,host_read,esp_random,error,sizeof(error))){free(module);module=NULL;++failures;return;}
    picture=(lv_image_dsc_t){.header={.magic=LV_IMAGE_HEADER_MAGIC,.cf=LV_COLOR_FORMAT_RGB565,.w=runtime.width,.h=runtime.height,.stride=runtime.width*2},.data_size=runtime.width*runtime.height*2,.data=(uint8_t *)pixels};
    lv_image_set_scale(image,runtime.width==640?141:282);lv_image_set_src(image,&picture);
    running=true;frames=0;last_frame=0;last_save=esp_timer_get_time()/1000;lv_obj_remove_flag(viewport,LV_OBJ_FLAG_HIDDEN);effects();
}
static cJSON *status(void) {
    cJSON *p=cJSON_CreateObject();cJSON_AddBoolToObject(p,"ready",ready);cJSON_AddBoolToObject(p,"running",running);
    cJSON_AddStringToObject(p,"engine","hachi-wasm-v1");cJSON_AddStringToObject(p,"error",error);
    cJSON_AddNumberToObject(p,"frames",frames);cJSON_AddNumberToObject(p,"failures",failures);
    if(running){cJSON_AddStringToObject(p,"activeId",catalog[selected].id);cJSON_AddNumberToObject(p,"frameHash",hash(pixels,runtime.width*runtime.height*2));}
    cJSON *list=cJSON_AddArrayToObject(p,"items");
    for(unsigned i=0;i<count;++i){cJSON *v=cJSON_CreateObject();cJSON_AddStringToObject(v,"id",catalog[i].id);cJSON_AddStringToObject(v,"title",catalog[i].title);cJSON_AddBoolToObject(v,"builtin",i<builtin_count);cJSON_AddItemToArray(list,v);}
    return p;
}
static bool install(const char *topic,const cJSON *p,uint64_t now) {
    if(s3_audio_active()){snprintf(error,sizeof(error),"请先结束语音，再安装组件");return false;}
    if(!strcmp(topic,"components/install_begin")) {
        const cJSON *id=cJSON_GetObjectItemCaseSensitive(p,"id"),*title=cJSON_GetObjectItemCaseSensitive(p,"title"),*size=cJSON_GetObjectItemCaseSensitive(p,"size"),*sha=cJSON_GetObjectItemCaseSensitive(p,"sha256");
        if(!cJSON_IsString(id)||!valid_id(id->valuestring)||!cJSON_IsString(title)||!strlen(title->valuestring)||strlen(title->valuestring)>96||!cJSON_IsNumber(size)||size->valueint<8||size->valueint>HACHI_MAX_MODULE||size->valuedouble!=size->valueint||!cJSON_IsString(sha)||strlen(sha->valuestring)!=64)return false;
        for(unsigned i=0;i<count;++i)if(!strcmp(catalog[i].id,id->valuestring)&&i<builtin_count)return false;
        for(const char *h=sha->valuestring;*h;++h)if(!((*h>='0'&&*h<='9')||(*h>='a'&&*h<='f')))return false;
        if(count>=LIMIT)return false;
        abort_upload();s3_widgets_close();error[0]=0;snprintf(pending.id,sizeof(pending.id),"%s",id->valuestring);snprintf(pending.title,sizeof(pending.title),"%s",title->valuestring);
        snprintf(upload_sha,sizeof(upload_sha),"%s",sha->valuestring);snprintf(pending.file,sizeof(pending.file),"u-%08lx-%.12s.wasm",(unsigned long)hash(pending.id,strlen(pending.id)),upload_sha);
        upload_size=size->valueint;upload=fopen("/assets/upload.tmp","wb");upload_deadline=now+120000;return upload!=NULL;
    }
    if(!strcmp(topic,"components/install_abort")){abort_upload();return true;}
    if(!upload)return false;
    if(!strcmp(topic,"components/install_chunk")) {
        const cJSON *offset=cJSON_GetObjectItemCaseSensitive(p,"offset"),*data=cJSON_GetObjectItemCaseSensitive(p,"data");
        if(!cJSON_IsNumber(offset)||offset->valuedouble!=upload_used||!cJSON_IsString(data)||strlen(data->valuestring)>5500)return false;
        uint8_t decoded[4096];size_t bytes=0;
        if(mbedtls_base64_decode(decoded,sizeof(decoded),&bytes,(const uint8_t *)data->valuestring,strlen(data->valuestring))||!bytes||upload_used+bytes>upload_size)return false;
        if(fwrite(decoded,1,bytes,upload)!=bytes){abort_upload();return false;}
        upload_used+=bytes;upload_deadline=now+120000;return true;
    }
    if(strcmp(topic,"components/install_commit")||upload_used!=upload_size)return false;
    if(fflush(upload)||fsync(fileno(upload))){abort_upload();return false;}
    fclose(upload);upload=NULL;
    uint8_t *bytes=heap_caps_malloc(upload_size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);FILE *file=fopen("/assets/upload.tmp","rb");
    bool ok=bytes&&file&&fread(bytes,1,upload_size,file)==upload_size;if(file)fclose(file);
    uint8_t digest[32];size_t digest_size=0;char hex[65];
    if(ok)ok=psa_hash_compute(PSA_ALG_SHA_256,bytes,upload_size,digest,sizeof(digest),&digest_size)==PSA_SUCCESS&&digest_size==32;
    if(ok){for(unsigned i=0;i<32;++i)sprintf(hex+i*2,"%02x",digest[i]);ok=!strcmp(hex,upload_sha);}
    if(ok) {
        s3_widgets_close();hachi_saves_t blank={0};
        ok=hachi_open_host(&runtime,bytes,upload_size,pixels,640*480,&blank,host_read,esp_random,error,sizeof(error));
        if(ok)hachi_close(&runtime);
    }
    free(bytes);
    char path[80];snprintf(path,sizeof(path),"/assets/%s",pending.file);
    if(ok){if(access(path,F_OK)==0)unlink("/assets/upload.tmp");else ok=rename("/assets/upload.tmp",path)==0;}
    if(ok) {
        unsigned i=builtin_count;for(;i<count;++i)if(!strcmp(catalog[i].id,pending.id))break;
        entry_t old=catalog[i];bool added=i==count;
        catalog[i]=pending;if(added)++count;
        if(!save_catalog()){catalog[i]=old;if(added)--count;ok=false;}
        else if(!added&&strcmp(old.file,pending.file)){snprintf(path,sizeof(path),"/assets/%s",old.file);unlink(path);}
    }
    abort_upload();return ok;
}
bool s3_widgets_route(const char *line,size_t length,s3_emit_fn emit,void *context) {
    cJSON *root=cJSON_ParseWithLength(line,length);const cJSON *topic=cJSON_GetObjectItemCaseSensitive(root,"topic");
    if(!cJSON_IsString(topic)||strncmp(topic->valuestring,"components/",11)){cJSON_Delete(root);return false;}
    command_t cmd={root,emit,context};
    if(xQueueSend(commands,&cmd,0)!=pdTRUE){cJSON *p=cJSON_CreateObject();cJSON_AddBoolToObject(p,"ok",false);cJSON_AddStringToObject(p,"error","command_queue_full");emit("components/status",p,context);cJSON_Delete(p);cJSON_Delete(root);}
    return true;
}
void s3_widgets_tick(uint64_t now) {
    command_t cmd;
    if(xQueueReceive(commands,&cmd,0)==pdTRUE) {
        const cJSON *topic=cJSON_GetObjectItemCaseSensitive(cmd.root,"topic"),*payload=cJSON_GetObjectItemCaseSensitive(cmd.root,"payload");
        bool ok=ready&&cJSON_IsObject(payload);
        if(ok&&!strcmp(topic->valuestring,"components/launch")) {
            const cJSON *id=cJSON_GetObjectItemCaseSensitive(payload,"id");unsigned i=0;
            if(cJSON_IsString(id)){for(;i<count;++i)if(!strcmp(id->valuestring,catalog[i].id))break;}else i=count;
            if(i<count){s3_widgets_launch(i);ok=running;}else ok=false;
        } else if(ok&&!strcmp(topic->valuestring,"components/close"))s3_widgets_close();
        else if(ok&&!strcmp(topic->valuestring,"components/key")) {const cJSON *key=cJSON_GetObjectItemCaseSensitive(payload,"key");ok=running&&cJSON_IsNumber(key)&&key->valueint>=1&&key->valueint<=7;if(ok)s3_widgets_key(key->valueint);}
        else if(ok&&!strncmp(topic->valuestring,"components/install_",19))ok=install(topic->valuestring,payload,now);
        else if(ok&&!strcmp(topic->valuestring,"components/delete")) {
            const cJSON *id=cJSON_GetObjectItemCaseSensitive(payload,"id");unsigned i=builtin_count;
            if(cJSON_IsString(id)){for(;i<count;++i)if(!strcmp(catalog[i].id,id->valuestring))break;}else i=count;
            ok=i<count&&!s3_audio_active();
            if(ok){s3_widgets_close();entry_t old=catalog[i];memmove(&catalog[i],&catalog[i+1],(count-i-1)*sizeof(entry_t));--count;ok=save_catalog();if(ok){char path[80];snprintf(path,sizeof(path),"/assets/%s",old.file);unlink(path);}else{memmove(&catalog[i+1],&catalog[i],(count-i)*sizeof(entry_t));catalog[i]=old;++count;}}
        }
        else if(ok&&strcmp(topic->valuestring,"components/status"))ok=false;
        cJSON *p=status();cJSON_AddBoolToObject(p,"ok",ok);const cJSON *id=cJSON_GetObjectItemCaseSensitive(payload,"requestId");if(id)cJSON_AddItemToObject(p,"requestId",cJSON_Duplicate(id,true));
        cmd.emit("components/status",p,cmd.context);cJSON_Delete(p);cJSON_Delete(cmd.root);
    }
    if(upload&&now>upload_deadline)abort_upload();
    if(!running||now-last_frame<67)return;
    int elapsed=last_frame?(int)(now-last_frame):67;if(elapsed>250)elapsed=250;last_frame=now;
    if(!hachi_frame_run(&runtime,elapsed)){snprintf(error,sizeof(error),"组件执行超出限制");++failures;s3_widgets_close();return;}
    ++frames;effects();
    if(!runtime.frame_pending){lv_image_cache_drop(&picture);lv_obj_invalidate(image);}
    for(unsigned i=0;i<HACHI_TEXT_LIMIT;++i) {
        if(i>=runtime.text.count){lv_obj_add_flag(texts[i],LV_OBJ_FLAG_HIDDEN);continue;}
        const hachi_text_t *t=&runtime.text.items[i];
        lv_obj_set_pos(texts[i],t->x*352/runtime.width,t->y*264/runtime.height);
        lv_obj_set_style_text_color(texts[i],lv_color_hex(((t->color>>11)*255/31<<16)|(((t->color>>5)&63)*255/63<<8)|((t->color&31)*255/31)),0);
        lv_label_set_text(texts[i],t->utf8);lv_obj_remove_flag(texts[i],LV_OBJ_FLAG_HIDDEN);
    }
    if(now-last_save>=10000){persist();last_save=now;}
}
