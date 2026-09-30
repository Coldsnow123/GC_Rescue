'use strict';

// 只负责波形显示和测量，不发控制命令。样本格式：[序号, 主机单调时钟秒, 通道数组]。
class Waveform {
  constructor(canvas, {source, channels, unit, onLive = () => {}}) {
    this.canvas = canvas;
    this.source = source;
    this.onLive = onLive;
    this.channels = channels;
    this.unit = unit;
    this.scale = 1;
    this.span = 20;
    this.end = 0;
    this.origin = null;
    this.snapshot = null;
    this.cursors = [];
    this.nextCursor = 0;
    this.autoY = true;
    this.yRange = [-1, 1];
    this.hover = null;
    this.drag = null;
    this.card = canvas.closest('.chart-card');
    this.buildControls();
    this.bindPointer();
  }

  buildControls() {
    this.legend = this.card.querySelector('.legend');
    this.legend.classList.add('wave-legend');
    this.toolbar = document.createElement('div');
    this.toolbar.className = 'wave-toolbar';
    this.toolbar.setAttribute('aria-label', '波形工具');
    this.toolbar.innerHTML = `
      <div class="wave-buttons">
        <button type="button" data-tool="live" title="返回实时跟随，恢复默认时间窗（Home）">实时跟随</button>
        <button type="button" data-tool="fit" title="查看已缓存的全部波形">适应数据</button>
        <button type="button" data-tool="zoom-in" aria-label="放大时间轴">放大 ＋</button>
        <button type="button" data-tool="zoom-out" aria-label="缩小时间轴">缩小 −</button>
        <button type="button" data-tool="left" aria-label="向较早时间平移">←</button>
        <button type="button" data-tool="right" aria-label="向较晚时间平移">→</button>
        <button type="button" data-tool="cursor">添加游标</button>
        <button type="button" data-tool="clear-cursors">清除游标</button>
        <button type="button" data-tool="png">导出 PNG</button>
      </div>
      <details class="wave-axis"><summary>Y 轴量程</summary>
        <div class="wave-axis-fields">
          <label class="wave-check"><input type="checkbox" data-axis="auto" checked>自动量程</label>
          <label>最小值<input type="number" data-axis="min" value="-100" step="any"></label>
          <label>最大值<input type="number" data-axis="max" value="100" step="any"></label>
          <button type="button" data-tool="range">应用固定量程</button>
        </div>
        <p class="wave-error" role="status"></p>
      </details>`;
    this.legend.before(this.toolbar);
    this.status = document.createElement('div');
    this.status.className = 'wave-status';
    this.legend.after(this.status);
    this.readout = document.createElement('div');
    this.readout.className = 'wave-readout';
    this.canvas.parentElement.after(this.readout);
    const help = document.createElement('p');
    help.className = 'wave-help';
    help.textContent = '滚轮：以指针缩放 X 轴 · 右键拖动：平移 · 双击：添加 A/B 游标 · 拖动游标：测量 · 键盘 ← → / ＋ − / Home';
    this.readout.after(help);
    this.canvas.tabIndex = 0;
    this.canvas.setAttribute('aria-label', '交互波形。方向键平移，加减键缩放，Home 返回实时。也可使用上方按钮。');
    this.canvas.classList.add('wave-canvas');
    this.tooltip = document.createElement('div');
    this.tooltip.className = 'wave-tooltip hidden';
    this.canvas.parentElement.append(this.tooltip);

    this.toolbar.addEventListener('click', event => {
      const tool = event.target.closest('[data-tool]')?.dataset.tool;
      if (!tool) return;
      if (tool === 'live') this.live();
      if (tool === 'fit') this.fit();
      if (tool === 'zoom-in') this.zoom(.65, .5);
      if (tool === 'zoom-out') this.zoom(1 / .65, .5);
      if (tool === 'left') this.pan(-this.span * .2);
      if (tool === 'right') this.pan(this.span * .2);
      if (tool === 'cursor') {
        this.freeze();
        const data = this.data();
        const start = Math.max(this.end - this.span, data[0]?.[1] ?? this.end);
        this.addCursor(start + (this.end - start) * (this.nextCursor ? .7 : .3));
      }
      if (tool === 'clear-cursors') { this.cursors = []; this.nextCursor = 0; }
      if (tool === 'range') this.applyRange();
      if (tool === 'png') this.exportPNG();
      this.draw();
    });
    this.toolbar.querySelector('[data-axis="auto"]').onchange = event => {
      if (event.target.checked) this.autoY = true;
      else this.applyRange();
      this.draw();
    };
    this.makeLegend();
  }

  makeLegend() {
    this.legend.replaceChildren(...this.channels.map(channel => {
      const label = document.createElement('label');
      const input = document.createElement('input');
      input.type = 'checkbox';
      input.checked = channel.visible !== false;
      channel.visible = input.checked;
      input.onchange = () => { channel.visible = input.checked; this.draw(); };
      const swatch = document.createElement('i');
      swatch.style.borderColor = channel.color;
      swatch.style.borderTopStyle = channel.dashed ? 'dashed' : 'solid';
      label.append(input, swatch, document.createTextNode(channel.name));
      return label;
    }));
  }

  setChannels(channels, unit) {
    this.channels = channels;
    this.unit = unit;
    this.autoY = true;
    this.makeLegend();
    this.draw();
  }

  setUnit(unit, scale = 1) {
    const ratio = scale / this.scale;
    this.yRange = this.yRange.map(value => value * ratio);
    for (const name of ['min', 'max']) {
      const input = this.toolbar.querySelector(`[data-axis="${name}"]`);
      if (input.value.trim() && Number.isFinite(Number(input.value))) input.value = Number(input.value) * ratio;
    }
    this.unit = unit;
    this.scale = scale;
    this.draw();
  }

  applyRange() {
    const inputs = ['min', 'max'].map(name => this.toolbar.querySelector(`[data-axis="${name}"]`));
    const [lo, hi] = inputs.map(input => Number(input.value));
    const valid = inputs.every(input => input.value.trim()) && Number.isFinite(lo) && Number.isFinite(hi) && hi > lo && Number.isFinite(hi - lo);
    this.toolbar.querySelector('.wave-error').textContent = valid ? '' : '请输入有限数值，且最大值大于最小值。';
    if (valid) { this.yRange = [lo, hi]; this.autoY = false; }
    this.toolbar.querySelector('[data-axis="auto"]').checked = this.autoY;
  }

  data() { return this.snapshot || this.source(); }

  freeze() {
    if (this.snapshot) return;
    this.snapshot = this.source().slice(); // 固定显示副本，串口采集与 CSV 记录仍继续。
    this.end = this.snapshot.at(-1)?.[1] || 0;
  }

  live(span = this.defaultSpan || 20) {
    this.snapshot = null;
    this.span = span;
    this.cursors = [];
    this.nextCursor = 0;
    this.hover = null;
    this.onLive();
    this.draw();
  }

  reset() { this.origin = null; this.live(); }

  fit() {
    this.freeze();
    const data = this.data();
    this.end = data.at(-1)?.[1] || 0;
    this.span = Math.max(.05, this.end - (data[0]?.[1] || 0));
    this.autoY = true;
  }

  zoom(factor, fraction) {
    this.freeze();
    const span = Math.max(.05, Math.min(3600, this.span * factor));
    const anchor = this.end - this.span * (1 - fraction);
    this.end = anchor + span * (1 - fraction);
    this.span = span;
    this.clampEnd();
  }

  pan(seconds) { this.freeze(); this.end += seconds; this.clampEnd(); }

  clampEnd() {
    const data = this.data();
    if (!data.length) return;
    // 留出半个窗口余量，允许查看边缘；不让图拖到无限远。
    const first = data[0][1], last = data.at(-1)[1];
    this.end = Math.max(first + this.span * .5, Math.min(last + this.span * .5, this.end));
  }

  nearest(time) {
    const data = this.data();
    let lo = 0, hi = data.length;
    while (lo < hi) {
      const mid = (lo + hi) >> 1;
      if (data[mid][1] < time) lo = mid + 1; else hi = mid;
    }
    const candidates = [data[lo - 1], data[lo]].filter(Boolean);
    candidates.sort((a, b) => Math.abs(a[1] - time) - Math.abs(b[1] - time));
    // 断流空白处不伪造插值或远处读数。
    return candidates[0] && Math.abs(candidates[0][1] - time) <= .15 ? candidates[0] : null;
  }

  addCursor(time) {
    this.freeze();
    const sample = this.nearest(time);
    if (!sample) return;
    this.cursors[this.nextCursor] = sample;
    this.nextCursor = 1 - this.nextCursor;
  }

  bindPointer() {
    const canvas = this.canvas;
    const point = event => {
      const r = canvas.getBoundingClientRect();
      return {x: event.clientX - r.left, y: event.clientY - r.top};
    };
    canvas.oncontextmenu = event => event.preventDefault();
    canvas.addEventListener('wheel', event => {
      if (!this.geometry) return;
      event.preventDefault();
      const {left, right} = this.geometry;
      const fraction = Math.max(0, Math.min(1, (point(event).x - left) / (right - left)));
      const delta = event.deltaY * (event.deltaMode === 1 ? 16 : event.deltaMode === 2 ? 300 : 1);
      this.zoom(Math.exp(Math.max(-1, Math.min(1, delta * .002))), fraction);
      this.draw();
    }, {passive: false});
    canvas.ondblclick = event => {
      if (event.button !== 0 || !this.geometry) return;
      this.freeze();
      this.addCursor(this.timeAt(point(event).x));
      this.draw();
    };
    canvas.onpointerdown = event => {
      if (![0, 2].includes(event.button) || !this.geometry) return;
      event.preventDefault();
      canvas.focus({preventScroll: true});
      const p = point(event);
      const cursor = event.button === 0 ? this.cursors.findIndex(s => Math.abs(this.xAt(s[1]) - p.x) < 10) : -1;
      this.drag = {x: p.x, end: this.end, cursor, moved: false};
      canvas.setPointerCapture(event.pointerId);
    };
    canvas.onpointermove = event => {
      const p = point(event);
      this.hover = p;
      if (this.drag) {
        if (!this.drag.moved && Math.abs(p.x - this.drag.x) > 3) {
          this.freeze();
          this.drag.end = this.end;
          this.drag.moved = true;
        }
        if (this.drag.moved) {
          if (this.drag.cursor >= 0) {
            const sample = this.nearest(this.timeAt(p.x));
            if (sample) this.cursors[this.drag.cursor] = sample;
          } else {
            const {left, right} = this.geometry;
            this.end = this.drag.end - (p.x - this.drag.x) / (right - left) * this.span;
            this.clampEnd();
          }
        }
      }
      this.draw();
    };
    canvas.onpointerup = canvas.onpointercancel = event => {
      this.drag = null;
      if (canvas.hasPointerCapture(event.pointerId)) canvas.releasePointerCapture(event.pointerId);
    };
    canvas.onpointerleave = () => { if (!this.drag) { this.hover = null; this.draw(); } };
    canvas.onkeydown = event => {
      if (!['ArrowLeft', 'ArrowRight', '+', '=', '-', 'Home'].includes(event.key)) return;
      event.preventDefault();
      if (event.key === 'ArrowLeft') this.pan(-this.span * .2);
      if (event.key === 'ArrowRight') this.pan(this.span * .2);
      if (['+', '='].includes(event.key)) this.zoom(.65, .5);
      if (event.key === '-') this.zoom(1 / .65, .5);
      if (event.key === 'Home') this.live();
      this.draw();
    };
  }

  timeAt(x) {
    const {left, right} = this.geometry;
    return this.end - this.span + (x - left) / (right - left) * this.span;
  }

  xAt(time) {
    const {left, right} = this.geometry;
    return left + (time - this.end + this.span) / this.span * (right - left);
  }

  value(sample, channel) {
    if (!sample || sample[2][31] & 1) return null;
    if ((sample[2][31] & 32) && channel.index >= 4 && channel.index <= 18) return null;
    if ([12,17,18,40,41].includes(channel.index) && sample[2].length >= 48 && sample[2][45] > 50) return null;
    if ([40,41].includes(channel.index) && !(sample[2][31] & 64)) return null;
    const value = sample[2][channel.index] * this.scale;
    return Number.isFinite(value) ? value : null;
  }

  format(value) {
    if (value === null || !Number.isFinite(value)) return '—';
    if (Math.abs(value) >= 1e6 || (value !== 0 && Math.abs(value) < .001)) return value.toExponential(3);
    return Number(value.toFixed(4)).toString();
  }

  ticks(lo, hi, count) {
    const rough = (hi - lo) / count;
    const power = 10 ** Math.floor(Math.log10(rough));
    const step = [1, 2, 5, 10].find(n => n * power >= rough) * power;
    const result = [];
    for (let value = Math.ceil(lo / step) * step; value <= hi && result.length < 30; value += step) result.push(value);
    return result;
  }

  draw() {
    const rect = this.canvas.getBoundingClientRect();
    if (!rect.width || !rect.height) return;
    const dpr = devicePixelRatio || 1;
    const width = Math.round(rect.width * dpr), height = Math.round(rect.height * dpr);
    if (this.canvas.width !== width || this.canvas.height !== height) { this.canvas.width = width; this.canvas.height = height; }
    const ctx = this.canvas.getContext('2d');
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.fillStyle = '#fbfdfc';
    ctx.fillRect(0, 0, rect.width, rect.height);
    ctx.font = '11px Consolas, monospace';
    const data = this.data();
    if (this.origin === null && data.length) this.origin = data[0][1];
    if (!this.snapshot) this.end = data.at(-1)?.[1] || 0;
    const begin = this.end - this.span;
    const visible = this.channels.filter(channel => channel.visible);
    const shown = data.filter(s => s[1] >= begin && s[1] <= this.end);
    if (this.autoY) {
      let lo = Infinity, hi = -Infinity;
      for (const sample of shown) for (const channel of visible) {
        const v = this.value(sample, channel);
        if (v !== null) { lo = Math.min(lo, v); hi = Math.max(hi, v); }
      }
      if (!Number.isFinite(lo)) { lo = -1; hi = 1; }
      const pad = Math.max((hi - lo) * .1, Math.max(Math.abs(lo), Math.abs(hi)) * .01, .01);
      this.yRange = [lo - pad, hi + pad];
    }
    const [lo, hi] = this.yRange;
    const yTicks = this.ticks(lo, hi, 5);
    const left = Math.min(rect.width * .36, Math.max(58, ...yTicks.map(v => ctx.measureText(this.format(v)).width + 14)));
    const right = rect.width - 16, top = 30, bottom = rect.height - 35;
    this.geometry = {left, right, top, bottom};
    const x = time => this.xAt(time), y = value => bottom - (value - lo) / (hi - lo) * (bottom - top);
    ctx.lineWidth = 1;
    ctx.fillStyle = '#536b61';
    ctx.textAlign = 'left';
    ctx.fillText(this.unit, left, 16);
    ctx.textAlign = 'right';
    ctx.fillText(`X: s · ${this.snapshot ? 'HISTORY' : 'LIVE'}`, right, 16);
    for (const value of yTicks) {
      ctx.strokeStyle = value === 0 ? '#b4c9c0' : '#dbe6e0';
      ctx.setLineDash(value === 0 ? [] : [3, 3]);
      ctx.beginPath(); ctx.moveTo(left, y(value)); ctx.lineTo(right, y(value)); ctx.stroke();
      ctx.fillText(this.format(value), left - 8, y(value) + 4);
    }
    const origin = this.origin || 0;
    for (const t of this.ticks(begin - origin, this.end - origin, Math.max(2, Math.floor((right - left) / 85)))) {
      ctx.strokeStyle = '#dbe6e0'; ctx.setLineDash([3, 3]);
      ctx.beginPath(); ctx.moveTo(x(t + origin), top); ctx.lineTo(x(t + origin), bottom); ctx.stroke();
      ctx.textAlign = 'center'; ctx.fillText(this.format(t), x(t + origin), bottom + 20);
    }
    ctx.setLineDash([]);
    ctx.strokeStyle = '#a8bdb3'; ctx.strokeRect(left, top, right - left, bottom - top);
    ctx.save(); ctx.beginPath(); ctx.rect(left, top, right - left, bottom - top); ctx.clip();
    for (const channel of visible) {
      ctx.strokeStyle = channel.color; ctx.lineWidth = channel.dashed ? 1.5 : 1.8;
      ctx.setLineDash(channel.dashed ? [6, 4] : []); ctx.beginPath();
      let previous = null;
      // 连同窗口外紧邻样本一起裁剪，放大至采样点之间时也能正确显示。
      for (let i = 0; i < data.length; i++) {
        const sample = data[i];
        if (sample[1] < begin && data[i + 1]?.[1] < begin) continue;
        if (sample[1] > this.end && data[i - 1]?.[1] > this.end) break;
        const value = this.value(sample, channel);
        if (value === null) { previous = null; continue; }
        const wrapped = [12,17,40].includes(channel.index) && previous && Math.abs(sample[2][channel.index]-previous[2][channel.index]) > 180;
        const continuous = previous && !wrapped && sample[0] === previous[0] + 1 && sample[1] - previous[1] <= .15;
        if (continuous) ctx.lineTo(x(sample[1]), y(value)); else ctx.moveTo(x(sample[1]), y(value));
        previous = sample;
      }
      ctx.stroke();
    }
    ctx.setLineDash([4, 3]); ctx.lineWidth = 1;
    this.cursors.forEach((sample, index) => {
      ctx.strokeStyle = index ? '#a04483' : '#356ac3'; ctx.fillStyle = ctx.strokeStyle;
      const xx = x(sample[1]);
      ctx.beginPath(); ctx.moveTo(xx, top); ctx.lineTo(xx, bottom); ctx.stroke();
      ctx.textAlign = 'left'; ctx.fillText(index ? 'B' : 'A', xx + 5, top + 14);
      for (const channel of visible) {
        const value = this.value(sample, channel);
        if (value !== null) { ctx.beginPath(); ctx.arc(xx, y(value), 3, 0, Math.PI * 2); ctx.fill(); }
      }
    });
    if (this.hover && this.hover.x >= left && this.hover.x <= right && this.hover.y >= top && this.hover.y <= bottom) {
      ctx.strokeStyle = '#829d90'; ctx.setLineDash([2, 3]);
      ctx.beginPath(); ctx.moveTo(this.hover.x, top); ctx.lineTo(this.hover.x, bottom);
      ctx.moveTo(left, this.hover.y); ctx.lineTo(right, this.hover.y); ctx.stroke();
      const sample = this.nearest(this.timeAt(this.hover.x));
      this.tooltip.textContent = sample ? `t ${this.format(sample[1] - origin)} s\n` + visible.map(c => `${c.name}  ${this.format(this.value(sample, c))} ${this.unit}`).join('\n') : '此处无采样';
      this.tooltip.classList.remove('hidden');
      this.tooltip.style.left = `${Math.max(0, Math.min(rect.width - this.tooltip.offsetWidth, this.hover.x + 14))}px`;
      this.tooltip.style.top = `${Math.max(0, this.hover.y - this.tooltip.offsetHeight - 12)}px`;
    } else this.tooltip.classList.add('hidden');
    ctx.restore();
    this.toolbar.querySelector('[data-axis="auto"]').checked = this.autoY;
    this.toolbar.querySelector('[data-tool="live"]').setAttribute('aria-pressed', String(!this.snapshot));
    const cached = data.length ? data.at(-1)[1] - data[0][1] : 0;
    this.status.textContent = `${this.snapshot ? '历史回看 · 显示快照' : '跟随最新样本'}　|　窗口 ${this.format(this.span)} s　|　缓存 ${data.length} 帧 / ${this.format(cached)} s　|　${this.autoY ? '自动' : '固定'} Y 轴`;
    this.updateReadout(visible);
  }

  updateReadout(channels) {
    const [a, b] = this.cursors;
    if (!a && !b) {
      if (this.readout.dataset.empty !== 'yes') {
        this.readout.textContent = '双击曲线放置游标，读取采样时刻、各通道数值及差值。';
        this.readout.dataset.empty = 'yes';
      }
      return;
    }
    this.readout.dataset.empty = 'no';
    const time = s => s ? this.format(s[1] - (this.origin || 0)) + ' s' : '—';
    const rows = [['测量项', '游标 A', '游标 B', 'B − A'], ['时间', time(a), time(b), a && b ? this.format(b[1] - a[1]) + ' s' : '—']];
    for (const channel of channels) {
      const av = this.value(a, channel), bv = this.value(b, channel);
      rows.push([`${channel.name} (${this.unit})`, this.format(av), this.format(bv), this.format(av !== null && bv !== null ? bv - av : null)]);
    }
    const key = JSON.stringify(rows);
    if (this.readout.dataset.rows === key && this.readout.querySelector('table')) return;
    this.readout.dataset.rows = key;
    const table = document.createElement('table');
    for (const [i, row] of rows.entries()) {
      const tr = document.createElement('tr');
      for (const value of row) { const cell = document.createElement(i ? 'td' : 'th'); cell.textContent = value; tr.append(cell); }
      table.append(tr);
    }
    this.readout.replaceChildren(table);
  }

  exportPNG() {
    // 导出当前视窗及测量表；不会改变采集、控制和 CSV 记录状态。
    const hover = this.hover;
    this.hover = null; this.draw(); this.hover = hover;
    const output = document.createElement('canvas');
    const dpr = devicePixelRatio || 1;
    const rows = [...this.readout.querySelectorAll('tr')];
    // 窄屏导出也为标题、图例与读数留足宽度，避免长数值被裁掉。
    output.width = Math.max(this.canvas.width, Math.round(760 * dpr));
    output.height = this.canvas.height + Math.round((70 + rows.length * 22) * dpr);
    const ctx = output.getContext('2d');
    ctx.fillStyle = '#ffffff'; ctx.fillRect(0, 0, output.width, output.height);
    ctx.drawImage(this.canvas, 0, 44 * dpr, output.width, this.canvas.height);
    ctx.scale(dpr, dpr); ctx.font = '12px Segoe UI, Microsoft YaHei'; ctx.fillStyle = '#244639';
    ctx.fillText(`${this.card.querySelector('h2').textContent} · ${this.unit} · ${new Date().toLocaleString()}`, 12, 17);
    ctx.font = '10px Segoe UI, Microsoft YaHei';
    let legendX = 12;
    for (const channel of this.channels.filter(c => c.visible)) {
      ctx.strokeStyle = channel.color; ctx.lineWidth = 2; ctx.setLineDash(channel.dashed ? [5, 3] : []);
      ctx.beginPath(); ctx.moveTo(legendX, 31); ctx.lineTo(legendX + 20, 31); ctx.stroke();
      ctx.fillText(channel.name, legendX + 26, 34);
      legendX += 46 + ctx.measureText(channel.name).width;
    }
    const y = this.canvas.height / dpr + 62;
    [...this.readout.querySelectorAll('tr')].forEach((tr, i) => {
      ctx.fillText([...tr.children].map(td => td.textContent).join('     |     '), 12, y + i * 22);
    });
    output.toBlob(blob => {
      if (!blob) return;
      const url = URL.createObjectURL(blob), a = document.createElement('a');
      a.href = url; a.download = `${this.canvas.id}-${Date.now()}.png`; a.click();
      setTimeout(() => URL.revokeObjectURL(url), 10000);
    });
  }
}
