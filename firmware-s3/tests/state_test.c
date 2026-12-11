#include "state.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static bool last_ok;
static unsigned replies;
static void emit(const char *topic,const cJSON *p,void *ctx) {
    (void)ctx;
    assert(!strcmp(topic,"protocol/ack"));
    last_ok=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(p,"ok"));
    ++replies;
}
static bool receive(s3_state_t *s,const char *json) {
    return s3_receive(s,json,strlen(json),100,emit,NULL);
}
int main(void) {
    s3_state_t s;
    s3_state_init(&s);
    assert(!s.online && !strcmp(s.lifecycle,"idle"));
    assert(receive(&s,"{\"topic\":\"bind\",\"payload\":{\"desktopDeviceId\":\"test\"}}"));
    assert(s.online);
    assert(receive(&s,"{\"topic\":\"state/codex\",\"payload\":{\"state\":\"thinking\",\"statusText\":\"正在思考\",\"requestId\":\"test-1\"}}"));
    assert(!strcmp(s.lifecycle,"working") && !strcmp(s.text,"正在思考"));
    assert(replies==1 && last_ok);
    s3_state_t before=s;
    assert(!receive(&s,"{\"topic\":\"firmware/begin\",\"payload\":{\"requestId\":\"never-write\"}}"));
    assert(!last_ok && !memcmp(&before,&s,sizeof(s)));
    assert(!receive(&s,"{\"topic\":\"state/codex\",\"payload\":[]} "));
    assert(!receive(&s,"{}junk"));
    assert(!receive(&s,"{broken"));
    const char embedded[]={ '{','}',0,'x' };
    assert(!s3_receive(&s,embedded,sizeof(embedded),100,emit,NULL));
    assert(!s3_receive(&s,"{}",S3_LINE_MAX+1,100,emit,NULL));
    assert(receive(&s,"{\"topic\":\"session/current\",\"payload\":{\"agentId\":\"codex\",\"sessions\":[{\"id\":\"a\",\"title\":\"会话甲\",\"state\":\"completed\",\"content\":\"完成\"},{\"id\":\"b\",\"title\":\"会话乙\",\"state\":\"notification\"}]}}"));
    assert(s.count==2 && !strcmp(s.lifecycle,"done"));
    s3_select(&s,1);
    assert(s.selected==1 && !strcmp(s.lifecycle,"waiting_user"));
    assert(receive(&s,"{\"topic\":\"session/current\",\"payload\":{\"sessions\":[{\"id\":\"b\",\"title\":\"会话乙\",\"state\":\"failed\"},{\"id\":\"b\",\"title\":\"重复\"},{\"id\":\"a\",\"title\":\"甲\"}]}}"));
    assert(s.count==2 && s.selected==0 && !strcmp(s.lifecycle,"error"));
    s3_select(&s,-1); assert(s.selected==1);
    assert(receive(&s,"{\"topic\":\"session/current\",\"payload\":{\"displayEnabled\":false,\"sessions\":[{\"id\":\"a\",\"title\":\"不可显示\"}]}}"));
    assert(s.count==0 && !strcmp(s.lifecycle,"idle"));
    char long_text[1000];
    for(unsigned i=0;i<300;++i) memcpy(long_text+3*i,"你",3);
    long_text[900]=0;
    cJSON *p=cJSON_CreateObject(),*root=cJSON_CreateObject();
    cJSON_AddStringToObject(root,"topic","speech/text");
    cJSON_AddStringToObject(p,"text",long_text); cJSON_AddItemToObject(root,"payload",p);
    char *json=cJSON_PrintUnformatted(root); assert(receive(&s,json));
    assert(strlen(s.text)==510 && strlen(s.text)%3==0);
    assert(strlen(s.voice_text)==510);
    assert(receive(&s,"{\"topic\":\"state/codex\",\"payload\":{\"state\":\"working\",\"statusText\":\"新任务\"}}"));
    assert(!strcmp(s.text,"新任务") && strlen(s.voice_text)==510);
    free(json); cJSON_Delete(root);
    char nested[200]; memset(nested,'[',70); memset(nested+70,']',70); nested[140]=0;
    assert(!receive(&s,nested));
    s3_state_tick(&s,30101); assert(!s.online && !strcmp(s.lifecycle,"idle"));
    assert(receive(&s,"{\"topic\":\"dashboard/update\",\"payload\":{\"epoch\":1796299200,\"providers\":[{\"name\":\"Codex\",\"windows\":[{\"remaining\":88,\"resetAt\":1796308423}],\"manualResets\":null}],\"noticeId\":\"one\",\"notice\":\"完成\"}}"));
    assert(s.clock_epoch==1796299200 && s.quota_count==1);
    assert(s.quotas[0].remaining[0]==88 && s.quotas[0].remaining[1]==-1 && s.quotas[0].manual_resets==-1);
    assert(receive(&s,"{\"topic\":\"dashboard/update\",\"payload\":{\"providers\":[{\"name\":\"Codex\",\"windows\":[{\"remaining\":999}],\"manualResets\":0}]}}"));
    assert(s.quotas[0].remaining[0]==-1 && s.quotas[0].manual_resets==0);
    s3_state_tick(&s,30101);assert(!s.online && s.clock_epoch==1796299200);
    assert(receive(&s,"{\"topic\":\"input/voice-state\",\"payload\":{\"active\":false,\"available\":true}}"));
    assert(s.input_voice_mode && s.input_voice_available && !s.input_voice_active);
    assert(receive(&s,"{\"topic\":\"input/voice-state\",\"payload\":{\"active\":true,\"available\":true}}"));
    assert(s.input_voice_active);
    before=s;
    assert(!receive(&s,"{\"topic\":\"input/voice-state\",\"payload\":{\"active\":\"true\",\"available\":true}}"));
    assert(!memcmp(&before,&s,sizeof(s)));
    assert(receive(&s,"{\"topic\":\"input/voice-state\",\"payload\":{\"active\":true,\"available\":false}}"));
    assert(!s.input_voice_available && !s.input_voice_active);
    assert(receive(&s,"{\"topic\":\"dashboard/update\",\"payload\":{\"presenceKnown\":true,\"providers\":[{\"name\":\"Codex\",\"appRunning\":true},{\"name\":\"WorkBuddy\",\"appRunning\":false},{\"name\":\"Grok\",\"appRunning\":false},{\"name\":\"DeepSeek Harness\",\"appRunning\":true},{\"name\":\"Muse\",\"appRunning\":true},{\"name\":\"Claude\",\"appRunning\":true}]}}"));
    assert(s.quota_count==6&&s.presence_known);
    assert(receive(&s,"{\"topic\":\"session/current\",\"payload\":{\"sessions\":[{\"id\":\"busy\",\"title\":\"Active test\",\"agent\":\"Claude\",\"state\":\"working\"}]}}"));
    unsigned order[S3_AGENTS_MAX];assert(s3_visible_agents(&s,order)==4);
    assert(order[0]==5&&order[1]==0&&order[2]==3&&order[3]==4);
    assert(receive(&s,"{\"topic\":\"dashboard/update\",\"payload\":{\"presenceKnown\":false}}"));
    assert(s3_visible_agents(&s,order)==0);
    assert(receive(&s,"{\"topic\":\"dashboard/update\",\"payload\":{\"presenceKnown\":true,\"providers\":[{\"name\":\"Claude\",\"appRunning\":false}]}}"));
    assert(s3_visible_agents(&s,order)==0); /* An old working task cannot keep a closed app visible. */
    /* Full catalog: fair visibility and bounds beyond the former six/eight limits. */
    root=cJSON_CreateObject();p=cJSON_AddObjectToObject(root,"payload");
    cJSON_AddStringToObject(root,"topic","dashboard/update");cJSON_AddBoolToObject(p,"presenceKnown",true);
    cJSON *catalog=cJSON_AddArrayToObject(p,"providers");
    for(unsigned i=0;i<S3_AGENTS_MAX+2;++i){cJSON *entry=cJSON_CreateObject();
        cJSON_AddStringToObject(entry,"name",s3_agent_names[i%S3_AGENTS_MAX]);cJSON_AddBoolToObject(entry,"appRunning",true);cJSON_AddItemToArray(catalog,entry);}
    json=cJSON_PrintUnformatted(root);assert(receive(&s,json));free(json);cJSON_Delete(root);
    assert(s.quota_count==S3_AGENTS_MAX);assert(s3_visible_agents(&s,order)==S3_AGENTS_MAX);
    root=cJSON_CreateObject();p=cJSON_AddObjectToObject(root,"payload");cJSON_AddStringToObject(root,"topic","session/current");
    catalog=cJSON_AddArrayToObject(p,"sessions");
    for(unsigned i=0;i<S3_SESSIONS_MAX+2;++i){char id[20];snprintf(id,sizeof(id),"task-%u",i);cJSON *entry=cJSON_CreateObject();
        cJSON_AddStringToObject(entry,"id",id);cJSON_AddStringToObject(entry,"title","Catalog task");cJSON_AddStringToObject(entry,"agent",s3_agent_names[i%S3_AGENTS_MAX]);cJSON_AddStringToObject(entry,"state","working");cJSON_AddItemToArray(catalog,entry);}
    json=cJSON_PrintUnformatted(root);assert(receive(&s,json));free(json);cJSON_Delete(root);
    assert(s.count==S3_SESSIONS_MAX);assert(!strcmp(s.sessions[S3_SESSIONS_MAX-1].agent,s3_agent_names[S3_SESSIONS_MAX-1]));
    puts("S3 protocol tests passed (ASan + UBSan)");
    return 0;
}
