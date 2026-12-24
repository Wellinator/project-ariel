// SPDX-License-Identifier: MIT
// Measures the prototype's Home menu over a running title (shell/design/home.html ?run=1&hmenu=1: .hmenu, hmLayout())
// for shell/menu_test: in four states (the rows with Resume focused, the rows with Close title focused, the question
// with Keep playing focused, then with Close title focused) the boxes on the 1920 x 1080 stage of the wordmark, the
// title's name, the rail's current category, each row and its two texts, the question's line, the panel and its
// heading, its first note line, the source's dot and text, and each hint's prompt and verb. Every box is the
// element's border box, or a text's line box (a Range over its text: left, top, width, height); a hint's verb also
// its width with font-kerning: none (the launcher's atlas does not kern). The menu's columns
// at rest (the 260 ms rise finished). Also a screenshot of the first and third states for the author's comparison.
//
// Usage: open shell/design/home.html?input=pad&run=1&hmenu=1 in Edge at a 1920 x 1080 window with
// --remote-debugging-port, wait ~6 s, then: node --experimental-websocket hmenu.mjs <port> <out.txt>
// (measure.ps1 -Script hmenu.mjs -Query "?input=pad&run=1&hmenu=1" -Out shell\design\measure\hmenu-1920.txt does
// both; the screenshots go beside out.txt as hmenu-1920.png and hmenu-ask-1920.png, local only: git ignores them).
import { writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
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
await cmd("Page.enable");
const version = (await cmd("Browser.getVersion")).result.product;
await cmd("Emulation.setDeviceMetricsOverride", { width: 1920, height: 1080, deviceScaleFactor: 1, mobile: false });
for (let i = 0; i < 40; i++) {
  if (await ev(`document.getElementById('hmenu').classList.contains('on') && document.querySelector('#hmenu .stage').getBoundingClientRect().width === 1920`)) break;
  await sleep(250);
}
await sleep(500);

const measure = (setup) => ev(`(async () => {
  ${setup}
  hmLayout();
  document.getAnimations().forEach((a) => { try { a.finish(); } catch (e) {} });
  await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
  const stage = document.querySelector('#hmenu .stage').getBoundingClientRect();
  const f = (v) => (+v).toFixed(2);
  const box = (r) => f(r.left - stage.left) + ' ' + f(r.top - stage.top) + ' ' + f(r.width) + ' ' + f(r.height);
  const text = (el) => { const n = [...el.childNodes].find((c) => c.nodeType === 3 && c.textContent.trim());
    if (!n) return 'none'; const rg = document.createRange(); rg.selectNodeContents(n);
    return box(rg.getClientRects()[0]) + ' "' + n.textContent + '"'; };
  const L = [];
  L.push('brand ' + box(document.querySelector('#hmenu .brand').getBoundingClientRect()));
  L.push('name ' + text(document.getElementById('hm-name')));
  const cat = document.querySelector('#hm-rail .scat.current');
  L.push('cat ' + box(cat.getBoundingClientRect()) + ' text ' + text(cat));
  const q = document.querySelector('#hm-rows .hm-q');
  if (q) L.push('question ' + box(q.getBoundingClientRect()) + ' text ' + text(q));
  document.querySelectorAll('#hm-rows .srow').forEach((r, i) => {
    const s = r.querySelectorAll('span');
    L.push('row ' + i + (r.classList.contains('focused') ? ' focused ' : ' rest ') + box(r.getBoundingClientRect()) +
      ' label ' + text(s[0]) + ' value ' + text(s[1]));
  });
  L.push('panel ' + box(document.getElementById('hm-prev').getBoundingClientRect()));
  L.push('heading ' + text(document.getElementById('hp-h')));
  const note = document.getElementById('hp-note'), nn = [...note.childNodes].find((c) => c.nodeType === 3);
  if (nn) { const rg = document.createRange(); rg.selectNodeContents(nn); L.push('note1 ' + box(rg.getClientRects()[0])); }
  L.push('srcdot ' + box(document.querySelector('#hp-src i').getBoundingClientRect()));
  L.push('srctext ' + text(document.querySelector('#hp-src span')));
  document.querySelectorAll('#hmenu .hints .hint').forEach((h) => {
    if (getComputedStyle(h).display === 'none') return;
    const v = h.lastElementChild, k0 = v.getBoundingClientRect().width;
    v.style.fontKerning = 'none'; const k1 = v.getBoundingClientRect().width; v.style.fontKerning = '';
    L.push('hint ' + h.dataset.a + ' prompt ' + box(h.querySelector('.gb').getBoundingClientRect()) + ' verb ' +
      text(v) + ' unkerned ' + f(k1));
  });
  return L;
})()`);

const lines = ["# " + version + ", shell/design/home.html?input=pad&run=1&hmenu=1, 1920 x 1080, scale 1",
  "# boxes: left top width height on the stage; a text's: its line box (a Range over its text node)"];
const shots = [];
const states = [
  ["rows-resume", "hm.cat = 0; hm.row = 0; hm.zone = 'rows'; hm.ask = false;", "hmenu-1920.png"],
  ["rows-close", "hm.cat = 0; hm.row = 3; hm.zone = 'rows'; hm.ask = false;", null],
  ["ask-keep", "hm.cat = 0; hm.row = 3; hm.ask = 'close'; hm.askSel = 0;", "hmenu-ask-1920.png"],
  ["ask-close", "hm.cat = 0; hm.row = 3; hm.ask = 'close'; hm.askSel = 1;", null],
];
for (const [name, setup, shot] of states) {
  lines.push("state " + name);
  for (const l of await measure(setup)) lines.push(l);
  if (shot) {
    const r = await cmd("Page.captureScreenshot", { format: "png" });
    writeFileSync(join(dirname(out), shot), Buffer.from(r.result.data, "base64"));
    shots.push(shot);
  }
}
writeFileSync(out, lines.join("\n") + "\n");
console.log(lines.join("\n"));
console.log("screenshots: " + shots.join(", "));
ws.close();
