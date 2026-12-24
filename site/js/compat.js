// SPDX-License-Identifier: MIT
// The Compatibility tab: how far each title gets, and on which build it was last tested. Each
// release may attach a compatibility.json with the titles tested on that build; the Pages workflow
// merges them at deploy time, the newest line per title winning, into the compatibility.json next
// to this page (release asset downloads carry no CORS header, so the browser cannot read them from
// GitHub directly; docs/SITE.md, "Compatibility"). The merged shape:
//   { "titles": [ { "title": "...", "id": "PPSA00000", "level": "playable|ingame|menu|nothing",
//                   "note": "...", "build": "<tag>", "tested": "YYYY-MM-DD" } ] }
// A release's own file may give "build" and "tested" once at the top; they apply to its lines.
(function () {
	"use strict";
	var box = document.querySelector("[data-compat]");
	if (!box) return;
	var URL_ = "compatibility.json";
	var local = /^(localhost|127\.0\.0\.1)$/.test(location.hostname);
	var override = local && new URLSearchParams(location.search).get("compat");
	if (override) URL_ = override;
	var LEVELS = ["playable", "ingame", "menu", "nothing"];
	var NAMES = { playable: "Playable", ingame: "In-game", menu: "Menu", nothing: "Doesn't start" };
	var list = box.querySelector("[data-compat-list]");
	var status = box.querySelector("[data-compat-status]");
	var filters = box.querySelector("[data-compat-filters]");
	var shown = "";

	function el(tag, cls, text) {
		var e = document.createElement(tag);
		if (cls) e.className = cls;
		if (text != null) e.textContent = text;
		return e;
	}
	function say(text) { status.hidden = false; status.firstElementChild.textContent = text; list.hidden = true; filters.hidden = true; }
	function day(iso) {
		var d = new Date(iso + "T00:00:00Z");
		return isNaN(d) ? "" : d.toLocaleDateString("en-GB", { day: "numeric", month: "long", year: "numeric", timeZone: "UTC" });
	}

	function render(data) {
		var titles = (data.titles || []).filter(function (t) { return t && t.title && LEVELS.indexOf(t.level) >= 0; });
		titles.forEach(function (t) { t.build = t.build || data.build || ""; t.tested = t.tested || data.tested || ""; });
		if (!titles.length) { say("The compatibility list comes with the next build."); return; }
		titles.sort(function (a, b) {
			return LEVELS.indexOf(a.level) - LEVELS.indexOf(b.level) || a.title.localeCompare(b.title);
		});
		list.textContent = "";
		titles.forEach(function (t) {
			var li = el("li", "t-row");
			li.dataset.level = t.level;
			var name = el("div", "t-title");
			name.append(el("strong", null, t.title));
			if (t.id) name.append(el("span", "t-id", t.id));
			var lvl = el("span", "t-level lv-" + t.level);
			var m = el("i", "meter m" + (4 - LEVELS.indexOf(t.level))); m.setAttribute("aria-hidden", "true");
			lvl.append(m, NAMES[t.level]);
			var note = el("div", "t-note");
			if (t.note) note.append(el("p", null, t.note));
			var when = [t.build, t.tested ? day(t.tested) : ""].filter(Boolean).join(" · ");
			if (when) note.append(el("p", "t-when", "Tested on " + when));
			li.append(name, lvl, note);
			list.append(li);
		});
		filters.querySelectorAll("[data-count]").forEach(function (c) {
			var k = c.dataset.count;
			c.textContent = titles.filter(function (t) { return !k || t.level === k; }).length;
		});
		status.hidden = true; list.hidden = false; filters.hidden = false;
		box.dataset.state = "ready";
		filter(shown);
	}
	function filter(level) {
		shown = level;
		filters.querySelectorAll("button").forEach(function (b) { b.setAttribute("aria-pressed", b.dataset.level === level ? "true" : "false"); });
		list.querySelectorAll(".t-row").forEach(function (li) { li.hidden = !!level && li.dataset.level !== level; });
	}
	filters.addEventListener("click", function (e) {
		var b = e.target.closest("button");
		if (b) filter(b.dataset.level);
	});

	say("Loading the compatibility list.");
	fetch(URL_, { cache: "no-cache" }).then(function (res) {
		if (res.status === 404) { say("The compatibility list comes with the next build."); return; }
		if (!res.ok) { say("The compatibility list could not be loaded just now."); return; }
		return res.json().then(render);
	}).catch(function () { say("The compatibility list could not be loaded just now."); });
})();
