// SPDX-License-Identifier: MIT
// Measures the prototype's notice of why a title ended (shell/design/home.html ?run=1&tend=1: .tend, teLayout())
// for shell/ui_layout_test (section 31): in three states (Close focused; Details shown and focused; a long summary,
// subject and log with Details shown: the log in capitals, so that 760 bytes, under the record's 768, pass the
// column's ten lines) the inputs, then the boxes on the 1920 x 1080 stage of the top line, each
// visible line of the summary, the subject and the log with its text (lines the column's max-height hides are left
// out), the code's line, each row and its label, and each hint's prompt and verb (its width also with
// font-kerning: none: the launcher's atlas does not kern). A box is the element's border box, or a text line's box
// (a Range over that line's characters, trailing spaces left out). Also a screenshot of each state.
//
// Usage: shell\design\measure\measure.ps1 -Script te.mjs -Query "?input=pad&run=1&tend=1"
//   -Out shell\design\measure\te-1920.txt (the screenshots go beside it as te-<state>-1920.png, local only: git ignores them).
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
  if (await ev(`document.getElementById('tend').classList.contains('on') && document.querySelector('#tend .stage').getBoundingClientRect().width === 1920`)) break;
  await sleep(250);
}
await sleep(500);

const measure = (setup) => ev(`(async () => {
  ${setup}
  teLayout();
  await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
  const stage = document.querySelector('#tend .stage').getBoundingClientRect();
  const f = (v) => (+v).toFixed(2);
  const box = (r) => f(r.left - stage.left) + ' ' + f(r.top - stage.top) + ' ' + f(r.width) + ' ' + f(r.height);
  const q = (s) => '"' + s + '"';
  const text = (el) => { const n = [...el.childNodes].find((c) => c.nodeType === 3 && c.textContent.trim());
    if (!n) return 'none'; const rg = document.createRange(); rg.selectNodeContents(n);
    return box(rg.getClientRects()[0]) + ' ' + q(n.textContent); };
  // the visible lines of an element's one text node: characters grouped by their line's top
  const lines = (el, clip) => {
    const n = [...el.childNodes].find((c) => c.nodeType === 3);
    if (!n) return [];
    const s = n.textContent, rg = document.createRange(), out = [];
    let cur = null;
    for (let i = 0; i < s.length; i++) {
      rg.setStart(n, i); rg.setEnd(n, i + 1);
      const r = rg.getClientRects()[0];
      if (!r) continue;
      if (!cur || Math.abs(r.top - cur.top) > 1) { cur = { top: r.top, a: i, b: i + 1 }; out.push(cur); } else cur.b = i + 1;
    }
    const cb = clip.getBoundingClientRect().bottom;
    return out.map((l) => {
      let b = l.b; while (b > l.a && s[b - 1] === ' ') b--;
      rg.setStart(n, l.a); rg.setEnd(n, b);
      const r = rg.getBoundingClientRect();
      return (r.top + r.height / 2 < cb) ? box(r) + ' ' + q(s.slice(l.a, b)) : null;
    }).filter(Boolean);
  };
  const L = [];
  const t = te.t ? te.t.name : 'A title';
  L.push('input title ' + q(t));
  L.push('input summary ' + q(te.n.summary));
  L.push('input subject ' + q(te.n.subject));
  L.push('input detail ' + q(te.n.detail));
  L.push('input code ' + q(te.n.code));
  L.push('input sel ' + te.sel + ' det ' + (te.det ? 1 : 0));
  L.push('from ' + text(document.getElementById('te-from')));
  const tt = document.querySelector('#tend .te-text');
  for (const l of lines(document.getElementById('te-sum'), tt)) L.push('text sum ' + l);
  for (const l of lines(document.getElementById('te-sub'), tt)) L.push('text sub ' + l);
  L.push('code ' + text(document.getElementById('te-code')));
  document.querySelectorAll('#te-rows .srow').forEach((r, i) => {
    L.push('row ' + i + (r.classList.contains('focused') ? ' focused ' : ' rest ') + box(r.getBoundingClientRect()) +
      ' label ' + text(r.querySelector('span')));
  });
  const log = document.getElementById('te-log');
  if (log.classList.contains('on')) for (const l of lines(log, log)) L.push('log ' + l);
  document.querySelectorAll('#tend .hints .hint').forEach((h) => {
    if (getComputedStyle(h).display === 'none') return;
    const v = h.lastElementChild, k0 = v.getBoundingClientRect().width;
    v.style.fontKerning = 'none'; const k1 = v.getBoundingClientRect().width; v.style.fontKerning = '';
    L.push('hint ' + h.dataset.a + ' prompt ' + box(h.querySelector('.gb').getBoundingClientRect()) + ' verb ' +
      text(v) + ' unkerned ' + f(k1));
  });
  return L;
})()`);

const LONG_LOG = "[trap] the title called libSceNpWebApi2:abcdEFGH-123 sceNpWebApi2CreateUserContext from " +
  "eboot.bin+0x1a2b3c4; nothing provides it yet (title thread NetWorker) ";   // no quotes: cut anywhere
const lines = ["# " + version + ", shell/design/home.html?input=pad&run=1&tend=1, 1920 x 1080, scale 1",
  "# boxes: left top width height on the stage; a text line's: a Range over its characters"];
const shots = [];
const states = [
  ["close", "te.n = Object.assign({}, TESAMPLE); te.sel = 0; te.det = false;", "te-close-1920.png"],
  ["details", "te.n = Object.assign({}, TESAMPLE); te.sel = 1; te.det = true;", "te-details-1920.png"],
  ["long", "te.n = { code: 'AR-203', summary: 'Ariel stopped the title because the frame it submitted named a " +
    "display buffer it never registered', subject: 'sceVideoOutSubmitFlip: " +
    "buffer index 7 of 3 registered, flip mode vsync, the second time in 2 frames', detail: '" + LONG_LOG.toUpperCase().repeat(6).slice(0, 760) +
    "' }; te.t = { name: 'A Title With A Rather Long Name For The Top Line' }; te.sel = 1; te.det = true;",
    "te-long-1920.png"],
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
