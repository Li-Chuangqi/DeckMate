"""Pack A4 glyphs in flash, decode once to A8 for LVGL's software renderer."""
from pathlib import Path
import json
ROOT=Path(__file__).resolve().parents[1]
catalog=json.loads((ROOT/'tools/agents/catalog.json').read_text())
rows=['#include "agent_logos.h"','// Compact A4 in flash; decoded A8 in LVGL PSRAM, once at startup.']
headers=['#pragma once','#include "lvgl.h"','bool s3_logos_init(void);']
ids=[]
for agent in catalog:
    name=agent['id'].replace('-','_');ids.append(name)
    data=(ROOT/'tools/agents/masks'/f"{agent['id']}.a4").read_bytes()
    assert len(data)==648
    rows.append(f'static const uint8_t {name}_pixels[] __attribute__((aligned(4))) = {{')
    rows.extend(','.join(str(n) for n in data[i:i+32])+',' for i in range(0,len(data),32))
    rows.append('};')
    rows.append(f'lv_image_dsc_t s3_logo_{name}={{.header={{.magic=LV_IMAGE_HEADER_MAGIC,.cf=LV_COLOR_FORMAT_A8,.w=36,.h=36,.stride=36}},.data_size=1296}};')
    headers.append(f'extern lv_image_dsc_t s3_logo_{name};')
rows.append('bool s3_logos_init(void){')
rows.append('static bool ready=false;if(ready)return true;')
rows.append('const uint8_t *packed[]={'+','.join(n+'_pixels' for n in ids)+'};')
rows.append('lv_image_dsc_t *images[]={'+','.join('&s3_logo_'+n for n in ids)+'};')
rows.append(f'uint8_t *alpha=lv_malloc({len(ids)}*1296);if(!alpha)return false;')
rows.append(f'for(unsigned i=0;i<{len(ids)};++i){{uint8_t *mask=alpha+i*1296;for(unsigned j=0;j<648;++j){{mask[j*2]=(packed[i][j]>>4)*17;mask[j*2+1]=(packed[i][j]&15)*17;}}images[i]->data=mask;}}')
rows.append('ready=true;return true;}')
(ROOT/'main/agent_logos.c').write_text('\n'.join(rows)+'\n')
(ROOT/'main/agent_logos.h').write_text('\n'.join(headers)+'\n')
