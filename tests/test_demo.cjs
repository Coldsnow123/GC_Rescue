const { chromium } = require('C:/Users/15K/.cache/codex-runtimes/codex-primary-runtime/dependencies/node/node_modules/playwright');
const { pathToFileURL } = require('node:url');
const path = require('node:path');
const assert = require('node:assert/strict');
const {execFileSync} = require('node:child_process');
(async()=>{
 const browser=await chromium.launch({executablePath:'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',headless:true});
 try {
 const page=await browser.newPage({viewport:{width:1440,height:1000}});const errors=[];
 page.on('pageerror',e=>errors.push(e.message));
 await page.goto(pathToFileURL(path.resolve('doc/protocol_demo.html')).href);
 assert.equal(await page.locator('#channels tr').count(),32);
 const golden=execFileSync('python',['tools/c03d_host.py','--hex','--sequence','3','--session','123','--deadline','10250','pwm','500.5','250.25'],{encoding:'utf8'}).trim();
 assert.equal(await page.locator('#hex').innerText(),golden);
 assert.equal(await page.evaluate(()=>demo.crc16(new TextEncoder().encode('123456789'))),0x29b1);
 await page.locator('#corrupt').click();assert.match(await page.locator('#crc').innerText(),/不匹配/);
 await page.locator('#restore').click();assert.match(await page.locator('#crc').innerText(),/通过/);
 await page.locator('#deadline').fill('10000');assert.match(await page.locator('#result').innerText(),/拒绝/);
 await page.locator('#deadline').fill('10401');assert.match(await page.locator('#result').innerText(),/拒绝/);
 await page.locator('#deadline').fill('10400');assert.match(await page.locator('#result').innerText(),/通过/);
 for(const value of ['-1','1001']) {await page.locator('#a').fill(value);assert.match(await page.locator('#hex').innerText(),/无法组帧/);}
 await page.locator('#a').fill('500.5');
 for(const [cmd,n] of [['1',10],['3',10],['4',18],['5',10],['8',18],['7',26]]){
   await page.locator('#command').selectOption(cmd);assert.equal((await page.locator('#hex').innerText()).split(' ').length,n);
 }
 await page.locator('#command').selectOption('2');await page.locator('#a').fill('20');await page.locator('#b').fill('-20');
 assert.equal((await page.locator('#hex').innerText()).split(' ').length,26);
 await page.screenshot({path:'build/tests/demo-desktop.png'});
 await page.setViewportSize({width:390,height:844});
 assert.equal(await page.evaluate(()=>document.documentElement.scrollWidth>innerWidth),false);
 await page.screenshot({path:'build/tests/demo-mobile.png'});
 assert.deepEqual(errors,[]);
 console.log('PASS: v2 HTML/Python golden frame, CRC corruption, deadlines/limits, lengths, 32 channels, desktop/mobile, zero JS errors');
 } finally {await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1});
