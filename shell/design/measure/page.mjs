// SPDX-License-Identifier: MIT
// Measures the prototype's opening and closing of the title page (shell/design/home.html: .view { transition: opacity
// 220ms var(--ease) }, .view.off { opacity: 0; visibility: hidden }; .tabs { transition: opacity 220ms var(--ease) },
// body.page .tabs { opacity: 0; visibility: hidden }; #v-title .rise { transition: transform 360ms var(--ease) 100ms },
// #v-title.off .rise { transform: translateY(16px) }) for shell/ui_layout_test: the Library's first cover opened, then
// the page closed, each paused every 10 ms with the Web Animations API (0 to 460 ms opening, 0 to 220 closing), the
// opacity and visibility of v-lib, v-title and the tabs and the translation in y of each .rise element read at each
// step (the transform's matrix f and the box's top on the stage).
//
// Usage: open shell/design/home.html?input=pad in Edge at a 1920 x 1080 window with --remote-debugging-port, wait
// ~6 s (the boot plays), then: node --experimental-websocket page.mjs <port> <out.txt>
// (measure.ps1 -Script page.mjs -Out shell\design\measure\page-1920.txt does both).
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
  const stage = document.getElementById('stage');
  const sv = (el) => { const cs = getComputedStyle(el); return parseFloat(cs.opacity).toFixed(6) + ' ' + cs.visibility; };
  const lib = document.getElementById('v-lib'), tp = document.getElementById('v-title'), tabs = document.querySelector('.tabs');
  const rises = [...document.querySelectorAll('#v-title .rise')];
  const frame = () => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
  const ty = (el) => new DOMMatrixReadOnly(getComputedStyle(el).transform === 'none' ? undefined : getComputedStyle(el).transform).f;
  const top = (el) => (el.getBoundingClientRect().top - stage.getBoundingClientRect().top);
  const row = () => 'lib ' + sv(lib) + ' title ' + sv(tp) + ' tabs ' + sv(tabs) + ' rise ' +
    rises.map((el) => el.id + ' ' + ty(el).toFixed(6) + ' ' + top(el).toFixed(4)).join(' ');
  const watched = [lib, tp, tabs, ...rises];
  const runs = () => document.getAnimations().filter((a) => watched.includes(a.effect.target));
  const lines = ['rise ' + rises.map((el) => el.id).join(' ')];
  showSection(1);
  document.getAnimations().forEach((a) => a.finish());
  await frame();
  for (const [tag, go, end] of [['open', () => openPage(libList()[0]), 460], ['close', () => closePage(), 220]]) {
    document.getAnimations().forEach((a) => a.finish());
    await frame();
    lines.push('rest ' + tag + ' ' + row());
    go();
    const an = runs();
    an.forEach((a) => a.pause());
    lines.push('change ' + tag + ' ' + an.length + ' transitions: ' + an.map((a) => (a.effect.target.id || a.effect.target.className) + ' ' +
      a.transitionProperty + ' ' + a.effect.getComputedTiming().duration + '+' + a.effect.getComputedTiming().delay).join(', '));
    for (let t = 0; t <= end; t += 10) {
      an.forEach((a) => { a.currentTime = t; });
      lines.push('t ' + tag + ' ' + t + ' ' + row());
    }
  }
  return lines.join('\\n');
})()`);
writeFileSync(out, `# ${version}; shell/design/measure/page.mjs: the title page opening and closing: v-lib, v-title, the tabs (opacity, visibility), each .rise (translate y, top)\n${res}\n`);
console.log(`wrote ${out}`);
ws.close();
