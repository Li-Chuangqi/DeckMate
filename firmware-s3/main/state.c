/* HachimoDock S3 port. JSONL topic and lifecycle semantics follow firmware/main/
 * pet_p4_protocol.c and pet_p4_behavior.c. Licensed under the project LICENSE. */
#include "state.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "agent_names.inc"

static const char *str(const cJSON *obj, const char *key) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsString(v) ? v->valuestring : "";
}
static void copy(char *dst, size_t cap, const char *src) {
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)src[n] & 0xc0) == 0x80) --n;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}
const char *s3_lifecycle(const char *s) {
    if (!s || !*s) return "idle";
    if (!strcmp(s,"unknown")) return "unknown";
    if (!strcmp(s,"active") || !strcmp(s,"thinking") || !strcmp(s,"tool_running") || !strcmp(s,"working") || !strcmp(s,"speaking") || !strcmp(s,"juggling")) return "working";
    if (!strcmp(s,"notification") || !strcmp(s,"waiting_user") || !strcmp(s,"codex-permission")) return "waiting_user";
    if (!strcmp(s,"complete") || !strcmp(s,"completed") || !strcmp(s,"done") || !strcmp(s,"attention")) return "done";
    if (!strcmp(s,"failed") || !strcmp(s,"error")) return "error";
    return "idle";
}
void s3_state_init(s3_state_t *s) {
    memset(s, 0, sizeof(*s));
    copy(s->lifecycle, sizeof(s->lifecycle), "idle");
    copy(s->title, sizeof(s->title), "HachimoDock S3");
    copy(s->text, sizeof(s->text), "等待电脑连接");
    for(unsigned i=0;i<S3_AGENTS_MAX;++i) {
        s->quotas[i].remaining[0]=s->quotas[i].remaining[1]=-1;
        s->quotas[i].manual_resets=-1;
    }
}
unsigned s3_visible_agents(const s3_state_t *s,unsigned order[S3_AGENTS_MAX]){
    if(s->presence_enabled&&!s->presence_known)return 0;
    unsigned count=0;
    for(unsigned priority=0;priority<2;++priority)for(unsigned agent=0;agent<S3_AGENTS_MAX;++agent){
        const s3_quota_t *q=NULL;
        for(unsigned i=0;i<s->quota_count;++i)if(!strcmp(s->quotas[i].name,s3_agent_names[agent])){q=&s->quotas[i];break;}
        if(!q||(s->presence_enabled&&(!q->app_known||!q->app_running)))continue;
        bool busy=false;
        for(unsigned i=0;i<s->count;++i)if(!strcmp(s->sessions[i].agent,s3_agent_names[agent])&&
            (!strcmp(s->sessions[i].state,"working")||!strcmp(s->sessions[i].state,"waiting_user"))){busy=true;break;}
        if(busy==(priority==0))order[count++]=agent;
    }
    return count;
}
static double number(const cJSON *o,const char *k,double fallback,double low,double high) {
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(o,k);
    return cJSON_IsNumber(v)&&isfinite(v->valuedouble)&&v->valuedouble>=low&&v->valuedouble<=high?v->valuedouble:fallback;
}
static void show_selected(s3_state_t *s) {
    if (!s->count) return;
    const s3_session_t *v = &s->sessions[s->selected];
    copy(s->session_id,sizeof(s->session_id),v->id);
    copy(s->title,sizeof(s->title),v->title);
    copy(s->text,sizeof(s->text),v->text);
    copy(s->lifecycle,sizeof(s->lifecycle),s3_lifecycle(v->state));
}
void s3_select(s3_state_t *s, int direction) {
    if (!s->count) return;
    s->selected = (s->selected + s->count + (direction < 0 ? -1 : 1)) % s->count;
    show_selected(s);
}
static void ack(s3_emit_fn emit, void *ctx, const char *topic, const cJSON *p, bool ok) {
    if (!emit || (ok && !cJSON_HasObjectItem(p,"requestId"))) return;
    cJSON *reply = cJSON_CreateObject();
    cJSON_AddStringToObject(reply,"requestTopic",topic);
    cJSON_AddBoolToObject(reply,"ok",ok);
    cJSON_AddStringToObject(reply,"code",ok ? "ok" : "unsupported_on_s3");
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(p,"requestId");
    if (id) cJSON_AddItemToObject(reply,"requestId",cJSON_Duplicate(id,true));
    emit("protocol/ack",reply,ctx);
    cJSON_Delete(reply);
}
bool s3_receive(s3_state_t *s, const char *line, size_t len,
                uint64_t now, s3_emit_fn emit, void *ctx) {
    if (!line || !len || len > S3_LINE_MAX) return false;
    const char *end = NULL;
    cJSON *root = cJSON_ParseWithLengthOpts(line,len,&end,false);
    if (!cJSON_IsObject(root)) { cJSON_Delete(root); return false; }
    /* Reject valid JSON followed by non-whitespace or embedded NUL data. */
    while (end < line+len && (*end==' ' || *end=='\r' || *end=='\n' || *end=='\t')) ++end;
    if (end != line+len) { cJSON_Delete(root); return false; }
    const char *topic = str(root,"topic");
    const cJSON *p = cJSON_GetObjectItemCaseSensitive(root,"payload");
    if (!*topic && !strcmp(str(root,"type"),"hello")) {
        cJSON_Delete(root); return true; /* legacy probe; periodic hello follows */
    }
    if (!*topic || !cJSON_IsObject(p)) { cJSON_Delete(root); return false; }
    bool handled = true;
    if (!strcmp(topic,"bind") || !strcmp(topic,"ack") || !strcmp(topic,"ping")) {
        const char *transport=str(p,"transport");
        if(!strcmp(transport,"USB")||!strcmp(transport,"Bluetooth LE")||!strcmp(transport,"Wi-Fi"))copy(s->transport,sizeof(s->transport),transport);
        /* Transport owner emits hello after this handler releases state. */
    } else if (!strcmp(topic,"input/voice-state")) {
        const cJSON *active=cJSON_GetObjectItemCaseSensitive(p,"active");
        const cJSON *available=cJSON_GetObjectItemCaseSensitive(p,"available");
        if(cJSON_IsBool(active)&&cJSON_IsBool(available)) {
            s->input_voice_mode=true;s->input_voice_active=cJSON_IsTrue(active)&&cJSON_IsTrue(available);
            s->input_voice_available=cJSON_IsTrue(available);
        } else handled=false;
    } else if (!strcmp(topic,"dashboard/update")) {
        double epoch=number(p,"epoch",0,1700000000,4102444800);
        if(epoch) {s->clock_epoch=(int64_t)epoch;s->clock_sync_ms=now;}
        const cJSON *presence=cJSON_GetObjectItemCaseSensitive(p,"presenceKnown");
        if(cJSON_IsBool(presence)){s->presence_enabled=true;s->presence_known=cJSON_IsTrue(presence);}
        const cJSON *list=cJSON_GetObjectItemCaseSensitive(p,"providers");
        if(cJSON_IsArray(list)) {
            s->quota_count=0;
            const cJSON *item;
            cJSON_ArrayForEach(item,list) {
                if(!cJSON_IsObject(item)||s->quota_count==S3_AGENTS_MAX)break;
                s3_quota_t *q=&s->quotas[s->quota_count++];memset(q,0,sizeof(*q));
                copy(q->name,sizeof(q->name),str(item,"name"));copy(q->source,sizeof(q->source),str(item,"source"));
                const cJSON *running=cJSON_GetObjectItemCaseSensitive(item,"appRunning");q->app_known=cJSON_IsBool(running);q->app_running=cJSON_IsTrue(running);
                q->manual_resets=(int)number(item,"manualResets",-1,0,1000000);
                q->tokens_today=(uint64_t)number(item,"tokensToday",0,0,1e15);
                q->observed_at=(int64_t)number(item,"observedAt",0,1700000000,4102444800);
                const cJSON *windows=cJSON_GetObjectItemCaseSensitive(item,"windows");
                for(unsigned j=0;j<2;++j) {
                    const cJSON *w=cJSON_GetArrayItem(windows,j);
                    q->remaining[j]=(int)number(w,"remaining",-1,0,100);
                    q->reset_at[j]=(int64_t)number(w,"resetAt",0,1700000000,4102444800);
                }
            }
        }
        if(*str(p,"noticeId")&&strcmp(s->notice_id,str(p,"noticeId"))) {
            copy(s->notice_id,sizeof(s->notice_id),str(p,"noticeId"));
            copy(s->notice,sizeof(s->notice),str(p,"notice"));s->notice_ms=now;
        }
    } else if (!strncmp(topic,"state/",6) && topic[6]) {
        copy(s->agent,sizeof(s->agent),!strcmp(topic,"state/active") && *str(p,"source") ? str(p,"source") : topic+6);
        copy(s->lifecycle,sizeof(s->lifecycle),s3_lifecycle(str(p,"state")));
        copy(s->text,sizeof(s->text),str(p,"statusText"));
        if (!s->text[0]) copy(s->text,sizeof(s->text),str(p,"status"));
        if(!strcmp(topic,"state/voice"))copy(s->voice_text,sizeof(s->voice_text),s->text);
    } else if (!strcmp(topic,"speech/text")) {
        copy(s->text,sizeof(s->text),str(p,"text"));
        copy(s->voice_text,sizeof(s->voice_text),str(p,"text"));
    } else if (!strcmp(topic,"s3/status")) {
        cJSON *reply=cJSON_CreateObject();
        cJSON_AddStringToObject(reply,"state",s->lifecycle);
        cJSON_AddStringToObject(reply,"title",s->title);
        cJSON_AddStringToObject(reply,"text",s->text);
        cJSON_AddNumberToObject(reply,"sessionCount",s->count);
        cJSON_AddNumberToObject(reply,"agentCapacity",S3_AGENTS_MAX);
        cJSON_AddNumberToObject(reply,"selected",s->selected);
        cJSON_AddNumberToObject(reply,"clockEpoch",s->clock_epoch);
        cJSON_AddNumberToObject(reply,"providerCount",s->quota_count);
        cJSON_AddStringToObject(reply,"transport",s->transport);
        cJSON_AddBoolToObject(reply,"voiceInputActive",s->input_voice_active&&s->online);
        cJSON_AddBoolToObject(reply,"voiceInputAvailable",s->input_voice_available&&s->online);
        cJSON_AddBoolToObject(reply,"presenceKnown",s->presence_known);
        unsigned order[S3_AGENTS_MAX],visible=s3_visible_agents(s,order);cJSON_AddNumberToObject(reply,"visibleAgentCount",visible);
        cJSON *opened=cJSON_AddArrayToObject(reply,"visibleAgents");for(unsigned i=0;i<visible;++i)cJSON_AddItemToArray(opened,cJSON_CreateString(s3_agent_names[order[i]]));
        cJSON_AddStringToObject(reply,"notice",s->notice);
        cJSON *providers=cJSON_AddArrayToObject(reply,"providers");
        for(unsigned i=0;i<s->quota_count;++i) {
            const s3_quota_t *q=&s->quotas[i];cJSON *v=cJSON_CreateObject();
            cJSON_AddStringToObject(v,"name",q->name);cJSON_AddNumberToObject(v,"remaining",q->remaining[0]);
            if(q->app_known)cJSON_AddBoolToObject(v,"appRunning",q->app_running);else cJSON_AddNullToObject(v,"appRunning");
            cJSON_AddNumberToObject(v,"manualResets",q->manual_resets);cJSON_AddNumberToObject(v,"resetAt",q->reset_at[0]);
            cJSON_AddItemToArray(providers,v);
        }
        const cJSON *id=cJSON_GetObjectItemCaseSensitive(p,"requestId");
        if (id) cJSON_AddItemToObject(reply,"requestId",cJSON_Duplicate(id,true));
        if (emit) emit("s3/status",reply,ctx);
        cJSON_Delete(reply);
    } else if (!strcmp(topic,"session/current")) {
        const cJSON *display=cJSON_GetObjectItemCaseSensitive(p,"displayEnabled");
        const cJSON *items=cJSON_GetObjectItemCaseSensitive(p,"sessions");
        char keep[128];
        copy(keep,sizeof(keep),s->session_id);
        s->count=0; s->selected=0;
        if (!cJSON_IsFalse(display) && cJSON_IsArray(items)) {
            const cJSON *item;
            cJSON_ArrayForEach(item,items) {
                if (!cJSON_IsObject(item) || !*str(item,"id") || strlen(str(item,"id"))>=128 || !*str(item,"title")) continue;
                if (s->count==S3_SESSIONS_MAX) break;
                bool duplicate=false;
                for (unsigned i=0;i<s->count;++i) if (!strcmp(s->sessions[i].id,str(item,"id"))) duplicate=true;
                if (duplicate) continue;
                s3_session_t *v=&s->sessions[s->count];
                copy(v->id,sizeof(v->id),str(item,"id"));
                copy(v->title,sizeof(v->title),str(item,"title"));
                copy(v->text,sizeof(v->text),str(item,"content"));
                copy(v->state,sizeof(v->state),s3_lifecycle(str(item,"state")));
                copy(v->agent,sizeof(v->agent),str(item,"agent"));
                if (!strcmp(v->id,keep)) s->selected=s->count;
                ++s->count;
            }
        }
        if (s->count) show_selected(s);
        else {
            copy(s->session_id,sizeof(s->session_id),str(p,"sessionId"));
            copy(s->title,sizeof(s->title),cJSON_IsFalse(display) ? "HachimoDock S3" : str(p,"title"));
            copy(s->text,sizeof(s->text),str(p,"notice"));
            copy(s->lifecycle,sizeof(s->lifecycle),"idle");
        }
        copy(s->agent,sizeof(s->agent),str(p,"agentId"));
    } else if (!strcmp(topic,"control/screen-page") && !strcmp(str(p,"page"),"main")) {
    } else handled=false;
    if (handled) { s->last_host_ms=now; s->online=true; }
    ack(emit,ctx,topic,p,handled);
    cJSON_Delete(root);
    return handled;
}
void s3_state_tick(s3_state_t *s, uint64_t now) {
    if (s->online && now-s->last_host_ms > 30000) {
        s->online=false;
        copy(s->lifecycle,sizeof(s->lifecycle),"idle");
        copy(s->text,sizeof(s->text),"电脑连接已断开");
    }
}
