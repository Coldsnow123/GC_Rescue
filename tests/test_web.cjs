// 浏览器端到端测试，只连接 DemoSerial；可用环境变量指定本机测试工具。
const {chromium}=require(process.env.PLAYWRIGHT_MODULE||'C:/Users/15K/.cache/codex-runtimes/codex-primary-runtime/dependencies/node/node_modules/playwright');
const {spawn}=require('node:child_process');
const fs=require('node:fs');
const path=require('node:path');
const assert=require('node:assert/strict');
const root=path.resolve(__dirname,'..');
(async()=>{
 const child=spawn(process.env.PYTHON_EXE||'E:/Anaconda/python.exe',['-u','-c',"import sys;sys.path.insert(0,'tools');from c03d_web import Studio;s=Studio();print(s.url,flush=True);s.server.serve_forever(poll_interval=.05)"],{cwd:root,windowsHide:true});
 let browser;const stderr=[];child.stderr.on('data',d=>stderr.push(d.toString()));
 try{
 const url=await new Promise((resolve,reject)=>{let s='';const timer=setTimeout(()=>reject(Error('server startup timeout')),10000);child.stdout.on('data',d=>{s+=d;const m=s.match(/http:\/\/127\.0\.0\.1:\d+\/#[\w-]+/);if(m){clearTimeout(timer);resolve(m[0]);}});child.on('error',reject);child.on('exit',()=>reject(Error(stderr.join(''))));});
 browser=await chromium.launch({executablePath:process.env.BROWSER_EXE||'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',headless:true});
 const page=await browser.newPage({viewport:{width:1440,height:1000},acceptDownloads:true});const errors=[];page.on('pageerror',e=>{errors.push(e.message);console.error('PAGE ERROR',e.stack);});
 let portResponse={ok:true,ports:[{device:'COM2',description:'Bluetooth',sources:['test']},{device:'COM19',description:'USB serial',hwid:'USB VID:PID=1234:5678',sources:['test']}],warnings:[]};
 await page.route('**/api/ports',route=>route.fulfill({json:portResponse}));
 await page.goto(url);await page.waitForFunction(()=>!document.getElementById('demo').disabled);
 await page.waitForFunction(()=>document.getElementById('port-count').textContent==='2');
 await page.locator('#port').fill('COM19');await page.locator('#scan').click();await page.waitForFunction(()=>!document.getElementById('scan').disabled);
 assert.equal(await page.locator('#port-select option').count(),3); // 输入COM19不能过滤COM2。
 await page.locator('#port-select').selectOption('COM2');assert.equal(await page.locator('#port').inputValue(),'COM2');
 portResponse={ok:false,ports:[],warnings:['模拟枚举失败']};await page.locator('#scan').click();await page.waitForFunction(()=>document.getElementById('scan-status').textContent.includes('扫描失败'));assert.equal(await page.locator('#port-select option').count(),3);
 portResponse={ok:true,ports:[{device:'COM21',description:'New USB device',sources:['test']}],warnings:[]};
 await page.waitForFunction(()=>document.getElementById('port-count').textContent==='1'); // 自动刷新模拟热插拔。
 assert.equal(await page.locator('#port').inputValue(),'COM2');assert.equal(await page.locator('#port-select option[value=COM2]').count(),0);
 await page.unroute('**/api/ports');await page.locator('#scan').click();await page.waitForFunction(()=>!document.getElementById('scan').disabled);
 await page.locator('.port-discovery details').evaluate(e=>e.open=true);
 fs.mkdirSync(path.join(root,'build/tests'),{recursive:true});await page.screenshot({path:path.join(root,'build/tests/studio-ports.png'),fullPage:true});
 await page.locator('.port-discovery details').evaluate(e=>e.open=false);
 await page.locator('#demo').click();await page.waitForFunction(()=>document.getElementById('mode-badge').textContent==='离线模拟');
 assert.equal(await page.locator('#start').isDisabled(),true);
 // 舵机端到端：控件→HTTP→串口二进制→模拟遥测→页面，移动滑块不自动发送。
 await page.waitForFunction(()=>!document.querySelector('[data-servo="1"][data-action="0"]').disabled);
 const oldTx=await page.locator('#last-tx').textContent();
 await page.locator('#servo-slider-1').fill('120.5');
 assert.equal(await page.locator('#servo-angle-1').inputValue(),'120.5');
 assert.equal(await page.locator('#last-tx').textContent(),oldTx);
 await page.locator('[data-servo="1"][data-action="0"]').click();
 await page.waitForFunction(()=>document.getElementById('servo-feedback-1').textContent.includes('120.51'),null,{timeout:5000}).catch(async e=>{console.error(await page.locator('#banner').textContent(),await page.locator('#servo-feedback-1').textContent(),await page.locator('#logs').textContent());throw e;});
 assert.equal(await page.locator('#armed').textContent(),'已停机');
 await page.waitForFunction(()=>!document.querySelector('[data-servo="2"][data-action="0"]').disabled);
 await page.locator('#servo-angle-2').fill('15');await page.locator('[data-servo="2"][data-action="0"]').click();
 await page.waitForFunction(()=>document.getElementById('servo-feedback-2').textContent.includes('15.03'));
 assert.match(await page.locator('#servo-feedback-1').textContent(),/120.51/);
 for(const action of [1,2,3]) {
   await page.waitForFunction(()=>!document.querySelector('[data-servo="2"][data-action="0"]').disabled);
   await page.locator(`[data-servo="2"][data-action="${action}"]`).click();
   await page.waitForFunction(a=>document.getElementById('servo-feedback-2').textContent.includes(['','抬起','降落','归中'][a]),action);
 }
 await page.locator('.servo-section').screenshot({path:path.join(root,'build/tests/studio-servos.png')});

 await page.locator('#target-a').fill('60');assert.equal(await page.locator('#target-mps-a').innerText(),'0.2042 m/s');
 await page.locator('#target-a').fill('260');await page.locator('#target-b').fill('-300');assert.equal(await page.locator('#target-mps-a').innerText(),'0.8849 m/s');assert.equal(await page.locator('#target-mps-b').innerText(),'-1.0210 m/s');await page.locator('#duration').selectOption('0');await page.locator('#safe').check();await page.locator('#start').click();
 await page.waitForFunction(()=>document.getElementById('armed').textContent==='运行中');await page.waitForFunction(()=>Number(document.getElementById('rpm-a').textContent)>200);assert.equal(await page.locator('[data-servo="1"][data-action="0"]').isDisabled(),true);assert.equal(await page.locator('#feedback-mps-a').innerText(),'0.8849 m/s');assert.match(await page.locator('#mps-a').innerText(),/m\/s$/);
 await page.locator('#target-a').fill('280');await page.locator('#apply').click();await page.waitForFunction(()=>Number(document.getElementById('rpm-a').textContent)>270);
 // 不只检查数据：确认有效flags=0时确实绘制了彩色曲线。
 await page.waitForFunction(()=>{const c=document.getElementById('speed-chart'),p=c.getContext('2d').getImageData(0,0,c.width,c.height).data;let count=0;for(let i=0;i<p.length;i+=4)if(p[i]<70&&p[i+1]>100&&p[i+1]<180&&p[i+2]>60&&p[i+3]>100)count++;return count>40;});
 fs.mkdirSync(path.join(root,'build/tests'),{recursive:true});await page.screenshot({path:path.join(root,'build/tests/studio-desktop.png'),fullPage:true});
 await page.locator('#record').click();await page.waitForFunction(()=>document.getElementById('record-state').textContent.includes('正在记录'));await page.waitForTimeout(250);await page.locator('#record').click();await page.waitForSelector('#downloads button');
 const download=page.waitForEvent('download');await page.locator('#downloads button').last().click();const file=await download;await file.saveAs(path.join(root,'build/tests/studio-recording.csv'));assert.ok(fs.readFileSync(path.join(root,'build/tests/studio-recording.csv'),'utf8').includes('host_utc'));
 await page.locator('#zero').click();await page.waitForFunction(()=>Math.abs(Number(document.getElementById('rpm-a').textContent))<2);await page.keyboard.press('Escape');await page.waitForFunction(()=>document.getElementById('armed').textContent==='已停机');assert.equal(await page.locator('#safe').isChecked(),false);
 await page.locator('#pwm-mode').click();assert.equal(await page.locator('#target-mps-a').innerText(),'PWM不能直接换算成m/s');await page.locator('#target-a').fill('90');await page.locator('#target-b').fill('900');assert.match(await page.locator('#limit-hint').innerText(),/A = 9% · B = 90%/);await page.screenshot({path:path.join(root,'build/tests/studio-pwm-percent.png'),fullPage:true});await page.locator('#target-a').fill('500.5');await page.locator('#target-b').fill('250.25');await page.locator('#safe').check();await page.locator('#start').click();await page.waitForFunction(()=>document.getElementById('armed').textContent==='运行中');await page.locator('#stop').click();await page.waitForFunction(()=>document.getElementById('armed').textContent==='已停机');
 // 位置模式：真实HTTP链路、二进制模拟设备、固定任务续期与到位停车。
 await page.locator('#position-mode').click();assert.equal(await page.locator('#position-options').isVisible(),true);assert.equal(await page.locator('#position-max').getAttribute('max'),null);assert.equal(await page.locator('#duration').isVisible(),false);
 await page.locator('#target-a').fill('0.5');await page.locator('#target-b').fill('-0.5');await page.locator('#position-max').fill('600');await page.locator('#safe').check();await page.locator('#start').click();
 await page.waitForFunction(()=>document.getElementById('position-status').textContent.includes('运行中'));
 assert.equal(await page.locator('#apply').isDisabled(),true);assert.equal(await page.locator('#speed-mode').isDisabled(),true);assert.match(await page.locator('#position-detail').innerText(),/A 0.500 m \/ B -0.500 m/);
 assert.match(await page.locator('#position-detail').innerText(),/上限 600.0 rpm/);
 await page.screenshot({path:path.join(root,'build/tests/studio-position.png'),fullPage:true});
 await page.setViewportSize({width:390,height:844});assert.equal(await page.evaluate(()=>document.documentElement.scrollWidth>innerWidth),false);await page.screenshot({path:path.join(root,'build/tests/studio-position-mobile.png'),fullPage:true});await page.setViewportSize({width:1440,height:1000});
 await page.locator('#zero').click();await page.waitForFunction(()=>document.getElementById('position-status').textContent.includes('已中止'));
 await page.waitForFunction(()=>document.getElementById('armed').textContent==='已停机');
 await page.locator('#target-a').fill('0.015');await page.locator('#target-b').fill('0');await page.locator('#safe').check();await page.locator('#start').click();
 await page.waitForFunction(()=>document.getElementById('position-status').textContent.includes('已到位'));
 await page.waitForFunction(()=>document.getElementById('armed').textContent==='已停机');assert.equal(await page.locator('#safe').isChecked(),false);
 await page.screenshot({path:path.join(root,'build/tests/studio-position-done.png'),fullPage:true});
 // 航向与蜂鸣器完整链路，模拟器不连接真实硬件。
 await page.locator('#buzzer-duration').fill('1000');await page.locator('#buzzer-on').click();
 await page.waitForFunction(()=>document.getElementById('buzzer-state').textContent==='正在鸣叫');
 await page.locator('#buzzer-off').click();await page.waitForFunction(()=>document.getElementById('buzzer-state').textContent==='已关闭');
 await page.locator('#heading-gains').click();await page.waitForFunction(()=>document.getElementById('logs').textContent.includes('heading_gains ACK成功'));
 await page.locator('#heading-mode').click();await page.locator('#heading-angle').fill('12');
 await page.locator('#safe').check();await page.locator('#start').click();
 await page.waitForFunction(()=>document.getElementById('heading-state').textContent==='运行中');
 await page.locator('.heading-section').screenshot({path:path.join(root,'build/tests/studio-heading.png')});
 await page.waitForFunction(()=>document.getElementById('heading-state').textContent==='已到位',null,{timeout:8000});
 assert.equal(await page.locator('#armed').textContent(),'已停机');
 await page.locator('[data-page=settings]').click();await page.locator('#write-pi').click();await page.waitForFunction(()=>document.getElementById('logs').textContent.includes('PI设置ACK成功'));
 await page.locator('[data-page=overview]').click();await page.locator('#speed-mode').click();await page.locator('#target-a').fill('260');await page.locator('#target-b').fill('-300');await page.locator('[data-page=settings]').click();
 const configDownload=page.waitForEvent('download');await page.locator('#save-config').click();const configFile=path.join(root,'build/tests/studio-config.json');await (await configDownload).saveAs(configFile);
 await page.locator('[data-page=sensors]').click();await page.locator('#sensor-kind').selectOption('gyro');await page.screenshot({path:path.join(root,'build/tests/studio-sensors.png'),fullPage:true});
 await page.locator('[data-page=diagnostics]').click();assert.equal(await page.locator('#telemetry tr').count(),48);await page.locator('#hello').click();await page.waitForFunction(()=>document.getElementById('logs').textContent.includes('HELLO ACK'));await page.locator('#filter').fill('speed_a');assert.equal(await page.locator('#telemetry tr:visible').count(),1);
 await page.locator('[data-page=overview]').click();await page.setViewportSize({width:390,height:844});assert.equal(await page.evaluate(()=>document.documentElement.scrollWidth>innerWidth),false);await page.screenshot({path:path.join(root,'build/tests/studio-mobile.png'),fullPage:true});
 // 真实HTTP操作权：另一个页面不能静默抢走运行控制。
 const second=await browser.newPage();await second.goto(url);await second.waitForSelector('#ownership:not(.hidden)');assert.equal(await second.locator('#demo').isDisabled(),true);await second.close();
 // 模拟浏览器隐藏事件，撤销操作权和运动；返回页面不得自动RUN。
 await page.locator('#speed-mode').click();await page.locator('#safe').check();await page.locator('#start').click();await page.waitForFunction(()=>document.getElementById('armed').textContent==='运行中');
 await page.evaluate(()=>{Object.defineProperty(document,'hidden',{configurable:true,value:true});document.dispatchEvent(new Event('visibilitychange'));});await page.waitForFunction(()=>document.getElementById('armed').textContent==='已停机');
 await page.evaluate(()=>{Object.defineProperty(document,'hidden',{configurable:true,value:false});document.dispatchEvent(new Event('visibilitychange'));});await page.locator('#claim').click();await page.waitForFunction(()=>!document.getElementById('disconnect').disabled);assert.equal(await page.locator('#safe').isChecked(),false);
 await page.locator('#disconnect').click();await page.waitForFunction(()=>document.getElementById('mode-badge').textContent==='未连接');await page.locator('[data-page=settings]').click();await page.locator('#config-file').setInputFiles(configFile);await page.waitForFunction(()=>document.getElementById('toast').textContent.includes('配置已导入'));assert.equal(await page.locator('#mode-badge').innerText(),'未连接');assert.equal(await page.locator('#target-a').inputValue(),'260');assert.equal(await page.locator('#target-b').inputValue(),'-300');assert.equal(await page.locator('#target-mps-b').innerText(),'-1.0210 m/s');
 assert.deepEqual(errors,[]);await page.locator('[data-page=help]').click();await page.locator('#exit-help').click();await page.waitForFunction(()=>document.getElementById('banner').textContent.includes('上位机已退出'));
 console.log('PASS: demo connect, speed/PWM, apply/zero/STOP, CSV, PI, telemetry, mobile, ownership, hidden stop, exit; no JS errors');
 }finally{if(browser)await browser.close();child.kill();if(stderr.length)console.error(stderr.join(''));}
})().catch(e=>{console.error(e);process.exitCode=1;});
