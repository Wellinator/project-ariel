// SPDX-License-Identifier: MIT
// Measures the prototype's change of screens (shell/design/home.html: .view { transition: opacity 220ms var(--ease) },
// .view.off { opacity: 0; visibility: hidden }) for shell/ui_layout_test: Home to Library, then Library to Settings
// paused every 10 ms from 0 to 220 with the Web Animations API, each view's computed opacity and visibility read at
// each step.
//
// Usage: open shell/design/home.html?input=pad in Edge at a 1920 x 1080 window with --remote-debugging-port, wait
// ~6 s (the boot plays), then: node --experimental-websocket view.mjs <port> <out.txt>
// (measure.ps1 -Script view.mjs -Out shell\design\measure\view-1920.txt does both).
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
  const views = ['v-home', 'v-lib', 'v-set'].map((v) => document.getElementById(v));
  const frame = () => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
  const row = () => views.map((el) => { const cs = getComputedStyle(el); return parseFloat(cs.opacity).toFixed(6) + ' ' + cs.visibility; }).join(' ');
  const fades = () => document.getAnimations().filter((a) => a.transitionProperty === 'opacity' && views.includes(a.effect.target));
  const lines = [];
  // each change from rest: every transition ends first
  for (const [tag, to] of [['lib', 1], ['set', 2]]) {
    document.getAnimations().forEach((a) => a.finish());
    await frame();
    showSection(to);
    const an = fades();
    an.forEach((a) => a.pause());
    lines.push('change ' + tag + ' ' + an.length + ' transitions: ' + an.map((a) => a.effect.target.id + ' ' + a.effect.getComputedTiming().duration).join(', '));
    for (let t = 0; t <= 220; t += 10) {
      an.forEach((a) => { a.currentTime = t; });
      lines.push('t ' + tag + ' ' + t + ' ' + row());
    }
  }
  return lines.join('\\n');
})()`);
writeFileSync(out, `# ${version}; shell/design/measure/view.mjs: the change of screens, opacity and visibility of v-home, v-lib, v-set\n${res}\n`);
console.log(`wrote ${out}`);
ws.close();
