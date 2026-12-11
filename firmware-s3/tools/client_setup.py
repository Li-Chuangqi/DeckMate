"""Read-only first-run checks. No permission prompts or input-source changes."""
import asyncio,json
from pathlib import Path
from system_dictation import command,HELPER
from doubao_input import KEY

async def inspect_setup():
    async def read(executable,*args):
        try:return json.loads(await command(executable,*args))
        except Exception:return None
    devices,key=await asyncio.gather(read(HELPER,'devices'),read(KEY,'status'))
    return {'keyboardAccess':key.get('eventAccess') if isinstance(key,dict) else None,
        'audioLoopback':any(row.get('uid')=='BlackHole2ch_UID' for row in devices) if isinstance(devices,list) else None,
        'helpersReady':all((HELPER.parent/name).is_file() for name in ('agent-audio-pipe','agent-voice-key','agent-input-methods','agent-doubao-settings','agent-presence','agent-ble-transport')),
        'audioDriverOnDisk':Path('/Library/Audio/Plug-Ins/HAL/BlackHole2ch.driver').exists(),
        'audioDownloadURL':'https://existential.audio/blackhole/'}

async def inspect_agents():
    """Application/executable metadata only; works before a device is connected."""
    try:
        raw=json.loads(await command(HELPER.parent/'agent-presence',Path(__file__).parent/'agents/catalog.json'))
        if raw.get('known') is not True:return {}
        return raw
    except Exception:return {}
