'use strict';

// An isolated design prototype: all device, account, permission and task values
// below are fixtures. This file never calls a bridge, microphone or system API.
const icons = {
  device: '<rect x="5" y="2" width="14" height="20" rx="3"/><rect x="8" y="5" width="8" height="10" rx="1.4"/><path d="M10 19h4"/>',
  agents: '<rect x="3" y="3" width="7" height="7" rx="2"/><rect x="14" y="3" width="7" height="7" rx="2"/><rect x="3" y="14" width="7" height="7" rx="2"/><rect x="14" y="14" width="7" height="7" rx="2"/>',
  mic: '<rect x="9" y="2" width="6" height="13" rx="3"/><path d="M5 10v2a7 7 0 0 0 14 0v-2M12 19v3M8 22h8"/>',
  chip: '<rect x="6" y="6" width="12" height="12" rx="2"/><path d="M9 2v4m6-4v4M9 18v4m6-4v4M2 9h4m-4 6h4m12-6h4m-4 6h4"/>',
  pulse: '<path d="M2 13h5l3-9 4 16 3-7h5"/>',
  pc: '<rect x="2" y="3" width="20" height="14" rx="2"/><path d="M12 17v4m-5 0h10"/>',
  bluetooth: '<path d="m6 6 12 12-6 5V1l6 5L6 18"/>',
  check: '<path d="m5 12 4 4L19 6"/>',
  circleCheck: '<circle cx="12" cy="12" r="9"/><path d="m8 12 3 3 5-6"/>',
  clock: '<circle cx="12" cy="12" r="9"/><path d="M12 6v6l4 2"/>',
  chevron: '<path d="m9 5 7 7-7 7"/>',
  down: '<path d="m7 10 5 5 5-5"/>',
  arrow: '<path d="M3 12h17m-6-6 6 6-6 6"/>',
  refresh: '<path d="M20 7v5h-5M4 17v-5h5"/><path d="M5 8a8 8 0 0 1 13-3l2 2M4 17l2 2a8 8 0 0 0 13-3"/>',
  info: '<circle cx="12" cy="12" r="9"/><path d="M12 11v6m0-10v.1"/>',
  warning: '<path d="m10.4 3.5-8 14A2 2 0 0 0 4.1 21h15.8a2 2 0 0 0 1.7-3.5l-8-14a1.8 1.8 0 0 0-3.2 0Z"/><path d="M12 8v5m0 4v.1"/>',
  sidebar: '<rect x="2" y="3" width="20" height="18" rx="2"/><path d="M9 3v18M5 7h1m-1 4h1"/>',
  search: '<circle cx="10" cy="10" r="6.5"/><path d="m15 15 6 6"/>',
  more: '<circle cx="5" cy="12" r=".9"/><circle cx="12" cy="12" r=".9"/><circle cx="19" cy="12" r=".9"/>',
  close: '<path d="m6 6 12 12M6 18 18 6"/>',
  settings: '<path d="m9 3 1-2h4l1 2 3 2h3v4l-1 3 1 3v4h-3l-3 2-1 2h-4l-1-2-3-2H3v-4l1-3-1-3V5h3Z"/><circle cx="12" cy="12" r="3"/>',
  bell: '<path d="M5 10a7 7 0 0 1 14 0v5l2 3H3l2-3Zm4 11h6"/>',
  lock: '<rect x="5" y="10" width="14" height="12" rx="2"/><path d="M8 10V6a4 4 0 0 1 8 0v4m-4 5v3"/>',
  exit: '<path d="M10 3H4v18h6m4-15 6 6-6 6m-5-6h11"/>',
  download: '<path d="M12 2v13m-5-5 5 5 5-5M3 17v5h18v-5"/>',
  wave: '<path d="M3 10v4m4-8v12m5-16v20m5-16v12m4-8v4"/>',
  keyboard: '<rect x="2" y="5" width="20" height="14" rx="2"/><path d="M6 9h.1m4 0h.1m4 0h.1m4 0h.1M6 13h.1m4 0h.1m4 0h.1m4 0h.1M8 16h8"/>',
};

const icon = name => `<svg class="icon" viewBox="0 0 24 24" aria-hidden="true">${icons[name] || icons.device}</svg>`;
const badge = (text, type = 'good', symbol = 'check') => `<span class="badge ${type}">${icon(symbol)}${text}</span>`;
const asset = name => `assets/${name}.png`;
const toggle = (name, checked, label) => `<label class="toggle"><input type="checkbox" data-toggle="${name}" aria-label="${label}" ${checked ? 'checked' : ''}><span aria-hidden="true"></span></label>`;
const row = (title, detail, value) => `<div class="row"><div class="row-copy"><strong>${title}</strong>${detail ? `<small>${detail}</small>` : ''}</div><div class="row-value">${value}</div></div>`;
const heading = (title, subtitle, action = '') => `<div class="page-heading"><div><h1>${title}</h1><p>${subtitle}</p></div>${action}</div>`;
const note = text => `<p class="support-note">${icon('info')}<span>${text}</span></p>`;

const pages = [
  { id: 'device', name: '设备', symbol: 'device' },
  { id: 'agents', name: 'Agent', symbol: 'agents' },
  { id: 'voice', name: '语音输入', symbol: 'mic' },
  { id: 'firmware', name: '固件更新', symbol: 'chip' },
  { id: 'diagnostics', name: '诊断', symbol: 'pulse' },
];

const agents = [
  { id: 'codex', name: 'Codex', opened: true, status: '正在执行', statusIcon: 'pulse', task: '完善客户端首次连接流程', remaining: 68, window: '5 小时', updated: '刚刚更新', source: '当前账号实时额度', reset: '今天 14:30', secondary: '7 天窗口剩余 82%', resets: '1 次' },
  { id: 'workbuddy', name: 'WorkBuddy', opened: true, status: '等待确认', statusIcon: 'clock', task: '审核设备连接文案', remaining: null, updated: '来源未提供', source: '未提供可验证的额度来源', reset: '未提供', resets: '未提供' },
  { id: 'grok', name: 'Grok', opened: true, status: '已打开', statusIcon: 'check', task: '暂无进行中的任务', remaining: 38, window: '周窗口', updated: '客户端缓存 · 23 秒前', source: 'Grok 客户端缓存', reset: '周五 09:00', resets: '未提供' },
  { id: 'muse', name: 'Muse', opened: true, status: '正在执行', statusIcon: 'pulse', task: '整理本周项目进展', remaining: null, updated: '来源未提供', source: '来源未提供', reset: '未提供', resets: '未提供' },
  { id: 'claude', name: 'Claude', opened: false, status: '未打开', statusIcon: 'clock', task: '已安装', remaining: null, updated: '应用未打开', source: '应用未打开', reset: '未提供', resets: '未提供' },
];

const state = {
  page: 'device', scenario: 'usb', voiceReady: true, testing: false, search: '',
  settingsPane: 'general', onboardingStep: 0, checking: false,
  preferences: { fallback: true, autoSwitch: true, followShortcut: true, openedOnly: true, startAtLogin: false, menuBar: true, completedNotice: true, sound: false },
};
const $ = selector => document.querySelector(selector);
let noticeTimer;

function connected() { return state.scenario !== 'offline'; }
function connectionText() { return state.scenario === 'offline' ? '设备未连接' : state.scenario === 'ble' ? '蓝牙已连接' : 'USB 已连接'; }
function connectionIcon() { return state.scenario === 'ble' ? 'bluetooth' : 'pc'; }
function quotaStale(agent) { return state.scenario === 'stale' && ['codex', 'grok'].includes(agent.id); }

function deviceFace() {
  const values = [['codex', 'Codex', '连接流程', 68], ['workbuddy', 'WorkBuddy', '等待确认', 0], ['grok', 'Grok', '已打开', 38]];
  return `<div class="device-face" aria-label="设备屏幕示意，示例任务与额度"><div class="device-top"><span class="device-time">09:41</span>${icon(connectionIcon())}</div><div class="device-date">12月9日　周三</div>${values.map(([id, name, task, remaining]) => `<div class="device-agent"><span ${id !== 'codex' ? 'style="visibility:hidden"' : ''} class="orange-dot"></span><img src="${asset(id)}" alt=""><div>${name}<div class="small-text">${task}</div></div><span>${id === 'workbuddy' ? '—' : state.scenario === 'stale' ? '—' : `${remaining}%`}</span><span class="tiny-line" style="--remaining:${state.scenario === 'stale' ? 0 : remaining}%"></span></div>`).join('')}<div class="device-voice">${icon('mic')}语音输入</div></div>`;
}

function devicePage() {
  let content;
  if (!connected()) {
    content = `<div class="empty-state">${icon('device')}<h2>连接你的 Agent Deck</h2><p>使用 USB 数据线将设备连接到这台 Mac。连接后，时间和 Agent 状态会自动同步。</p><button class="primary" data-action="connection-help">查看连接帮助</button></div>`;
  } else {
    content = `<div class="device-hero"><div class="device-visual">${deviceFace()}<span class="device-caption">方屏布局示意</span></div><div class="device-info"><div>${badge(connectionText(), 'good', connectionIcon())}</div><h2 class="device-name">Agent Deck</h2><p class="device-model">ESP32-S3 · 2 英寸方屏</p><dl class="connection-meta"><dt>连接方式</dt><dd>${state.scenario === 'ble' ? '蓝牙' : 'USB'}</dd><dt>屏幕</dt><dd>480 × 480</dd><dt>固件版本</dt><dd>0.6.5 <span class="subtle">测试版</span></dd><dt>上次同步</dt><dd>刚刚</dd></dl><div class="device-actions"><button data-action="identify">识别设备</button><button data-nav="firmware">管理固件</button></div></div></div>`;
  }
  const macStatus = `<div class="section-heading"><h2>这台 Mac</h2></div><div class="linked-summary"><button class="summary-link" data-nav="agents">${icon('agents')}<span><strong>4 家 Agent 已打开</strong><small>2 项任务正在执行，1 项等待确认</small></span><span class="chevron">${icon('chevron')}</span></button><button class="summary-link" data-nav="voice">${icon('mic')}<span><strong>${state.voiceReady ? '语音输入已准备' : '语音输入待设置'}</strong><small>豆包输入法 · ${state.voiceReady ? '跟随实际快捷键' : '完成设置后即可使用'}</small></span><span class="chevron">${icon('chevron')}</span></button></div>`;
  const connectionSettings = `<div class="section-heading"><h2>连接与同步</h2></div><div class="panel">${row('USB 优先连接', '接回 USB 并确认连接后，自动断开蓝牙。', badge('自动', '', 'pc'))}${row('拔线后通过蓝牙接管', connected() ? '已配对，设备需要保持独立供电。' : '首次连接 USB 后，可配对蓝牙。', toggle('fallback', state.preferences.fallback, '拔线后通过蓝牙接管'))}</div>`;
  return `${heading('设备', '查看连接、同步与语音准备状态。', `<button data-action="detect">${icon('refresh')} 重新检测</button>`)}${content}${macStatus}${connectionSettings}${note('电脑端负责同步任务和额度；输入内容由你正在使用的 Agent 接收。')}`;
}

function agentRows() {
  const filtered = agents.filter(agent => agent.name.toLowerCase().includes(state.search.toLowerCase()));
  if (!filtered.length) return `<div class="empty-state"><h2>没有找到匹配的 Agent</h2><p>试试其他名称，或清空搜索。</p><button data-action="clear-search">清空搜索</button></div>`;
  return `<div class="panel">${filtered.map(agent => `<div class="agent-item"><div class="identity"><img src="${asset(agent.id)}" alt=""><span><strong>${agent.name}</strong><small>${agent.opened ? '已打开' : '已安装 · 未打开'}</small></span></div><div class="agent-status"><span class="status-label ${agent.status === '等待确认' ? 'warning' : ''}">${icon(agent.statusIcon)}${agent.status}</span><span class="subtle">${agent.status === '正在执行' ? '1 项任务' : agent.status === '等待确认' ? '需要你的操作' : '—'}</span></div><div><span class="usage-number ${quotaStale(agent) ? 'warning' : ''}">${quotaStale(agent) ? '待刷新' : agent.remaining === null ? '未提供' : `${agent.remaining}%`}</span><span class="subtle">${quotaStale(agent) ? '旧记录已隐藏' : agent.remaining === null ? agent.updated : `${agent.window}剩余`}</span>${agent.remaining !== null ? `<span class="usage-track" aria-label="${agent.window}剩余 ${quotaStale(agent) ? '未知' : `${agent.remaining}%`}"><span style="--remaining:${quotaStale(agent) ? 0 : agent.remaining}%"></span></span>` : ''}</div><button class="icon-button" data-agent="${agent.id}" aria-label="查看 ${agent.name} 的任务和额度详情">${icon('chevron')}</button></div>`).join('')}<div class="agent-footer">${icon('info')} ${state.scenario === 'stale' ? '额度记录已过期，等待来源更新后恢复显示。' : '额度为账号用量窗口的剩余比例，来源和更新时间可在详情中查看。'}</div></div>`;
}

function agentsPage() {
  return `${heading('Agent', '打开你常用的应用，其余交给自动检测。', `<button data-action="detect">${icon('refresh')} 重新检测</button>`)}<div class="agent-toolbar"><label class="search">${icon('search')}<input id="agent-search" type="search" placeholder="搜索 Agent" aria-label="搜索 Agent" value="${state.search.replaceAll('&', '&amp;').replaceAll('"', '&quot;').replaceAll('<', '&lt;')}"></label><span class="subtle">已识别 5 家，4 家已打开</span></div><div class="agent-header"><span>应用</span><span class="agent-status">任务状态</span><span>额度剩余</span><span></span></div><div id="agent-list">${agentRows()}</div><div class="section-heading"><h2>设备显示</h2></div><div class="panel">${row('只显示已打开的 Agent', '正在执行的任务优先排列。', toggle('openedOnly', state.preferences.openedOnly, '只显示已打开的 Agent'))}</div>${note('已安装、已打开、可读取任务、可读取额度分别判断。没有真实数据时显示“未提供”。')}`;
}

function voicePage() {
  return `${heading('语音输入', '按下设备语音键，在当前输入框里说话。', `<button data-action="detect-input">${icon('refresh')} 检查输入法</button>`)}<div class="voice-route"><div class="route-node">${icon('device')}<span><strong>板载麦克风</strong><small>${connected() ? '已连接' : '等待设备连接'}</small></span></div><span class="route-arrow">${icon('arrow')}</span><div class="route-node"><span class="input-brand">豆</span><span><strong>豆包输入法</strong><small>负责语音转文字</small></span></div><span class="route-arrow">${icon('arrow')}</span><div class="route-node">${icon('keyboard')}<span><strong>当前输入框</strong><small>文字由你确认后发送</small></span></div></div><div class="panel">${row('语音输入工具', '已安装；读取它当前保存的语音快捷键。', '<select id="voice-tool" aria-label="语音输入工具"><option>豆包输入法</option><option disabled>微信输入法 · 未安装</option><option disabled>网易叭哥说 · 未安装</option><option disabled>Typeless · 未安装</option></select>')}${row('设备语音键', '实体键按住说话，松开结束；屏幕键点击开始或结束。', '<span class="key">fn</span><span class="subtle">跟随输入法</span>')}${row('按语音键时自动切换输入法', '当前输入源：ABC', toggle('autoSwitch', state.preferences.autoSwitch, '按语音键时自动切换输入法'))}${row('语音开关与快捷键', '开始前检查，关闭时自动启用语音。', badge('自动检查', '', 'check'))}</div>${state.preferences.autoSwitch ? note('当前输入源不是豆包。按下设备语音键时才会切换，连接设备不会改变当前输入源。') : `<div class="inline-note">${icon('info')}<span>自动切换已关闭。使用语音前，请先手动选择豆包输入法。</span></div>`}${!state.voiceReady ? `<div class="inline-note">${icon('warning')}<span>语音设置尚未完成，设备同步仍可正常使用。</span></div>` : ''}<div class="section-heading"><h2>使用准备</h2></div><div class="panel">${row('辅助功能', '用于触发输入法实际配置的语音快捷键。', state.voiceReady ? badge('已准备') : '<button data-action="permission">查看授权步骤</button>')}${row('板载麦克风音频组件', state.voiceReady ? '输入法使用设备麦克风，Mac 默认麦克风保持原样。' : '需要安装音频组件，并完成一次输入法麦克风设置。', state.voiceReady ? badge('已准备') : '<button data-action="audio-setup">设置音频组件</button>')}</div><div class="test-panel"><div class="test-heading"><h3>试说一句</h3><button ${!connected() || !state.voiceReady ? 'disabled' : ''} data-action="voice-test">${icon(state.testing ? 'wave' : 'mic')} ${state.testing ? '结束测试' : '测试语音输入'}</button></div><p>${state.testing ? '预览演示中；没有开启麦克风或语音识别。' : '先选中下方输入框，再按设备语音键。此处的文字不会发送给 Agent。'}</p><textarea class="test-field" aria-label="语音输入测试文本" placeholder="在这里试说一句，或直接键入文字。">${state.testing ? '演示文字：整理一下今天的项目进展。' : ''}</textarea></div><details class="details-list"><summary>其他输入工具</summary><p>微信输入法、网易叭哥说、Typeless：当前未安装。安装后仍需验证语音开关、快捷键和麦克风适配；本客户端不会假定已经支持。</p></details>`;
}

function firmwarePage() {
  return `${heading('固件更新', '让设备保持可靠，也保留退回上一版本的选择。')}<div class="firmware-head"><div class="firmware-symbol">${icon('chip')}</div><h2>Agent Deck 0.6.5</h2><p>当前使用测试版通道</p><div style="margin-top:14px">${badge('已安装', '', 'check')}</div><button ${state.checking ? 'disabled' : ''} data-action="check-update">${icon('refresh')} ${state.checking ? '正在检查…' : '检查更新'}</button></div><div class="section-heading"><h2>更新选项</h2></div><div class="panel">${row('更新通道', '稳定版优先保证日常使用；测试版用于体验新功能。', '<select id="update-channel" aria-label="更新通道"><option>测试版</option><option>稳定版</option></select>')}${row('上一版本', '保留版本文件，恢复时仍需使用 USB 连接。', '<button data-action="rollback">查看恢复方式</button>')}</div>${note('安装固件需要 USB 连接。更新前会检查设备身份、电源和语音使用状态；原型不会执行升级。')}<details class="details-list" open><summary>本版本关注的改进</summary><p>屏幕滚动与绘制、Agent 状态同步、额度数据时效，以及 USB 与蓝牙的连接恢复。这里是界面文案示例，不代表所有项目已完成验收。</p></details>`;
}

function diagnosticsPage() {
  return `${heading('诊断', '遇到问题时，从这里找到下一步。', `<button class="primary" data-action="diagnose" ${state.checking ? 'disabled' : ''}>${state.checking ? '正在检查…' : '运行检查'}</button>`)}<div class="panel">${row('设备连接', connected() ? connectionText() : '检查 USB 数据线与设备供电。', connected() ? badge('正常') : badge('未连接', 'warning', 'warning'))}${row('Agent 同步', '已识别 4 家打开的应用。', badge('正常'))}${row('额度数据', state.scenario === 'stale' ? '来源记录已过期，旧百分比已隐藏。' : 'Codex 实时来源，Grok 客户端缓存。', state.scenario === 'stale' ? badge('待更新', 'warning', 'clock') : badge('有可用来源'))}${row('语音准备', state.voiceReady ? '快捷键与麦克风路由已完成设置。' : '辅助功能与音频组件需要设置。', state.voiceReady ? badge('正常') : '<button data-nav="voice">去设置</button>')}</div><div class="section-heading"><h2>最近事件</h2><span>仅保留必要的运行状态</span></div><div class="log-lines"><div>09:41:08　<b>${connected() ? '设备连接已确认' : '等待设备重新连接'}</b></div><div>09:41:09　Agent 状态已同步</div><div>09:41:10　${state.scenario === 'stale' ? '额度记录过期，停止显示旧值' : '额度来源检查完成'}</div></div><div style="margin-top:18px"><button data-action="export">${icon('download')} 导出诊断报告</button></div>${note('诊断报告不包含录音、输入文字、Agent 对话或账号凭据。此预览只导出示例状态。')}`;
}

const renderers = { device: devicePage, agents: agentsPage, voice: voicePage, firmware: firmwarePage, diagnostics: diagnosticsPage };

function render({ focus = false } = {}) {
  document.body.dataset.scenario = state.scenario;
  $('#navigation').innerHTML = '<p class="nav-label">管理</p>' + pages.map(page => `<button data-nav="${page.id}" ${state.page === page.id ? 'aria-current="page"' : ''}>${icon(page.symbol)}<span>${page.name}</span>${page.id === 'agents' ? '<span class="nav-count">4</span>' : ''}</button>`).join('');
  $('#main').innerHTML = renderers[state.page]();
  $('#sidebar-connection').textContent = connectionText();
  $('#tray-button').innerHTML = icon('device');
  $('.sidebar-toggle').innerHTML = icon('sidebar');
  $('#scenario').value = state.scenario;
  if (focus) $('#main').focus({ preventScroll: true });
}

function notify(message) {
  $('#preview-message').textContent = message;
  $('#preview-message').hidden = false;
  $('#announcer').textContent = message;
  clearTimeout(noticeTimer);
  noticeTimer = setTimeout(() => { $('#preview-message').hidden = true; }, 6500);
}

function navigate(page) {
  state.page = page;
  state.testing = false;
  document.body.classList.remove('sidebar-open');
  $('#main').scrollTop = 0;
  closeMenus();
  render({ focus: true });
}

function closeMenus() {
  $('#tray-menu').hidden = true;
  $('#app-menu').hidden = true;
  $('#tray-button').setAttribute('aria-expanded', 'false');
}

function showMenu(kind) {
  const target = $(`#${kind}-menu`);
  const open = target.hidden;
  closeMenus();
  if (!open) return;
  const items = kind === 'tray' ? `<div class="menu-status"><strong>${connectionText()}</strong>${state.voiceReady ? '语音输入已准备' : '语音输入待设置'} · 2 项任务正在执行</div><hr><button role="menuitem" data-action="open-window">${icon('device')}打开 Agent Deck</button><button role="menuitem" data-action="open-voice">${icon('mic')}语音输入…</button><hr><button role="menuitem" data-action="settings">设置…<kbd>⌘ ,</kbd></button><button role="menuitem" data-action="quit">退出 Agent Deck<kbd>⌘ Q</kbd></button>` : `<button role="menuitem" data-action="about">关于 Agent Deck</button><button role="menuitem" data-action="settings">设置…<kbd>⌘ ,</kbd></button><hr><button role="menuitem" data-action="open-window">显示主窗口</button><button role="menuitem" data-action="onboarding">首次使用指引…</button><hr><button role="menuitem" data-action="quit">退出 Agent Deck<kbd>⌘ Q</kbd></button>`;
  target.innerHTML = items;
  target.classList.toggle('left', kind === 'app');
  target.hidden = false;
  if (kind === 'tray') $('#tray-button').setAttribute('aria-expanded', 'true');
}

function showSheet(html) {
  closeMenus();
  const sheet = $('#sheet');
  sheet.innerHTML = html;
  if (!sheet.open) sheet.showModal();
}
function sheetHeader(title) { return `<header class="sheet-header"><h2 id="sheet-title">${title}</h2><button class="icon-button" data-action="close-sheet" aria-label="关闭窗口">${icon('close')}</button></header>`; }
function information(title, text) { showSheet(`${sheetHeader(title)}<div class="sheet-body"><p>${text}</p></div><div class="sheet-actions"><button class="primary" data-action="close-sheet">知道了</button></div>`); }

function showSettings(pane = state.settingsPane) {
  state.settingsPane = pane;
  const labels = { general: '通用', notifications: '通知', privacy: '隐私' };
  let content;
  if (pane === 'general') content = `<div class="panel">${row('登录时启动', '登录这台 Mac 后，在后台准备设备连接。', toggle('startAtLogin', state.preferences.startAtLogin, '登录时启动'))}${row('在菜单栏中显示', '快速查看连接状态与打开主窗口。', toggle('menuBar', state.preferences.menuBar, '在菜单栏中显示'))}</div>${note('外观、文字大小与辅助功能遵循 macOS 系统设置。')}`;
  if (pane === 'notifications') content = `<div class="panel">${row('任务完成提醒', '任务从执行中变为完成时提醒。', toggle('completedNotice', state.preferences.completedNotice, '任务完成提醒'))}${row('设备提示音', '在设备端播放短提示音。', toggle('sound', state.preferences.sound, '设备提示音'))}</div>${note('首次开启系统通知时再请求授权；提醒也会保留在设备界面中。')}`;
  if (pane === 'privacy') content = `<div class="panel">${row('Agent 数据', '在这台 Mac 上检测应用与支持的数据来源。', badge('本机处理', '', 'lock'))}${row('语音转写', '由所选输入工具处理；其数据策略由该工具决定。', '豆包输入法')}${row('输入与诊断', '当前豆包模式下，客户端不保存录音或输入文字。', badge('不记录内容', '', 'check'))}</div>${note('读取额度不会创建 Agent 任务，也不会执行额度重置。')}`;
  showSheet(`${sheetHeader(labels[pane])}<div class="settings-tabs" role="tablist" aria-label="设置分类">${Object.entries(labels).map(([id, label]) => `<button id="settings-tab-${id}" role="tab" tabindex="${id === pane ? 0 : -1}" aria-selected="${id === pane}" aria-controls="settings-panel" data-settings="${id}">${icon(id === 'general' ? 'settings' : id === 'privacy' ? 'lock' : 'bell')}${label}</button>`).join('')}</div><div class="sheet-body" role="tabpanel" id="settings-panel" aria-labelledby="settings-tab-${pane}">${content}</div>`);
}

function showOnboarding(step = 0) {
  state.onboardingStep = step;
  let body;
  if (step === 0) body = `<div class="onboard-device">${deviceFace()}</div><h1>让设备连接这台 Mac</h1><p>插入 USB 后，自动同步时间、任务和额度。无需为这台 Mac 重新刷写固件。</p><div>${connected() ? badge('已发现 Agent Deck', 'good', 'pc') : badge('等待 USB 连接', 'warning', 'clock')}</div>`;
  if (step === 1) body = `<div class="onboard-icons">${['codex', 'workbuddy', 'grok', 'muse'].map(id => `<img src="${asset(id)}" alt="${agents.find(a => a.id === id).name}">`).join('')}</div><h1>你常用的 Agent，自动出现</h1><p>识别这台 Mac 已打开的应用。只展示来源实际提供的任务与额度，不需要把账号交给设备。</p><div class="onboard-summary panel">${row('已检测到 4 家打开的应用', 'Codex、WorkBuddy、Grok、Muse', badge('已发现'))}</div><label class="small-check"><input type="checkbox" data-toggle="openedOnly" ${state.preferences.openedOnly ? 'checked' : ''}>仅在设备上显示已打开的 Agent</label>`;
  if (step === 2) body = `<div style="margin:23px auto 22px;color:var(--accent)">${icon('mic')}</div><h1>想用设备说话吗？</h1><p>已检测到豆包输入法。语音设置会检查麦克风、语音开关和实际快捷键；也可以稍后再设置。</p><div class="onboard-summary panel">${row('设备同步', '时间、任务与额度', badge('已准备'))}${row('语音输入', '需要配置音频组件和辅助功能', badge('可稍后设置', '', 'mic'))}</div><label class="small-check"><input type="checkbox" data-toggle="menuBar" ${state.preferences.menuBar ? 'checked' : ''}>在菜单栏中显示 Agent Deck</label>`;
  showSheet(`${sheetHeader('首次使用')}<div class="onboard-body">${body}<div class="step-markers" aria-label="第 ${step + 1} 步，共 3 步">${[0, 1, 2].map(index => `<span class="${index === step ? 'active' : ''}"></span>`).join('')}</div></div><footer class="onboard-actions"><button class="text-button" data-action="${step ? 'onboard-back' : 'close-sheet'}">${step ? '上一步' : '稍后设置'}</button><div>${step === 2 ? '<button data-action="finish-onboarding">先使用设备</button> ' : ''}<button class="primary" data-action="${step === 2 ? 'onboard-voice' : 'onboard-next'}" ${step === 0 && !connected() ? 'disabled' : ''}>${step === 2 ? '设置语音输入' : '继续'}</button></div></footer>`);
}

function showAgent(id) {
  const agent = agents.find(item => item.id === id);
  if (!agent) return;
  const quota = quotaStale(agent) ? '记录已过期，等待来源刷新' : agent.remaining === null ? '未提供' : `${agent.window}剩余 ${agent.remaining}%`;
  showSheet(`${sheetHeader(`${agent.name} 详情`)}<div class="sheet-body task-detail"><div class="identity"><img src="${asset(id)}" alt=""><span><strong>${agent.name}</strong><small>${agent.status}</small></span></div><h2>${agent.task}</h2><dl><dt>额度</dt><dd>${quota}</dd><dt>数据来源</dt><dd>${agent.source}</dd><dt>更新时间</dt><dd>${quotaStale(agent) ? '超过 5 分钟' : agent.updated}</dd><dt>恢复时间</dt><dd>${quotaStale(agent) ? '等待新数据' : agent.reset}</dd>${agent.secondary ? `<dt>其他窗口</dt><dd>${quotaStale(agent) ? '等待来源刷新' : agent.secondary}</dd>` : ''}<dt>手动重置剩余</dt><dd>${quotaStale(agent) ? '待刷新' : agent.resets}</dd></dl>${note('这里仅显示账号来源提供的数据，不会替你重置额度或发送任务。')}</div><div class="sheet-actions"><button class="primary" data-action="close-sheet">完成</button></div>`);
}

function openWindow() {
  $('#app-window').hidden = false;
  $('#closed-window').hidden = true;
  closeMenus();
}

async function handleAction(action) {
  switch (action) {
    case 'tray': showMenu('tray'); break;
    case 'app-menu': showMenu('app'); break;
    case 'window-menu': information('窗口', '通过“打开 Agent Deck”显示主窗口。正式 Mac 客户端将提供系统的最小化、缩放与窗口菜单。'); break;
    case 'open-window': openWindow(); break;
    case 'close-window': $('#app-window').hidden = true; $('#closed-window').hidden = false; closeMenus(); break;
    case 'zoom': $('#app-window').classList.toggle('wide'); break;
    case 'sidebar': document.body.classList.toggle(innerWidth <= 700 ? 'sidebar-open' : 'sidebar-collapsed'); break;
    case 'settings': showSettings(); break;
    case 'close-sheet': $('#sheet').close(); break;
    case 'onboarding': showOnboarding(); break;
    case 'onboard-next': showOnboarding(Math.min(2, state.onboardingStep + 1)); break;
    case 'onboard-back': showOnboarding(Math.max(0, state.onboardingStep - 1)); break;
    case 'onboard-voice': state.voiceReady = false; $('#sheet').close(); openWindow(); navigate('voice'); break;
    case 'finish-onboarding': state.voiceReady = false; $('#sheet').close(); openWindow(); navigate('device'); notify('预览：设备同步已准备，语音输入可以稍后设置。'); break;
    case 'open-voice': openWindow(); navigate('voice'); break;
    case 'detect': notify('预览：已重新检测。这里展示的是示例设备与 Agent 状态。'); break;
    case 'identify': notify('预览：正式客户端会让已连接设备短暂显示识别提示。'); break;
    case 'detect-input': notify('预览：豆包输入法已安装，当前输入源为 ABC，读取到的快捷键为 fn。'); break;
    case 'voice-test': state.testing = !state.testing; render(); if (state.testing) $('.test-field').focus(); notify('仅演示语音流程，没有开启麦克风、转写或向 Agent 输入。'); break;
    case 'permission': information('辅助功能授权', '在正式客户端中，可从“系统设置 → 隐私与安全性 → 辅助功能”允许 Agent Deck 触发输入法快捷键。此界面原型不会打开设置或更改任何权限。'); break;
    case 'audio-setup': information('准备设备麦克风', '当前音频方案需要安装本地音频组件，并把输入法的麦克风指向设备音频。正式安装流程会说明需要的授权，并在完成后验证收音；此预览不会安装组件。'); break;
    case 'check-update': state.checking = true; render(); setTimeout(() => { state.checking = false; render(); notify('预览：已完成更新检查；不会下载或刷写固件。'); }, 700); break;
    case 'diagnose': state.checking = true; render(); setTimeout(() => { state.checking = false; render(); notify('预览：检查完成。实际客户端会根据设备、数据来源与权限状态给出结果。'); }, 700); break;
    case 'rollback': information('恢复上一版本', '使用 USB 连接设备，在停止语音输入后选择已验证的上一版本。恢复前会显示目标版本和设备身份，并保留现有设置。本原型不会执行恢复操作。'); break;
    case 'connection-help': information('连接帮助', '确认设备有电，使用支持数据传输的 USB 线直接连接 Mac。如果仅充电而没有被发现，可换一条数据线或更换 USB 接口，再重新检测。'); break;
    case 'help': information('使用 Agent Deck', '插入设备后查看连接状态。在 Agent 页检查各个来源是否可用；在语音输入页完成输入法准备。连接失败、额度未更新或语音不可用时，可到诊断页查看具体原因。'); break;
    case 'about': information('关于 Agent Deck', 'macOS 客户端界面设计 V1。采用菜单栏快捷入口、设备管理窗口和独立设置窗口。此版本仅用于设计预览，不具备设备控制功能。'); break;
    case 'quit': closeMenus(); $('#app-window').hidden = true; $('#closed-window').hidden = false; notify('预览：未退出任何真实应用。点击“打开 Agent Deck”可继续查看设计。'); break;
    case 'clear-search': state.search = ''; render(); break;
    case 'export': {
      const report = { fixture: true, purpose: 'UI design preview only', connection: state.scenario, voiceSetup: state.voiceReady, containsAudio: false, containsInputText: false };
      const url = URL.createObjectURL(new Blob([JSON.stringify(report, null, 2)], { type: 'application/json' }));
      const anchor = document.createElement('a'); anchor.href = url; anchor.download = 'agent-deck-design-example.json'; anchor.click();
      setTimeout(() => URL.revokeObjectURL(url), 1000); notify('已导出仅包含示例状态的设计报告。'); break;
    }
  }
}

document.addEventListener('click', event => {
  const element = event.target.closest('button');
  if (!element) { if (!event.target.closest('.native-menu')) closeMenus(); return; }
  if (element.dataset.nav) { if ($('#sheet').open) $('#sheet').close(); navigate(element.dataset.nav); }
  else if (element.dataset.agent) showAgent(element.dataset.agent);
  else if (element.dataset.settings) showSettings(element.dataset.settings);
  else if (element.dataset.action) handleAction(element.dataset.action);
});
document.addEventListener('change', event => {
  if (event.target.dataset.toggle) {
    const key = event.target.dataset.toggle;
    state.preferences[key] = event.target.checked;
    if (key === 'menuBar') { $('#tray-button').hidden = !event.target.checked; notify(event.target.checked ? '预览：已显示菜单栏入口。' : '预览：菜单栏入口已隐藏；仍可从 Agent Deck 菜单打开设置。'); }
    if (key === 'autoSwitch') render();
    if (key === 'openedOnly') notify('预览：此选项决定设备显示范围，Mac 客户端仍保留已安装应用的状态。');
    if (key === 'completedNotice' && event.target.checked) notify('预览：正式客户端会在需要系统通知时请求授权。');
  }
  if (event.target.id === 'scenario') { state.scenario = event.target.value; closeMenus(); render(); notify('已切换示例连接场景；没有更改真实设备连接。'); }
  if (event.target.id === 'update-channel') notify('预览：已切换版本通道，没有安装任何固件。');
});
document.addEventListener('input', event => {
  if (event.target.id === 'agent-search') { state.search = event.target.value; $('#agent-list').innerHTML = agentRows(); }
});
document.addEventListener('keydown', event => {
  if ((event.metaKey || event.ctrlKey) && event.key === ',') { event.preventDefault(); showSettings(); }
  if (event.key === 'Escape') { closeMenus(); document.body.classList.remove('sidebar-open'); }
  const menu = event.target.closest('.native-menu');
  if (menu && ['ArrowDown', 'ArrowUp'].includes(event.key)) {
    event.preventDefault(); const items = [...menu.querySelectorAll('button')]; const index = items.indexOf(document.activeElement);
    const next = index < 0 ? (event.key === 'ArrowDown' ? 0 : items.length - 1) : (index + (event.key === 'ArrowDown' ? 1 : -1) + items.length) % items.length;
    items[next].focus();
  }
  if (event.target.matches('[role="tab"]') && ['ArrowLeft', 'ArrowRight'].includes(event.key)) {
    event.preventDefault(); const ids = ['general', 'notifications', 'privacy']; const index = ids.indexOf(state.settingsPane);
    const next = ids[(index + (event.key === 'ArrowRight' ? 1 : -1) + ids.length) % ids.length];
    showSettings(next); $(`#settings-tab-${next}`).focus();
  }
});
$('#tray-button').addEventListener('keydown', event => { if (event.key === 'ArrowDown') { event.preventDefault(); showMenu('tray'); $('#tray-menu button').focus(); } });
$('#sheet').addEventListener('close', () => { $('#announcer').textContent = '已关闭辅助窗口'; });

render();
