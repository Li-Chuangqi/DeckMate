#!/usr/bin/env python3
"""Build an arm64 menu-bar app with a private, relocatable Python/Node bridge."""
import argparse,hashlib,json,os,plistlib,re,shutil,subprocess,sys
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
MONITORS=['codex-log-monitor.js','claude-log-monitor.js','antigravity-log-monitor.js','dsh-status-monitor.js','hermes-monitor.js','mimo-desktop-monitor.js']
PYTHON_MODULES=['voice_bridge.py','doubao_duplex.py','system_dictation.py','doubao_input.py','audio_wire.py','ble_transport.py','transport_priority.py','usb_transport.py','lan_transport.py','local_control.py','agent_events.py','voice_inputs.py','client_setup.py']
JS_MODULES=['agent-monitor.cjs','codex-monitor.cjs','grok-cache.cjs','agent-presence.cjs','agent-catalog.cjs','agent-routing.cjs','codex-live-quota.cjs','quota-freshness.cjs']
HELPERS=['agent-audio-pipe','agent-voice-key','agent-input-methods','agent-doubao-settings','agent-presence','agent-ble-transport']
DEPENDENCIES=['pyserial','cryptography','cffi','pycparser','websockets','certifi','typing_extensions']

def run(*args,**kwargs):return subprocess.run([str(a) for a in args],check=True,**kwargs)
def copy(source,target):
    target.parent.mkdir(parents=True,exist_ok=True)
    if source.is_dir():shutil.copytree(source,target,dirs_exist_ok=True,ignore=shutil.ignore_patterns('__pycache__','*.pyc','tests','test'))
    else:shutil.copy2(source,target)
def adapter_closure():
    base=ROOT.parent/'pc/src-tauri/bridge';pending=[base/'agents'/name for name in MONITORS];seen=set()
    while pending:
        item=pending.pop().resolve()
        if item in seen:continue
        if not item.is_relative_to(base):raise RuntimeError('adapter escaped bridge source tree')
        seen.add(item)
        for name in re.findall(r'''require\(["']([^"']+)["']\)''',item.read_text()):
            if not name.startswith('.'):continue
            q=item.parent/name
            resolved=next((p for p in [q,q.with_suffix('.js'),q/'index.js'] if p.is_file()),None)
            if not resolved:raise RuntimeError('unresolved bundled adapter dependency: '+name)
            pending.append(resolved)
    return seen
def macho(path):
    if path.is_symlink() or not path.is_file():return False
    with path.open('rb') as stream:return stream.read(4) in [b'\xcf\xfa\xed\xfe',b'\xca\xfe\xba\xbe',b'\xca\xfe\xba\xbf']
def validate_native(path):
    raw=subprocess.check_output(['otool','-L',str(path)],text=True)
    for line in raw.splitlines()[1:]:
        if not line.startswith(('\t',' ')):continue
        dependency=line.strip().split(' (',1)[0]
        if dependency.startswith('/') and not dependency.startswith(('/usr/lib/','/System/Library/')):
            raise RuntimeError('nonportable binary dependency: '+str(path)+' -> '+dependency)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--python-source',type=Path,required=True)
    parser.add_argument('--dependency-python',type=Path,required=True)
    parser.add_argument('--node',type=Path,default=Path('/usr/local/bin/node'))
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args();app=args.output.resolve()
    if app.suffix!='.app':parser.error('output must be an .app directory')
    if app.exists():shutil.rmtree(app)
    contents=app/'Contents';resources=contents/'Resources';macos=contents/'MacOS'
    macos.mkdir(parents=True);resources.mkdir()
    run('xcrun','swiftc','-parse-as-library','-swift-version','5','-O','-target','arm64-apple-macos14.2',
        ROOT/'mac-client/AppMain.swift',ROOT/'mac-client/ClientModel.swift',ROOT/'mac-client/ClientViews.swift',ROOT/'mac-client/ClientSettings.swift','-o',macos/'AgentDeck')
    info={'CFBundleIdentifier':'com.hachimodock.agentdeck','CFBundleName':'DeckMate','CFBundleDisplayName':'DeckMate',
        'CFBundleExecutable':'AgentDeck','CFBundlePackageType':'APPL','CFBundleShortVersionString':'0.1.1','CFBundleVersion':'2',
        'LSMinimumSystemVersion':'14.2','LSUIElement':True,'NSHighResolutionCapable':True,
        'NSBluetoothAlwaysUsageDescription':'在 USB 断开时连接你的 DeckMate，传输设备按键、状态和板载麦克风声音。',
        'NSMicrophoneUsageDescription':'仅在选择系统语音功能时，将设备麦克风用于你主动开始的语音输入。',
        'NSAppleEventsUsageDescription':'仅在选择系统听写兼容模式时调用系统听写快捷键。',
        'NSAppTransportSecurity':{'NSAllowsLocalNetworking':True},'CFBundleIconFile':'AgentDeck'}
    with (contents/'Info.plist').open('wb') as stream:plistlib.dump(info,stream)
    python=resources/'runtime/python';(python/'bin').mkdir(parents=True);(python/'lib').mkdir()
    copy(args.python_source/'bin/python3.12',python/'bin/python3.12')
    (python/'bin/python3').symlink_to('python3.12')
    stdlib=args.python_source/'lib/python3.12'
    for source in stdlib.iterdir():
        if source.name in ('site-packages','__pycache__','test','tests','idlelib','tkinter','ensurepip'):continue
        copy(source,python/'lib/python3.12'/source.name)
    for file in (python/'lib/python3.12/lib-dynload').glob('_tkinter*'):file.unlink()
    for source in (args.python_source/'lib').glob('*.dylib'):
        if 'tcl' not in source.name:copy(source,python/'lib'/source.name)
    query='import importlib.metadata as m,json;print(json.dumps({n:str(m.distribution(n)._path) for n in '+repr(DEPENDENCIES)+'}))'
    distributions=json.loads(subprocess.check_output([str(args.dependency_python),'-c',query],text=True))
    site=python/'lib/python3.12/site-packages';site.mkdir(exist_ok=True)
    for name,raw in distributions.items():
        metadata=Path(raw);copy(metadata,site/metadata.name)
        dist_files=(metadata/'top_level.txt').read_text().splitlines() if (metadata/'top_level.txt').exists() else []
        if not dist_files:dist_files={'pyserial':['serial'],'cryptography':['cryptography'],'websockets':['websockets'],'certifi':['certifi'],'typing_extensions':['typing_extensions']}[name]
        for module in dist_files:
            source=metadata.parent/module
            if source.is_dir():copy(source,site/source.name)
            else:
                candidates=list(metadata.parent.glob(module+'.*'))
                if not candidates:raise RuntimeError('missing Python module: '+module)
                for candidate in candidates:
                    if candidate.suffix in ('.py','.so'):copy(candidate,site/candidate.name)
    node=resources/'runtime/node/bin/node';node.parent.mkdir(parents=True)
    architectures=subprocess.check_output(['lipo','-archs',str(args.node)],text=True).split()
    if len(architectures)>1:run('lipo',args.node,'-thin','arm64','-output',node)
    else:copy(args.node,node)
    node.chmod(0o755)
    bridge=resources/'bridge/firmware-s3';tools=bridge/'tools'
    for name in PYTHON_MODULES+JS_MODULES+['control.html','voice-inputs.json']:copy(ROOT/'tools'/name,tools/name)
    copy(ROOT/'tools/macos/dictation.applescript',tools/'macos/dictation.applescript')
    copy(ROOT/'tools/agents/catalog.json',tools/'agents/catalog.json')
    copy(ROOT/'tools/agents/masks',tools/'agents/masks')
    for helper in HELPERS:
        source=ROOT/'build/host-tools'/helper
        build=subprocess.check_output(['xcrun','vtool','-show-build',str(source)],text=True)
        match=re.search(r'minos\s+(\d+)\.(\d+)',build)
        if not match or tuple(map(int,match.groups()))>(14,2):raise RuntimeError('rebuild helper for macOS 14.2: '+helper)
        copy(source,bridge/'build/host-tools'/helper)
    for source in adapter_closure():copy(source,resources/'bridge'/source.relative_to(ROOT.parent))
    licenses=resources/'Licenses';licenses.mkdir()
    for source in [ROOT.parent/'LICENSE',ROOT.parent/'THIRD_PARTY_NOTICES.md',ROOT/'tools/agents/icons-src/LobeHub-LICENSE',
                   ROOT/'tools/macos/licenses/MMKV-LICENSE.txt',stdlib/'LICENSE.txt',ROOT/'build/mac-client/licenses/Node-LICENSE.txt']:
        if not source.is_file():raise RuntimeError('missing license: '+str(source))
        copy(source,licenses/(('Python-' if source==stdlib/'LICENSE.txt' else '')+source.name))
    copy(ROOT/'mac-client',resources/'Source/mac-client')
    for source in [ROOT/'tools/build-mac-client.py',ROOT/'tools/client_setup.py']:copy(source,resources/'Source/tools'/source.name)
    iconset=ROOT/'build/mac-client/AgentDeck.iconset'
    run('xcrun','swift',ROOT/'mac-client/MakeIcon.swift',iconset)
    import struct
    icon_chunks=[]
    icon_types={(16,1):b'icp4',(16,2):b'ic11',(32,1):b'icp5',(32,2):b'ic12',(128,1):b'ic07',(128,2):b'ic13',(256,1):b'ic08',(256,2):b'ic14',(512,1):b'ic09',(512,2):b'ic10'}
    for (size,scale),kind in icon_types.items():
        png=(iconset/f'icon_{size}x{size}{"@2x" if scale==2 else ""}.png').read_bytes()
        icon_chunks.append(kind+struct.pack('>I',len(png)+8)+png)
    payload=b''.join(icon_chunks)
    (resources/'AgentDeck.icns').write_bytes(b'icns'+struct.pack('>I',len(payload)+8)+payload)
    (resources/'README.txt').write_text('DeckMate 0.1.1\nApple Silicon · macOS 14.2+\n首次安装请打开应用，完成设备、按键权限、音频组件与输入法检测。\n退出菜单栏应用会结束其拥有的连接服务。\n此构建为本地测试签名，未完成 Developer ID 签名和 Apple 公证。\n不包含账号、凭据、聊天、录音或本机配对文件。\n',encoding='utf8')
    env={**os.environ,'PYTHONHOME':str(python),'PYTHONNOUSERSITE':'1','PYTHONDONTWRITEBYTECODE':'1','PYTHONPATH':str(tools)}
    run(python/'bin/python3.12','-B','-c','import serial,cryptography,websockets,audioop,voice_bridge,client_setup,lan_transport;print("bundled Python imports passed")',env=env,cwd=resources)
    run(node,'-e','const {DatabaseSync}=require("node:sqlite");require('+json.dumps(str(tools/'agent-monitor.cjs'))+');console.log("bundled Node imports passed")',cwd=resources)
    binaries=[p for p in app.rglob('*') if macho(p)]
    for binary in binaries:
        architectures=subprocess.check_output(['lipo','-archs',str(binary)],text=True).split()
        if 'arm64' not in architectures:raise RuntimeError('missing arm64 binary: '+str(binary))
        if len(architectures)>1:
            temporary=binary.with_name(binary.name+'.arm64')
            run('lipo',binary,'-thin','arm64','-output',temporary);temporary.replace(binary)
        validate_native(binary);run('codesign','--force','--sign','-',binary,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    manifest={'version':'0.1.1','architecture':'arm64','minimumMacOS':'14.2','notarized':False,'signing':'local ad hoc',
        'nodeVersion':subprocess.check_output([str(node),'--version'],text=True).strip(),
        'pythonVersion':subprocess.check_output([str(python/'bin/python3.12'),'--version'],env=env,text=True).strip(),
        'pythonDependencies':DEPENDENCIES,'agentAdapterFiles':len(adapter_closure()),
        'bundledNativeBinaries':len(binaries),'sourceFiles':{str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in [ROOT/'mac-client/AppMain.swift',ROOT/'mac-client/ClientModel.swift',ROOT/'mac-client/ClientViews.swift',ROOT/'mac-client/ClientSettings.swift']}}
    (resources/'build-manifest.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+'\n')
    run('codesign','--force','--sign','-','--identifier','com.hachimodock.agentdeck',app)
    run('codesign','--verify','--deep','--strict',app)
    print('Built:',app);print('Payload MiB:',round(sum(p.stat().st_size for p in app.rglob('*') if p.is_file())/1024**2,1))

if __name__=='__main__':main()
