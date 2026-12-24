// SPDX-License-Identifier: MIT
// Measures the prototype's Settings > Storage panel (shell/design/home.html ?sec=settings&cat=N&srow=M&drives=3:
// storeVis()) for shell/ui_layout_test (section 32): in four states (the rows focused on each storage: the console's
// ext4, USB drive 1 exFAT, USB drive 2 NTFS, USB drive 3 FAT32) the inputs (the storage's total, its titles' count
// and bytes, its other files, its free space in GB as the prototype holds them, its file system, read only), then
// the boxes on the 1920 x 1080 stage of the note's lines, the bar and its two parts, the key's dots and labels and
// each fact's label and value (a text's box: a Range over its characters; its width also with font-kerning: none,
// the launcher's atlas does not kern). Also a screenshot of the console's state.
//
// Usage: shell\design\measure\measure.ps1 -Script store.mjs -Query "?input=pad&sec=settings&cat=6&srow=0&drives=3"
//   -Out shell\design\measure\store-1920.txt (the screenshot beside it as store-1920.png, local only: git ignores it).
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
  if (await ev(`!!document.querySelector('#sp-vis .stbar') && document.getElementById('stage').getBoundingClientRect().width === 1920`)) break;
  await sleep(250);
}
await sleep(500);

const measure = (row) => ev(`(async () => {
  set.row = ${row}; st.zone = 'rows'; layoutSet();
  await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
  const stage = document.getElementById('stage').getBoundingClientRect();
  const f = (v) => (+v).toFixed(2);
  const box = (r) => f(r.left - stage.left) + ' ' + f(r.top - stage.top) + ' ' + f(r.width) + ' ' + f(r.height);
  const q = (s) => '"' + s + '"';
  const rg = document.createRange();
  // a text node's box, and its width unkerned
  const text = (el) => { const n = [...el.childNodes].find((c) => c.nodeType === 3 && c.textContent.trim());
    if (!n) return 'none'; rg.selectNodeContents(n); const b = box(rg.getBoundingClientRect());
    el.style.fontKerning = 'none'; rg.selectNodeContents(n); const u = rg.getBoundingClientRect().width; el.style.fontKerning = '';
    return b + ' ' + q(n.textContent) + ' unkerned ' + f(u); };
  // the lines of an element's one text node: characters grouped by their line's top
  const lines = (el) => {
    const n = [...el.childNodes].find((c) => c.nodeType === 3);
    if (!n) return [];
    const s = n.textContent, out = [];
    let cur = null;
    for (let i = 0; i < s.length; i++) {
      rg.setStart(n, i); rg.setEnd(n, i + 1);
      const r = rg.getClientRects()[0];
      if (!r) continue;
      if (!cur || Math.abs(r.top - cur.top) > 1) { cur = { top: r.top, a: i, b: i + 1 }; out.push(cur); } else cur.b = i + 1;
    }
    return out.map((l) => { let b = l.b; while (b > l.a && s[b - 1] === ' ') b--;
      rg.setStart(n, l.a); rg.setEnd(n, b); return box(rg.getBoundingClientRect()) + ' ' + q(s.slice(l.a, b)); });
  };
  const s = STORES[set.row], L = [];
  L.push('state ' + s.id);
  L.push('input total ' + s.total + ' titles ' + sTitles(s).length + ' used ' + f(sUsed(s)) + ' other ' + s.other +
    ' free ' + f(sFree(s)) + ' fs ' + q(s.fs) + ' ro ' + (s.ro ? 1 : 0));
  L.push('input note ' + q(document.getElementById('sp-note').textContent));
  for (const l of lines(document.getElementById('sp-note'))) L.push('note ' + l);
  const vis = document.getElementById('sp-vis');
  L.push('vis ' + box(vis.getBoundingClientRect()));
  const bar = vis.querySelector('.stbar');
  L.push('bar ' + box(bar.getBoundingClientRect()));
  for (const b of bar.children) L.push('part ' + b.className + ' ' + box(b.getBoundingClientRect()) + ' css ' + b.style.width);
  for (const sp of vis.querySelectorAll('.stkey span')) L.push('key dot ' + box(sp.querySelector('i').getBoundingClientRect()) + ' text ' + text(sp));
  const dt = vis.querySelectorAll('.stfacts dt'), dd = vis.querySelectorAll('.stfacts dd');
  for (let i = 0; i < dt.length; i++) L.push('fact ' + i + ' label ' + text(dt[i]) + ' value ' + text(dd[i]));
  return L.join('\\n');
})()`);

const lines = [`# ${version}, shell/design/home.html?input=pad&sec=settings&cat=6&srow=N&drives=3, 1920 x 1080, scale 1`,
  "# boxes: left top width height on the stage; a text's: a Range over its characters (unkerned: font-kerning none)"];
const n = await ev("STORES.length");
for (let row = 0; row < n; row++) {
  lines.push(await measure(row));
  if (row === 0) {
    const shot = await cmd("Page.captureScreenshot", { format: "png" });
    writeFileSync(join(dirname(out), "store-1920.png"), Buffer.from(shot.result.data, "base64"));
  }
}
writeFileSync(out, lines.join("\n") + "\n");
console.log(`wrote ${out} (${n} states)`);
ws.close();
