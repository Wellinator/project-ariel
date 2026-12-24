// SPDX-License-Identifier: MIT
// Measures the prototype's power button and its menu (shell/design/home.html: .pwr, #status, #pmenu, pmLayout())
// for shell/ui_layout_test (section 35). The clock is held at "21:40" (the launcher's dump sample), so the pill's
// box does not change with the time of the run. States: "rest" (the bar's focus elsewhere), "focus" (on the
// button), "menu" (Restart focused), "menu sel 1", "menu off" (not ArielOS: both items off, why as their value),
// "ask restart" and "ask off" (the safe answer focused), "ask restart sel 1", "ask off open" (a title open behind
// Home: the question names it), "sent off". For each: the pill's and the button's boxes on the 1920 x 1080 stage,
// the icon's, the menu's, the question's lines (a Range over each line's characters) and first baseline, each
// item's box, its label's left, width, baseline and top (the font's area), its value's left, width and top. Also a
// screenshot of "ask restart".
//
// Usage: shell\design\measure\measure.ps1 -Script pwr.mjs -Query "?input=pad&users=1"
//   -Out shell\design\measure\pwr-1920.txt (the screenshot beside it as pwr-1920.png).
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
  if (await ev(`document.getElementById('facts-name').textContent.length > 0 && document.getElementById('stage').getBoundingClientRect().width === 1920`)) break;
  await sleep(250);
}
await sleep(500);
// the clock held, nobody logged in (the launcher has no users), no transition in the way of a box
await ev(`(statusText = () => "21:40", who.user = -1, who.on = false,
  document.querySelectorAll('.smenu, .pwr, .status, .tab').forEach((el) => { el.style.transition = 'none'; }), 0)`);

const state = (tag, set) => ev(`(async () => {
  Object.assign(pm, { open: false, sel: 0, ask: null, askSel: 0, sent: null, can: true });
  st.open = null; st.zone = "bar"; st.bar = 4;
  ${set}
  showSection(st.sec); pmLayout(); fillStatus(document.getElementById("status"));
  await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
  const stage = document.getElementById('stage').getBoundingClientRect();
  const f = (v) => (+v).toFixed(3);
  const box = (r) => f(r.left - stage.left) + ' ' + f(r.top - stage.top) + ' ' + f(r.width) + ' ' + f(r.height);
  const q = (s) => '"' + s + '"';
  const rg = document.createRange();
  const base = (el) => { const p = document.createElement('span'); p.style.cssText = 'display:inline-block;width:0;height:0';
    el.insertBefore(p, el.firstChild); const b = p.getBoundingClientRect().bottom - stage.top; p.remove(); return f(b); };
  // flex: the element is a flex container (an item's value, .tg), where the probe would be an item of its own and
  // say no baseline: the Range's top instead (the font's area; the same font and top as the label's: the same line)
  const text = (el, flex) => { const n = [...el.childNodes].find((c) => c.nodeType === 3 && c.textContent.length);
    if (!n) return 'none'; rg.selectNodeContents(n); const r = rg.getBoundingClientRect();
    return f(r.left - stage.left) + ' ' + f(r.width) + ' ' + (flex ? f(r.top - stage.top) : base(el)) + ' ' + q(n.textContent); };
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
      rg.setStart(n, l.a); rg.setEnd(n, b); const r = rg.getBoundingClientRect();
      return f(r.left - stage.left) + ' ' + f(r.width) + ' ' + q(s.slice(l.a, b)); });
  };
  const L = ['state ' + ${JSON.stringify(tag)}];
  const stt = document.getElementById('status'), pw = document.getElementById('pwr'), m = document.getElementById('pmenu');
  L.push('status ' + box(stt.getBoundingClientRect()) + ' text ' + text(stt.querySelector('.stx')));
  L.push('pwr ' + (pw.classList.contains('focused') ? 'focused' : 'rest') + ' ' + box(pw.getBoundingClientRect()) + ' icon ' +
    box(pw.querySelector('svg').getBoundingClientRect()));
  L.push('tab ' + [...document.querySelectorAll('.tab')].map((el) => el.classList.contains('focused') ? 'focused' : el.classList.contains('current') ? 'current' : 'rest').join(' '));
  if (pm.open) {
    L.push('menu ' + box(m.getBoundingClientRect()));
    const uq = m.querySelector('.uq');
    if (uq) { L.push('q ' + box(uq.getBoundingClientRect()) + ' base ' + base(uq)); for (const l of lines(uq)) L.push('qline ' + l); }
    m.querySelectorAll('.it').forEach((el, i) => {
      const sp = el.querySelectorAll('span');
      L.push('item ' + i + ' ' + (el.classList.contains('hl') ? 'focused' : el.classList.contains('off') ? 'off' : 'rest') + ' ' +
        box(el.getBoundingClientRect()) + ' label ' + text(sp[0]) + ' top ' + text(sp[0], true).split(' ')[2] + ' value ' + text(sp[1], true));
    });
  }
  return L.join('\\n');
})()`);

const out_l = [`# ${version}, shell/design/home.html?input=pad&users=1, 1920 x 1080, scale 1; the clock held at 21:40, nobody logged in`,
  "# boxes: left top width height on the stage; a text: left width baseline \"text\" (an item's label: then top, the font's area's;",
  "# its value: left width top \"text\"); a question's line: left width \"text\""];
out_l.push(await state("rest", `st.zone = "row"; st.bar = 0;`));
out_l.push(await state("focus", ``));
out_l.push(await state("menu", `pm.open = true;`));
out_l.push(await state("menu sel 1", `pm.open = true; pm.sel = 1;`));
out_l.push(await state("menu off", `pm.open = true; pm.can = false;`));
out_l.push(await state("ask restart", `pm.open = true; pm.ask = "restart";`));
const shot = await cmd("Page.captureScreenshot", { format: "png" });
writeFileSync(join(dirname(out), "pwr-1920.png"), Buffer.from(shot.result.data, "base64"));
out_l.push(await state("ask off", `pm.open = true; pm.ask = "off"; pm.sel = 1;`));
out_l.push(await state("ask restart sel 1", `pm.open = true; pm.ask = "restart"; pm.askSel = 1;`));
out_l.push(await state("ask off open", `pm.open = true; pm.ask = "off"; pm.sel = 1; st.open = titles[0];`));
out_l.push(await state("sent off", `pm.open = true; pm.sent = "off";`));
await ev(`(st.open = null, pm.open = false, pmLayout(), 0)`);
writeFileSync(out, out_l.join("\n") + "\n");
console.log(`wrote ${out} (10 states)`);
ws.close();
