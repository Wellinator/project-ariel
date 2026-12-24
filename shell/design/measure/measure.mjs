// SPDX-License-Identifier: MIT
// Measures the prototype's text where the launcher draws the same text (shell/README.md, "The system
// UI in the launcher", step 2): the baseline and width of the Home's text elements, the advance of
// every Latin-1 glyph the atlas holds in each of DESIGN.md's four styles, and a set of strings with
// and without kerning. Writes the plain text table shell/launcher/ui_layout_test.c reads.
//
// Usage: open shell/design/home.html?input=pad in Edge at a 1920 x 1080 window with --remote-debugging-port,
// wait ~6 s (the boot plays), then: node --experimental-websocket measure.mjs <port> <out.txt>
// (measure.ps1 next to this file does both).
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
// the stage at scale 1: text is rasterized and laid out at the design's own pixel size
await cmd("Emulation.setDeviceMetricsOverride", { width: 1920, height: 1080, deviceScaleFactor: 1, mobile: false });
for (let i = 0; i < 40; i++) {
  if (await ev(`document.getElementById('facts-name').textContent.length > 0 && document.getElementById('stage').getBoundingClientRect().width === 1920`)) break;
  await sleep(250);
}
await sleep(500);

// DESIGN.md's four styles, as the prototype's classes set them.
const STYLES = { HEADLINE: [48, 600, 56], TITLE: [32, 600, 40], BODY: [32, 400, 40], LABEL: [28, 400, 36] };
// The strings the launcher draws, and a few of the prototype's names.
const STRINGS = ["Your titles", "Ariel", "Cube", "Triangle", "Test program", "Last played", "Ação",
  "Left / Right: move   ·   Bottom button: play   ·   Home held: leave a title",
  "Ghost of Tsushima", "Marvel's Spider-Man 2", "Astro Bot", "32 h played · last played today",
  "AVATAR WATER Tokyo Wave", "Ready, no cover"];

const res = await ev(`(async () => {
  await document.fonts.ready;
  const stage = document.getElementById('stage');
  const sr = stage.getBoundingClientRect();
  const scale = sr.width / 1920;
  const fam = getComputedStyle(document.body).fontFamily;
  const loaded = [...document.fonts].filter(f => f.status === 'loaded').map(f => f.family + ' ' + f.weight).join(', ');
  // an element's first line: its box top, the baseline (a zero-size inline-block's bottom), its text width
  function elem(el) {
    const cs = getComputedStyle(el);
    const range = document.createRange(); range.selectNodeContents(el);
    const w = range.getBoundingClientRect().width / scale;
    const probe = document.createElement('span');
    probe.style.cssText = 'display:inline-block;width:0;height:0';
    el.insertBefore(probe, el.firstChild);
    const base = (probe.getBoundingClientRect().bottom - sr.top) / scale;
    probe.remove();
    const top = (el.getBoundingClientRect().top - sr.top) / scale;
    const left = (el.getBoundingClientRect().left - sr.left) / scale;
    return { size: parseFloat(cs.fontSize), weight: +cs.fontWeight, line: parseFloat(cs.lineHeight), top, left, base, w, text: el.textContent };
  }
  const els = {
    rowlabel: document.getElementById('rowlabel'),
    name: document.getElementById('facts-name'),
    facts: document.getElementById('facts'),
    hint: document.getElementById('home-hint'),
  };
  // the top bar (step (b)): each tab's text in an inline-block span of the tab's own line, which takes
  // exactly the line box (one line, the same font and line-height), so its top is the line's; the status
  // pill's text (.stx, a flex item: its own line box). Nobody is logged in at load (Who is playing), so the
  // pill holds the input and the clock alone, as the launcher's.
  document.querySelectorAll('.tab').forEach((tab, i) => {
    tab.innerHTML = '<span style="display:inline-block">' + tab.textContent + '</span>';
    els['tab' + i] = tab.firstChild;
  });
  els.status = document.querySelector('#status .stx');
  // the boxes: the tabs' glass pill, each tab, the status pill (border boxes, design px)
  const boxes = {};
  const boxOf = (el) => { const r = el.getBoundingClientRect();
    return [(r.left - sr.left) / scale, (r.top - sr.top) / scale, r.width / scale, r.height / scale]; };
  boxes.tabs = boxOf(document.querySelector('.tabs'));
  document.querySelectorAll('.tab').forEach((tab, i) => { boxes['tabbox' + i] = boxOf(tab); });
  boxes.statusbox = boxOf(document.getElementById('status'));
  // the Home's hint: its prompt's circle and the shape in it
  boxes.hintprompt = boxOf(document.querySelector('.hint-play .gb'));
  boxes.hintshape = boxOf(document.querySelector('.hint-play .gb svg'));
  // the row (step (c)): the first six cards and the ring with the focus on the first title, then on the third
  // (layout() places them; the move's transition switched off so the boxes are the targets), and each card's
  // filter (the dimmed ones: brightness(0.82)); the focus put back after
  { const tr = []; document.querySelectorAll('.card, #ring').forEach((el) => { tr.push([el, el.style.transition]); el.style.transition = 'none'; });
    const keep = st.sel;
    for (const sel of [0, 2]) {
      st.sel = sel; layout();
      document.querySelectorAll('#row .card').forEach((el, i) => { if (i < 6) {
        boxes['s' + sel + 'card' + i] = boxOf(el);
        boxes['s' + sel + 'card' + i].push(getComputedStyle(el).filter === 'none' ? 1 : parseFloat(getComputedStyle(el).filter.replace(/[^0-9.]/g, '')));
      } });
      boxes['s' + sel + 'ring'] = boxOf(document.getElementById('ring'));
    }
    st.sel = keep; layout(); tr.forEach(([el, t]) => { el.style.transition = t; }); }
  // the Library's grid (step (d)): the first eight covers and the ring with the focus on the first title and
  // on the eighth (the second row, scrolled to the top), each cover's filter; the grid's window and the foot
  // scrim; the focused name and facts (their text measured below, with the Library shown); the transitions off
  // so the boxes are the targets. The Home is put back after.
  const lib8 = {};
  { const tr = []; document.querySelectorAll('.lc, #lring, #lgrid').forEach((el) => { tr.push([el, el.style.transition]); el.style.transition = 'none'; });
    const keepZone = st.zone, keepSec = st.sec, keepBar = st.bar;
    st.zone = 'grid'; st.bar = 1;
    for (const ls of [0, 7]) {
      lib.sel = ls; showSection(1);
      libList().forEach((t, i) => { if (i < 8) {
        const el = lcards.get(t);
        boxes['l' + ls + 'card' + i] = boxOf(el);
        boxes['l' + ls + 'card' + i].push(getComputedStyle(el).filter === 'none' ? 1 : parseFloat(getComputedStyle(el).filter.replace(/[^0-9.]/g, '')));
      } });
      boxes['l' + ls + 'ring'] = boxOf(document.getElementById('lring'));
    }
    lib.sel = 0; showSection(1);
    boxes.gridwrap = boxOf(document.querySelector('.gridwrap'));
    boxes.footscrim = boxOf(document.querySelector('.footscrim'));
    lib8.name = elem(document.getElementById('lib-name'));
    lib8.facts = elem(document.getElementById('lib-facts'));
    st.zone = keepZone; st.bar = keepBar; showSection(keepSec);
    tr.forEach(([el, t]) => { el.style.transition = t; }); }
  // the title page (step (e1)), opened on the Library's first title: the crumb's text and chevron, the logo box,
  // the facts line, the Play pill, its icon and text, the ring around it; the rise's transition off so the boxes
  // are the targets. The Library is shown again after.
  const tp = {};
  { const rise = [...document.querySelectorAll('#v-title .rise, #tp-ring, .tp-play')];
    const tr = rise.map((el) => [el, el.style.transition]); rise.forEach((el) => { el.style.transition = 'none'; });
    openPage(libList()[0]);
    const crumb = document.querySelector('#v-title .crumb');
    const ct = [...crumb.childNodes].find((n) => n.nodeType === 3);
    const cs = document.createElement('span'); cs.textContent = ct.textContent; ct.replaceWith(cs);
    const play = document.querySelector('.tp-play');
    const pt = [...play.childNodes].find((n) => n.nodeType === 3);
    const ps = document.createElement('span'); ps.textContent = pt.textContent; pt.replaceWith(ps);
    tp.crumb = elem(cs); tp.tpfacts = elem(document.getElementById('tp-facts')); tp.tpplay = elem(ps);
    boxes.crumbicon = boxOf(crumb.querySelector('svg'));
    boxes.tplogo = boxOf(document.getElementById('tp-logo'));
    boxes.tpplay = boxOf(play);
    boxes.tpplayicon = boxOf(play.querySelector('svg'));
    boxes.tpring = boxOf(document.getElementById('tp-ring'));
    ps.replaceWith(pt); cs.replaceWith(ct);
    // step (e2): Information right after Play (the launcher's row has no Favorite or Options: hidden here), focused:
    // its round button, icon, label and the ring; then the sheet open: its box, title, name, the first two rows
    // (dt, dd) and the second row's dt, the close hint's prompt and verb. Put back after.
    const acts = [...document.querySelectorAll('#tp-acts [data-a]')];
    const sheet = document.getElementById('tp-sheet');
    const tr2 = [sheet, document.getElementById('tp-ring'), ...acts, ...document.querySelectorAll('.tp-round')]
      .map((el) => [el, el.style.transition]);
    tr2.forEach(([el]) => { el.style.transition = 'none'; });
    acts[1].style.display = acts[2].style.display = 'none';
    page.act = 3; layoutPage();
    const ib = acts[3];
    boxes.tpinfo = boxOf(ib.querySelector('.tp-round'));
    boxes.tpinfoicon = boxOf(ib.querySelector('svg'));
    boxes.tpinforing = boxOf(document.getElementById('tp-ring'));
    tp.tpinfolabel = elem(ib.querySelector('span'));
    page.info = true; layoutPage();
    boxes.tpsheet = boxOf(sheet);
    tp.sheettitle = elem(sheet.querySelector('.t48'));
    tp.sheetname = elem(document.getElementById('tp-sheet-name'));
    const dts = sheet.querySelectorAll('dt'), dds = sheet.querySelectorAll('dd');
    tp.sheetdt0 = elem(dts[0]); tp.sheetdd0 = elem(dds[0]); tp.sheetdt1 = elem(dts[1]);
    const close = sheet.querySelector('.close');
    boxes.sheetprompt = boxOf(close.querySelector('.g'));
    tp.sheetback = elem(close.querySelector('.g + span'));
    page.info = false; page.act = 0;
    acts[1].style.display = acts[2].style.display = '';
    layoutPage(); tr2.forEach(([el, t]) => { el.style.transition = t; });
    closePage(); rise.forEach((el) => { el.style.transition = tr.find(([e]) => e === el)[1]; }); }
  // Settings (step (f)): Display (the prototype's category 1) with the focus on the rail, then on its first row:
  // the first two categories' boxes and the current one's text, the first two rows' boxes, the first row's label and
  // value (each wrapped in a span), the preview's box, title, note, source mark and words. The
  // section and the focus are put back after.
  const sg = {};
  { const keepZone = st.zone, keepSec = st.sec, keepBar = st.bar;
    set.cat = 1; set.row = 0; st.bar = 2; st.zone = 'rail'; showSection(2);
    const cats = document.querySelectorAll('#srail .scat');
    boxes.scat0 = boxOf(cats[0]); boxes.scat1 = boxOf(cats[1]);
    cats[1].innerHTML = '<span>' + cats[1].textContent + '</span>';
    sg.scat1 = elem(cats[1].firstChild);
    st.zone = 'rows'; layoutSet();
    const rows = document.querySelectorAll('#srows .srow');
    boxes.srow0 = boxOf(rows[0]); boxes.srow1 = boxOf(rows[1]);
    sg.srow0label = elem(rows[0].firstChild);
    const v = rows[0].querySelector('.v');
    v.innerHTML = '<span>' + v.textContent + '</span>';
    sg.srow0value = elem(v.firstChild);
    boxes.sprev = boxOf(document.getElementById('sprev'));
    sg.sph = elem(document.getElementById('sp-h'));
    sg.spnote = elem(document.getElementById('sp-note'));
    boxes.spsrcdot = boxOf(document.querySelector('#sp-src i'));
    sg.spsrc = elem(document.querySelector('#sp-src span'));
    set.cat = 0; set.row = 0; st.zone = keepZone; st.bar = keepBar; showSection(keepSec); }
  const E = {};
  for (const k in els) E[k] = elem(els[k]);
  Object.assign(E, sg);
  E.libname = lib8.name; E.libfacts = lib8.facts;
  Object.assign(E, tp);
  // a probe line in a style: the advance of one string
  const box = document.createElement('div');
  box.style.cssText = 'position:absolute;left:0;top:0;white-space:pre;font-family:' + fam;
  stage.appendChild(box);
  function width(px, wt, s, kern) {
    box.style.fontSize = px + 'px'; box.style.fontWeight = wt; box.style.fontKerning = kern ? 'normal' : 'none';
    box.textContent = s;
    const range = document.createRange(); range.selectNodeContents(box);
    return range.getBoundingClientRect().width / scale;
  }
  const ST = ${JSON.stringify(STYLES)}, STR = ${JSON.stringify(STRINGS)};
  const adv = {}, str = {};
  for (const k in ST) {
    const [px, wt] = ST[k];
    adv[k] = [];
    for (let cp = 0x20; cp <= 0xff; cp++) {
      if (cp > 0x7e && cp < 0xa0) continue;
      // a glyph's advance alone: between two 'H's, minus the pair, so no edge effect is counted
      adv[k].push([cp, width(px, wt, 'H' + String.fromCharCode(cp) + 'H', false) - width(px, wt, 'HH', false)]);
    }
    str[k] = STR.map(s => [s, width(px, wt, s, true), width(px, wt, s, false)]);
  }
  box.remove();
  return { scale, fam, loaded, E, boxes, adv, str };
})()`);

const f = (v) => v.toFixed(3);
const L = [];
L.push(`# The prototype measured by shell/design/measure/measure.mjs (${version}, scale ${res.scale}).`);
L.push(`# font-family ${res.fam}; loaded: ${res.loaded}`);
L.push(`# elem NAME SIZE WEIGHT LINE TOP LEFT BASELINE WIDTH "TEXT"   (design px, the 1920 x 1080 stage)`);
for (const k in res.E) { const e = res.E[k]; L.push(`elem ${k} ${e.size} ${e.weight} ${e.line} ${f(e.top)} ${f(e.left)} ${f(e.base)} ${f(e.w)} "${e.text}"`); }
L.push(`# box NAME LEFT TOP WIDTH HEIGHT [BRIGHTNESS]   (border boxes, design px; a row card's filter brightness, 1 none)`);
for (const k in res.boxes) L.push(`box ${k} ${res.boxes[k].map(f).join(" ")}`);
L.push(`# adv STYLE CODEPOINT ADVANCE   (no kerning)`);
for (const k in res.adv) for (const [cp, a] of res.adv[k]) L.push(`adv ${k} ${cp} ${f(a)}`);
L.push(`# str STYLE KERNED UNKERNED "TEXT"`);
for (const k in res.str) for (const [s, a, b] of res.str[k]) L.push(`str ${k} ${f(a)} ${f(b)} "${s}"`);
writeFileSync(out, L.join("\n") + "\n", "utf8");
console.log(`wrote ${out}: ${Object.keys(res.E).length} elements, ${Object.values(res.adv).flat().length} advances; loaded ${res.loaded}`);
for (const k in res.E) console.log(k, JSON.stringify(res.E[k]));
ws.close();
