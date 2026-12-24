// SPDX-License-Identifier: MIT
// Measures the prototype's eased move of the Library's focus along a row (shell/design/home.html: .lc transform
// scale(1.04) and filter brightness(.82), .lring left / top, all with --move 260ms and --ease cubic-bezier(.2, .8, .2,
// 1)) for shell/ui_layout_test section 24: one move to the right in the grid (the focus from title 0 to 1), paused
// every 10 ms from 0 to 260 with the Web Animations API; at each step, for the two covers the box as painted
// (getBoundingClientRect: left, top, width, height with the transform, CSS px, fractional) and the brightness
// amount (the computed filter), then the ring's computed left and top (in the grid's coordinates).
//
// Usage: open shell/design/home.html?input=pad in Edge at a 1920 x 1080 window with --remote-debugging-port, wait
// ~6 s (the boot plays), then: node --experimental-websocket lib-move.mjs <port> <out.txt>
// (measure.ps1 -Script lib-move.mjs -Out shell\design\measure\lib-move-1920.txt does both).
import { writeFileSync } from "node:fs";
const [port, out] = process.argv.slice(2);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const targets = await (await fetch(`http://127.0.0.1:${port}/json`)).json();
const tg = targets.find((t) => t.type === "page" && t.url.includes("home.html"));
const ws = new WebSocket(tg.webSocketDebuggerUrl);
await new Promise((r) => ws.addEventListener("open", r));
let id = 0; const pend = new Map();
ws.addEventListener("message", (m) => { const d = JSON.parse(m.data); if (d.id && pend.has(d.id)) { pend.get(d.id)(d); pend.delete(d.id); } });
const cmd = (method, params = {}) => new Promise((r) => { const i = ++id; pend.set(i, r); ws.send(JSON.stringify({ id: i, method, params })); });
async function ev(expr) {
  const r = await cmd("Runtime.evaluate", { expression: expr, returnByValue: true, awaitPromise: true });
  if (r.result.exceptionDetails) throw new Error(JSON.stringify(r.result.exceptionDetails).slice(0, 800));
  return r.result.result.value;
}
await cmd("Runtime.enable");
const version = (await cmd("Browser.getVersion")).result.product;
await cmd("Emulation.setDeviceMetricsOverride", { width: 1920, height: 1080, deviceScaleFactor: 1, mobile: false });
for (let i = 0; i < 40; i++) {
  if (await ev(`document.getElementById('facts-name').textContent.length > 0 && document.getElementById('stage').getBoundingClientRect().width === 1920`)) break;
  await sleep(250);
}
await sleep(500);

const res = await ev(`(async () => {
  const frame = () => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
  const key = (k) => dispatchEvent(new KeyboardEvent('keydown', { key: k, bubbles: true }));
  const up = (k) => dispatchEvent(new KeyboardEvent('keyup', { key: k, bubbles: true }));
  const lines = [];
  // the Library's tab, then down into the grid, on its first cover
  key('e'); up('e'); await frame();
  for (let i = 0; i < 4 && st.zone !== 'grid'; i++) { key('ArrowDown'); up('ArrowDown'); await frame(); }
  for (let i = 0; i < 8 && lib.sel > 0; i++) { key('ArrowLeft'); up('ArrowLeft'); await frame(); }
  lines.push('state zone ' + st.zone + ' sel ' + lib.sel);
  const list = libList();
  const card = (i) => lcards.get(list[i]);
  const ring = document.getElementById('lring');
  const sp = (v) => parseFloat(v);
  const bright = (el) => { const m = /brightness\\(([0-9.]+)\\)/.exec(getComputedStyle(el).filter); return m ? +m[1] : 1; };
  document.getAnimations().forEach((a) => a.finish());
  await frame();
  key('ArrowRight'); up('ArrowRight');
  const props = ['left', 'top', 'transform', 'filter'];
  const anims = document.getAnimations().filter((a) => props.includes(a.transitionProperty));
  anims.forEach((a) => a.pause());
  lines.push('move ' + anims.length + ' transitions: ' + anims.map((a) => a.transitionProperty).sort().join(' ') + '; sel ' + lib.sel);
  for (let t = 0; t <= 260; t += 10) {
    anims.forEach((a) => { a.currentTime = t; });
    const row = [0, 1].map((i) => { const el = card(i), r = el.getBoundingClientRect();
      return [r.left, r.top, r.width, r.height, bright(el)].map((v) => v.toFixed(4)).join(' '); });
    const cs = getComputedStyle(ring);
    lines.push('t ' + t + ' ' + row.join(' ') + ' ' + sp(cs.left).toFixed(4) + ' ' + sp(cs.top).toFixed(4));
  }
  // where the grid sits on the screen (the ring's left / top are in its coordinates)
  const gr = document.querySelector('.lgrid').getBoundingClientRect();
  lines.push('grid ' + gr.left.toFixed(4) + ' ' + gr.top.toFixed(4));
  return lines.join('\\n');
})()`);
writeFileSync(out, `# ${version}; shell/design/measure/lib-move.mjs: the Library's move along a row; per step covers 0 and 1 (left top width height brightness, as painted), then the ring's left top (grid px)\n${res}\n`);
console.log(`wrote ${out}`);
ws.close();
