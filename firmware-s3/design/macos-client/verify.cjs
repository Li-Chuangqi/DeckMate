'use strict';
// Design-only checks in a fresh browser context; no bridge or account access.
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const base = process.env.PREVIEW_URL || 'http://127.0.0.1:43127';
const out = path.join(__dirname, 'previews');
fs.mkdirSync(out, { recursive: true });

function luminance(hex) {
  if (/^#[\da-f]{3}$/i.test(hex)) hex = '#' + [...hex.slice(1)].map(value => value + value).join('');
  const [r, g, b] = hex.match(/[\da-f]{2}/gi).map(value => parseInt(value, 16) / 255)
    .map(value => value <= .04045 ? value / 12.92 : ((value + .055) / 1.055) ** 2.4);
  return .2126 * r + .7152 * g + .0722 * b;
}
function contrast(a, b) { const x = luminance(a), y = luminance(b); return +((Math.max(x, y) + .05) / (Math.min(x, y) + .05)).toFixed(2); }

(async () => {
  const browser = await chromium.launch({ channel: 'chrome', headless: true });
  const context = await browser.newContext({ viewport: { width: 1440, height: 1000 }, deviceScaleFactor: 2, colorScheme: 'light' });
  const page = await context.newPage();
  const errors = [], externalRequests = [], checks = [], contrasts = {};
  page.on('pageerror', error => errors.push(error.message));
  page.on('request', request => { if (!request.url().startsWith(base) && !request.url().startsWith('data:')) externalRequests.push(request.url()); });
  const check = (name, result) => { assert.ok(result, name); checks.push(name); };
  const screenshot = name => page.screenshot({ path: path.join(out, name + '.png') });
  const nav = async name => page.locator(`#navigation [data-nav="${name}"]`).click();
  const visibleText = selector => page.locator(selector).innerText();
  try {
    await page.goto(base, { waitUntil: 'networkidle' });
    check('five persistent destinations', await page.locator('#navigation button').count() === 5);
    check('device content and connection visible', (await visibleText('#main')).includes('USB 已连接'));
    await screenshot('device-light');

    await nav('agents');
    check('separate installed/opened/task/quota states', (await visibleText('#main')).includes('已安装 · 未打开') && (await visibleText('#main')).includes('来源未提供'));
    await screenshot('agents-light');
    await page.locator('#app-window').screenshot({path:path.join(out,'agents-window.png')});
    await page.getByRole('button', { name: '查看 Codex 的任务和额度详情' }).click();
    check('quota details retain source, window and resets', (await visibleText('#sheet')).includes('当前账号实时额度') && (await visibleText('#sheet')).includes('7 天窗口剩余 82%') && (await visibleText('#sheet')).includes('1 次'));
    await page.getByRole('button', { name: '完成', exact: true }).click();
    await page.locator('#agent-search').fill('not installed');
    check('search empty state is actionable', (await visibleText('#agent-list')).includes('清空搜索'));
    await page.getByRole('button', { name: '清空搜索', exact: true }).click();

    await page.locator('#scenario').selectOption('stale');
    const stale = await visibleText('#agent-list');
    check('expired quota is unknown, not a stale percentage', stale.includes('待刷新') && !stale.includes('68%') && !stale.includes('38%'));
    await screenshot('agents-stale');
    await page.locator('#scenario').selectOption('usb');
    await nav('voice');
    check('detected input tool and actual-shortcut intent are explicit', (await visibleText('#main')).includes('当前输入源：ABC') && (await visibleText('#main')).includes('跟随输入法'));
    await screenshot('voice-light');
    await page.locator('#app-window').screenshot({path:path.join(out,'voice-window.png')});
    await page.getByRole('checkbox', { name: '按语音键时自动切换输入法' }).uncheck();
    check('turning off auto-switch explains required action', (await visibleText('#main')).includes('先手动选择豆包输入法'));
    await page.getByRole('checkbox', { name: '按语音键时自动切换输入法' }).check();
    await page.getByRole('button', { name: '测试语音输入', exact: true }).click();
    check('voice preview never claims real microphone capture', (await visibleText('#main')).includes('没有开启麦克风或语音识别'));
    await page.getByRole('button', { name: '结束测试', exact: true }).click();

    await page.locator('#scenario').selectOption('offline');
    check('voice test disabled without device', await page.getByRole('button', { name: '测试语音输入', exact: true }).isDisabled());
    await nav('device');
    check('offline recovery path', (await visibleText('#main')).includes('查看连接帮助'));
    await screenshot('device-offline');
    await page.locator('#scenario').selectOption('ble');
    check('bluetooth takeover uses matching glyph and wording', (await visibleText('#main')).includes('蓝牙已连接'));
    await page.locator('#scenario').selectOption('usb');

    await page.locator('[data-action="onboarding"]').first().click();
    check('first run starts at device connection', (await visibleText('#sheet')).includes('让设备连接这台 Mac'));
    await screenshot('onboarding');
    await page.getByRole('button', { name: '继续', exact: true }).click();
    await page.getByRole('button', { name: '继续', exact: true }).click();
    check('voice setup is optional', (await visibleText('#sheet')).includes('先使用设备'));
    await page.getByRole('button', { name: '设置语音输入', exact: true }).click();
    check('first run links to pending permission guidance', (await visibleText('#main')).includes('查看授权步骤') && await page.getByRole('button', { name: '测试语音输入', exact: true }).isDisabled());
    await page.getByRole('button', { name: '查看授权步骤', exact: true }).click();
    check('no fake operating-system authorization dialog', (await visibleText('#sheet')).includes('此界面原型不会打开设置或更改任何权限'));
    await page.keyboard.press('Escape');

    await page.keyboard.press('Control+,');
    check('standard settings shortcut', await page.getByRole('tab', { name: '通用', exact: true }).isVisible());
    await page.getByRole('tab', { name: '通用', exact: true }).focus();
    await page.keyboard.press('ArrowRight');
    check('settings panes support arrow-key navigation', await page.getByRole('tab', { name: '通知', exact: true }).getAttribute('aria-selected') === 'true');
    await page.keyboard.press('ArrowRight');
    await screenshot('settings-privacy');
    await page.keyboard.press('Escape');

    await nav('device');
    await page.locator('#tray-button').click();
    check('menu-bar extra is a menu', await page.getByRole('menu', { name: 'Agent Deck 菜单', exact: true }).isVisible());
    await screenshot('menu-bar');
    await page.keyboard.press('Escape');
    await page.locator('[data-action="close-window"]').first().click();
    check('window can close while utility remains reachable', await page.locator('#closed-window').isVisible());
    await page.getByRole('button', { name: '打开 Agent Deck', exact: true }).click();
    check('main window reopens', await page.locator('#app-window').isVisible());

    await page.reload({waitUntil:'networkidle'});
    for (const mode of ['light', 'dark']) {
      await page.emulateMedia({ colorScheme: mode });
      contrasts[mode] = await page.evaluate(() => {
        const styles = getComputedStyle(document.documentElement);
        return Object.fromEntries(['text','secondary','accent','selection','surface','surface-alt','good','good-bg','warning','warning-bg'].map(key => [key, styles.getPropertyValue('--' + key).trim()]));
      });
      const c = contrasts[mode];
      c.ratios = { body: contrast(c.text,c.surface), secondary: contrast(c.secondary,c.surface), secondaryOnCanvas: contrast(c.secondary,c['surface-alt']), accent: contrast(c.accent,c.surface), selectedNavigation: contrast(c.accent,c.selection), status: contrast(c.good,c['good-bg']), warning: contrast(c.warning,c['warning-bg']) };
      check(mode + ' text and status contrast at least 4.5:1', Object.values(c.ratios).every(value => value >= 4.5));
      await screenshot('device-' + mode);
      await page.locator('#app-window').screenshot({path:path.join(out,'device-window-'+mode+'.png')});
    }
    await page.emulateMedia({ colorScheme: 'dark', contrast: 'more', reducedMotion: 'reduce' });
    const highContrast = await page.evaluate(() => { const s=getComputedStyle(document.documentElement);return [s.getPropertyValue('--secondary').trim(),s.getPropertyValue('--surface').trim()]; });
    check('dark increased-contrast text remains readable', contrast(...highContrast) >= 4.5);
    await screenshot('device-dark-contrast');
    await page.emulateMedia({ colorScheme: 'light', contrast: 'no-preference', reducedMotion: 'reduce' });

    const layouts = [];
    for (const width of [800, 720, 390]) {
      await page.setViewportSize({ width, height: 1000 });
      for (const destination of ['device','agents','voice','firmware','diagnostics']) {
        // On compact previews the sidebar is a collapsible overlay.
        if (width <= 700) await page.locator('.sidebar-toggle').click();
        await nav(destination);
        const overflow = await page.evaluate(() => ({ page: document.documentElement.scrollWidth > innerWidth, content: document.querySelector('main').scrollWidth > document.querySelector('main').clientWidth + 1 }));
        assert.ok(!overflow.page && !overflow.content, `${width}px ${destination}: horizontal overflow`);
        layouts.push({ width, destination, horizontalOverflow: false });
      }
      await screenshot('compact-' + width);
    }
    check('all five destinations fit three preview widths', layouts.length === 15);
    check('no JavaScript errors', errors.length === 0);
    check('no external service requests', externalRequests.length === 0);
    fs.writeFileSync(path.join(out,'verification.json'), JSON.stringify({ checks, contrasts, layouts, errors, externalRequests, limitations: ['HTML interaction prototype, not a native macOS executable','Native VoiceOver, system font enlargement and live hardware integration need later verification'] },null,2));
    console.log(JSON.stringify({ passed: checks.length, layoutChecks: layouts.length, errors, externalRequests }));
  } finally { await browser.close(); }
})().catch(error => { console.error(error); process.exitCode = 1; });
