#include "touch_state.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
int main(void) {
    uint16_t x,y;
    /* Native touch coordinates at each visible bottom navigation target.
     * Regression: the reported (405,231) used to miss every bottom button. */
    assert(s3_touch_to_display(418,327,&x,&y)&&x==152&&y==418);
    assert(s3_touch_to_display(418,239,&x,&y)&&x==240&&y==418);
    assert(s3_touch_to_display(418,151,&x,&y)&&x==328&&y==418);
    assert(s3_touch_to_display(405,231,&x,&y)&&x==248&&y==405);
    assert(s3_touch_to_display(0,0,&x,&y)&&x==479&&y==0);
    assert(s3_touch_to_display(479,479,&x,&y)&&x==0&&y==479);
    assert(!s3_touch_to_display(480,0,&x,&y));
    s3_touch_state_t s={0};s3_touch_sample_t events[4],event;unsigned count=0;
    /* A UI stalled through a short tap must receive both edges, with the
     * original time and release coordinate, even with a no-data packet. */
    assert(s3_touch_update(&s,true,true,240,418,10,&events[count++]));
    assert(!s3_touch_update(&s,false,false,0,0,20,&event));
    assert(s3_touch_update(&s,true,false,0,0,30,&events[count++]));
    assert(count==2&&events[0].pressed&&!events[1].pressed&&!events[1].cancel);
    assert(events[1].x==240&&events[1].y==418&&events[1].timestamp==30);
    /* Stationary valid reports keep a long hold alive without flooding the
     * event FIFO. Only actual movement generates another contact sample. */
    assert(s3_touch_update(&s,true,true,152,418,100,&event));
    for(uint32_t t=110;t<=1100;t+=10)assert(!s3_touch_update(&s,true,true,152,418,t,&event));
    assert(s3_touch_update(&s,true,true,160,410,1110,&event)&&event.pressed);
    assert(!s3_touch_update(&s,false,false,0,0,1200,&event));
    assert(s3_touch_update(&s,false,false,0,0,1310,&event)&&event.cancel&&!event.pressed);
    assert(!s3_touch_update(&s,false,false,0,0,1500,&event));
    /* Invalid coordinates never become clicks; a fresh valid press recovers. */
    assert(!s3_touch_update(&s,true,true,500,100,1510,&event));
    assert(s3_touch_update(&s,true,true,328,418,1520,&event)&&!event.cancel);
    assert(s3_touch_update(&s,true,false,0,0,1540,&event)&&!event.pressed);
    /* Millisecond wraparound must not cancel a newly pressed finger. */
    s=(s3_touch_state_t){0};
    assert(s3_touch_update(&s,true,true,200,200,UINT32_MAX-99,&event));
    assert(!s3_touch_update(&s,false,false,0,0,50,&event));
    assert(s3_touch_update(&s,false,false,0,0,100,&event)&&event.cancel);
    puts("Touch rotation, edge, no-data, long-hold, cancellation and clock-wrap checks passed");
    return 0;
}
