// SPDX-License-Identifier: MIT
// Report a problem: the visitor drops the error report the launcher saved (the zip from
// ARIEL-REPORTS, or its report.txt). The page reads it in the browser (nothing is sent), takes the
// "key: value" head of report.txt (shell/ariel_report.c: code, title id, title name, title
// version, image commit), looks on GitHub for an open issue with the same title id and AR- code,
// and either points to it or opens the issue form filled in (GitHub fills a form's fields from
// the URL, by field id). docs/SITE.md, "Reports".
(function () {
	"use strict";
	var box = document.querySelector("[data-report]");
	if (!box) return;
	var REPO = "Wellinator/project-ariel";
	var ISSUES = "https://github.com/" + REPO + "/issues";
	var SEARCH = "https://api.github.com/search/issues";
	var local = /^(localhost|127\.0\.0\.1)$/.test(location.hostname);
	var override = local && new URLSearchParams(location.search).get("search"); // a saved answer, local tests only
	var URL_MAX = 7000; // GitHub refuses much longer issue links; the rest goes through the clipboard

	var drop = box.querySelector("[data-report-drop]");
	var file = box.querySelector("[data-report-file]");
	var status = box.querySelector("[data-report-status]");
	var found = box.querySelector("[data-report-found]");
	var facts = box.querySelector("[data-report-facts]");
	var verdict = box.querySelector("[data-report-verdict]");

	function el(tag, cls, text) {
		var e = document.createElement(tag);
		if (cls) e.className = cls;
		if (text != null) e.textContent = text;
		return e;
	}
	function say(text) { status.hidden = false; status.firstElementChild.textContent = text; }

	// ---- the zip: the central directory, then report.txt (stored or deflate) ----
	function u16(d, o) { return d.getUint16(o, true); }
	function u32(d, o) { return d.getUint32(o, true); }
	function zipText(buf) {
		var d = new DataView(buf), end = -1;
		for (var i = buf.byteLength - 22; i >= Math.max(0, buf.byteLength - 22 - 65535); i--) {
			if (u32(d, i) === 0x06054b50) { end = i; break; }
		}
		if (end < 0) return Promise.reject(new Error("not a zip"));
		var n = u16(d, end + 10), p = u32(d, end + 16);
		for (var k = 0; k < n; k++) {
			if (u32(d, p) !== 0x02014b50) break;
			var method = u16(d, p + 10), csize = u32(d, p + 20), nlen = u16(d, p + 28);
			var xlen = u16(d, p + 30), clen = u16(d, p + 32), off = u32(d, p + 42);
			var name = new TextDecoder().decode(new Uint8Array(buf, p + 46, nlen));
			if (/(^|\/)report\.txt$/.test(name)) {
				var data = off + 30 + u16(d, off + 26) + u16(d, off + 28);
				var bytes = new Uint8Array(buf, data, csize);
				if (method === 0) return Promise.resolve(new TextDecoder().decode(bytes));
				if (method !== 8 || typeof DecompressionStream === "undefined") return Promise.reject(new Error("cannot inflate"));
				var out = new Blob([bytes]).stream().pipeThrough(new DecompressionStream("deflate-raw"));
				return new Response(out).text();
			}
			p += 46 + nlen + xlen + clen;
		}
		return Promise.reject(new Error("no report.txt"));
	}

	// ---- report.txt's head: "key: value" lines ----
	function parse(text) {
		var f = {};
		text.split(/\r?\n/).forEach(function (line) {
			var m = line.match(/^([a-z][a-z' ().-]*?):\s?(.*)$/i);
			if (m && !(m[1].toLowerCase() in f)) f[m[1].toLowerCase()] = m[2].trim();
		});
		return {
			code: (f.code || "").toUpperCase(), id: (f["title id"] || "").toUpperCase(), name: f["title name"] || "",
			version: f["title version"] || "", image: f["image commit"] || "", summary: f.summary || ""
		};
	}
	var NOT = /^(not in param\.json|not found|unknown-title)/i;
	function clean(v) { return v && !NOT.test(v) ? v : ""; }

	function issueUrl(r, text, zipped) {
		var titled = /^[A-Z]{4}\d{5}$/.test(r.id);
		var q = new URLSearchParams();
		q.set("template", titled ? "title-compat.yml" : "bug-report.yml");
		q.set("title", titled ? "[Title] " + r.id + " · " + (r.code || "AR-000") + (clean(r.name) ? " · " + r.name : "")
			: "[Problem] " + (r.code ? r.code + " · " : "") + (r.summary || ""));
		if (titled) q.set("title_id", r.id);
		if (titled && clean(r.version)) q.set("title_version", r.version);
		if (r.code) q.set("error_code", r.code);
		if (clean(r.image)) q.set("image", r.image);
		var tail = zipped ? "\n\n(Drag the report zip into this box too: it carries the logs.)" : "";
		var body = "```text\n" + text.trim() + "\n```" + tail;
		var whole = ISSUES + "/new?" + q.toString() + "&report=" + encodeURIComponent(body);
		if (whole.length <= URL_MAX) return { url: whole, clip: false, body: body };
		q.set("report", "(Paste the report here: it is in your clipboard.)" + tail);
		return { url: ISSUES + "/new?" + q.toString(), clip: body, body: body };
	}

	function action(href, text, primary, clip) {
		var a = el("a", primary ? "get get-main" : "act", text);
		a.href = href; a.target = "_blank"; a.rel = "noopener";
		if (clip) a.addEventListener("click", function () { if (navigator.clipboard) navigator.clipboard.writeText(clip); });
		return a;
	}

	function show(r, text, zipped) {
		facts.textContent = "";
		[["Error", r.code || "none"], ["Title", clean(r.name) || "not named"], ["Title id", clean(r.id) || "none"],
		 ["Version", clean(r.version) || "not given"], ["Ariel image", clean(r.image) || "not given"]].forEach(function (kv) {
			var d = el("div"); d.append(el("dt", null, kv[0]), el("dd", null, kv[1])); facts.append(d);
		});
		found.hidden = false; status.hidden = true;
		var made = issueUrl(r, text, zipped);
		verdict.textContent = "";
		if (!/^[A-Z]{4}\d{5}$/.test(r.id) || !r.code) { newIssue([], made); return; }
		verdict.append(el("p", "v-line", "Looking on GitHub for an open issue with " + r.id + " and " + r.code + "."));
		var q = "repo:" + REPO + " is:issue is:open \"" + r.id + "\" \"" + r.code + "\"";
		fetch(override || SEARCH + "?per_page=5&q=" + encodeURIComponent(q), { headers: { Accept: "application/vnd.github+json" } })
			.then(function (res) { if (!res.ok) throw new Error(res.status); return res.json(); })
			.then(function (data) { newIssue((data.items || []).filter(function (i) { return !i.pull_request; }), made, r); })
			.catch(function () { newIssue(null, made, r); });
	}

	function newIssue(same, made, r) {
		verdict.textContent = "";
		if (same && same.length) {
			verdict.append(el("p", "v-line v-head", same.length === 1 ? "This problem already has an open issue:" : "These open issues have the same title and error:"));
			var ul = el("ul", "v-issues");
			same.forEach(function (i) {
				var li = el("li"), a = el("a", null, "#" + i.number + " " + i.title);
				a.href = i.html_url; a.target = "_blank"; a.rel = "noopener";
				li.append(a); ul.append(li);
			});
			verdict.append(ul,
				el("p", "v-line", "Add your report there: it helps more than a new issue. Copy it, open the issue and paste it in a comment, then drag the zip in."));
			var acts = el("p", "v-acts");
			var copy = el("button", "get get-main", "Copy the report");
			copy.type = "button";
			copy.addEventListener("click", function () {
				if (!navigator.clipboard) return;
				navigator.clipboard.writeText(made.body).then(function () { copy.textContent = "Copied"; });
			});
			acts.append(copy, action(made.url, "Open a new issue anyway", false, made.clip));
			verdict.append(acts);
			return;
		}
		verdict.append(el("p", "v-line v-head", same === null ? "GitHub could not be checked just now, so look at the open issues first if you can." : "No open issue has this title and error yet."));
		var p = el("p", "v-acts");
		p.append(action(made.url, "Open the issue on GitHub", true, made.clip));
		if (same === null) p.append(action(ISSUES + "?q=" + encodeURIComponent("is:issue is:open " + (r ? r.id + " " + r.code : "")), "Open issues", false));
		verdict.append(p);
		verdict.append(el("p", "v-line", made.clip
			? "The report is long: it goes to your clipboard when you open the issue. Paste it in the Error report box, then drag the zip in."
			: "The form opens filled in. Add what you did before it stopped, then drag the zip in for the logs."));
	}

	function read(f) {
		if (!f) return;
		say("Reading " + f.name + ".");
		var zipped = /\.zip$/i.test(f.name);
		(zipped ? f.arrayBuffer().then(zipText) : f.text()).then(function (text) {
			var r = parse(text);
			if (!r.code && !r.id) { found.hidden = true; say("This does not look like an Ariel report: no code and no title id in it."); return; }
			show(r, text, zipped);
		}).catch(function (e) {
			found.hidden = true;
			say(e && e.message === "no report.txt" ? "This zip has no report.txt." : "This file could not be read as a report.");
		});
	}
	file.addEventListener("change", function () { read(file.files[0]); });
	["dragenter", "dragover"].forEach(function (t) {
		drop.addEventListener(t, function (e) { e.preventDefault(); drop.classList.add("over"); });
	});
	["dragleave", "drop"].forEach(function (t) {
		drop.addEventListener(t, function () { drop.classList.remove("over"); });
	});
	drop.addEventListener("drop", function (e) { e.preventDefault(); read(e.dataTransfer.files[0]); });
})();
