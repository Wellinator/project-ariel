// SPDX-License-Identifier: MIT
// Measures the prototype's Settings > Storage rows and a storage's titles (shell/design/home.html
// ?sec=settings&cat=6&srow=0&drives=3: layoutSet() with set.sl, slPreview()) for shell/ui_layout_test (section 33).
// States: "rows" (the storages' rows, the first focused: each row's box, label, value and chevron); then a storage's
// titles: the console's (the first focused), USB drive 1's (the second focused), USB drive 2's (NTFS), USB drive 3's
// (FAT32, none). For a list: the inputs (each title's name and size in GB, the storage's file system), the boxes on
// the 1920 x 1080 stage of the question line (.sq), each row and its label and value, the panel's heading lines,
// note lines, cover and facts (a text's box: a Range over its characters; its width also with font-kerning: none,
// the launcher's atlas does not kern). Also a screenshot of the console's list.
//
// Usage: shell\design\measure\measure.ps1 -Script stlist.mjs -Query "?input=pad&sec=settings&cat=6&srow=0&drives=3"
//   -Out shell\design\measure\stlist-1920.txt (the screenshot beside it as stlist-1920.png, local only: git ignores it).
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
  if (await ev(`!!document.querySelector('#srows .srow') && document.getElementById('stage').getBoundingClientRect().width === 1920`)) break;
  await sleep(250);
}
await sleep(500);

const COMMON = `
  await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
  const stage = document.getElementById('stage').getBoundingClientRect();
  const f = (v) => (+v).toFixed(2);
  const box = (r) => f(r.left - stage.left) + ' ' + f(r.top - stage.top) + ' ' + f(r.width) + ' ' + f(r.height);
  const q = (s) => '"' + s + '"';
  const rg = document.createRange();
  const textNode = (el) => [...el.childNodes].find((c) => c.nodeType === 3 && c.textContent.trim());
  const text = (el) => { const n = textNode(el); if (!n) return 'none'; rg.selectNodeContents(n); const b = box(rg.getBoundingClientRect());
    el.style.fontKerning = 'none'; rg.selectNodeContents(n); const u = rg.getBoundingClientRect().width; el.style.fontKerning = '';
    return b + ' ' + q(n.textContent) + ' unkerned ' + f(u); };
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
  const rowLines = (L) => {
    const rows = document.getElementById('srows');
    L.push('srows ' + box(rows.getBoundingClientRect()) + ' scroll ' + rows.scrollTop);
    const sq = rows.querySelector('.sq');
    if (sq) L.push('sq ' + box(sq.getBoundingClientRect()) + ' text ' + text(sq));
    rows.querySelectorAll('.srow').forEach((el, i) => {
      const v = el.querySelector('.v'), svg = v && v.querySelector('svg');
      L.push('row ' + i + ' ' + (el.classList.contains('focused') ? 'focused' : el.classList.contains('off') ? 'off' : 'rest') + ' ' +
        box(el.getBoundingClientRect()) + ' label ' + text(el.firstElementChild) + ' value ' + (v && textNode(v) ? text(v) : 'none') +
        ' chevron ' + (svg ? box(svg.getBoundingClientRect()) : 'none'));
    });
  };`;

const rowsState = () => ev(`(async () => {
  set.row = 0; set.sl = null; st.zone = 'rows'; layoutSet();
  ${COMMON}
  const L = ['state rows'];
  rowLines(L);
  return L.join('\\n');
})()`);

const listState = (i, sel) => ev(`(async () => {
  set.row = ${i}; st.zone = 'rows'; set.sl = { i: ${i}, sel: ${sel}, del: null }; layoutSet();
  ${COMMON}
  const s = STORES[${i}], list = slTitles(s), L = ['state list ' + s.id + ' sel ' + ${sel}];
  L.push('input store ' + q(sLabel(s)) + ' name ' + q(s.name) + ' ro ' + (s.ro ? 1 : 0));
  for (const t of list) L.push('input title ' + f(t.size) + ' ' + q(t.name));
  rowLines(L);
  for (const l of lines(document.getElementById('sp-h'))) L.push('head ' + l);
  for (const l of lines(document.getElementById('sp-note'))) L.push('note ' + l);
  const vis = document.getElementById('sp-vis');
  L.push('vis ' + box(vis.getBoundingClientRect()));
  const im = vis.querySelector('img');
  if (im) L.push('cover ' + box(im.getBoundingClientRect()));
  const dt = vis.querySelectorAll('.stfacts dt'), dd = vis.querySelectorAll('.stfacts dd');
  for (let k = 0; k < dt.length; k++) L.push('fact ' + k + ' label ' + text(dt[k]) + ' value ' + text(dd[k]));
  return L.join('\\n');
})()`);

const out_l = [`# ${version}, shell/design/home.html?input=pad&sec=settings&cat=6&srow=0&drives=3, 1920 x 1080, scale 1`,
  "# boxes: left top width height on the stage; a text's: a Range over its characters (unkerned: font-kerning none)"];
out_l.push(await rowsState());
const lists = [[0, 0], [1, 1], [2, 0], [3, 0]];
for (const [i, sel] of lists) {
  out_l.push(await listState(i, sel));
  if (i === 0) {
    const shot = await cmd("Page.captureScreenshot", { format: "png" });
    writeFileSync(join(dirname(out), "stlist-1920.png"), Buffer.from(shot.result.data, "base64"));
  }
}
writeFileSync(out, out_l.join("\n") + "\n");
console.log(`wrote ${out} (${1 + lists.length} states)`);
ws.close();
