"""Export a source-linked, offline icon and integration matrix (no task text)."""
import argparse,base64,html,json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def export(target,snapshot):
 catalog=json.loads((ROOT/'tools/agents/catalog.json').read_text())
 statuses={a['id']:a for a in snapshot.get('catalog',{}).get('status',{}).get('agents',[])}
 kinds={'local':'桌面/本机','cli':'终端 CLI','ide':'IDE/工作台','extension':'IDE 插件','cloud':'云端'}
 rows=[];md=['# Agent 目录与实际对接状态','', '整理日期：2026-12-08。40 项包含原有六家本机应用与 34 个代表性产品；这是覆盖清单，不是市场份额排名。','',
 '图标全部完成，统一白色圆角框与黑色居中主体。40 家已打通统一任务、心跳和额度事件协议；专用自动读取与实际已有数据见下表，不能把接口就绪当成已连接账号。','',
 '当前检测到六个已打开应用：Codex、WorkBuddy、Grok、DeepSeek Harness、Muse、Claude。当前任务记录来自 Codex、WorkBuddy、Grok；真实额度来自 Codex、Grok。没有记录不等于任务已完成或额度为零。','',
 '| Agent / 官方来源 | 类型 | 当前识别 | 任务接入 | 额度接入 |','|---|---|---|---|---|']
 for a in catalog:
  st=statuses.get(a['id'],{});running=st.get('appRunning')
  presence='已打开' if running is True else '未打开' if running is False else '待独立信号'
  task='本机记录已读取' if st.get('taskObserved') and a['task']=='native' else '钩子记录已读取' if st.get('taskObserved') and a['task']=='hook' else '已有任务事件' if st.get('taskObserved') else '本机适配就绪，待记录' if a['task']=='native' else 'Hook 已安装，待事件' if a['id']in ['gemini','copilot','workbuddy'] else 'Hook 适配就绪，待安装' if a['task']=='hook' else '通用事件/包装器，待来源'
  quota='本机真实额度' if st.get('quotaObserved') else '统一额度事件，待真实来源'
  label=f"[{a['name']}]({a['url']})" if a.get('url') else a['name']+'（本机已验证）'
  md.append('| '+' | '.join([label,kinds[a['category']],presence,task,quota])+' |')
  png=base64.b64encode((ROOT/'tools/agents/masks'/f"{a['id']}.png").read_bytes()).decode()
  name=html.escape(a['name']);link=f'<a href="{html.escape(a["url"],quote=True)}" target="_blank" rel="noreferrer">{name}</a>' if a.get('url') else name
  cells=[f'<span class="identity"><img src="data:image/png;base64,{png}" alt="">{link}</span>',kinds[a['category']],presence,task,quota]
  rows.append(f'<tr data-kind="{a["category"]}" data-search="{html.escape(a["id"]+" "+a["name"],quote=True).lower()}">'+''.join('<td>'+s+'</td>' for s in cells)+'</tr>')
 md+=['', '所有 Agent 支持：任务 ID/标题、工作/等待确认/完成/失败/空闲、完成提醒、显式应用心跳、最多两个额度窗口及恢复时间、真实手动重置剩余次数。具体字段需要生产方提供；手动重置未公开时显示“未提供”。原生应用存在只说明打开，不说明正在执行。','',
 '云端 Agent 尚未连接账号/API，IDE 插件不能仅通过 VS Code/JetBrains 进程推断。Manus、Devin 等的账号授权与任务数据生产方仍待连接。Muse 没有可核验的任务数据来源时仅显示已打开。','',
 '产品更名保留稳定 ID：Windsurf → Devin Desktop；Cursor 文档转向 Grok Build。Muse 与 DeepSeek Harness 以本机安装标识为准，公开产品文档未确认。','',
 '官方机制参考：[Gemini CLI Hooks](https://geminicli.com/docs/hooks/reference/)、[Cursor/Grok Build Hooks](https://docs.grok.com/build/agents-window/hooks)、[Copilot Hooks](https://docs.github.com/en/copilot/reference/hooks-reference)、[Manus API v2](https://open.manus.im/docs/v2/introduction)、[Devin API](https://docs.devin.ai/)。','',
 '图标来自原有本机素材、[LobeHub Icons](https://github.com/lobehub/lobe-icons)、[Simple Icons](https://simpleicons.org/) 与各家官方品牌资源。保留原比例，未生成近似 Logo；原始 URL、SHA-256、许可证和裁切规则见源码 tools/agents。','']
 target.mkdir(parents=True,exist_ok=True);(target/'agent-catalog.md').write_text('\n'.join(md))
 document='''<!doctype html><html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Agent 目录 · 40 家</title><style>
:root{font:15px/1.6 system-ui;color:#eef0f3;background:#0d1013;color-scheme:dark}body{max-width:1280px;margin:48px auto;padding:0 24px}h1{font-size:32px;margin:0}p{color:#a9b2bc;max-width:980px}a{color:inherit;text-decoration-color:#58616d}input,select{background:#171e25;border:1px solid #3a4753;color:#fff;padding:12px 14px;border-radius:8px;font:inherit;min-height:48px}input{min-width:260px}.filters{display:flex;gap:12px;flex-wrap:wrap;margin:28px 0}table{border-collapse:collapse;width:100%;min-width:820px}th,td{text-align:left;border-bottom:1px solid #29313a;padding:16px 12px;vertical-align:middle}th{color:#9ba8b5;font-size:13px;font-weight:500}.identity{display:flex;align-items:center;gap:14px;white-space:nowrap}.identity img{width:48px;height:48px;flex:none}.scroll{overflow:auto}small{color:#9ba8b5}footer{margin:32px 0}input:focus-visible,select:focus-visible,a:focus-visible{outline:2px solid #65dcc4;outline-offset:4px}</style>
<h1>Agent 目录 · 40 家</h1><p>2026-12-08 · 全部图标已按设备规则完成。任务和额度分别标明实际读取、适配就绪或待来源。覆盖桌面、CLI、IDE 和云端；不代表市场份额排名。</p><p>当前打开 6 家；已读取任务记录：Codex、WorkBuddy、Grok。真实额度：Codex、Grok。云端账号和缺失的生产方仍待接入，未知值不会填成零。</p>
<div class="filters"><input id="search" aria-label="搜索 Agent" placeholder="搜索 Agent"><select id="kind" aria-label="类型"><option value="">全部类型</option>'''+''.join(f'<option value="{k}">{v}</option>'for k,v in kinds.items())+'''</select><span id="count" aria-live="polite">40 家</span></div><div class="scroll"><table><thead><tr><th>Agent · 点击查看官方来源</th><th>类型</th><th>当前识别</th><th>任务接入</th><th>额度接入</th></tr></thead><tbody>'''+''.join(rows)+'''</tbody></table></div><footer><small>任务事件支持工作、等待确认、完成、失败和提醒；额度支持最多两个窗口、重置时间和手动重置剩余次数。数据由实际生产方提供。插件和云端需独立信号；应用打开不会自动显示工作点。CLI 包装器跟踪一次命令执行，退出后释放心跳。</small><p><small>Muse、DeepSeek Harness 的公开产品文档未确认，以本机安装标识为准。品牌图标版权和商标归原权利人。详细来源与接入方式见同目录 agent-catalog.md 及源码 tools/agents/README.md。</small></p></footer><script>
const q=document.querySelector('#search'),kind=document.querySelector('#kind'),rows=[...document.querySelectorAll('tbody tr')];function filter(){let n=0;for(const r of rows){r.hidden=!(r.dataset.search.includes(q.value.trim().toLowerCase())&&(!kind.value||r.dataset.kind===kind.value));if(!r.hidden)n++}document.querySelector('#count').textContent=n+' 家'}q.oninput=filter;kind.onchange=filter;
</script></html>'''
 (target/'agent-catalog.html').write_text(document)
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('--output',type=Path,required=True);p.add_argument('--snapshot',type=Path,required=True);a=p.parse_args();export(a.output,json.loads(a.snapshot.read_text()))
