// SPDX-License-Identifier: MIT
// Measures the prototype's boot screen (shell/design/home.html: .boot, .boot.on, .boot .lockup, startBoot(),
// endBoot(), the orbit) for shell/ui_layout_test: the lockup's box and the layer's colour while it is on; the boot
// played (startBoot(false)): the layer's transitions as it comes on, the time until it goes off by itself, and its
// fade out sampled every 10 ms with the Web Animations API; then played again with a key pressed 500 ms in (does it
// end at once, with the same fade?).
//
// Usage: open shell/design/home.html?input=pad in Edge at a 1920 x 1080 window with --remote-debugging-port, wait
// ~6 s (the boot plays), then: node --experimental-websocket boot.mjs <port> <out.txt>
// (measure.ps1 -Script boot.mjs -Out shell\design\measure\boot-1920.txt does both).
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
  if (await ev(`!boot.on && document.getElementById('stage').getBoundingClientRect().width === 1920`)) break;
  await sleep(250);
}
await sleep(500);

const res = await ev(`(async () => {
  const el = document.getElementById('boot'), svg = el.querySelector('.lockup');
  const frame = () => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  const runs = () => document.getAnimations().filter((a) => a.effect.target === el);
  const desc = (an) => an.length + ' transitions: ' + an.map((a) => a.transitionProperty + ' ' +
    a.effect.getComputedTiming().duration + '+' + a.effect.getComputedTiming().delay + ' ' +
    a.effect.getComputedTiming().easing).join(', ');
  const op = () => parseFloat(getComputedStyle(el).opacity).toFixed(6);
  const offAt = () => new Promise((r) => { const mo = new MutationObserver(() => { if (!el.classList.contains('on')) { mo.disconnect(); r(performance.now()); } });
    mo.observe(el, { attributes: true, attributeFilter: ['class'] }); });
  const lines = [];
  document.getAnimations().forEach((a) => a.finish());
  await frame();
  // the boot played by itself
  let off = offAt();
  const t0 = performance.now();
  startBoot(false);
  lines.push('start ' + desc(runs()));
  runs().forEach((a) => a.finish());
  await frame();
  const r = svg.getBoundingClientRect();
  lines.push('lockup ' + r.left.toFixed(4) + ' ' + r.top.toFixed(4) + ' ' + r.width.toFixed(4) + ' ' + r.height.toFixed(4) +
    ' viewBox ' + svg.getAttribute('viewBox') + ' background ' + getComputedStyle(el).backgroundColor + ' opacity ' + op());
  lines.push('orbit from ' + ORB.from.toFixed(4) + ' lift ' + ORB.lift.toFixed(4) + ' dur ' + ORB.dur);
  const t1 = await off;
  lines.push('off by itself ' + (t1 - t0).toFixed(1) + ' ms after startBoot');
  let an = runs();
  an.forEach((a) => a.pause());
  lines.push('end ' + desc(an));
  for (let t = 0; t <= 400; t += 10) { an.forEach((a) => { a.currentTime = t; }); lines.push('t end ' + t + ' ' + op()); }
  an.forEach((a) => a.finish());
  await frame();
  await wait(200);
  // played again, a key 500 ms in
  off = offAt();
  const t2 = performance.now();
  startBoot(false);
  runs().forEach((a) => a.finish());
  await wait(500);
  const tk = performance.now();
  dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter' }));
  const t3 = await Promise.race([off, wait(3000).then(() => -1)]);
  lines.push('key at ' + (tk - t2).toFixed(1) + ' ms: off ' + (t3 < 0 ? 'never' : ((t3 - tk).toFixed(1) + ' ms after the key')));
  an = runs();
  lines.push('key end ' + desc(an));
  return lines.join('\\n');
})()`);
writeFileSync(out, `# ${version}; shell/design/measure/boot.mjs: the boot screen: the lockup's box, the layer's transitions, its fade out (opacity)\n${res}\n`);
console.log(`wrote ${out}`);
ws.close();
