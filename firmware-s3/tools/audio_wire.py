"""Self-contained 20ms USB / 40ms BLE PCM/IMA-ADPCM audio frames."""
import audioop,base64

def decode_audio(payload):
    raw=base64.b64decode(payload.get('data',''),validate=True)
    codec=payload.get('codec','pcm_s16le')
    if codec=='ima-adpcm':
        predictor=payload.get('predictor');index=payload.get('stepIndex')
        if type(predictor) is not int or not -32768<=predictor<=32767 or type(index) is not int or not 0<=index<=88 or len(raw) not in (160,320):
            raise ValueError('Invalid ADPCM frame')
        pcm,_=audioop.adpcm2lin(raw,2,(predictor,index))
    elif codec=='pcm_s16le':pcm=raw
    else:raise ValueError('Unsupported audio codec')
    if len(pcm) not in ((640,1280) if codec=='ima-adpcm' else (640,)):raise ValueError('Invalid device PCM')
    return pcm
