#pragma once
#include <stdint.h>
#include <stddef.h>
typedef struct {int predictor,index;} s3_adpcm_state_t;
/* IMA ADPCM, high nibble first, matching Python audioop's wire convention. */
void s3_adpcm_encode(const int16_t *pcm,size_t count,uint8_t *out,s3_adpcm_state_t *state);
