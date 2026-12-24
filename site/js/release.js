// SPDX-License-Identifier: MIT
// The Home download and the Download tab (the newest build shown in full, earlier ones listed): the newest builds, read from the GitHub API at page load, so a new
// build appears here with no change to the page (docs/SITE.md, "The download"). Every
// published release, pre-release or not, is listed; a daily-* tag is called a daily build.
// One request (GET /repos/{repo}/releases, newest first; drafts are never visible to it) gives
// each build's tag, date, files and the SHA-256 GitHub computes for each file (the asset's
// digest). Each row keeps only what a visitor needs: the build, the date, the image's size, its
// SHA-256 to copy, the notes and the GPL sources on its page, and the download. Unauthenticated
// calls are limited to 60 an hour per address, so one answer is kept in sessionStorage for ten
// minutes. The static row links to the releases, so the page works without JavaScript too.
(function () {
	"use strict";
	var REPO = "Wellinator/project-ariel";
	var RELEASES = "https://github.com/" + REPO + "/releases";
	var SHOWN = 5;
	var API = "https://api.github.com/repos/" + REPO + "/releases?per_page=" + (SHOWN + 5);
	// local testing only: ?api=<url of a saved answer> on localhost
	var local = /^(localhost|127\.0\.0\.1)$/.test(location.hostname);
	var override = local && new URLSearchParams(location.search).get("api");
	if (override) API = override;
	var KEY = "ariel-builds-v1:" + API, TTL = 10 * 60 * 1000;
	var IMAGE = /\.(img|raw|iso)(\.(xz|gz|zst|zip))?$/i;
	var SOURCES = /(source|gpl|legal)/i;

	var box = document.querySelector("[data-release]");
	if (!box) return;
	var status = box.querySelector("[data-builds-status]");
	var newest = box.querySelector("[data-newest]");
	var olderH = box.querySelector("[data-older-h]");
	var list = box.querySelector("[data-builds]"), more = box.querySelector("[data-more]");
	// Home: one button for the newest build, its date and size under it
	var hero = document.querySelector("[data-latest]");
	var heroGet = hero && hero.querySelector("[data-latest-get]");
	var heroMeta = hero && hero.querySelector("[data-latest-meta]");

	function size(bytes) {
		if (bytes >= 1e9) return (bytes / 1e9).toFixed(2) + " GB";
		if (bytes >= 1e6) return Math.round(bytes / 1e6) + " MB";
		return Math.max(1, Math.round(bytes / 1e3)) + " kB";
	}
	function day(iso) {
		var d = new Date(iso);
		return isNaN(d) ? "" : d.toLocaleDateString("en-GB", { day: "numeric", month: "short", year: "numeric", timeZone: "UTC" });
	}
	function el(tag, cls, text) {
		var e = document.createElement(tag);
		if (cls) e.className = cls;
		if (text != null) e.textContent = text;
		return e;
	}
	function link(href, cls, text) { var a = el("a", cls, text); a.href = href; return a; }
	function when(rel, cls) { var t = el("time", cls, day(rel.published_at)); t.dateTime = rel.published_at || ""; return t; }
	function imageOf(rel) { return (rel.assets || []).filter(function (a) { return IMAGE.test(a.name); })[0]; }
	function sourcesOf(rel, image) { return (rel.assets || []).filter(function (a) { return a !== image && SOURCES.test(a.name); })[0]; }
	function kind(image) { return (image.name.match(/\.(img|raw|iso)(\.\w+)?$/i) || [""])[0]; }

	// the newest build: its name, date, size, the full SHA-256 to compare, the download
	function feature(rel) {
		var image = imageOf(rel), sources = sourcesOf(rel, image);
		newest.textContent = "";
		var info = el("div", "n-info");
		var h = el("h3", "n-name", rel.tag_name || rel.name); h.id = "newest-h";
		h.append(" ", el("span", "chip", "Latest"));
		var meta = el("p", "n-meta");
		meta.append(when(rel, "n-date"));
		if (image) meta.append(" · " + [size(image.size), kind(image)].filter(Boolean).join(" · "));
		info.append(h, meta);
		var sha = image && image.digest ? image.digest.replace(/^sha256:/, "") : "";
		var shaRow = null;
		if (sha) {
			shaRow = el("p", "n-sha");
			var code = el("code", "hash", sha);
			var copy = el("button", "act", "Copy SHA-256");
			var said = el("span", "visually-hidden");
			said.setAttribute("aria-live", "polite");
			copy.type = "button";
			copy.addEventListener("click", function () {
				function pick() { // no clipboard: select the hash so it can be copied by hand
					var r = document.createRange(); r.selectNodeContents(code);
					var sel = getSelection(); sel.removeAllRanges(); sel.addRange(r);
					said.textContent = "SHA-256 selected";
				}
				if (!navigator.clipboard) { pick(); return; }
				navigator.clipboard.writeText(sha).then(function () {
					copy.textContent = "Copied";
					said.textContent = "SHA-256 copied";
					setTimeout(function () { copy.textContent = "Copy SHA-256"; said.textContent = ""; }, 1400);
				}, pick);
			});
			shaRow.append(el("span", "n-label", "SHA-256"), code, copy, said);
		}
		var acts = el("div", "n-acts");
		var get;
		if (image) {
			get = link(image.browser_download_url, "get get-main", "Download");
			get.setAttribute("aria-label", "Download " + image.name + ", " + size(image.size));
		} else {
			get = link(rel.html_url || RELEASES, "get get-main", "Open the build");
		}
		var links = el("p", "n-links");
		var notes = link(rel.html_url || RELEASES, null, "Release notes");
		notes.setAttribute("aria-label", "Release notes for " + (rel.tag_name || rel.name));
		links.append(notes);
		if (sources) links.append(" · ", link(sources.browser_download_url, null, "GPL sources"));
		acts.append(get, links);
		newest.append(info, acts);
		if (shaRow) newest.append(shaRow);
	}

	// an earlier build: one line, listed only
	function row(rel) {
		var image = imageOf(rel);
		var li = el("li");
		li.append(el("span", "o-name", rel.tag_name || rel.name), when(rel, "o-date"), el("span", "o-size", image ? size(image.size) : ""));
		var acts = el("span", "o-acts");
		var notes = link(rel.html_url || RELEASES, null, "Notes");
		notes.setAttribute("aria-label", "Release notes for " + (rel.tag_name || rel.name));
		acts.append(notes);
		if (image) {
			var a = link(image.browser_download_url, null, "Download");
			a.setAttribute("aria-label", "Download " + image.name + ", " + size(image.size));
			acts.append(a);
		}
		li.append(acts);
		return li;
	}

	function message(text, none) {
		status.hidden = false;
		status.firstElementChild.textContent = text;
		var a = status.querySelector("a");
		a.href = none ? "https://github.com/" + REPO : RELEASES;
		a.textContent = none ? "Follow on GitHub" : "All builds on GitHub";
		newest.hidden = true; olderH.hidden = true; list.hidden = true; more.hidden = true;
	}

	function latest(state, rel) {
		if (!hero) return;
		hero.dataset.state = state;
		var image = rel && imageOf(rel);
		if (state === "ready" && image) {
			heroGet.href = image.browser_download_url;
			heroGet.textContent = "Download";
			heroGet.setAttribute("aria-label", "Download " + image.name + ", " + size(image.size));
			heroMeta.textContent = [(/^daily-/.test(rel.tag_name) ? "Daily build, " : "Release, ") + day(rel.published_at), size(image.size), kind(image)].filter(Boolean).join(" · ");
			return;
		}
		heroGet.href = state === "ready" ? (rel.html_url || RELEASES) : state === "none" ? "https://github.com/" + REPO : RELEASES;
		heroGet.textContent = state === "ready" ? "Open the newest build" : state === "none" ? "Follow on GitHub" : "Builds on GitHub";
		heroGet.removeAttribute("aria-label");
		heroMeta.textContent = state === "ready" ? rel.tag_name || rel.name
			: state === "none" ? "No build is out yet."
			: state === "loading" ? "" : "The newest build could not be checked just now.";
	}

	function show(state, rels) {
		latest(state, rels && rels[0]);
		box.dataset.state = state;
		box.setAttribute("aria-busy", state === "loading" ? "true" : "false");
		status.setAttribute("aria-live", state === "loading" ? "off" : "polite");
		if (state === "loading") { message("Checking GitHub for builds."); return; }
		if (state === "none") { message("No build is out yet. The first one will appear on GitHub.", true); return; }
		if (state === "limit") { message("GitHub's hourly limit for this address is reached."); return; }
		if (state === "error") { message("GitHub could not be reached just now."); return; }
		status.hidden = true;
		feature(rels[0]);
		newest.hidden = false;
		list.textContent = "";
		rels.slice(1, SHOWN).forEach(function (r) { list.append(row(r)); });
		olderH.hidden = list.hidden = rels.length < 2;
		more.hidden = false;
	}

	function slim(r) {
		return { tag_name: r.tag_name, name: r.name, published_at: r.published_at, html_url: r.html_url,
			assets: (r.assets || []).map(function (a) {
				return { name: a.name, size: a.size, browser_download_url: a.browser_download_url, digest: a.digest || null };
			}) };
	}
	function cached() {
		try {
			var c = JSON.parse(sessionStorage.getItem(KEY));
			return c && Date.now() - c.at < TTL ? c : null;
		} catch (e) { return null; }
	}
	function keep(state, rels) {
		try { sessionStorage.setItem(KEY, JSON.stringify({ at: Date.now(), state: state, rels: rels })); } catch (e) {}
	}

	var c = cached();
	if (c) { show(c.state, c.rels); return; }
	show("loading");
	fetch(API, { headers: { Accept: "application/vnd.github+json" } }).then(function (res) {
		if (res.status === 404) { show("none"); return; }
		if ((res.status === 403 || res.status === 429) && res.headers.get("x-ratelimit-remaining") === "0") { show("limit"); return; }
		if (!res.ok) { show("error"); return; }
		return res.json().then(function (data) {
			var rels = (Array.isArray(data) ? data : [data]).filter(function (r) { return r && !r.draft; }).map(slim);
			if (!rels.length) { keep("none", null); show("none"); return; }
			keep("ready", rels); show("ready", rels);
		});
	}).catch(function () { show("error"); });
})();
