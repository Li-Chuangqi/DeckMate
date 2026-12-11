#include "dashboard.h"
#include "audio.h"
#include "bluetooth.h"
#include "board.h"
#include "esp_timer.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
LV_FONT_DECLARE(s3_font_cn_24);
LV_FONT_DECLARE(s3_font_cn_28);
#include "agent_logos.h"
static lv_obj_t *clock_label,*date_label,*connection,*connection_label,*home,*details,*toast,*agent_list,*agent_empty,*parked_rows;
static lv_obj_t *connection_pc,*connection_bt,*connection_frame,*connection_offline,*connection_strokes[4];
static lv_obj_t *quota_values[S3_AGENTS_MAX],*quota_remaining[S3_AGENTS_MAX],*quota_track[S3_AGENTS_MAX],*agent_icons[S3_AGENTS_MAX],*agent_dots[S3_AGENTS_MAX],*agent_texts[S3_AGENTS_MAX],*agent_rows[S3_AGENTS_MAX],*agent_quota_areas[S3_AGENTS_MAX],*agent_subtexts[S3_AGENTS_MAX];
static lv_obj_t *completion,*reset_label,*manual_label,*footer,*voice_button,*voice_label,*navigation[3],*navigation_labels[3],*detail_empty;
static lv_obj_t *detail_rows[S3_AGENTS_MAX],*detail_names[S3_AGENTS_MAX],*detail_states[S3_AGENTS_MAX],*detail_texts[S3_AGENTS_MAX],*detail_subtexts[S3_AGENTS_MAX];
static unsigned current,last_voice_mode=99;
static uint64_t next_tick;
static char notice_seen[128];
static unsigned layout_order[S3_AGENTS_MAX],layout_count=S3_AGENTS_MAX+1;
static atomic_bool benchmark_active;
static uint64_t benchmark_warmup,benchmark_end;
static bool benchmark_measuring;
void s3_dashboard_benchmark_start(unsigned duration_ms){
    uint64_t now=esp_timer_get_time()/1000;
    benchmark_warmup=now+1000;benchmark_end=benchmark_warmup+duration_ms;
    benchmark_measuring=false;atomic_store(&benchmark_active,true);
}
bool s3_dashboard_benchmark_active(void){return atomic_load(&benchmark_active);}
static void benchmark_tick(uint64_t now){
    if(!atomic_load(&benchmark_active))return;
    if(now>=benchmark_warmup&&!benchmark_measuring){s3_board_display_measure(true);benchmark_measuring=true;}
    if(now>=benchmark_end){s3_board_display_measure(false);atomic_store(&benchmark_active,false);return;}
    lv_obj_t *list=current==4?agent_list:details;lv_obj_update_layout(list);
    int max=lv_obj_get_scroll_y(list)+lv_obj_get_scroll_bottom(list);if(max<1)return;
    unsigned distance=(unsigned)((now-(benchmark_warmup-1000))*180/1000)%(2*(unsigned)max);
    int position=distance>(unsigned)max?2*max-(int)distance:(int)distance;
    lv_obj_scroll_to_y(list,position,LV_ANIM_OFF);
}
static const char *const *names=s3_agent_names;
#include "agent_visuals.inc"
static const uint32_t WHITE=0xF3F5F7,MUTED=0xA3A8B0;
static lv_event_cb_t voice_handler;
static void changed(lv_obj_t *o,const char *s){if(strcmp(lv_label_get_text(o),s))lv_label_set_text(o,s);}
static void visible(lv_obj_t *o,bool show){if(show)lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);else lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);}
static lv_obj_t *group(lv_obj_t *p,int x,int y,int w,int h){
    lv_obj_t *o=lv_obj_create(p);lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);
    lv_obj_set_style_pad_all(o,0,0);lv_obj_set_style_border_width(o,0,0);lv_obj_set_style_bg_opa(o,LV_OPA_TRANSP,0);
    lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);return o;
}
static lv_obj_t *label(lv_obj_t *p,int x,int y,int w,int h,const lv_font_t *font,uint32_t color){
    lv_obj_t *o=lv_label_create(p);lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);
    lv_obj_set_style_text_font(o,font,0);lv_obj_set_style_text_color(o,lv_color_hex(color),0);
    lv_obj_set_style_text_line_space(o,5,0);lv_label_set_long_mode(o,LV_LABEL_LONG_DOT);lv_label_set_text(o,"");return o;
}
static void divider(lv_obj_t *p,int x,int y,int w){
    lv_obj_t *o=group(p,x,y,w,w==1?66:1);lv_obj_set_style_bg_color(o,lv_color_hex(0x30343A),0);lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
}
static lv_obj_t *button(lv_obj_t *p,int x,int y,int w,int h,const char *title,uint32_t bg,uint32_t fg,lv_event_cb_t cb,unsigned target,lv_obj_t **caption){
    lv_obj_t *o=lv_button_create(p);lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);
    lv_obj_set_style_pad_all(o,0,0);lv_obj_set_style_border_width(o,0,0);lv_obj_set_style_radius(o,12,0);
    lv_obj_set_style_bg_color(o,lv_color_hex(bg),0);lv_obj_set_style_shadow_width(o,0,0);
    lv_obj_set_style_bg_color(o,lv_color_hex(bg==0x65DCC4?0x41BDA5:0x3B424B),LV_STATE_PRESSED);
    lv_obj_t *t=label(o,4,(h-32)/2,w-8,32,&s3_font_cn_28,fg);lv_obj_set_style_text_align(t,LV_TEXT_ALIGN_CENTER,0);lv_label_set_text(t,title);
    if(cb)lv_obj_add_event_cb(o,cb,LV_EVENT_CLICKED,(void *)(uintptr_t)target);
    if(caption)*caption=t;
    return o;
}
/* Both connection glyphs use a 36px vector canvas and 3px rounded strokes.
 * Their surrounding 48px button retains the existing settings action. */
static lv_obj_t *connection_stroke(lv_obj_t *parent,const lv_point_precise_t *points,unsigned count){
    lv_obj_t *line=lv_line_create(parent);lv_obj_set_pos(line,0,0);lv_line_set_points(line,points,count);
    lv_obj_set_style_line_width(line,3,0);lv_obj_set_style_line_rounded(line,true,0);
    lv_obj_remove_flag(line,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_SCROLLABLE);return line;
}
static void connection_icons_init(void){
    static const lv_point_precise_t stand[]={{18,26},{18,32}},base[]={{10,32},{26,32}};
    static const lv_point_precise_t bluetooth[]={{9,9},{27,27},{18,34},{18,2},{27,9},{9,27}};
    static const lv_point_precise_t offline[]={{6,32},{30,4}};
    lv_obj_t *glyph=group(connection,6,6,36,36);lv_obj_remove_flag(glyph,LV_OBJ_FLAG_CLICKABLE);
    connection_pc=group(glyph,0,0,36,36);lv_obj_remove_flag(connection_pc,LV_OBJ_FLAG_CLICKABLE);
    connection_frame=group(connection_pc,3,5,30,22);lv_obj_remove_flag(connection_frame,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_border_width(connection_frame,3,0);lv_obj_set_style_radius(connection_frame,3,0);
    connection_strokes[0]=connection_stroke(connection_pc,stand,2);connection_strokes[1]=connection_stroke(connection_pc,base,2);
    connection_bt=group(glyph,0,0,36,36);lv_obj_remove_flag(connection_bt,LV_OBJ_FLAG_CLICKABLE);
    connection_strokes[2]=connection_stroke(connection_bt,bluetooth,6);
    connection_offline=connection_strokes[3]=connection_stroke(glyph,offline,2);
    visible(connection_bt,false);
}
static void connection_icons_update(bool online,bool bluetooth){
    uint32_t color=online?0x65DCC4:MUTED;
    visible(connection_pc,!bluetooth);visible(connection_bt,bluetooth);visible(connection_offline,!online);
    lv_obj_set_style_border_color(connection_frame,lv_color_hex(color),0);
    for(unsigned i=0;i<4;++i)lv_obj_set_style_line_color(connection_strokes[i],lv_color_hex(color),0);
}
static void voice_clicked(lv_event_t *e){changed(voice_label,"准备中");if(voice_handler)voice_handler(e);next_tick=0;}
static unsigned phase(const char *s){return !strcmp(s,"working")?0:!strcmp(s,"waiting_user")?1:!strcmp(s,"done")?2:!strcmp(s,"error")?3:!strcmp(s,"idle")?4:5;}
static const char *phase_name(unsigned s){static const char *n[]={"运行中","等待确认","已完成","失败","空闲","状态未知"};return n[s<6?s:5];}
static uint32_t phase_color(unsigned p){return p==0?0xF1B876:p==1?0xF1C96A:p==2?0x65DCC4:p==3?0xFF8989:MUTED;}
static const s3_quota_t *quota(const s3_state_t *s,unsigned provider){for(unsigned i=0;i<s->quota_count;++i)if(!strcmp(s->quotas[i].name,names[provider]))return &s->quotas[i];return NULL;}
static const s3_session_t *task(const s3_state_t *s,unsigned provider){
    const s3_session_t *first=NULL;
    for(unsigned i=0;i<s->count;++i)if(!strcmp(s->sessions[i].agent,names[provider])){
        if(!first)first=&s->sessions[i];
        if(!strcmp(s->sessions[i].state,"working")||!strcmp(s->sessions[i].state,"waiting_user"))return &s->sessions[i];
    }
    return first;
}
static void reset_text(char *buf,size_t cap,int64_t reset,int64_t now){
    if(!reset){snprintf(buf,cap,"恢复时间未提供");return;}
    if(reset<=now){snprintf(buf,cap,"等待新额度数据");return;}
    time_t local=reset+8*3600;struct tm t;gmtime_r(&local,&t);int64_t left=reset-now;
    snprintf(buf,cap,"%02d/%02d %02d:%02d / %lld时%02lld分",t.tm_mon+1,t.tm_mday,t.tm_hour,t.tm_min,(long long)(left/3600),(long long)((left%3600)/60));
}
void s3_dashboard_init(lv_event_cb_t voice,lv_event_cb_t navigate){
    voice_handler=voice;bool logos_ready=s3_logos_init();lv_obj_t *screen=lv_screen_active();
    parked_rows=group(screen,0,0,1,1);visible(parked_rows,false);
    clock_label=label(screen,16,7,246,56,&lv_font_montserrat_48,WHITE);
    date_label=label(screen,18,59,246,28,&s3_font_cn_24,MUTED);
    connection=button(screen,416,11,48,48,"",0,0x65DCC4,navigate,2,&connection_label);
    lv_obj_set_style_bg_opa(connection,LV_OPA_TRANSP,0);
    lv_obj_set_style_bg_opa(connection,LV_OPA_40,LV_STATE_PRESSED);
    visible(connection_label,false);connection_icons_init();connection_icons_update(false,false);
    home=group(screen,0,88,480,338);
    agent_list=group(home,0,0,480,298);lv_obj_add_flag(agent_list,LV_OBJ_FLAG_SCROLLABLE);lv_obj_set_scroll_dir(agent_list,LV_DIR_VER);lv_obj_set_scrollbar_mode(agent_list,LV_SCROLLBAR_MODE_AUTO);
    agent_empty=label(home,32,116,416,68,&s3_font_cn_28,MUTED);lv_obj_set_style_text_align(agent_empty,LV_TEXT_ALIGN_CENTER,0);
    for(unsigned i=0;i<S3_AGENTS_MAX;++i){
        lv_obj_t *row=agent_rows[i]=group(parked_rows,16,i*98,448,98);
        lv_obj_add_flag(row,LV_OBJ_FLAG_SCROLL_ON_FOCUS);lv_obj_remove_flag(row,LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(row,navigate,LV_EVENT_CLICKED,(void *)(uintptr_t)6);
        agent_dots[i]=group(row,0,39,8,8);
        lv_obj_remove_flag(agent_dots[i],LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(agent_dots[i],lv_color_hex(0xFFAA42),0);
        lv_obj_set_style_bg_opa(agent_dots[i],LV_OPA_COVER,0);
        lv_obj_set_style_radius(agent_dots[i],LV_RADIUS_CIRCLE,0);
        agent_icons[i]=group(row,16,19,48,48);lv_obj_remove_flag(agent_icons[i],LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(agent_icons[i],lv_color_hex(WHITE),0);lv_obj_set_style_bg_opa(agent_icons[i],LV_OPA_COVER,0);
        lv_obj_set_style_clip_corner(agent_icons[i],true,0);
        lv_obj_set_style_border_width(agent_icons[i],2,0);lv_obj_set_style_border_color(agent_icons[i],lv_color_hex(WHITE),0);
        lv_obj_set_style_border_post(agent_icons[i],true,0);
        lv_obj_set_style_radius(agent_icons[i],10,0);
        lv_obj_t *glyph=lv_image_create(agent_icons[i]);if(logos_ready)lv_image_set_src(glyph,logos[i]);lv_obj_center(glyph);
        lv_obj_remove_flag(glyph,LV_OBJ_FLAG_CLICKABLE);lv_obj_set_style_image_recolor(glyph,lv_color_hex(0x000000),0);lv_obj_set_style_image_recolor_opa(glyph,LV_OPA_COVER,0);
        agent_texts[i]=label(row,80,9,244,70,&s3_font_cn_28,WHITE);
        agent_subtexts[i]=label(row,80,84,244,40,&s3_font_cn_24,MUTED);visible(agent_subtexts[i],false);
        lv_obj_t *quota_area=agent_quota_areas[i]=group(row,326,0,122,90);
        lv_obj_add_event_cb(quota_area,navigate,LV_EVENT_CLICKED,(void *)(uintptr_t)5);
        quota_values[i]=label(quota_area,0,28,122,32,&s3_font_cn_24,colors[i]);
        lv_obj_set_style_text_align(quota_values[i],LV_TEXT_ALIGN_RIGHT,0);
        // Adjacent segments avoid alpha compositing: remaining=50%, total track=10%.
        quota_remaining[i]=group(row,0,94,1,3);
        quota_track[i]=group(row,0,94,448,3);
        lv_obj_set_style_bg_opa(quota_remaining[i],128,0);
        lv_obj_set_style_bg_opa(quota_track[i],26,0);
        lv_obj_set_style_radius(quota_remaining[i],0,0);
        lv_obj_set_style_radius(quota_track[i],0,0);
        lv_obj_remove_flag(quota_remaining[i],LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(quota_track[i],LV_OBJ_FLAG_CLICKABLE);
    }
    completion=label(screen,286,59,178,28,&s3_font_cn_24,MUTED);
    lv_obj_set_style_text_align(completion,LV_TEXT_ALIGN_RIGHT,0);
    reset_label=label(home,16,308,248,28,&s3_font_cn_24,MUTED);
    manual_label=label(home,270,308,194,28,&s3_font_cn_24,MUTED);
    lv_obj_set_style_text_align(manual_label,LV_TEXT_ALIGN_RIGHT,0);
    /* Keep every entry in the same slot on every dashboard page. Navigation
     * highlights the selected page; no entry is hidden or replaced. */
    footer=group(screen,0,426,480,54);
    voice_button=button(footer,16,4,104,44,"语音",0x65DCC4,0x000000,voice_clicked,0,&voice_label);
    static const char *const navigation_names[]={"首页","额度","任务"};
    for(unsigned i=0;i<3;++i){
        navigation[i]=button(footer,130+i*114,4,i==2?106:104,44,navigation_names[i],0x252A31,WHITE,navigate,4+i,&navigation_labels[i]);
        lv_obj_set_style_border_width(navigation[i],2,0);
        lv_obj_set_style_border_color(navigation[i],lv_color_hex(0x252A31),0);
        lv_obj_center(navigation_labels[i]);
    }
    details=lv_obj_create(screen);lv_obj_set_pos(details,16,94);lv_obj_set_size(details,448,322);
    lv_obj_set_style_pad_all(details,0,0);lv_obj_set_style_border_width(details,0,0);lv_obj_set_style_bg_opa(details,LV_OPA_TRANSP,0);
    for(unsigned i=0;i<S3_AGENTS_MAX;++i){
        detail_rows[i]=group(parked_rows,0,i*168,440,160);
        detail_names[i]=label(detail_rows[i],4,4,240,30,&lv_font_montserrat_24,WHITE);
        detail_states[i]=label(detail_rows[i],246,5,190,30,&s3_font_cn_24,MUTED);lv_obj_set_style_text_align(detail_states[i],LV_TEXT_ALIGN_RIGHT,0);
        detail_texts[i]=label(detail_rows[i],4,42,432,62,&s3_font_cn_24,WHITE);
        detail_subtexts[i]=label(detail_rows[i],4,112,432,42,&s3_font_cn_24,MUTED);divider(detail_rows[i],0,159,440);
    }
    detail_empty=label(details,12,118,416,64,&s3_font_cn_28,MUTED);
    lv_obj_set_style_text_align(detail_empty,LV_TEXT_ALIGN_CENTER,0);
    visible(detail_empty,false);
    toast=label(screen,16,370,448,56,&s3_font_cn_24,WHITE);
    lv_obj_set_style_bg_opa(toast,LV_OPA_COVER,0);lv_obj_set_style_bg_color(toast,lv_color_hex(0x25423B),0);lv_obj_set_style_pad_all(toast,8,0);
    lv_obj_add_flag(toast,LV_OBJ_FLAG_CLICKABLE);lv_obj_add_event_cb(toast,navigate,LV_EVENT_CLICKED,(void *)(uintptr_t)6);
    s3_dashboard_show(4);
}
void s3_dashboard_show(unsigned p){
    if(current!=p&&atomic_exchange(&benchmark_active,false))s3_board_display_measure(false);
    bool show=p>=4&&p<=6;visible(clock_label,show);visible(date_label,show);visible(connection,show);visible(completion,show);visible(home,p==4);visible(details,p==5||p==6);
    visible(footer,show);
    for(unsigned i=0;i<3;++i){
        bool selected=p==4+i;
        lv_obj_set_style_bg_color(navigation[i],lv_color_hex(selected?0x233B34:0x252A31),0);
        lv_obj_set_style_border_color(navigation[i],lv_color_hex(selected?0x65DCC4:0x252A31),0);
        lv_obj_set_style_text_color(navigation_labels[i],lv_color_hex(selected?WHITE:MUTED),0);
    }
    visible(toast,false);if(current!=p){current=p;lv_obj_scroll_to_y(details,0,LV_ANIM_OFF);next_tick=0;}
}
static void update_home(const s3_state_t *s,int64_t epoch,bool voice){
    char text[512];
    unsigned order[S3_AGENTS_MAX],count=s3_visible_agents(s,order);int height=count&&count<3?294/(int)count:98;
    visible(agent_empty,count==0);changed(agent_empty,!s->online?"等待电脑连接":s->presence_known?"暂无已打开的 Agent":"等待应用状态");
    bool layout_changed=count!=layout_count||memcmp(order,layout_order,count*sizeof(*order));
    if(layout_changed){
        for(unsigned i=0;i<S3_AGENTS_MAX;++i){
            bool show=false;for(unsigned slot=0;slot<count;++slot)if(order[slot]==i){show=true;break;}
            lv_obj_t *parent=show?agent_list:parked_rows;
            if(lv_obj_get_parent(agent_rows[i])!=parent)lv_obj_set_parent(agent_rows[i],parent);
            visible(agent_rows[i],show);
        }
        memcpy(layout_order,order,count*sizeof(*order));layout_count=count;
    }
    for(unsigned slot=0;slot<count;++slot){
        unsigned i=order[slot];
        if(layout_changed){
            lv_obj_set_pos(agent_rows[i],16,slot*height);lv_obj_set_height(agent_rows[i],height);
            lv_obj_set_y(agent_icons[i],(height-48)/2);lv_obj_set_y(agent_dots[i],(height-8)/2);lv_obj_set_y(agent_quota_areas[i],(height-90)/2);
            lv_obj_set_y(quota_remaining[i],height-4);lv_obj_set_y(quota_track[i],height-4);
        }
        const s3_quota_t *q=quota(s,i);bool known=q&&q->remaining[0]>=0;
        bool stale=!s->online||(q&&q->observed_at&&epoch-q->observed_at>900);
        if(known)snprintf(text,sizeof(text),"%d%%%s",q->remaining[0],stale?"*":"");else snprintf(text,sizeof(text),"未提供");changed(quota_values[i],text);
        int remaining=known?q->remaining[0]:0;
        if(remaining>100)remaining=100;
        int width=(448*remaining+50)/100;
        uint32_t color=stale?0x777B87:colors[i];
        lv_obj_set_style_text_color(quota_values[i],lv_color_hex(color),0);
        lv_obj_set_style_bg_color(quota_remaining[i],lv_color_hex(color),0);
        lv_obj_set_style_bg_color(quota_track[i],lv_color_hex(color),0);
        visible(quota_remaining[i],width>0);
        lv_obj_set_width(quota_remaining[i],width>0?width:1);
        visible(quota_track[i],width<448);
        lv_obj_set_x(quota_track[i],width);
        lv_obj_set_width(quota_track[i],width<448?448-width:1);
        const s3_session_t *t=task(s,i);unsigned ph=t?phase(t->state):5;
        lv_obj_set_y(agent_texts[i],height>120&&t&&t->text[0]?9:(height-70)/2);
        visible(agent_dots[i],s->online&&t&&ph==0);
        if(voice&&i==0)changed(agent_texts[i],s->voice_text);
        else if(t&&t->title[0])changed(agent_texts[i],t->title);
        else {snprintf(text,sizeof(text),"%s\n%s",i==3?"DeepSeek":names[i],i==3?"Harness":"已打开");changed(agent_texts[i],text);}
        visible(agent_subtexts[i],height>120&&t&&t->text[0]);
        if(height>120){lv_obj_set_height(agent_subtexts[i],height-100);changed(agent_subtexts[i],t?t->text:"");}
    }
    if(layout_changed){lv_obj_update_layout(agent_list);lv_obj_readjust_scroll(agent_list,LV_ANIM_OFF);}
    const s3_quota_t *q=quota(s,0);
    if(q&&q->reset_at[0]>epoch){time_t local=q->reset_at[0]+8*3600;struct tm t;gmtime_r(&local,&t);snprintf(text,sizeof(text),"Codex 恢复 %02d:%02d",t.tm_hour,t.tm_min);}else snprintf(text,sizeof(text),q&&q->reset_at[0]?"等待新额度数据":"恢复时间未提供");changed(reset_label,text);
    if(q&&q->manual_resets>=0)snprintf(text,sizeof(text),"手动重置 %d 次",q->manual_resets);else snprintf(text,sizeof(text),"手动重置 未提供");changed(manual_label,text);
}
static void update_details(const s3_state_t *s,int64_t epoch){
    char text[512],r1[96],r2[96],manual[40];
    unsigned order[S3_AGENTS_MAX],count=s3_visible_agents(s,order);
    bool empty=current==5?count==0:s->count==0;visible(detail_empty,empty);
    changed(detail_empty,current==5?"暂无已打开的 Agent":"暂无任务记录");
    for(unsigned i=0;i<S3_AGENTS_MAX;++i){
        bool show=current==5?i<count:i<s->count;
        lv_obj_t *parent=show?details:parked_rows;
        if(lv_obj_get_parent(detail_rows[i])!=parent){lv_obj_set_parent(detail_rows[i],parent);if(show)lv_obj_set_pos(detail_rows[i],0,i*168);}
        visible(detail_rows[i],show);if(!show)continue;
        if(current==5){
            unsigned provider=order[i];const s3_quota_t *q=quota(s,provider);changed(detail_names[i],names[provider]);
            if(q&&q->remaining[0]>=0)snprintf(text,sizeof(text),"余量 %d%%",q->remaining[0]);else snprintf(text,sizeof(text),"额度未提供");changed(detail_states[i],text);
            lv_obj_set_style_text_color(detail_states[i],lv_color_hex(colors[provider]),0);
            reset_text(r1,sizeof(r1),q?q->reset_at[0]:0,epoch);reset_text(r2,sizeof(r2),q?q->reset_at[1]:0,epoch);
            if(q&&q->manual_resets>=0)snprintf(manual,sizeof(manual),"%d 次",q->manual_resets);else snprintf(manual,sizeof(manual),"未提供");
            if(q&&q->remaining[1]>=0)snprintf(text,sizeof(text),"%s\n周窗口 %d%% / %s",r1,q->remaining[1],r2);else snprintf(text,sizeof(text),"%s\n手动重置：%s",r1,manual);changed(detail_texts[i],text);
            snprintf(text,sizeof(text),"%s%s",q?q->source:"等待电脑数据",q&&q->observed_at&&epoch-q->observed_at>900?" / 旧记录":"");changed(detail_subtexts[i],text);
        }else{
            const s3_session_t *t=&s->sessions[i];unsigned ph=phase(t->state);changed(detail_names[i],t->agent);changed(detail_states[i],phase_name(ph));lv_obj_set_style_text_color(detail_states[i],lv_color_hex(phase_color(ph)),0);
            changed(detail_texts[i],t->title);changed(detail_subtexts[i],t->text);
        }
    }
}
void s3_dashboard_tick(const s3_state_t *s,uint64_t now,bool voice,unsigned pending){
    benchmark_tick(now);
    if(s->notice_id[0]&&strcmp(s->notice_id,notice_seen)){
        snprintf(notice_seen,sizeof(notice_seen),"%s",s->notice_id);
        if(now-s->notice_ms<10000&&!voice){s3_audio_tone(880,110,16);s3_audio_tone(1175,150,16);}
    }
    bool alert=s->notice[0]&&now-s->notice_ms<9000;
    int32_t pairing=s3_bluetooth_pairing_code();
    if(pairing>=0&&current>=4&&current<=6){char code[64];snprintf(code,sizeof(code),"蓝牙配对码 %06ld",(long)pairing);changed(toast,code);visible(toast,true);lv_obj_move_foreground(toast);}
    else if(alert&&current>=4&&current<=6){changed(toast,s->notice);visible(toast,true);lv_obj_move_foreground(toast);}else visible(toast,false);
    unsigned voice_mode=pending?pending:voice?3:0;if(voice_mode!=last_voice_mode){last_voice_mode=voice_mode;next_tick=0;}
    if(now<next_tick||current<4||current>6)return;
    next_tick=now+1000;
    char text[128];int64_t epoch=s->clock_epoch?s->clock_epoch+(now-s->clock_sync_ms)/1000:0;
    if(epoch){time_t local=epoch+8*3600;struct tm t;gmtime_r(&local,&t);snprintf(text,sizeof(text),"%02d:%02d",t.tm_hour,t.tm_min);changed(clock_label,text);snprintf(text,sizeof(text),"%04d.%02d.%02d",t.tm_year+1900,t.tm_mon+1,t.tm_mday);changed(date_label,text);}else{changed(clock_label,"--:--");changed(date_label,"等待时间同步");}
    bool bluetooth=s->online&&!strcmp(s->transport,"Bluetooth LE");
    changed(connection_label,s->online?(bluetooth?"蓝牙已连接":"电脑已连接"):"电脑未连接");
    connection_icons_update(s->online,bluetooth);
    changed(voice_label,pending==1?"准备中":pending==2?"结束中":voice?"结束":"语音");
    unsigned done=0;for(unsigned i=0;i<s->count;++i)if(!strcmp(s->sessions[i].state,"done")){++done;}
    snprintf(text,sizeof(text),"已完成 %u 项",done);changed(completion,text);
    if(current==4)update_home(s,epoch,voice);else update_details(s,epoch);
}
