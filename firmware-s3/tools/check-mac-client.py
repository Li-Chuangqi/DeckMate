#!/usr/bin/env python3
"""Exercise the shipped bridge entry point in a clean home without a device."""
import argparse,json,os,select,signal,socket,subprocess,tempfile,time,urllib.parse,urllib.request
from pathlib import Path

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('app',type=Path);parser.add_argument('--output',type=Path,required=True);args=parser.parse_args()
    resources=args.app.resolve()/'Contents/Resources';python=resources/'runtime/python/bin/python3.12';tools=resources/'bridge/firmware-s3/tools'
    with socket.socket() as sock:sock.bind(('127.0.0.1',0));port=sock.getsockname()[1]
    report={'appVersion':'0.1.1','cleanHome':True,'deviceOpened':False,'checks':{}}
    with tempfile.TemporaryDirectory(prefix='agent-deck-startup-',dir='/private/tmp') as name:
        home=Path(name);state=home/'.config/hachimodock-s3'
        env={'HOME':name,'PATH':str(resources/'runtime/node/bin')+':/usr/bin:/bin','PYTHONHOME':str(resources/'runtime/python'),
            'PYTHONNOUSERSITE':'1','PYTHONDONTWRITEBYTECODE':'1','PYTHONPATH':str(tools)}
        log=open(home/'bridge.log','wb')
        child=subprocess.Popen([str(python),str(tools/'voice_bridge.py'),'--service','--port','agent-deck-no-device-test',
            '--transport','usb','--control-port',str(port),'--parent-pid',str(os.getpid())],env=env,cwd=name,stdout=log,stderr=log)
        try:
            until=time.monotonic()+12
            while not (state/'controller.json').exists():
                if child.poll() is not None:raise RuntimeError('packaged bridge exited during startup')
                if time.monotonic()>until:raise RuntimeError('packaged bridge startup timeout')
                time.sleep(.1)
            token=urllib.parse.urlparse(json.loads((state/'controller.json').read_text())['url']).fragment
            def api(endpoint):
                req=urllib.request.Request(f'http://127.0.0.1:{port}'+endpoint,data=b'{}',headers={'Content-Type':'application/json','X-Hachi-Token':token})
                with urllib.request.urlopen(req,timeout=8) as response:return json.load(response)
            status=api('/api/status');agents=api('/api/agents');setup=api('/api/setup')
            assert status['connected'] is False and status['hostBridgeVersion']=='0.6.6-mac-client'
            assert len(agents['agents'])==40 and setup['helpersReady'] is True
            report['checks'].update(serviceStartup=True,authenticatedAPI=True,agentCatalog=True,setupChecks=True)
        finally:
            child.terminate()
            try:child.wait(timeout=6)
            except subprocess.TimeoutExpired:child.kill();child.wait();raise RuntimeError('packaged bridge did not shut down')
            log.close()
        report['checks']['cleanShutdown']=not (state/'controller.json').exists()
        assert report['checks']['cleanShutdown']
        command=[str(python),str(tools/'voice_bridge.py'),'--service','--port','agent-deck-no-device-test','--transport','usb','--control-port',str(port)]
        launcher_code='import os,subprocess,signal; p=subprocess.Popen('+repr(command)+'+["--parent-pid",str(os.getpid())],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL); print(p.pid,flush=True); signal.pause()'
        launcher=subprocess.Popen([str(python),'-c',launcher_code],env=env,cwd=name,stdout=subprocess.PIPE,text=True)
        orphan=None
        try:
            if not select.select([launcher.stdout],[],[],5)[0]:raise RuntimeError('parent watcher launcher timeout')
            orphan=int(launcher.stdout.readline())
            until=time.monotonic()+8
            while not (state/'controller.json').exists():
                if time.monotonic()>until:raise RuntimeError('parent watcher service startup timeout')
                time.sleep(.1)
            launcher.terminate();launcher.wait(timeout=3)
            until=time.monotonic()+8
            while (state/'controller.json').exists():
                if time.monotonic()>until:raise RuntimeError('backend outlived owning client')
                time.sleep(.1)
            report['checks']['parentCrashCleanup']=True
        finally:
            if launcher.poll() is None:launcher.terminate();launcher.wait(timeout=3)
            launcher.stdout.close()
            if orphan and (state/'controller.json').exists():
                try:os.kill(orphan,signal.SIGTERM)
                except ProcessLookupError:pass
    args.output.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))

if __name__=='__main__':main()
