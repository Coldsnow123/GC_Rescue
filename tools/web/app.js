'use strict';
// 页面只编辑目标、展示数据；串口收发和目标续期由 Python 独立线程负责。
const $=id=>document.getElementById(id), client=crypto.randomUUID();
let token=location.hash.slice(1)||sessionStorage.getItem('studio-token')||'';
sessionStorage.setItem('studio-token',token);history.replaceState(null,'',location.pathname);
let state={},owns=false,ended=false,busy=false,pending=0,mode=2,cursor=0,logCursor=0;
let samples=[],logLines=[],paused=null,page='overview',lastPoll=0,lastDraw=0,toastTimer,heartbeatBusy=false;
const rpmToMps=rpm=>rpm*(Math.PI*.065/60);
const FLOAT32_MAX=3.4028234663852886e38;
const fmt=(v,d=1)=>Number.isFinite(v)?v.toFixed(d):'—';
const text=(id,value)=>$(id).textContent=value;
function notify(message){text('toast',message);$('toast').classList.remove('hidden');clearTimeout(toastTimer);toastTimer=setTimeout(()=>$('toast').classList.add('hidden'),3500);}
function error(message){text('banner',message);$('banner').classList.remove('hidden');}
async function api(path,data,keepalive=false){
  const r=await fetch(path,{method:data?'POST':'GET',headers:{'X-Studio-Token':token,...(data?{'Content-Type':'application/json'}:{})},body:data?JSON.stringify(data):undefined,signal:keepalive?undefined:AbortSignal.timeout(2500),keepalive});
  const body=await r.json();if(!r.ok)throw Error(body.error||`HTTP ${r.status}`);return body;
}
const command=(action,args={},keepalive=false)=>api('/api/command',{client,action,args},keepalive);
async function act(action,args={}){
  if(busy||pending)return;busy=true;render();
  try{const r=await command(action,args);pending=r.operation||0;if(!pending)notify('操作已提交');$('banner').classList.add('hidden');}
  catch(e){error(e.message);}finally{busy=false;render();}
}
async function stop(){
  $('safe').checked=false;pending=0;busy=false;
  try{await command('stop');text('command-feedback','停车请求已发送，请观察底盘反馈');}catch(e){error(e.message);}render();
}
function number(id,min,max){const raw=$(id).value,v=Number(raw);if(!raw.trim()||!Number.isFinite(v)||v<min||v>max)throw Error(`${$(id).closest('label')?.childNodes[0]?.textContent.trim()||id} 应在 ${min}～${max} 之间`);return v;}
function target(){if(mode===11)return {command:11,a:number('heading-angle',-180,180),b:0,max_rpm:number('heading-max',.001,100),relative:$('heading-reference').value==='relative',period:number('period',.005,.1),duration:30};const min=mode===9?-20:mode===2?-FLOAT32_MAX:0,max=mode===9?20:mode===2?FLOAT32_MAX:1000;return {command:mode,a:number('target-a',min,max),b:number('target-b',min,max),period:number('period',.005,.1),duration:mode===9?30:number('duration',0,3600),...(mode===9?{max_rpm:number('position-max',.001,FLOAT32_MAX)}:{})};}
function attempt(fn){try{fn();}catch(e){error(e.message);}}
function setMode(value){
  if(state.controlling)return;
  mode=value;const pwm=mode===7,position=mode===9;
  for(const [id,n] of [['speed-mode',2],['pwm-mode',7],['position-mode',9],['heading-mode',11]])$(id).classList.toggle('selected',mode===n);
  text('target-unit',position?'双轮相对距离 · m':pwm?'双轮占空比 · 千分比':'双轮目标 · rpm');
  for(const id of ['target-a','target-b']){if(position||pwm){$(id).min=position?-20:0;$(id).max=position?20:1000;}else{$(id).removeAttribute('min');$(id).removeAttribute('max');}$(id).step=position?.001:.1;$(id).value=0;}
  document.querySelectorAll('.target-suffix').forEach(e=>e.textContent=position?'m':pwm?'‰':'rpm');
  $('position-options').classList.toggle('hidden',!position);$('duration').closest('label').classList.toggle('hidden',position);
  $('heading-options').classList.toggle('hidden',mode!==11);
  $('target-a').closest('.target-fields').classList.toggle('hidden',mode===11);
  $('link-wheels').closest('label').classList.toggle('hidden',mode===11);
  $('duration').closest('label').classList.toggle('hidden',position||mode===11);
  $('safe').checked=false;updateTargetHint();render();
}
function updateTargetHint(){
  if(mode===11){text('target-unit','原地转向 · °');text('limit-hint','左转为正，右转为负。最短路径±180°，半圈统一右转。实际航向基于开机零点，非磁北。轮速上限100rpm对应当前陀螺量程。到位自动停车，最长30秒。');return;}
  for(const wheel of ['a','b']){const raw=$('target-'+wheel).value,v=Number(raw);text('target-mps-'+wheel,mode===9?'相对本次启动位置':mode===7?'PWM不能直接换算成m/s':raw.trim()&&Number.isFinite(v)?`${fmt(rpmToMps(v),4)} m/s`:'— m/s');}
  if(mode===9){text('limit-hint','正数前进，负数后退，0 保持零输出；每轮 ±20 m。到位自动停车，最长 30 秒；修改行程需先停车再开始。');text('position-max-mps',`${fmt(rpmToMps(Number($('position-max').value)),4)} m/s`);return;}
  if(mode!==7){text('limit-hint','速度目标不设幅度限制；A 接 MOTORA，B 接 MOTORD。');return;}
  const percent=id=>{const raw=$(id).value,v=Number(raw);return raw.trim()&&Number.isFinite(v)&&v>=0&&v<=1000?`${Number((v/10).toFixed(4))}%`:'数值无效';};
  text('limit-hint',`输入单位：千分比（0～1000）。A = ${percent('target-a')} · B = ${percent('target-b')}；90 = 9%，900 = 90%。仅正向输出。`);
}
function clearHistory(){samples=[];paused=null;text('pause','暂停显示');speedWaveform.reset();imuWaveform.reset();headingWaveform.reset();}
function connection(demo){clearHistory();$('safe').checked=false;const args={port:$('port').value.trim(),baud:Number($('baud').value),ttl:Number($('ttl').value),demo};localStorage.setItem('c03d-connection',JSON.stringify(args));act('connect',args);}
let scanBusy=false,knownPorts=[],portsLoaded=false;
function syncPortSelection(){
  const typed=$('port').value.trim(),match=knownPorts.find(p=>p.device.toLowerCase()===typed.toLowerCase());
  $('port-select').value=match?.device||'';
}
async function scan(manual=false){
  if(scanBusy||ended)return;
  scanBusy=true;render();text('scan-status','正在扫描全部串口…');
  try{
    const data=await api('/api/ports');
    if(data.ok===false)throw Error((data.warnings||[]).join('；')||'系统串口枚举失败');
    const changed=JSON.stringify(data.ports)!==JSON.stringify(knownPorts)||!portsLoaded;
    knownPorts=data.ports;portsLoaded=true;
    if(changed){
      const placeholder=document.createElement('option');placeholder.value='';placeholder.textContent=knownPorts.length?'选择串口（显示全部设备，不按输入内容过滤）':'当前没有枚举到串口，可手动输入端口名';
      $('port-select').replaceChildren(placeholder,...knownPorts.map(p=>{const o=document.createElement('option');o.value=p.device;o.textContent=`${p.device} · ${p.description}`;return o;}));
      $('port-details').replaceChildren(...knownPorts.map(p=>{const row=document.createElement('div');row.className='port-item';const title=document.createElement('strong');title.textContent=`${p.device} · ${p.description}`;const detail=document.createElement('p');detail.textContent=[p.manufacturer,p.serial_number&&'SN '+p.serial_number,p.hwid,(p.sources||[]).join(' + ')].filter(Boolean).join(' / ');row.append(title,detail);return row;}));
    }
    syncPortSelection();text('port-count',knownPorts.length);
    const selected=$('port').value.trim(),missing=selected&&!knownPorts.some(p=>p.device.toLowerCase()===selected.toLowerCase());
    text('scan-status',`发现 ${knownPorts.length} 个串口 · ${new Date().toLocaleTimeString()} 更新`);
    const messages=[...(data.warnings||[])];if(missing)messages.push(`当前输入 ${selected} 不在本次列表中；保留输入，未自动切换端口。`);
    text('scan-warning',messages.join('；'));$('scan-warning').classList.toggle('hidden',!messages.length);
    if(manual)notify(`扫描完成：${knownPorts.length} 个串口`);
  }catch(e){text('scan-status','扫描失败，已保留上次列表');text('scan-warning',e.message);$('scan-warning').classList.remove('hidden');}
  finally{scanBusy=false;render();}
}
setInterval(()=>{if(!document.hidden&&!ended)scan();},3000);

function render(){
  const connected=!!state.connected,fresh=connected&&state.age!==null&&state.age<.2,v=connected?state.latest:null,working=busy||!!pending,available=owns&&!working&&!ended;
  $('ownership').classList.toggle('hidden',owns||ended);$('stop').disabled=!owns||!connected||ended;
  for(const id of ['connect','demo'])$(id).disabled=!available||connected;
  for(const id of ['port','port-select','baud','ttl','load-config'])$(id).disabled=!available||connected;
  $('scan').disabled=scanBusy||ended;
  $('connect').classList.toggle('hidden',connected);$('disconnect').classList.toggle('hidden',!connected);$('disconnect').disabled=!owns;
  for(const id of ['hello','query','write-pi','record'])$(id).disabled=!available||!connected;
  // 写参数需要ACK等待，运行中避免打断固定周期目标下发。
  for(const id of ['write-pi','hello','query'])$(id).disabled||=!!state.controlling;
  $('start').disabled=!available||!fresh||state.controlling||!$('safe').checked||!!v?.[20];
  $('apply').disabled=!available||!fresh||!state.controlling||[9,11].includes(mode)||[9,11].includes(state.motion_command);
  $('zero').disabled=!available||!connected;
  for(const id of ['speed-mode','pwm-mode','position-mode','heading-mode'])$(id).disabled=!available||!!state.controlling;
  text('start',mode===11?'▷　开始本次转向':mode===9?'▷　开始本次行程':'▷　使能并开始');text('zero',[9,11].includes(mode)?'停止本次任务':'归零目标');
  const servoSupported = v?.length >= 40 && [2,3].includes(v[29]);
  const servoReady = available && fresh && servoSupported && !state.controlling && !v?.[20];
  document.querySelectorAll('[data-servo]').forEach(button => button.disabled = !servoReady);
  for (const id of [1, 2]) {
    $('servo-angle-'+id).disabled = $('servo-slider-'+id).disabled = !servoReady;
    text('servo-feedback-'+id, servoSupported
      ? `目标 ${fmt(v[31+id],2)}° · 目标脉宽 ${fmt(v[33+id],0)} μs · ${['指定角度','抬起','降落','归中'][v[37+id]] || '未知动作'}`
      : '目标 — ° · 目标脉宽 — μs');
  }
  text('servo-note', !connected ? '连接设备或离线体验后可用。' : !servoSupported ? '当前固件没有舵机遥测，请烧录新版固件。' : !fresh ? '遥测超时，暂停接受舵机操作。' : state.controlling || v?.[20] ? '车轮运行中：请先停车，再进行舵机调试。' : '可以调试。每次操作等待应答，不会使能车轮。');
  const v3=v?.length===48 && v[29]===3;
  const yawReady=v3 && v[45]<=50 && !(v[31]&33);
  text('heading-actual',fresh&&yawReady?`${fmt(v[12],2)}°`:'— °');
  text('heading-target',v3?`${fmt(v[40],2)}°`:'— °');
  text('heading-error',v3?`${fmt(v[41],2)}°`:'— °');
  const ht=state.position_task?.kind==='heading'?state.position_task:null;
  text('heading-state',ht?ht.status:v3?['空闲','转向中','已到位'][v[42]]:'需新版固件');
  text('heading-health',!fresh?'等待反馈':yawReady?`航向年龄 ${v[45]} ms`:'航向不可用：检查IMU；若丢采样或饱和，需重启重建零点');
  text('heading-task-note',ht?`任务 ${ht.task_id} · ${ht.reason}`:'在运动控制区选择角度环，再设定转角。');
  text('heading-gains-readback',v3?`板端 Kp=${fmt(v[46],3)}，Kd=${fmt(v[47],3)}；仅RAM，未实车整定。`:'新版固件可回读参数。');
  $('heading-gains').disabled=!available||!fresh||!v3||!!state.controlling||!!v?.[20];
  for(const id of ['buzzer-on','buzzer-off'])$(id).disabled=!available||!fresh||!v3;
  text('buzzer-state',v3?(v[44]?'正在鸣叫':'已关闭'):'需新版固件');
  if(mode===11)$('start').disabled||=!yawReady;
  const task=state.position_task;
  $('position-result').classList.toggle('hidden',mode!==9&&task?.kind!=='position');
  text('position-status',task?`${state.demo?'模拟 · ':''}${task.status} · 任务 ${task.task_id}`:'等待开始');
  text('position-detail',task?`已下发 A ${fmt(task.a,3)} m / B ${fmt(task.b,3)} m · 上限 ${fmt(task.max_rpm)} rpm。${task.reason}`:'本次起点由下位机在接受指令时记录。');
  for(const id of ['exit','exit-help'])$(id).disabled=!owns||ended;
  text('mode-badge',connected?(state.demo?'离线模拟':'设备已连接'):'未连接');$('mode-badge').className='badge'+(connected?(state.demo?' demo':' live'):'');
  text('connection-title',connected?state.endpoint:'连接你的底盘');text('rpm-a',fmt(v?.[0]));text('rpm-b',fmt(v?.[1]));
  for(const [i,wheel] of ['a','b'].entries()){text('mps-'+wheel,v?`${fmt(rpmToMps(v[i]),4)} m/s`:'— m/s');const speedTarget=v&&!(v[31]&4);text('feedback-rpm-'+wheel,speedTarget?`${fmt(v[i+2])} rpm`:'— rpm');text('feedback-mps-'+wheel,speedTarget?`${fmt(rpmToMps(v[i+2]),4)} m/s`:'— m/s');}
  text('armed',!connected?'待连接':!fresh?'反馈超时':v&&(v[31]&192)===192?'转向到位':v&&(v[31]&64)?'转向中':v&&(v[31]&24)===24?'距离到位':v&&(v[31]&8)?'距离运行':state.controlling?'运行中':v?.[20]?'已使能':'已停机');text('control-state',state.state||'连接后不会自动转动');
  text('age',connected&&state.age!==null?fmt(state.age*1000,0):'—');text('fps',connected?`${fmt(state.fps,0)} 帧/秒`:'等待遥测');
  text('endpoint',state.endpoint||'暂无连接');text('uptime',v?new Date(v[19]*1000).toISOString().slice(11,19):'00:00:00');
  const ack=v?`SEQ ${v[21]} · CMD ${v[22]} · STATUS ${v[23]}`:'尚无应答';text('ack-short',ack);text('ack-full',`ACK：${ack}`);text('last-tx',state.last_tx||'等待命令');
  text('record',state.record_path?'结束并保存':'开始记录');text('record-state',state.record_path?`正在记录 · ${state.record_rows} 帧 · CSV`:'CSV 保留时间戳与全部遥测通道。');
  text('plot-caption',paused?'Ⅱ 显示已暂停 · 控制与记录继续':fresh?'● 实时遥测 · '+(state.demo?'模拟数据':'设备数据'):'● 等待有效遥测');$('chart-empty').classList.toggle('hidden',samples.length>0);
  text('footer-status',ended?'后台已退出':`${owns?'本页可操作':'监视模式'} · ${state.state||'准备中'}`);
  if(working)text('command-feedback','正在处理，请等待命令应答…');
  text('link-stats',`RX ${state.rx_frames||0} 帧 / ${state.rx_bytes||0} B　　TX ${state.tx_frames||0} 帧 / ${state.tx_bytes||0} B　　序号间隙 ${state.gaps||0}　　解析丢弃 ${state.discarded||0} B　　会话 ${state.session??'无'}`);
  text('event-log-path',state.event_log_error|| (state.event_log_path?`事件自动保存：${state.event_log_path}`:'事件日志尚未启用；请重启上位机后台'));
  const channels=(state.channels||[]).slice(0,v?.length||40);if($('telemetry').children.length!==channels.length){$('telemetry').replaceChildren(...channels.map((name,i)=>{const tr=document.createElement('tr');for(const value of [String(i).padStart(2,'0'),name,'—']){const td=document.createElement('td');td.textContent=value;tr.append(td);}return tr;}));}
  Array.from($('telemetry').children).forEach((tr,i)=>{tr.lastChild.textContent=Number.isFinite(v?.[i])?Number(v[i]).toPrecision(6):'—';tr.hidden=!`${i} ${channels[i]}`.toLowerCase().includes($('filter').value.toLowerCase());});
  const imuUnavailable = v?.length >= 40 && !!(v[31]&32);
  text('imu-health', !connected ? '等待设备连接' : !fresh ? '遥测超时，无法判断IMU状态' : imuUnavailable ? 'IMU不可用：初始化或读取失败。串口、车轮和舵机调试仍可用，以下传感器/惯导数据不可作为有效测量。' : v?.length >= 40 ? 'IMU最近一次读取成功' : '旧固件没有IMU状态字段');
  $('imu-health').classList.toggle('banner', imuUnavailable);
  text('device-sensor-health', imuUnavailable ? 'IMU不可用 · 不影响串口连接' : '');
  $('device-sensor-health').classList.toggle('hidden', !imuUnavailable);
  const sensor=$('sensor-kind').value,indices=sensor==='pose'?[10,11,12]:sensor==='gyro'?[7,8,9]:[4,5,6],names=sensor==='pose'?['Pitch','Roll','Yaw']:['X','Y','Z'];
  text('imu-values',imuUnavailable?'IMU不可用':names.map((n,i)=>`${n} ${fmt(v?.[indices[i]],3)}`).join('   /   '));text('nav-values',imuUnavailable?'惯导不可用（IMU异常）':`X ${fmt(v?.[13],3)} m / Y ${fmt(v?.[14],3)} m`);
  const files=state.recordings||[];if($('downloads').dataset.files!==files.join(',')){$('downloads').dataset.files=files.join(',');$('downloads').replaceChildren(...files.slice(-3).map(name=>{const b=document.createElement('button');b.textContent='↓ '+name;b.onclick=()=>downloadRecording(name);return b;}));}
}
async function poll(){
  if(ended)return;
  try{const next=await api(`/api/state?cursor=${cursor}&log=${logCursor}`);lastPoll=performance.now();const wasControlling=state.controlling;state=next;owns=state.owner===client;
    for(const s of state.samples){cursor=s[0];samples.push(s);}samples=samples.slice(-3000);
    for(const l of state.logs){logCursor=l[0];logLines.push(`${l[1]}  ${l[2]}`);}logLines=logLines.slice(-500);if(state.logs.length){text('logs',logLines.join('\n'));$('logs').scrollTop=$('logs').scrollHeight;}
    if(pending&&state.completed_id>=pending){pending=0;text('command-feedback',state.completed_error||'操作完成，请观察反馈');if(state.completed_error)error(state.completed_error);}
    if(wasControlling&&!state.controlling){$('safe').checked=false;text('command-feedback','本次运行已结束，重新运行需再次确认');}
    if(state.error)error(state.error);render();
  }catch(e){error('后台通信中断：'+e.message);owns=false;$('safe').checked=false;render();}finally{if(!ended)setTimeout(poll,100);}
}
setInterval(async()=>{if(ended||!owns||document.hidden||heartbeatBusy)return;heartbeatBusy=true;try{await command('heartbeat');}catch{owns=false;render();}finally{heartbeatBusy=false;}},150);
function download(data,name,type){const url=URL.createObjectURL(new Blob([data],{type})),a=document.createElement('a');a.href=url;a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(url),10000);}
async function downloadRecording(name){try{const r=await fetch('/api/recording/'+encodeURIComponent(name),{headers:{'X-Studio-Token':token}});if(!r.ok)throw Error((await r.json()).error);download(await r.blob(),name,'text/csv');}catch(e){error(e.message);}}
function canvasBase(id){const c=$(id),r=c.getBoundingClientRect(),dpr=devicePixelRatio||1;if(!r.width||!r.height)return null;c.width=Math.round(r.width*dpr);c.height=Math.round(r.height*dpr);const ctx=c.getContext('2d');ctx.scale(dpr,dpr);ctx.font='10px Segoe UI, Microsoft YaHei';return [ctx,r.width,r.height];}
// 时序图共享交互组件；不参与串口命令发送。
const waveColors = ['#188775', '#c37732', '#487bc1', '#a75683'];
function waveChannels(indices, names, targets = false) {
  return indices.map((index, i) => ({index, name: names[i], color: waveColors[i], dashed: targets && i > 1}));
}
function resumeDisplay() {
  paused = null;
  text('pause', '暂停显示');
}
const speedWaveform = new Waveform($('speed-chart'), {
  source: () => paused || samples,
  channels: waveChannels([0, 1, 2, 3], ['A 实测', 'B 实测', 'A 目标', 'B 目标'], true),
  unit: 'rpm', onLive: resumeDisplay
});
const headingWaveform = new Waveform($('heading-chart'), {
 source:()=>paused||samples, channels:waveChannels([12,40],['实际航向','目标航向']),unit:'°',onLive:resumeDisplay
});
$('heading-mode').onclick=()=>setMode(11);
$('heading-gains').onclick=()=>attempt(()=>act('heading_gains',{kp:number('heading-kp',.001,20),kd:number('heading-kd',0,5)}));
$('buzzer-on').onclick=()=>attempt(()=>{const ms=number('buzzer-duration',1,10000);if(!Number.isInteger(ms))throw Error('时长须为整数ms');act('buzzer',{duration_ms:ms});});
$('buzzer-off').onclick=()=>act('buzzer',{duration_ms:0});
const imuWaveform = new Waveform($('imu-chart'), {
  source: () => paused || samples,
  channels: waveChannels([10, 11, 12], ['Pitch', 'Roll', 'Yaw']),
  unit: '°', onLive: resumeDisplay
});
$('sensor-kind').onchange = () => {
  const kind = $('sensor-kind').value;
  const indices = kind === 'pose' ? [10, 11, 12] : kind === 'gyro' ? [7, 8, 9] : [4, 5, 6];
  imuWaveform.setChannels(waveChannels(indices, kind === 'pose' ? ['Pitch', 'Roll', 'Yaw'] : ['X', 'Y', 'Z']), kind === 'pose' ? '°' : kind === 'gyro' ? '°/s' : 'g');
};
$('speed-unit').onchange = () => speedWaveform.setUnit($('speed-unit').value, $('speed-unit').value === 'm/s' ? rpmToMps(1) : 1);
$('time-window').onchange = () => {
  speedWaveform.defaultSpan = Number($('time-window').value);
  speedWaveform.live();
};
function trajectory(){const base=canvasBase('nav-chart');if(!base)return;const [ctx,w,h]=base,data=(paused||samples).filter(s=>!(s[2][31]&33)).map(s=>[s[2][13],s[2][14]]).filter(p=>p.every(Number.isFinite));const xs=data.map(p=>p[0]),ys=data.map(p=>p[1]),xmin=Math.min(0,...xs),xmax=Math.max(.1,...xs),ymin=Math.min(0,...ys),ymax=Math.max(.1,...ys),scale=Math.min((w-80)/(xmax-xmin||1),(h-70)/(ymax-ymin||1))*.85,cx=(xmin+xmax)/2,cy=(ymin+ymax)/2,x=v=>w/2+(v-cx)*scale,y=v=>h/2-(v-cy)*scale;ctx.strokeStyle='#e7eeea';ctx.fillStyle='#95a59a';for(let i=1;i<6;i++){ctx.beginPath();ctx.moveTo(35,h*i/6);ctx.lineTo(w-15,h*i/6);ctx.stroke();}ctx.fillText(`X ${fmt(xmin,2)} … ${fmt(xmax,2)} m · Y ${fmt(ymin,2)} … ${fmt(ymax,2)} m`,35,h-8);ctx.strokeStyle='#198675';ctx.lineWidth=2;ctx.beginPath();data.forEach((p,i)=>i?ctx.lineTo(x(p[0]),y(p[1])):ctx.moveTo(x(p[0]),y(p[1])));ctx.stroke();if(data.length){const p=data.at(-1);ctx.fillStyle='#198675';ctx.beginPath();ctx.arc(x(p[0]),y(p[1]),4,0,Math.PI*2);ctx.fill();}}
function draw(now){if(ended)return;if(now-lastDraw>100&&!document.hidden){lastDraw=now;if(page==='overview'){speedWaveform.draw();headingWaveform.draw();}if(page==='sensors'){imuWaveform.draw();trajectory();}}requestAnimationFrame(draw);}
document.querySelectorAll('[data-page]').forEach(b=>b.onclick=()=>{page=b.dataset.page;document.querySelectorAll('[data-page]').forEach(e=>e.classList.toggle('active',e===b));document.querySelectorAll('.page').forEach(e=>e.classList.toggle('active',e.id==='page-'+page));text('page-name',b.childNodes[1].textContent);window.scrollTo(0,0);});
for (const id of [1, 2]) {
  $('servo-angle-'+id).oninput = () => { const value=Number($('servo-angle-'+id).value); if(Number.isFinite(value)&&value>=0&&value<=180) $('servo-slider-'+id).value=value; };
  $('servo-slider-'+id).oninput = () => { $('servo-angle-'+id).value=$('servo-slider-'+id).value; };
}
document.querySelectorAll('[data-servo]').forEach(button => button.onclick = () => attempt(() => {
  const id=Number(button.dataset.servo), action=Number(button.dataset.action);
  act('servo', {servo_id:id, action, angle_deg:action===0?number('servo-angle-'+id,0,180):0});
}));
$('connect').onclick=()=>connection(false);$('demo').onclick=()=>connection(true);$('scan').onclick=()=>scan(true);$('disconnect').onclick=()=>{$('safe').checked=false;command('disconnect').catch(e=>error(e.message));};
$('stop').onclick=stop;document.addEventListener('keydown',e=>{if(e.key==='Escape'&&owns){e.preventDefault();stop();}});
$('port-select').onchange=()=>{if($('port-select').value)$('port').value=$('port-select').value;};$('port').oninput=syncPortSelection;
$('safe').onchange=render;$('speed-mode').onclick=()=>setMode(2);$('pwm-mode').onclick=()=>setMode(7);$('position-mode').onclick=()=>setMode(9);$('position-max').oninput=updateTargetHint;
$('target-a').oninput=()=>{if($('link-wheels').checked)$('target-b').value=$('target-a').value;updateTargetHint();};$('target-b').oninput=updateTargetHint;$('link-wheels').onchange=()=>{if($('link-wheels').checked)$('target-b').value=$('target-a').value;updateTargetHint();};
$('start').onclick=()=>attempt(()=>act('start',target()));$('apply').onclick=()=>attempt(()=>act('apply',target()));$('zero').onclick=()=>{if([9,11].includes(mode)){stop();return;} $('target-a').value=$('target-b').value=0;updateTargetHint();if(state.controlling)attempt(()=>act('apply',target()));else notify('目标已归零，尚未启动');};
$('write-pi').onclick=()=>attempt(()=>act('pi',{kp:number('kp',0,100),ki:number('ki',0,100)}));$('hello').onclick=()=>act('hello');$('query').onclick=()=>act('status');$('record').onclick=()=>act(state.record_path?'record_stop':'record');
$('pause').onclick=()=>{if(paused){speedWaveform.live();imuWaveform.live();headingWaveform.live();}else{paused=samples.slice();speedWaveform.freeze();imuWaveform.freeze();headingWaveform.freeze();}text('pause',paused?'继续显示':'暂停显示');render();};$('clear').onclick=()=>{clearHistory();render();};$('filter').oninput=render;
$('export-log').onclick=()=>download(logLines.join('\n'),'c03d-events.txt','text/plain;charset=utf-8');
$('save-config').onclick=()=>attempt(()=>download(JSON.stringify({version:1,port:$('port').value,baud:Number($('baud').value),ttl:Number($('ttl').value),mode,...target(),kp:number('kp',0,100),ki:number('ki',0,100)},null,2),'c03d-config.json','application/json'));
$('load-config').onclick=()=>$('config-file').click();$('config-file').onchange=async()=>{try{if(state.connected)throw Error('请先断开连接');const f=$('config-file').files[0];if(!f)return;if(f.size>8192)throw Error('配置文件过大');const c=JSON.parse(await f.text());if(c.version!==1||![2,7,9,11].includes(c.mode)||![115200,921600].includes(c.baud)||![150,250,400].includes(c.ttl)||typeof c.port!=='string')throw Error('配置格式无效');if(c.mode===11&&typeof c.relative!=='boolean')throw Error('航向参考类型无效');const ranges={a:[c.mode===11?-180:c.mode===9?-20:c.mode===2?-FLOAT32_MAX:0,c.mode===11?180:c.mode===9?20:c.mode===2?FLOAT32_MAX:1000],b:[c.mode===11?0:c.mode===9?-20:c.mode===2?-FLOAT32_MAX:0,c.mode===11?0:c.mode===9?20:c.mode===2?FLOAT32_MAX:1000],...([9,11].includes(c.mode)?{max_rpm:[.001,c.mode===11?100:FLOAT32_MAX]}:{}),kp:[0,100],ki:[0,100]};for(const [k,[a,b]] of Object.entries(ranges))if(!Number.isFinite(c[k])||c[k]<a||c[k]>b)throw Error('配置参数无效：'+k);if(![0,5,10,30].includes(c.duration)||![.01,.02,.05,.1].includes(c.period))throw Error('时长或周期无效');setMode(c.mode);for(const id of ['port','baud','ttl','kp','ki','duration','period'])$(id).value=c[id];$('target-a').value=c.a;$('target-b').value=c.b;if(c.mode===9)$('position-max').value=c.max_rpm;if(c.mode===11){$('heading-angle').value=c.a;$('heading-max').value=c.max_rpm;$('heading-reference').value=c.relative?'relative':'absolute';}updateTargetHint();$('safe').checked=false;notify('配置已导入，未连接或运行');}catch(e){error(e.message);}finally{$('config-file').value='';}};
$('claim').onclick=async()=>{try{await command('claim');owns=true;render();}catch(e){error(e.message);}};
async function exit(){try{await command('exit');ended=true;owns=false;state={};render();text('banner','上位机已退出，可以关闭此页面。再次运行 Python 文件即可重开。');$('banner').classList.remove('hidden');}catch(e){error(e.message);}}$('exit').onclick=$('exit-help').onclick=exit;
document.addEventListener('visibilitychange',()=>{if(document.hidden&&owns){$('safe').checked=false;command('release',{},true).catch(()=>{});owns=false;render();}});
window.addEventListener('pagehide',()=>{if(owns)command('release',{},true).catch(()=>{});});
(async()=>{try{const c=await api('/api/preferences');if(c){$('port').value=c.port||'';if([115200,921600].includes(c.baud))$('baud').value=c.baud;if([150,250,400].includes(c.ttl))$('ttl').value=c.ttl;}}catch{}try{await command('claim');owns=true;}catch(e){error(e.message);}render();poll();scan();requestAnimationFrame(draw);})();
