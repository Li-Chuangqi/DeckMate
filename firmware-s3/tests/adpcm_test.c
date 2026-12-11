#include "adpcm.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void){
    const int16_t pcm[16]={-32768,-20000,-12000,-4000,0,1000,4000,12000,24000,32767,14000,1000,-2000,-14000,-24000,0};
    const uint8_t expected[8]={0xff,0xfa,0x70,0x27,0x53,0xea,0x8b,0xa7};
    uint8_t out[160];s3_adpcm_state_t state={1234,37};
    s3_adpcm_encode(pcm,16,out,&state);
    assert(!memcmp(out,expected,8));assert(state.predictor==861&&state.index==87);
    int16_t silence[320]={0};state=(s3_adpcm_state_t){0};
    s3_adpcm_encode(silence,320,out,&state);
    for(unsigned i=0;i<sizeof(out);++i)assert(out[i]==0);
    assert(state.predictor==0&&state.index==0);
    puts("BLE IMA ADPCM matches audioop reference (ASan + UBSan)");return 0;
}
