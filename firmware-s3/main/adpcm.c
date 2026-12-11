#include "adpcm.h"
static const int steps[89]={7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
static const int shifts[8]={-1,-1,-1,-1,2,4,6,8};
void s3_adpcm_encode(const int16_t *pcm,size_t count,uint8_t *out,s3_adpcm_state_t *s){
    for(size_t i=0;i<count;++i){
        int step=steps[s->index],diff=(int)pcm[i]-s->predictor,code=0,delta=step>>3;
        if(diff<0){code=8;diff=-diff;}
        if(diff>=step){code|=4;diff-=step;delta+=step;}step>>=1;
        if(diff>=step){code|=2;diff-=step;delta+=step;}step>>=1;
        if(diff>=step){code|=1;delta+=step;}
        s->predictor+=(code&8)?-delta:delta;
        if(s->predictor>32767)s->predictor=32767;
        if(s->predictor< -32768)s->predictor=-32768;
        s->index+=shifts[code&7];if(s->index<0)s->index=0;if(s->index>88)s->index=88;
        if(i&1)out[i/2]|=(uint8_t)code;else out[i/2]=(uint8_t)(code<<4);
    }
}
