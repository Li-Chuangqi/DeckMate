#!/usr/bin/env python3
"""Report a CLI agent task to the AMOLED. Wrap a command or send a status."""
import argparse,json,subprocess,sys,urllib.request,uuid,threading
from agent_events import PROVIDERS
from pathlib import Path
ROOT=Path.home()/'.config/hachimodock-s3'
def send(data):
    config=json.loads((ROOT/'controller.json').read_text())
    token=config['url'].split('#',1)[1]
    req=urllib.request.Request('http://127.0.0.1:21347/api/agent-event',data=json.dumps(data).encode(),headers={'Content-Type':'application/json','X-Hachi-Token':token},method='POST')
    with urllib.request.urlopen(req,timeout=5) as r:
        if not json.load(r).get('ok'):raise RuntimeError('event_rejected')
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--agent',required=True,choices=sorted(PROVIDERS))
    p.add_argument('--title',required=True);p.add_argument('--id');p.add_argument('--state',choices=['working','waiting_user','done','error','idle'])
    p.add_argument('--content',default='');p.add_argument('command',nargs=argparse.REMAINDER)
    a=p.parse_args();event={'agent':a.agent,'title':a.title,'id':a.id or uuid.uuid4().hex,'content':a.content}
    cmd=a.command[1:] if a.command[:1]==['--'] else a.command
    if cmd:
        send({**event,'state':'working'})
        stopped=threading.Event()
        def presence(running):
            try:send({'kind':'presence','agent':a.agent,'running':running,'ttl':30})
            except (OSError,ValueError):pass
        def heartbeat():
            presence(True)
            while not stopped.wait(10):presence(True)
        thread=threading.Thread(target=heartbeat,daemon=True);thread.start()
        try:result=subprocess.run(cmd);code=result.returncode
        except KeyboardInterrupt:code=130
        except OSError:code=127
        finally:stopped.set();thread.join(timeout=6);presence(False)
        send({**event,'state':'done' if code==0 else 'error','content':'命令退出码 '+str(code)})
        raise SystemExit(code)
    if not a.state or not a.id:p.error('status events require --state and --id, or provide a command after --')
    send({**event,'state':a.state})
if __name__=='__main__':main()
