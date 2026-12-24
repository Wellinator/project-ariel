// SPDX-License-Identifier: MIT
// Measures the prototype's backdrop under the title page (shell/design/home.html, lines ~443-458: .bg img { transition:
// opacity 520ms var(--ease), filter 420ms var(--ease) }, body.page .bg img { filter: var(--page-filter) },
// body.page .bg img.on { opacity: 1 }, .scrim and #shafts { transition: opacity 420ms }, body.page .scrim { opacity: 0 },
// body.page #shafts { opacity: .3 }, .pscrim 0 -> 1 in 420 ms) for shell/ui_layout_test: the Library's first cover
// opened, then the page closed, then opened again and closed 200 ms in (does the close start where the open stood,
// and over which time?), each paused every 10 ms with the Web Animations API, the computed filter and opacity of each
// .bg img that is on and the opacity of .scrim, #shafts and .pscrim read at each step.
//
// Usage: open shell/design/home.html?input=pad in Edge at a 1920 x 1080 window with --remote-debugging-port, wait
// ~6 s (the boot plays), then: node --experimental-websocket page-back.mjs <port> <out.txt>
// (measure.ps1 -Script page-back.mjs -Out shell\design\measure\page-back-1920.txt does both).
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
  const scrim = document.querySelector('.scrim'), shafts = document.getElementById('shafts'), pscrim = document.querySelector('.pscrim');
  const imgs = () => [...document.querySelectorAll('.bg img')].filter((el) => el.classList.contains('on'));
  const frame = () => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
  const op = (el) => parseFloat(getComputedStyle(el).opacity).toFixed(6);
  const row = () => imgs().map((el) => 'img ' + op(el) + ' filter ' + getComputedStyle(el).filter).join(' ') +
    ' scrim ' + op(scrim) + ' shafts ' + op(shafts) + ' pscrim ' + op(pscrim);
  const watched = () => [...document.querySelectorAll('.bg img'), scrim, shafts, pscrim];
  const runs = () => document.getAnimations().filter((a) => watched().includes(a.effect.target));
  const desc = (an) => an.length + ' transitions: ' + an.map((a) => (a.effect.target.tagName === 'IMG' ? 'img' : (a.effect.target.id || a.effect.target.className)) +
    ' ' + a.transitionProperty + ' ' + a.effect.getComputedTiming().duration + '+' + a.effect.getComputedTiming().delay).join(', ');
  const lines = [];
  showSection(1);
  document.getAnimations().forEach((a) => a.finish());
  await frame();
  const steps = [['open', () => openPage(libList()[0]), 520, true], ['close', () => closePage(), 520, true],
                 ['open2', () => openPage(libList()[0]), 200, true], ['midclose', () => closePage(), 520, false]];
  for (const [tag, go, end, settle] of steps) {
    if (settle) { document.getAnimations().forEach((a) => a.finish()); await frame(); }
    else { runs().forEach((a) => a.pause()); }
    lines.push('rest ' + tag + ' ' + row());
    go();
    const an = runs();
    an.forEach((a) => a.pause());
    lines.push('change ' + tag + ' ' + desc(an));
    for (let t = 0; t <= end; t += 10) {
      an.forEach((a) => { a.currentTime = t; });
      lines.push('t ' + tag + ' ' + t + ' ' + row());
    }
  }
  return lines.join('\\n');
})()`);
writeFileSync(out, `# ${version}; shell/design/measure/page-back.mjs: the backdrop under the title page: each .bg img on (opacity, filter), .scrim, #shafts, .pscrim (opacity)\n${res}\n`);
console.log(`wrote ${out}`);
ws.close();
