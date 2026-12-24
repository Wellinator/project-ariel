// SPDX-License-Identifier: MIT
// Measures the prototype's eased move of the Home row (shell/design/home.html: the cards' and the ring's left / width /
// height transitions, --move 260ms, --ease cubic-bezier(.2, .8, .2, 1)) for shell/ui_layout_test section 23: two
// moves to the right (the focus from title 0 to 1, where the cards keep their places and the focused one grows, then
// from 1 to 2, where the whole row slides one card left), each paused every 10 ms from 0 to 260 with the Web
// Animations API, the computed left and width of every card and of the ring read at each step (CSS px, fractional).
//
// Usage: open shell/design/home.html?input=pad in Edge at a 1920 x 1080 window with --remote-debugging-port, wait
// ~6 s (the boot plays), then: node --experimental-websocket move.mjs <port> <out.txt>
// (measure.ps1 -Script move.mjs -Out shell\design\measure\move-1920.txt does both).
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
  const els = () => [...document.querySelectorAll('#row .card'), document.getElementById('ring')];
  const px = (v) => parseFloat(v);
  const lines = [];
  for (const mv of [1, 2]) {
    // every transition still running ends, then one press to the right
    document.getAnimations().forEach((a) => a.finish());
    await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
    dispatchEvent(new KeyboardEvent('keydown', { key: 'ArrowRight', bubbles: true }));
    const anims = document.getAnimations().filter((a) => a.transitionProperty === 'left' || a.transitionProperty === 'width');
    anims.forEach((a) => a.pause());
    lines.push('move ' + mv + ' ' + anims.length + ' transitions');
    for (let t = 0; t <= 260; t += 10) {
      anims.forEach((a) => { a.currentTime = t; });
      const row = els().map((el, i) => { const cs = getComputedStyle(el); return px(cs.left).toFixed(4) + ' ' + px(cs.width).toFixed(4); });
      lines.push('t ' + mv + ' ' + t + ' ' + row.join(' '));
    }
  }
  return lines.join('\\n');
})()`);
writeFileSync(out, `# ${version}; shell/design/measure/move.mjs: the Home row's move, left and width (CSS px) of each card then the ring\n${res}\n`);
console.log(`wrote ${out}`);
ws.close();
