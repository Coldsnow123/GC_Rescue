// 真实 Edge + 本地 HTTP，注入已知时刻/幅值的波形；绝不连接实物串口。
const {chromium} = require(process.env.PLAYWRIGHT_MODULE || 'C:/Users/15K/.cache/codex-runtimes/codex-primary-runtime/dependencies/node/node_modules/playwright');
const {spawn} = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const root = path.resolve(__dirname, '..');

(async () => {
  const child = spawn(process.env.PYTHON_EXE || 'E:/Anaconda/python.exe', ['-u', '-c', "import sys;sys.path.insert(0,'tools');from c03d_web import Studio;s=Studio();print(s.url,flush=True);s.server.serve_forever(poll_interval=.05)"], {cwd:root, windowsHide:true});
  let browser;
  const stderr = [];
  child.stderr.on('data', d => stderr.push(d.toString()));
  try {
    const url = await new Promise((resolve, reject) => {
      let output = '';
      const timer = setTimeout(() => reject(Error('server timeout')), 10000);
      child.stdout.on('data', d => {
        output += d;
        const match = output.match(/http:\/\/127\.0\.0\.1:\d+\/#[\w-]+/);
        if (match) { clearTimeout(timer); resolve(match[0]); }
      });
      child.on('error', reject);
      child.on('exit', () => reject(Error(stderr.join(''))));
    });
    browser = await chromium.launch({executablePath:process.env.BROWSER_EXE || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe', headless:true});
    const page = await browser.newPage({viewport:{width:1440,height:1080}, acceptDownloads:true});
    const errors = [];
    page.on('pageerror', e => errors.push(e.message));
    await page.goto(url);
    await page.waitForFunction(() => typeof speedWaveform !== 'undefined');
    // 20秒，50Hz。t=5秒时A=50，t=15秒时A=150。
    await page.evaluate(() => {
      window.fixture = Array.from({length:1001}, (_, i) => {
        const v = Array(32).fill(0);
        v[0] = i / 5; v[1] = -20 + 15 * Math.sin(i / 20); v[2] = 120; v[3] = 60;
        v[10] = Math.sin(i / 30) * 20; v[11] = Math.cos(i / 30) * 10;
        return [i + 1, 100 + i * .02, v];
      });
      samples = fixture;
      speedWaveform.source = () => fixture;
      speedWaveform.reset();
      render();
    });
    const canvas = page.locator('#speed-chart');
    const card = page.locator('.chart-card').filter({has:canvas});
    await canvas.scrollIntoViewIfNeeded();
    const point = async time => {
      const box = await canvas.boundingBox();
      const p = await page.evaluate(t => ({x:speedWaveform.xAt(t),y:(speedWaveform.geometry.top + speedWaveform.geometry.bottom)/2}), time);
      return {x:box.x+p.x,y:box.y+p.y};
    };
    const a = await point(105), b = await point(115);
    await page.mouse.dblclick(a.x, a.y);
    await page.mouse.dblclick(b.x, b.y);
    const measured = await page.evaluate(() => ({times:speedWaveform.cursors.map(s=>s[1]),snapshot:!!speedWaveform.snapshot}));
    assert.equal(measured.snapshot,true);
    // 浏览器鼠标坐标量化到像素，20秒/约700px时一个像素可覆盖一个采样周期。
    assert.ok(Math.abs(measured.times[0]-105) < .04 && Math.abs(measured.times[1]-115) < .04);
    const values = await page.evaluate(() => {
      const [a,b]=speedWaveform.cursors.map(s=>s[2][0]);return [a,b,b-a];
    });
    const formatted = scale => values.map(v=>String(Number((v*scale).toFixed(4))));
    const aRow = card.locator('.wave-readout tr').filter({hasText:'A 实测'});
    assert.deepEqual(await aRow.locator('td').allTextContents(), ['A 实测 (rpm)',...formatted(1)]);
    const fixedBefore = await page.evaluate(() => speedWaveform.snapshot.length);
    await page.evaluate(() => {fixture = fixture.slice(500); fixture.push([1002,120.02,Array(32).fill(0)]);speedWaveform.draw();});
    assert.equal(await page.evaluate(() => speedWaveform.snapshot.length), fixedBefore);
    // 指针缩放锚点保持，键盘和右键拖动均能移动时间轴。
    const p = await point(110);
    await page.mouse.move(p.x,p.y);
    const before = await page.evaluate(() => ({span:speedWaveform.span,anchor:speedWaveform.timeAt(speedWaveform.hover.x)}));
    await page.mouse.wheel(0,-240);
    await page.waitForTimeout(150);
    const after = await page.evaluate(() => ({span:speedWaveform.span,anchor:speedWaveform.timeAt(speedWaveform.hover.x)}));
    assert.ok(after.span < before.span);
    assert.ok(Math.abs(after.anchor - before.anchor) < 1e-8);
    const oldEnd = await page.evaluate(() => speedWaveform.end);
    await page.mouse.down({button:'right'});await page.mouse.move(p.x+35,p.y,{steps:5});await page.mouse.up({button:'right'});
    assert.ok(await page.evaluate(e => speedWaveform.end < e, oldEnd));
    await canvas.focus();await page.keyboard.press('ArrowRight');
    assert.ok(await page.evaluate(() => Number.isFinite(speedWaveform.end)));
    await card.locator('.wave-axis summary').click();
    await card.locator('[data-axis=min]').fill('-50');await card.locator('[data-axis=max]').fill('250');
    await card.locator('[data-tool=range]').click();
    assert.deepEqual(await page.evaluate(() => speedWaveform.yRange), [-50,250]);
    await card.locator('[data-axis=max]').fill('-80');await card.locator('[data-tool=range]').click();
    assert.match(await card.locator('.wave-error').innerText(), /最大值/);
    assert.deepEqual(await page.evaluate(() => speedWaveform.yRange), [-50,250]);
    await card.locator('[data-axis=max]').fill('250');await card.locator('[data-tool=range]').click();
    await card.locator('.wave-axis summary').click();
    await page.locator('#speed-unit').selectOption('m/s');
    assert.deepEqual(await aRow.locator('td').allTextContents(), ['A 实测 (m/s)',...formatted(Math.PI*.065/60)]);
    await card.getByLabel('B 目标',{exact:true}).uncheck();
    assert.equal(await page.evaluate(() => speedWaveform.channels[3].visible), false);
    assert.equal(await card.locator('.wave-readout tr').filter({hasText:'B 目标'}).count(),0);
    await canvas.scrollIntoViewIfNeeded();
    const cursorTime = await page.evaluate(() => speedWaveform.cursors[1][1]);
    const dragFrom = await point(cursorTime), dragTo = await point(cursorTime + 1);
    await page.mouse.move(dragFrom.x,dragFrom.y);await page.mouse.down();
    await page.mouse.move(dragTo.x,dragTo.y,{steps:6});await page.mouse.up();
    assert.ok(Math.abs(await page.evaluate(() => speedWaveform.cursors[1][1]) - cursorTime - 1) < .04);
    fs.mkdirSync(path.join(root,'build/tests'),{recursive:true});
    await page.screenshot({path:path.join(root,'build/tests/waveform-desktop.png'),fullPage:true});
    const download = page.waitForEvent('download');
    await card.locator('[data-tool=png]').click();
    await (await download).saveAs(path.join(root,'build/tests/waveform-export.png'));
    assert.ok(fs.statSync(path.join(root,'build/tests/waveform-export.png')).size > 1000);
    // 避免从断流空白处吸附到远处样本；非法遥测无读数。
    assert.equal(await page.evaluate(() => speedWaveform.nearest(99)), null);
    assert.equal(await page.evaluate(() => {const v=Array(32).fill(5);v[31]=1;return speedWaveform.value([1,0,v],speedWaveform.channels[0]);}),null);
    assert.deepEqual(await page.evaluate(() => {
      const v=Array(40).fill(5);v[31]=32;
      return [speedWaveform.value([1,0,v],{index:4}),speedWaveform.value([1,0,v],{index:13}),speedWaveform.value([1,0,v],{index:0})];
    }),[null,null,5*(Math.PI*.065/60)]);
    await card.locator('[data-tool=clear-cursors]').click();
    assert.equal(await card.locator('.wave-readout table').count(), 0);
    await card.locator('[data-tool=live]').click();
    assert.equal(await page.evaluate(() => speedWaveform.snapshot), null);
    assert.equal(await page.evaluate(() => speedWaveform.span), 20);
    await card.locator('[data-tool=fit]').click();
    assert.ok(Math.abs(await page.evaluate(() => speedWaveform.span) - 10.02) < 1e-8);
    await page.setViewportSize({width:390,height:844});
    await canvas.scrollIntoViewIfNeeded();
    assert.equal(await page.evaluate(() => document.documentElement.scrollWidth > innerWidth),false);
    await page.screenshot({path:path.join(root,'build/tests/waveform-mobile.png'),fullPage:true});
    await page.locator('[data-page=sensors]').click();
    await page.locator('#sensor-kind').selectOption('gyro');
    assert.deepEqual(await page.evaluate(() => imuWaveform.channels.map(c=>c.index)),[7,8,9]);
    assert.equal(await page.evaluate(() => imuWaveform.unit),'°/s');
    await page.locator('[data-page=overview]').click();
    await page.locator('#pause').click();
    assert.equal(await page.evaluate(() => paused !== null && speedWaveform.snapshot !== null && imuWaveform.snapshot !== null),true);
    await page.locator('#pause').click();
    assert.equal(await page.evaluate(() => paused === null && speedWaveform.snapshot === null && imuWaveform.snapshot === null),true);
    assert.deepEqual(errors,[]);
    console.log('PASS: cursor timing/value/delta, frozen history, anchored zoom, right drag, keyboard, fixed Y validation, m/s conversion, channel visibility, PNG, gap/invalid readout, reset/fit, mobile, IMU channels');
  } finally {
    if(browser) await browser.close();
    child.kill();
  }
})().catch(error => {console.error(error);process.exitCode=1;});
