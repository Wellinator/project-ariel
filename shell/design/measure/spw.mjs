// SPDX-License-Identifier: MIT
// Measures the prototype's Settings > Power (shell/design/home.html ?sec=settings&cat=power: the category's two rows,
// layoutSet() with set.pw, layoutPreview()) for shell/ui_layout_test (section 36). States: "rail" (the rail's focus on
// Power, its rows at rest), "rows 0" and "rows 1" (a row focused), "off" (not ArielOS: both rows off, why as their
// value, the focus on the rail), "ask restart" and "ask off" (the question in the rows' place, the safe answer
// focused), each with "sel 1" (the action focused), "ask restart open" and "ask off open sel 1" (a title open behind
// Home: the question names it), "sent restart" and "sent off" (the one line, no rows). For each: the boxes on the
// 1920 x 1080 stage of the rows' box, the question's lines (.sq), each row with its label, value and chevron, the
// panel's heading lines, note lines and source line, and which hints show with the confirm hint's word (a text's
// box: a Range over its characters; its width also with font-kerning: none, the launcher's atlas does not kern).
// Also a screenshot of "ask restart".
//
// Usage: shell\design\measure\measure.ps1 -Script spw.mjs -Query "?input=pad&users=1&sec=settings&cat=power"
//   -Out shell\design\measure\spw-1920.txt (the screenshot beside it as spw-1920.png).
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
await ev(`(statusText = () => "21:40", 0)`);

const state = (tag, setup) => ev(`(async () => {
  pm.can = true; st.open = null; set.cat = CATS.findIndex((c) => c.name === "Power"); set.row = 0; set.pw = null; st.zone = "rows";
  ${setup}
  layoutSet();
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
    const s = n.textContent, o = [];
    let cur = null;
    for (let i = 0; i < s.length; i++) {
      rg.setStart(n, i); rg.setEnd(n, i + 1);
      const r = rg.getClientRects()[0];
      if (!r) continue;
      if (!cur || Math.abs(r.top - cur.top) > 1) { cur = { top: r.top, a: i, b: i + 1 }; o.push(cur); } else cur.b = i + 1;
    }
    return o.map((l) => { let b = l.b; while (b > l.a && s[b - 1] === ' ') b--;
      rg.setStart(n, l.a); rg.setEnd(n, b); return box(rg.getBoundingClientRect()) + ' ' + q(s.slice(l.a, b)); });
  };
  const shown = (el) => getComputedStyle(el).display !== 'none';
  const L = ['state ' + ${JSON.stringify(tag)}];
  const cat = document.querySelectorAll('#srail .scat')[set.cat];
  L.push('cat ' + (cat.classList.contains('focused') ? 'focused' : cat.classList.contains('current') ? 'current' : 'rest') + ' ' + q(cat.textContent));
  const rows = document.getElementById('srows');
  L.push('srows ' + box(rows.getBoundingClientRect()) + ' scroll ' + rows.scrollTop + ' ' + (rows.classList.contains('unfocused') ? 'unfocused' : 'focused'));
  const sq = rows.querySelector('.sq');
  if (sq) { L.push('sq ' + box(sq.getBoundingClientRect())); for (const l of lines(sq)) L.push('sqline ' + l); }
  rows.querySelectorAll('.srow').forEach((el, i) => {
    const v = el.querySelector('.v'), svg = v && v.querySelector('svg');
    L.push('row ' + i + ' ' + (el.classList.contains('focused') ? 'focused' : el.classList.contains('off') ? 'off' : 'rest') + ' ' +
      box(el.getBoundingClientRect()) + ' label ' + text(el.firstElementChild) + ' value ' + (v && textNode(v) ? text(v) : 'none') +
      ' chevron ' + (svg ? box(svg.getBoundingClientRect()) : 'none'));
  });
  for (const l of lines(document.getElementById('sp-h'))) L.push('head ' + l);
  for (const l of lines(document.getElementById('sp-note'))) L.push('note ' + l);
  const src = document.getElementById('sp-src');
  L.push('src ' + src.className.split(' ').find((c) => c.startsWith('src-')) + ' ' + text(src.querySelector('span')));
  const ok = document.getElementById('set-hint');
  L.push('hints secs ' + (shown(document.getElementById('set-secs')) ? 1 : 0) + ' back ' + (shown(document.getElementById('set-back')) ? 1 : 0) +
    ' ok ' + (shown(ok.parentElement) ? q(ok.textContent) : 'none'));
  return L.join('\\n');
})()`);

const out_l = [`# ${version}, shell/design/home.html?input=pad&users=1&sec=settings&cat=power, 1920 x 1080, scale 1`,
  "# boxes: left top width height on the stage; a text's: a Range over its characters (unkerned: font-kerning none)"];
const states = [
  ["rail", `st.zone = "rail";`],
  ["rows 0", ``],
  ["rows 1", `set.row = 1;`],
  ["off", `pm.can = false; st.zone = "rail";`],
  ["ask restart", `set.pw = { k: "restart", sel: 0, sent: false };`],
  ["ask off", `set.row = 1; set.pw = { k: "off", sel: 0, sent: false };`],
  ["ask restart sel 1", `set.pw = { k: "restart", sel: 1, sent: false };`],
  ["ask off sel 1", `set.row = 1; set.pw = { k: "off", sel: 1, sent: false };`],
  ["ask restart open", `st.open = titles[0]; set.pw = { k: "restart", sel: 0, sent: false };`],
  ["ask off open sel 1", `st.open = titles[0]; set.row = 1; set.pw = { k: "off", sel: 1, sent: false };`],
  ["sent restart", `set.pw = { k: "restart", sel: 1, sent: true };`],
  ["sent off", `set.row = 1; set.pw = { k: "off", sel: 1, sent: true };`],
];
for (const [tag, setup] of states) {
  out_l.push(await state(tag, setup));
  if (tag === "ask restart") {
    const shot = await cmd("Page.captureScreenshot", { format: "png" });
    writeFileSync(join(dirname(out), "spw-1920.png"), Buffer.from(shot.result.data, "base64"));
  }
}
await ev(`(st.open = null, set.pw = null, pm.can = true, layoutSet(), 0)`);
writeFileSync(out, out_l.join("\n") + "\n");
console.log(`wrote ${out} (${states.length} states)`);
ws.close();
