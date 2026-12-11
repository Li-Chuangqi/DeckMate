"""Validated, bounded local agent events. No command execution or credentials."""
import math
import time
import json
from pathlib import Path
CATALOG=json.loads((Path(__file__).parent/'agents/catalog.json').read_text())
PROVIDERS={agent['id'] for agent in CATALOG}
STATES={'working','waiting_user','done','error','idle'}
def validate_event(data,now=None):
    now=time.time() if now is None else now
    if data.get('agent') not in PROVIDERS:raise ValueError('unknown_agent')
    out={'agent':data['agent']}
    if data.get('kind','task')=='task':
        for field,limit in [('id',100),('title',60),('content',160)]:
            value=data.get(field,'')
            if not isinstance(value,str) or len(value)>limit or (field in ('id','title') and not value):raise ValueError('invalid_'+field)
            if any(0xd800<=ord(c)<=0xdfff for c in value):raise ValueError('invalid_unicode')
            if any(ord(c)<32 and c not in '\n\t' for c in value):raise ValueError('control_character')
            out[field]=value
        if data.get('state') not in STATES:raise ValueError('invalid_state')
        out.update(state=data['state'],updated=int(now*1000),kind='task')
    elif data['kind']=='presence':
        if type(data.get('running')) is not bool:raise ValueError('invalid_presence')
        ttl=data.get('ttl',30)
        if type(ttl) is not int or not 5<=ttl<=300:raise ValueError('invalid_presence_ttl')
        out.update(kind='presence',running=data['running'],ttl=ttl,observedAt=int(now))
    elif data['kind']=='quota':
        count=data.get('manualResets')
        if count is not None and (type(count) is not int or not 0<=count<=1000000):raise ValueError('invalid_reset_count')
        windows=data.get('windows',[])
        if not isinstance(windows,list) or len(windows)>2:raise ValueError('invalid_windows')
        result=[]
        for window in windows:
            if not isinstance(window,dict):raise ValueError('invalid_window')
            remaining=window.get('remaining');reset=window.get('resetAt')
            if type(remaining) not in (int,float) or not math.isfinite(remaining) or not 0<=remaining<=100:raise ValueError('invalid_remaining')
            if reset is not None and (type(reset) is not int or not 1700000000<=reset<=4102444800):raise ValueError('invalid_reset_time')
            result.append({'remaining':remaining,'resetAt':reset})
        out.update(kind='quota',manualResets=count,windows=result,observedAt=int(now))
    else:raise ValueError('invalid_event_kind')
    return out

def merge_event(existing,event):
    tasks=list(existing.get('tasks',[]));quotas=dict(existing.get('quotas',{}))
    if event['kind']=='task':
        tasks=[t for t in tasks if (t.get('agent'),t.get('id'))!=(event['agent'],event['id'])]
        tasks.append(event);tasks=tasks[-128:]
    elif event['kind']=='quota':quotas[event['agent']]=event
    presences=dict(existing.get('presences',{}))
    if event['kind']=='presence':presences[event['agent']]=event
    return {'tasks':tasks,'quotas':quotas,'presences':presences}
