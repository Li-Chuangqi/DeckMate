#include "touch_state.h"
/* CO5300 MADCTL 0xA0. Waveshare's matching BSP uses swap_xy + mirror_y
 * (mirror before swap). Use 479 so every mapped point remains in 0..479. */
bool s3_touch_to_display(uint16_t raw_x,uint16_t raw_y,uint16_t *x,uint16_t *y) {
    if(raw_x>=480||raw_y>=480)return false;
    *x=479-raw_y;*y=raw_x;return true;
}
bool s3_touch_update(s3_touch_state_t *s,bool valid,bool pressed,uint16_t x,uint16_t y,uint32_t now,s3_touch_sample_t *event) {
    if(valid&&pressed&&(x>=480||y>=480))valid=false;
    if(!valid) {
        if(!s->last.pressed||(uint32_t)(now-s->last_valid)<200)return false;
        s->last.pressed=false;s->last.cancel=true;s->last.timestamp=now;*event=s->last;return true;
    }
    s->last_valid=now;
    bool changed=pressed!=s->last.pressed||(pressed&&(x!=s->last.x||y!=s->last.y));
    s->last.cancel=false;s->last.pressed=pressed;s->last.timestamp=now;
    if(pressed){s->last.x=x;s->last.y=y;}
    if(changed)*event=s->last;
    return changed;
}
