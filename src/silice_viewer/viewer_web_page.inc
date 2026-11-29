// @sylefeb, web page of silixel_silice (C++ raw string, included by viewer_web.cc)
// LLM assisted <start>
R"html(<!doctype html>
<html><head><meta charset="utf-8"><title>silixel_silice</title>
<style>
html, body { margin: 0; height: 100%; overflow: hidden; background: #121212; }
canvas { position: absolute; left: 0; top: 0; }
#msg { position: absolute; left: 50%; top: 40%; transform: translate(-50%, -50%); display: none;
       padding: 1em 2em; background: #303030; color: #e0e0e0; border: 1px solid #606060;
       font: 16px sans-serif; }
</style></head>
<body><canvas id="img"></canvas><canvas id="txt"></canvas><div id="msg"></div>
<script>
'use strict';
// key codes of the viewer, filled in by the server
const K = @KEYS@;
const FAMILY = '"DejaVu Sans Mono", Menlo, Consolas, "Liberation Mono", monospace';
const SIZE   = 14;        // font size, in CSS pixels (the page zoom scales it)
const FG = 0xd0d0d0, BG = 0x121212;
const txt = document.getElementById('txt'), img = document.getElementById('img');
const tc  = txt.getContext('2d'), ic = img.getContext('2d');
let dpr = 1, px = SIZE, cw = 8, ch = 16;  // device pixels: font size, cell size
let cols = 0, rows = 0;
let cells  = { ch: new Uint32Array(0), fg: new Int32Array(0), bg: new Int32Array(0), at: new Uint8Array(0) };
let images = [];

function css(c) { return '#' + (c & 0xffffff).toString(16).padStart(6, '0'); }
function mix(a, b, t) {
  const m = (s) => Math.round(((a >> s) & 255) * (1 - t) + ((b >> s) & 255) * t);
  return (m(16) << 16) | (m(8) << 8) | m(0);
}

// -----------------------------------------------------------------------------
// layout: as many cells as fit the window

function layout() {
  dpr = window.devicePixelRatio || 1;
  px  = Math.max(6, Math.round(SIZE * dpr));
  tc.font = px + 'px ' + FAMILY;
  cw = Math.max(1, Math.round(tc.measureText('M').width));
  ch = Math.max(1, Math.round(px * 1.25));
  const w = Math.max(20, Math.floor(window.innerWidth * dpr / cw));
  const h = Math.max(5, Math.floor(window.innerHeight * dpr / ch));
  for (const c of [txt, img]) {
    c.width = w * cw; c.height = h * ch;
    c.style.width = (w * cw / dpr) + 'px'; c.style.height = (h * ch / dpr) + 'px';
  }
  redraw();
  return [w, h];
}

let sent = '';
function sendSize() {
  const [w, h] = layout();
  const s = 's ' + w + ' ' + h + ' ' + cw + ' ' + ch;
  if (s !== sent && ws.readyState === 1) { ws.send(s); sent = s; }
}

// -----------------------------------------------------------------------------
// cells

// characters drawn as shapes, so that they join across cells
function shape(c, X, Y, col) {
  const r  = (x, y, w, h) => { tc.fillStyle = col; tc.fillRect(X + x, Y + y, w, h); };
  const lw = Math.max(1, Math.round(cw / 8));
  const e8 = Math.max(1, Math.round(ch / 8));
  const line = (pts) => {
    tc.strokeStyle = col; tc.lineWidth = lw; tc.beginPath();
    for (let i = 0; i < pts.length; i += 4) { tc.moveTo(X + pts[i], Y + pts[i + 1]); tc.lineTo(X + pts[i + 2], Y + pts[i + 3]); }
    tc.stroke();
  };
  const hy = Math.round(ch / 2), hx = Math.round(cw / 2);
  switch (c) {
  case 0x2580: r(0, 0, cw, hy); return true;                 // ▀
  case 0x2584: r(0, hy, cw, ch - hy); return true;           // ▄
  case 0x2588: r(0, 0, cw, ch); return true;                 // █
  case 0x2581: r(0, ch - e8, cw, e8); return true;           // ▁
  case 0x2594: r(0, 0, cw, e8); return true;                 // ▔
  case 0x258c: r(0, 0, hx, ch); return true;                 // ▌
  case 0x2590: r(hx, 0, cw - hx, ch); return true;           // ▐
  case 0x2591: case 0x2592: case 0x2593:                     // ░▒▓
    tc.globalAlpha = (c - 0x2590) * 0.25; r(0, 0, cw, ch); tc.globalAlpha = 1; return true;
  case 0x2500: r(0, Math.floor((ch - lw) / 2), cw, lw); return true;            // ─
  case 0x2502: r(Math.floor((cw - lw) / 2), 0, lw, ch); return true;            // │
  case 0x2575: r(Math.floor((cw - lw) / 2), 0, lw, hy); return true;            // ╵
  case 0x2571: line([cw, 0, 0, ch]); return true;                               // ╱
  case 0x2572: line([0, 0, cw, ch]); return true;                               // ╲
  case 0x2573: line([cw, 0, 0, ch, 0, 0, cw, ch]); return true;                 // ╳
  }
  return false;
}

function drawCell(x, y) {
  const i = x + y * cols;
  const c = cells.ch[i], at = cells.at[i];
  let fg = cells.fg[i], bg = cells.bg[i];
  const X = x * cw, Y = y * ch;
  if (at & 8) { // reverse
    const f = fg < 0 ? FG : fg;
    fg = bg < 0 ? BG : bg; bg = f;
  }
  if (bg === -2) tc.clearRect(X, Y, cw, ch);
  else { tc.fillStyle = css(bg < 0 ? BG : bg); tc.fillRect(X, Y, cw, ch); }
  let f = fg < 0 ? FG : fg;
  if (at & 2) f = mix(f, bg < 0 ? BG : bg, 0.45); // dim
  const col = css(f);
  if (c !== 32 && c !== 0 && !shape(c, X, Y, col)) {
    tc.save();
    tc.beginPath(); tc.rect(X, Y, cw, ch); tc.clip();
    tc.font = ((at & 1) ? 'bold ' : '') + px + 'px ' + FAMILY;
    tc.fillStyle = col;
    tc.textBaseline = 'middle';
    tc.fillText(String.fromCodePoint(c), X, Y + ch / 2 + 1);
    tc.restore();
  }
  if (at & 4) { tc.fillStyle = col; tc.fillRect(X, Y + ch - lwU(), cw, lwU()); } // underline
}
function lwU() { return Math.max(1, Math.round(dpr)); }

function resizeCells(w, h) {
  cols = w; rows = h;
  const n = w * h;
  cells = { ch: new Uint32Array(n).fill(32), fg: new Int32Array(n).fill(-1),
            bg: new Int32Array(n).fill(-1), at: new Uint8Array(n) };
}

function onCells(dv) {
  const w = dv.getUint16(1, true), h = dv.getUint16(3, true), full = dv.getUint8(5);
  if (w !== cols || h !== rows) resizeCells(w, h);
  if (full) tc.clearRect(0, 0, txt.width, txt.height);
  let p = 6;
  while (p + 6 <= dv.byteLength) {
    const y = dv.getUint16(p, true), x0 = dv.getUint16(p + 2, true), n = dv.getUint16(p + 4, true);
    p += 6;
    for (let k = 0; k < n; ++k, p += 13) {
      const x = x0 + k;
      if (x >= cols || y >= rows) continue;
      const i = x + y * cols;
      cells.ch[i] = dv.getUint32(p, true);
      cells.fg[i] = dv.getInt32(p + 4, true);
      cells.bg[i] = dv.getInt32(p + 8, true);
      cells.at[i] = dv.getUint8(p + 12);
      drawCell(x, y);
    }
  }
}

// -----------------------------------------------------------------------------
// images, under the cells

function onImages(dv) {
  const n = dv.getUint16(1, true);
  let p = 3;
  images = [];
  for (let k = 0; k < n; ++k) {
    const f = [];
    for (let j = 0; j < 13; ++j, p += 4) f.push(dv.getInt32(p, true));
    const im = { cx: f[0], cy: f[1], cw: f[2], ch: f[3], ox: f[4], oy: f[5], dw: f[6], dh: f[7],
                 w: f[8], h: f[9], scale: f[10], bx: f[11], by: f[12] };
    im.color = css(dv.getUint32(p, true)); p += 4;
    const c = document.createElement('canvas');
    c.width = Math.max(1, im.w); c.height = Math.max(1, im.h);
    const d = c.getContext('2d').createImageData(c.width, c.height);
    const src = new Uint8Array(dv.buffer, dv.byteOffset + p, im.w * im.h * 3);
    for (let i = 0, o = 0; i < src.length; i += 3, o += 4) {
      d.data[o] = src[i]; d.data[o + 1] = src[i + 1]; d.data[o + 2] = src[i + 2]; d.data[o + 3] = 255;
    }
    c.getContext('2d').putImageData(d, 0, 0);
    p += im.w * im.h * 3;
    im.canvas = c;
    images.push(im);
  }
  drawImages();
}

function drawImages() {
  ic.clearRect(0, 0, img.width, img.height);
  ic.imageSmoothingEnabled = false;
  for (const im of images) {
    const X0 = im.cx * cw, Y0 = im.cy * ch, x = X0 + im.ox, y = Y0 + im.oy;
    ic.save();
    ic.beginPath(); ic.rect(x, y, im.dw, im.dh); ic.clip();
    ic.drawImage(im.canvas, x, y, im.w * im.scale, im.h * im.scale);
    ic.restore();
    if (im.bx < 0) continue;
    // ticks pointing at the beam, in the cells around the image
    const bx = x + (im.bx + 0.5) * im.scale, by = y + (im.by + 0.5) * im.scale;
    const t = Math.max(3, Math.round(Math.min(cw, ch) * 0.45));
    const Y1 = Y0 + (im.ch - 1) * ch, X1 = X0 + (im.cw - 1) * cw;
    ic.fillStyle = im.color;
    const tri = (ax, ay, bx_, by_, cx_, cy_) => {
      ic.beginPath(); ic.moveTo(ax, ay); ic.lineTo(bx_, by_); ic.lineTo(cx_, cy_); ic.fill();
    };
    tri(bx - t, Y0 + ch - t * 1.6, bx + t, Y0 + ch - t * 1.6, bx, Y0 + ch - 2);   // ▼
    tri(bx - t, Y1 + t * 1.6, bx + t, Y1 + t * 1.6, bx, Y1 + 2);                 // ▲
    tri(X0 + cw - t * 1.6, by - t, X0 + cw - t * 1.6, by + t, X0 + cw - 2, by);   // ▶
    tri(X1 + t * 1.6, by - t, X1 + t * 1.6, by + t, X1 + 2, by);                 // ◀
  }
}

function redraw() {
  tc.clearRect(0, 0, txt.width, txt.height);
  for (let y = 0; y < rows; ++y) for (let x = 0; x < cols; ++x) drawCell(x, y);
  drawImages();
}

// -----------------------------------------------------------------------------
// connection

const ws = new WebSocket((location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/ws' + location.search);
ws.binaryType = 'arraybuffer';
let bye = false;
function message(s) { const m = document.getElementById('msg'); m.textContent = s; m.style.display = 'block'; }
ws.onopen    = () => { sent = ''; sendSize(); };
ws.onmessage = (e) => {
  const dv = new DataView(e.data);
  switch (dv.getUint8(0)) {
  case 1: onCells(dv); break;
  case 2: onImages(dv); break;
  case 3: bye = true; message('silixel_silice exited'); break;
  }
};
ws.onclose = () => { if (!bye) message('connection to silixel_silice lost'); };

let pending = 0;
window.addEventListener('resize', () => { clearTimeout(pending); pending = setTimeout(sendSize, 50); });

// keys
window.addEventListener('keydown', (e) => {
  const s = e.shiftKey, c = e.ctrlKey;
  let k = null;
  switch (e.key) {
  case 'ArrowUp':    k = s ? K.ShiftUp : K.Up; break;
  case 'ArrowDown':  k = s ? K.ShiftDown : K.Down; break;
  case 'ArrowLeft':  k = c ? K.CtrlLeft : s ? K.ShiftLeft : K.Left; break;
  case 'ArrowRight': k = c ? K.CtrlRight : s ? K.ShiftRight : K.Right; break;
  case 'PageUp':     k = K.PgUp; break;
  case 'PageDown':   k = K.PgDn; break;
  case 'Home':       k = K.Home; break;
  case 'End':        k = K.End; break;
  case 'Delete':     k = K.Delete; break;
  case 'Enter':      k = K.Enter; break;
  case 'Backspace':  k = K.Backspace; break;
  case 'Tab':        k = 9; break;
  default:
    if (c && !e.altKey && e.key.toLowerCase() === 'l') k = 12;
    else if (e.key.length === 1 && !c && !e.altKey && !e.metaKey && e.key.charCodeAt(0) < 128) k = e.key.charCodeAt(0);
  }
  if (k === null || ws.readyState !== 1) return;
  e.preventDefault();
  ws.send('k ' + k);
});
layout();
</script></body></html>
)html"
// LLM assisted <end>
