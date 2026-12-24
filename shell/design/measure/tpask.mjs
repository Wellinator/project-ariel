// SPDX-License-Identifier: MIT
// Measures the prototype's title page with its storage actions (shell/design/home.html ?sec=library&drives=3: openPage(),
// optList(), askRows(), pageStore()) for shell/ui_layout_test (section 34). The launcher's action row has no Favorite
// (the system records none yet), so it is hidden here, and its Options menu holds only the storage actions (the
// prototype's title settings, its rule and its foot are illustrative: the system has none), so optList is cut there.
// States: "acts" (a console title's page, Options focused: Play, Options and Information, the ring); "menu" for a
// console title (Move to USB drive, Delete), for a drive title (Copy to console storage) and with no drive (Move
// off, "No USB drive"); "ask" copy, move (each drive with its free space or why not) and delete. For each: the
// inputs (the title's name and size, each storage's label, file system, free space, read only), the boxes on the
// 1920 x 1080 stage (a text's: a Range over its characters, its width also with font-kerning none) and the hint.
// Also a screenshot of the move question.
//
// Usage: shell\design\measure\measure.ps1 -Script tpask.mjs -Query "?input=pad&sec=library&drives=3"
//   -Out shell\design\measure\tpask-1920.txt (the screenshot beside it as tpask-1920.png, local only: git ignores it).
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
  if (await ev(`!!document.querySelectorAll('#lgrid .lc').length > 0 && document.getElementById('stage').getBoundingClientRect().width === 1920`)) break;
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


const PREP = `
  const acts = [...document.querySelectorAll('#tp-acts [data-a]')];
  acts[1].style.display = 'none';
  if (!window.__optCut) { const full = optList; window.__optCut = true;
    optList = (t) => { const L = full(t), k = L.findIndex((o) => o.sep); return k < 0 ? [] : L.slice(0, k); }; }
  document.querySelectorAll('#v-title .rise, #tp-ring, .tp-play, .tp-menu, .tp-round, #tp-acts [data-a]').forEach((el) => { el.style.transition = 'none'; });
  const foot = () => { const ft = document.querySelector('#tp-menu .foot'); if (ft) ft.remove(); };`;
const INPUTS = `
  const inputs = (L, t) => {
    L.push('input title ' + f(t.size) + ' ' + q(t.name) + ' on ' + t.on);
    for (const s of STORES) L.push('input store ' + s.id + ' ' + q(sLabel(s)) + ' fs ' + s.fs + ' free ' + f(sFree(s)) + ' ro ' + (s.ro ? 1 : 0));
  };
  const hint = () => { const th = document.getElementById('tp-hint'); return q(th.textContent) + ' ' + box(th.getBoundingClientRect()); };`;
const pick = (where) => `titles.find((t) => ${where})`;

const actsState = () => ev(`(async () => {
  ${PREP}
  const t = ${pick("t.on === 'console'")};
  openPage(t); page.act = 2; layoutPage();
  ${COMMON}
  ${INPUTS}
  const L = ['state acts'];
  inputs(L, t);
  const play = document.querySelector('.tp-play');
  L.push('play ' + box(play.getBoundingClientRect()));
  const b = (k, tag) => { const el = acts[k], r = el.querySelector('.tp-round');
    L.push(tag + ' col ' + box(el.getBoundingClientRect()) + ' round ' + box(r.getBoundingClientRect()) + ' icon ' +
      box(r.querySelector('svg').getBoundingClientRect()) + ' label ' + text(el.querySelector('span'))); };
  b(2, 'options'); b(3, 'info');
  L.push('ring ' + box(document.getElementById('tp-ring').getBoundingClientRect()));
  L.push('hint ' + hint());
  return L.join('\\n');
})()`);

const menuState = (tag, where, cut) => ev(`(async () => {
  ${PREP}
  const keep = STORES.slice();
  ${cut ? "STORES.splice(1);" : ""}
  const t = ${pick(where)};
  openPage(t); page.act = 2; page.menu = true; page.menuSel = firstOn(optList(t)); layoutPage(); foot();
  ${COMMON}
  ${INPUTS}
  const L = ['state menu ' + ${JSON.stringify(tag)}];
  inputs(L, t);
  const m = document.getElementById('tp-menu');
  L.push('menu ' + box(m.getBoundingClientRect()));
  m.querySelectorAll('.it').forEach((el, i) => {
    const sp = el.querySelectorAll('span');
    L.push('item ' + i + ' ' + (el.classList.contains('hl') ? 'focused' : el.classList.contains('off') ? 'off' : 'rest') + ' ' +
      box(el.getBoundingClientRect()) + ' label ' + text(sp[0]) + ' value ' + (textNode(sp[1]) ? text(sp[1]) : 'none'));
  });
  L.push('ring ' + box(document.getElementById('tp-ring').getBoundingClientRect()));
  L.push('hint ' + hint());
  page.menu = false; STORES.splice(0, STORES.length, ...keep); layoutPage();
  return L.join('\\n');
})()`);

const askState = (k, where, sel) => ev(`(async () => {
  ${PREP}
  const t = ${pick(where)};
  openPage(t); page.act = 2; page.menu = false; page.ask = { k: ${JSON.stringify(k)}, sel: ${sel} }; layoutPage();
  ${COMMON}
  ${INPUTS}
  const L = ['state ask ' + ${JSON.stringify(k)} + ' sel ' + ${sel}];
  inputs(L, t);
  const el = document.getElementById('tp-store');
  L.push('store ' + box(el.getBoundingClientRect()) + ' acts ' + getComputedStyle(document.getElementById('tp-acts')).visibility +
    ' facts ' + getComputedStyle(document.getElementById('tp-facts')).visibility);
  const sq = el.querySelector('.sq'), sub = el.querySelector('.sub');
  L.push('sq ' + box(sq.getBoundingClientRect()));
  for (const l of lines(sq)) L.push('qline ' + l);
  L.push('sub ' + box(sub.getBoundingClientRect()));
  for (const l of lines(sub)) L.push('subline ' + l);
  el.querySelectorAll('.srow').forEach((r, i) => {
    const v = r.querySelector('.v');
    L.push('row ' + i + ' ' + (r.classList.contains('focused') ? 'focused' : r.classList.contains('off') ? 'off' : 'rest') + ' ' +
      box(r.getBoundingClientRect()) + ' label ' + text(r.firstElementChild) + ' value ' + (v && textNode(v) ? text(v) : 'none'));
  });
  L.push('hint ' + hint());
  return L.join('\\n');
})()`);

const out_l = [`# ${version}, shell/design/home.html?input=pad&sec=library&drives=3, 1920 x 1080, scale 1`,
  "# boxes: left top width height on the stage; a text's: a Range over its characters (unkerned: font-kerning none)"];
await ev(`(showSection(1), 0)`);
out_l.push(await actsState());
out_l.push(await menuState("console", "t.on === 'console'", false));
out_l.push(await menuState("drive", "t.on && t.on !== 'console'", false));
out_l.push(await menuState("nodrive", "t.on === 'console'", true));
out_l.push(await askState("copy", "t.on && t.on !== 'console'", 0));
out_l.push(await askState("move", "t.on === 'console' && t.size > 4", 1));
const shot = await cmd("Page.captureScreenshot", { format: "png" });
writeFileSync(join(dirname(out), "tpask-1920.png"), Buffer.from(shot.result.data, "base64"));
out_l.push(await askState("delete", "t.on === 'console'", 1));
writeFileSync(out, out_l.join("\n") + "\n");
console.log(`wrote ${out} (7 states)`);
ws.close();
